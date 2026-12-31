// Camera, body turn, walking, depth, aim, bullets, drones and the held weapon: what M.update (after its camera checks),
// M.stand_height, M.face, M.unface, M.walk_look, M.linear_move, M.eye_begin, M.eye_end, M.update_aim, M.gun_muzzle,
// M.on_shell, M.drone_back, M.drone_front and M.hold_weapon of mod/pragmata_vr.lua do (see the comments there).
// Included by pv_native.cpp after pv_body.inl. Casting rays, recentring and reading menus stay calls into the script.

Obj* arg_obj(lua_State* L, int i) { return reinterpret_cast<Obj*>(static_cast<uintptr_t>(luaL_checkinteger(L, i))); }

void vector3(lua_State* L, V v) {                            // the script's Vector3f.new(x, y, z)
    lua_getglobal(L, "Vector3f");
    lua_getfield(L, -1, "new");
    lua_pushnumber(L, v.x), lua_pushnumber(L, v.y), lua_pushnumber(L, v.z);
    if (lua_pcall(L, 3, 1, 0) != LUA_OK) { lua_pop(L, 1); lua_pushnil(L); }
    lua_remove(L, -2);
}
void m_call(Lua& m, const char* name) { if (call_m(m, name, 0)) {} }
double wrap_angle(double a) { a = std::fmod(a + pvm::PI, 2 * pvm::PI); return (a < 0 ? a + 2 * pvm::PI : a) - pvm::PI; }
void set_yaw(Obj* j, double yaw) {
    ARG[0] = 0, ARG[1] = static_cast<float>(std::sin(yaw / 2)), ARG[2] = 0, ARG[3] = static_cast<float>(std::cos(yaw / 2));
    send(j, "set_Rotation", ARG);
}

struct Quat { double w; V v; };
Quat read_quat(lua_State* L, int t) { t = lua_absindex(L, t); return { field_num(L, t, "w"), read_xyz(L, t) }; }
V rotate(const Quat& q, V v) { const V t = pvm::cross(q.v, v) * 2; return v + t * q.w + pvm::cross(q.v, t); }

struct Levelled { double x, y, z, fx, fz, rx, rz; };
bool get_pose(Lua& m, Levelled& p) {                         // M.pose
    if (lua_getfield(m.L, m.M, "pose") != LUA_TTABLE) { lua_pop(m.L, 1); return false; }
    const int t = lua_gettop(m.L);
    p = { m.num(t, "x"), m.num(t, "y"), m.num(t, "z"), m.num(t, "fx"), m.num(t, "fz"), m.num(t, "rx"), m.num(t, "rz") };
    lua_pop(m.L, 1);
    return true;
}

bool headset_back(Lua& m, V& b) {                            // headset "backwards", tracking space
    lua_State* L = m.L;
    const int top = lua_gettop(L);
    if (!vr(L, "get_rotation_offset", 0)) return false;
    const Quat q = read_quat(L, -1);
    lua_pushinteger(L, 0);
    if (!vr(L, "get_rotation", 1)) { lua_settop(L, top); return false; }
    lua_geti(L, -1, 2);
    b = rotate(q, read_xyz(L, -1));
    lua_settop(L, top);
    return true;
}
bool headset_position(lua_State* L, const char* name, V& out) {     // vrmod:get_position(0) or get_standing_origin()
    const int top = lua_gettop(L);
    const bool indexed = std::string(name) == "get_position";
    if (indexed) lua_pushinteger(L, 0);
    if (!vr(L, name, indexed ? 1 : 0)) { lua_settop(L, top); return false; }
    out = read_xyz(L, -1);
    lua_settop(L, top);
    return true;
}

// ================= CORPO SEMPRE DE FRENTE (nome dado pelo usuario) =================
// ---- body turn ----  Lua: M.face / M.unface. NAO mexer sem combinar com o usuario.
struct GameRot { Obj* tr = nullptr; float q[4]{}; } GAME_ROT;

int l_unface(lua_State*) {
    if (GAME_ROT.tr == nullptr) return 0;
    memcpy(ARG, GAME_ROT.q, sizeof(ARG));
    send(GAME_ROT.tr, "set_Rotation", ARG);
    GAME_ROT.tr->release();
    GAME_ROT.tr = nullptr;
    return 0;
}

// face(player transform, M)
int l_face(lua_State* L) {
    Obj* tr = arg_obj(L, 1);
    luaL_checktype(L, 2, LUA_TTABLE);
    lua_settop(L, 2);
    lua_checkstack(L, 20);
    lua_getfield(L, 2, "cfg");
    Lua m{ L, 2, 3 };
    Levelled P;
    V b;
    if (tr == nullptr || !m.on("face_view") || !get_pose(m, P) || !headset_back(m, b)) return 0;
    const double x = -(P.rx * b.x - P.fx * b.z), z = -(P.rz * b.x - P.fz * b.z);
    if (x * x + z * z < 0.04) return 0;                     // looking straight up or down: keep the last turn
    const double y = std::atan2(x, z);
    if (GAME_ROT.tr == nullptr) {
        reframework::InvokeRet r{};
        if (!invoke(tr, "get_Rotation", r)) return 0;
        memcpy(GAME_ROT.q, r.bytes.data(), sizeof(GAME_ROT.q));
        tr->add_ref();
        GAME_ROT.tr = tr;
    }
    set_yaw(tr, y);
    lua_pushnumber(L, y * 180 / pvm::PI);
    lua_setfield(L, 2, "faced");
    return 0;
}

// walk(lx, ly, M) -> lx, ly turned to where the player looks
int l_walk(lua_State* L) {
    double lx = luaL_checknumber(L, 1), ly = luaL_checknumber(L, 2);
    luaL_checktype(L, 3, LUA_TTABLE);
    lua_settop(L, 3);
    lua_checkstack(L, 20);
    lua_getfield(L, 3, "cfg");
    Lua m{ L, 3, 4 };
    const auto out = [&](double x, double y) { lua_pushnumber(L, x); lua_pushnumber(L, y); return 2; };
    Levelled P;
    if (!m.on("walk_look") || !m.yes(3, "active") || !get_pose(m, P) || lx * lx + ly * ly < 0.02) return out(lx, ly);
    // Only while the game's own camera runs, so menus keep their plain directions.
    Obj* cs = API::get()->get_managed_singleton("app.CameraSystem");
    reframework::InvokeRet r{};
    Obj* blender = cs && invoke(cs, "getCameraBlender", r, { nullptr }) ? static_cast<Obj*>(r.ptr) : nullptr;
    if (blender == nullptr) return out(lx, ly);
    auto busy_field = blender->get_type_definition()->find_field("_BusyCameraController");
    Obj* busy = busy_field ? *static_cast<Obj**>(busy_field->get_data_raw(blender, false)) : nullptr;
    auto n_field = busy ? busy->get_type_definition()->find_field("_LastUpdateInputAndCameraObjectRotationFrameCount") : nullptr;
    if (n_field == nullptr) return out(lx, ly);
    const long long n = *static_cast<uint32_t*>(n_field->get_data_raw(busy, false));
    const long long lag = frame_count() - n;
    lua_pushinteger(L, lag);
    lua_setfield(L, 3, "cam_lag");
    V v;
    if (lag > 5 || !headset_back(m, v)) return out(lx, ly);     // a menu is open
    double x = -v.x, z = v.z;                               // look: right and forward of the game's camera
    const double l = std::sqrt(x * x + z * z);
    if (l < 0.2) return out(lx, ly);
    x /= l, z /= l;
    lua_pushnumber(L, std::atan2(x, z) * 180 / pvm::PI);
    lua_setfield(L, 3, "walk_deg");
    return out(lx * z + ly * x, ly * z - lx * x);
}

// linear(driver, M) -> true: the stick's dampers follow at once
int l_linear(lua_State* L) {
    Obj* driver = arg_obj(L, 1);
    luaL_checktype(L, 2, LUA_TTABLE);
    lua_settop(L, 2);
    lua_getfield(L, 2, "cfg");
    Lua m{ L, 2, 3 };
    const auto done = [&](bool ok) { lua_pushboolean(L, ok); return 1; };
    if (driver == nullptr || !(m.on("linear_move") && m.on("enabled") && m.yes(2, "active"))) return done(true);
    const auto object_field = [](Obj* o, const char* name) -> Obj* {
        auto f = o->get_type_definition()->find_field(name);
        return f ? *static_cast<Obj**>(f->get_data_raw(o, false)) : nullptr;
    };
    for (const char* name : { "<MoveDamperHandle>k__BackingField", "<MoveLoopDamperHandle>k__BackingField",
                              "<LStickDamperHandle>k__BackingField", "<MoveIntensityDamperHandle>k__BackingField" }) {
        Obj* handle = object_field(driver, name);
        Obj* damper = handle ? object_field(handle, "<Damper>k__BackingField") : nullptr;
        if (damper == nullptr) continue;
        auto type = damper->get_type_definition();
        auto current = type->find_field("<Current>k__BackingField"), target = type->find_field("<Target>k__BackingField");
        if (current == nullptr || target == nullptr) return done(false);
        const uint32_t size = current->get_type()->get_valuetype_size();
        if (size == 0 || size > 16) return done(false);     // not a plain value: the script does it
        memcpy(current->get_data_raw(damper, false), target->get_data_raw(damper, false), size);
    }
    m.count("linear_n");
    return done(true);
}

// ---- depth ----
struct EyeUndo { Obj* joint = nullptr; V move; } EYE;

Obj* first_joint(Obj* transform) {
    Obj* joints = obj(transform, "get_Joints");
    if (joints == nullptr) return nullptr;
    reframework::InvokeRet r{};
    return invoke(joints, "GetValue(System.Int32)", r, { nullptr }) ? static_cast<Obj*>(r.ptr) : nullptr;
}

// eye_begin(M): move the camera back by the part of the eye's offset that is not wanted.
int l_eye_begin(lua_State* L) {
    luaL_checktype(L, 1, LUA_TTABLE);
    lua_settop(L, 1);
    lua_checkstack(L, 20);
    lua_getfield(L, 1, "cfg");
    Lua m{ L, 1, 2 };
    EYE.joint = nullptr;
    const double k = m.set("depth3d") * m_number(m, "world_factor", 1.0);
    if (!m.yes(1, "active") || std::abs(k - 1) < 0.001) return 0;
    lua_pushboolean(L, 0);
    if (!vr(L, "get_current_eye_transform", 1)) return 0;
    lua_geti(L, -1, 3);
    const double e = field_num(L, lua_gettop(L), "x") * (1 - k);
    Obj* go = obj(static_cast<Obj*>(primary_camera(L)), "get_GameObject");
    Obj* joint = go ? first_joint(obj(go, "get_Transform")) : nullptr;
    if (joint == nullptr) return 0;
    const V p = position(joint), r = position(joint, "get_AxisX");
    set_pos(joint, p - r * e);
    EYE = { joint, r * e };
    return 0;
}

int l_eye_end(lua_State*) {
    if (EYE.joint == nullptr) return 0;
    set_pos(EYE.joint, position(EYE.joint) + EYE.move);
    EYE.joint = nullptr;
    return 0;
}

// ---- the view ----
// The upright height of the skeleton, except when the body is really down or the ceiling is lower.
double stand_height(Lua& m, Obj* tr, Obj* head, V root, double h, double now) {
    lua_State* L = m.L;
    const int top = lua_gettop(L);
    const double size = m_number(m, "char_factor", 1.0);
    const auto at = static_cast<lua_Integer>(reinterpret_cast<uintptr_t>(tr));
    bool fresh = lua_getfield(L, m.M, "stand") != LUA_TTABLE;
    if (!fresh) { lua_getfield(L, -1, "at"); fresh = lua_tointeger(L, -1) != at; lua_pop(L, 1); }
    if (fresh) {
        lua_pop(L, 1);
        std::vector<Obj*> chain;
        for (Obj* j = head; j != nullptr && chain.size() < 64; j = obj(j, "get_Parent")) chain.insert(chain.begin(), j);
        V pos{};
        pvm::Q rot;
        for (Obj* j : chain) {
            const V local = position(j, "get_BaseLocalPosition");
            reframework::InvokeRet r{};
            float q[4] = { 0, 0, 0, 1 };
            if (invoke(j, "get_BaseLocalRotation", r)) memcpy(q, r.bytes.data(), sizeof(q));
            pos = pos + pvm::turn(rot, local);
            rot = pvm::qmul(rot, { q[3], q[0], q[1], q[2] });
        }
        lua_createtable(L, 0, 4);
        const int s = lua_gettop(L);
        lua_pushinteger(L, at);
        lua_setfield(L, s, "at");
        m.put(s, "up", pos.y), m.put(s, "room", 9), m.put(s, "t", 0);
        lua_pushvalue(L, s);
        lua_setfield(L, m.M, "stand");
    }
    const int S = lua_gettop(L);
    const double up = m.num(S, "up");
    if (up < 1.2 || up > 2.2) { lua_settop(L, top); return h; }    // not a skeleton we know
    if (now - m.num(S, "t") > 0.1) {
        m.put(S, "t", now);
        lua_getfield(L, m.M, "trace");
        vector3(L, { root.x, root.y + 0.8, root.z });
        vector3(L, { root.x, root.y + 2.8, root.z });
        lua_pushnumber(L, 2);
        if (lua_pcall(L, 3, 1, 0) == LUA_OK) m.put(S, "room", 0.8 + lua_tonumber(L, -1));
        lua_pop(L, 1);
    }
    const double w = std::max(0.0, std::min(1.0, (h / size - 0.65) / 0.3));
    const double y = h + (up * size - h) * w;
    const double out = std::max(h, std::min(y, m.num(S, "room") - 0.15 - std::max(0.0, m.set("up"))));
    lua_settop(L, top);
    return out;
}

// view(player transform, camera transform, body transform, head joint, dt, now, M) -> true
int l_view(lua_State* L) {
    Obj* tr = arg_obj(L, 1);
    Obj* ctr = arg_obj(L, 2);
    Obj* body_tr = arg_obj(L, 3);
    Obj* head = arg_obj(L, 4);
    const double dt = luaL_checknumber(L, 5), now = luaL_checknumber(L, 6);
    luaL_checktype(L, 7, LUA_TTABLE);
    lua_settop(L, 7);
    lua_checkstack(L, 40);
    lua_getfield(L, 7, "cfg");
    Lua m{ L, 7, 8 };
    const auto done = [&](bool ok) { lua_pushboolean(L, ok); return 1; };
    Obj* joint = first_joint(ctr);
    if (!tr || !joint || !body_tr || !head) return done(false);

    // Head offset in the character frame, smoothed so walking animation does not shake the view.
    const V root = position(tr), hp = position(head);
    const V ax = position(tr, "get_AxisX"), az = position(tr, "get_AxisZ");
    const V d = hp - root;
    double r[3] = { d.x * ax.x + d.y * ax.y + d.z * ax.z, d.y, d.x * az.x + d.y * az.y + d.z * az.z };
    if (m.on("stand")) r[1] = stand_height(m, tr, head, root, r[1], now);
    double rel[3];
    if (lua_getfield(L, 7, "rel") != LUA_TTABLE) {
        lua_pop(L, 1);
        std::copy(r, r + 3, rel);
        m.put_list(7, "rel", rel, 3);
        m_call(m, "recenter");
    } else {
        lua_pop(L, 1);
        m.list(7, "rel", rel, 3);
    }
    lua_getfield(L, 7, "watch_headset");
    lua_pushnumber(L, now);
    if (lua_pcall(L, 1, 0, 0) != LUA_OK) lua_pop(L, 1);
    const double a = m.set("smooth") > 0 ? 1 - std::exp(-dt / m.set("smooth")) : 1;
    for (int i = 0; i < 3; ++i) rel[i] += (r[i] - rel[i]) * a;
    m.put_list(7, "rel", rel, 3);

    const V z = position(joint, "get_AxisZ");
    const double yaw = std::atan2(z.x, z.z), fx = -std::sin(yaw), fz = -std::cos(yaw);
    V pos = position(joint);
    double side = rel[0], front = rel[2];
    if (m.on("body_axis")) {
        const double far_ = std::sqrt(side * side + front * front);
        const double k = std::max(0.0, std::min(1.0, (far_ - 0.5) / 0.3));
        side *= k, front *= k;
    }
    const double forward = m.set("forward");
    pos.x = root.x + ax.x * side + az.x * front + fx * forward;
    pos.y = root.y + rel[1] + m.set("up");
    pos.z = root.z + ax.z * side + az.z * front + fz * forward;
    // REFramework adds the whole head movement to this camera: take out (or add) the part the world scale changes.
    const V base = pos;
    const double f = m_number(m, "world_factor", 1.0);
    if (std::abs(f - 1) > 0.001) {
        V h, o;
        if (headset_position(L, "get_position", h) && headset_position(L, "get_standing_origin", o) && vr(L, "get_rotation_offset", 0)) {
            const Quat q = read_quat(L, -1);
            lua_pop(L, 1);
            const V v = rotate(q, h - o);
            pos.x += (f - 1) * (-fz * v.x - fx * v.z);
            pos.y += (f - 1) * v.y;
            pos.z += (f - 1) * (fx * v.x - fz * v.z);
        }
    }
    set_pos(joint, pos);
    if (m.on("level")) set_yaw(joint, yaw);

    // Levelled view frame used to place the HUD, plus the left hand seen from it.
    const double rx = -fz, rz = fx;
    lua_createtable(L, 0, 7);
    const int t = lua_gettop(L);
    m.put(t, "x", base.x), m.put(t, "y", base.y), m.put(t, "z", base.z);
    m.put(t, "fx", fx), m.put(t, "fz", fz), m.put(t, "rx", rx), m.put(t, "rz", rz);
    lua_setfield(L, 7, "pose");
    vector3(L, root);
    lua_setfield(L, 7, "pose_root");

    Obj* hand = joint_of_body(body_tr, "L_Hand");
    if (hand) {
        const V h = position(hand) - pos;
        const double hr = m.set("hack_right");
        double q[3] = { h.x * rx + h.z * rz + hr, h.y + m.set("hack_up"), h.x * fx + h.z * fz + m.set("hack_fwd") };
        q[2] = std::max(0.60, std::min(0.95, q[2]));
        q[1] = std::max(-0.12, std::min(0.25, q[1]));
        const double s = hr + 0.10;                         // the slider moves the limits too
        q[0] = std::max(-0.50 * q[2] + s, std::min(-0.40 * q[2] + s, q[0]));   // 22 to 27 degrees left
        double kept[3];
        if (lua_getfield(L, 7, "hand") != LUA_TTABLE) { lua_pop(L, 1); std::copy(q, q + 3, kept); }
        else { lua_pop(L, 1); m.list(7, "hand", kept, 3); }
        const double b = 1 - std::exp(-dt / 0.25);
        for (int i = 0; i < 3; ++i) kept[i] += (q[i] - kept[i]) * b;
        m.put_list(7, "hand", kept, 3);
        if (!m.has(7, "wm_off")) {
            lua_getfield(L, 7, "find_world_matrix");
            push_object(L, body_tr);
            if (lua_pcall(L, 1, 1, 0) == LUA_OK) lua_setfield(L, 7, "wm_off"); else lua_pop(L, 1);
        }
    }
    return done(true);
}

// ---- aim and bullets ----
bool get_gun(Lua& m, V& pos, pvm::R& W, Obj*& t, Obj*& go) {   // M.gun
    lua_State* L = m.L;
    const int top = lua_gettop(L);
    if (lua_getfield(L, m.M, "gun") != LUA_TTABLE) { lua_settop(L, top); return false; }
    const int g = lua_gettop(L);
    lua_getfield(L, g, "pos");
    pos = read_v(L, -1);
    lua_getfield(L, g, "W");
    W = read_r(L, -1);
    for (auto [key, out] : { std::pair<const char*, Obj**>{ "t", &t }, { "go", &go } }) {
        lua_getfield(L, g, key);
        lua_getfield(L, -1, "get_address");
        lua_pushvalue(L, -2);
        *out = lua_pcall(L, 1, 1, 0) == LUA_OK ? reinterpret_cast<Obj*>(static_cast<uintptr_t>(lua_tointeger(L, -1))) : nullptr;
        lua_pop(L, 2);
    }
    lua_settop(L, top);
    return t != nullptr && go != nullptr;
}

V muzzle_of(V pos, const pvm::R& W, Obj* t, Obj* go) {
    static auto type = API::get()->tdb()->find_type("app.Weapon")->get_runtime_type();
    static auto get = go->get_type_definition()->find_method("getComponent(System.Type)");
    Obj* w = nullptr;
    if (get) { auto r = get->invoke(go, { type }); if (!r.exception_thrown) w = static_cast<Obj*>(r.ptr); }
    Obj* j = w ? obj(w, "getMuzzleJoint") : nullptr;
    if (j == nullptr) return pos;
    // Only the place of the muzzle inside the weapon is taken from the joint.
    return pos + pvm::apply(W, pvm::inv(rot_of(t), position(j) - position(t)));
}

// muzzle(M) -> x, y, z
int l_muzzle(lua_State* L) {
    luaL_checktype(L, 1, LUA_TTABLE);
    lua_settop(L, 1);
    lua_checkstack(L, 20);
    lua_getfield(L, 1, "cfg");
    Lua m{ L, 1, 2 };
    V pos; pvm::R W; Obj* t = nullptr; Obj* go = nullptr;
    if (!get_gun(m, pos, W, t, go)) return 0;
    const V p = muzzle_of(pos, W, t, go);
    lua_pushnumber(L, p.x), lua_pushnumber(L, p.y), lua_pushnumber(L, p.z);
    return 3;
}

pvm::R SHOT_FIRST;
double SHOT_T = -1e9;

// shell(request address, M): the bullet starts at the muzzle and follows the barrel.
int l_shell(lua_State* L) {
    auto req = reinterpret_cast<uint8_t*>(arg_obj(L, 1));
    luaL_checktype(L, 2, LUA_TTABLE);
    lua_settop(L, 2);
    lua_checkstack(L, 20);
    lua_getfield(L, 2, "cfg");
    Lua m{ L, 2, 3 };
    V pos; pvm::R W; Obj* t = nullptr; Obj* go = nullptr;
    if (req == nullptr || !m.yes(2, "in_shot") || !get_gun(m, pos, W, t, go)) return 0;
    const V mz = muzzle_of(pos, W, t, go);
    float* f = reinterpret_cast<float*>(req + 0x30);        // Position at +0x30, Rotation at +0x40 (x, y, z, w)
    const pvm::Q g{ f[7], f[4], f[5], f[6] };
    const pvm::R dir = pvm::axes(g);
    const double now = m.now();
    if (now - SHOT_T > 0.03) {                              // bullets of one shot come together; a gap is a new shot
        SHOT_FIRST = dir;
        lua_getfield(L, 2, "kick_shot");
        if (lua_pcall(L, 0, 0, 0) != LUA_OK) lua_pop(L, 1);
    }
    SHOT_T = now;
    const pvm::Q q = pvm::quat(pvm::mul(W, { { pvm::inv(SHOT_FIRST, dir.a[0]), pvm::inv(SHOT_FIRST, dir.a[1]), pvm::inv(SHOT_FIRST, dir.a[2]) } }));
    f[0] = static_cast<float>(mz.x), f[1] = static_cast<float>(mz.y), f[2] = static_cast<float>(mz.z);
    f[4] = static_cast<float>(q.x), f[5] = static_cast<float>(q.y), f[6] = static_cast<float>(q.z), f[7] = static_cast<float>(q.w);
    m.count("shots");
    return 0;
}

// aim(camera transform, M): where the reticle goes.
int l_aim(lua_State* L) {
    Obj* ctr = arg_obj(L, 1);
    luaL_checktype(L, 2, LUA_TTABLE);
    lua_settop(L, 2);
    lua_checkstack(L, 30);
    lua_getfield(L, 2, "cfg");
    Lua m{ L, 2, 3 };
    if (!m.on("reticle") || ctr == nullptr) { set_nil(m, "aim"); return 0; }
    V o = position(ctr), z = position(ctr, "get_AxisZ"), p;
    Levelled P;
    if (!get_pose(m, P)) return 0;
    p = { P.x, P.y, P.z };
    V pos; pvm::R W; Obj* t = nullptr; Obj* go = nullptr;
    if (get_gun(m, pos, W, t, go)) {                        // weapon in the real hand: follow the barrel instead
        o = muzzle_of(pos, W, t, go), p = o, z = W.a[2] * -1;
    }
    // Start beside the player, not at the camera behind the shoulder.
    const double skip = std::max(0.0, -pvm::dot(p - o, z)) + 0.3;
    set_nil(m, "aim_on");
    lua_getfield(L, 2, "trace");
    vector3(L, o - z * skip);
    vector3(L, o - z * (skip + 100));
    lua_pushnumber(L, 100);
    double d = 30;
    if (lua_pcall(L, 3, 1, 0) == LUA_OK) d = lua_tonumber(L, -1);
    lua_pop(L, 1);
    const V q = o - z * (skip + d);
    lua_createtable(L, 0, 4);
    const int a = lua_gettop(L);
    m.put(a, "x", q.x), m.put(a, "y", q.y), m.put(a, "z", q.z);
    lua_getfield(L, 2, "aim_on");
    lua_setfield(L, a, "hit");
    lua_setfield(L, 2, "aim");
    return 0;
}

// ---- drones ----
struct Drone { V was, set; };
std::unordered_map<Obj*, Drone> DRONES;
double DRONE_YAW = 0, DRONE_T = 0;
bool DRONE_SEEN = false;

bool drone_ours(Obj* tr, V q) {
    auto it = DRONES.find(tr);
    return it != DRONES.end() && std::abs(q.x - it->second.set.x) + std::abs(q.y - it->second.set.y) + std::abs(q.z - it->second.set.z) < 0.002;
}

// drone_back(drone address): the game gets its own position back before it moves it again.
int l_drone_back(lua_State* L) {
    Obj* ch = arg_obj(L, 1);
    Obj* go = ch ? obj(ch, "get_GameObject") : nullptr;
    Obj* tr = go ? obj(go, "get_Transform") : nullptr;
    if (tr && drone_ours(tr, position(tr))) set_pos(tr, DRONES[tr].was);
    return 0;
}

// drone_front(drone address, M)
int l_drone_front(lua_State* L) {
    Obj* ch = arg_obj(L, 1);
    luaL_checktype(L, 2, LUA_TTABLE);
    lua_settop(L, 2);
    lua_checkstack(L, 20);
    lua_getfield(L, 2, "cfg");
    Lua m{ L, 2, 3 };
    const double d = m.set("drones_fwd");
    Levelled P;
    if (ch == nullptr || !(d > 0 && m.on("enabled") && m.yes(2, "active") && get_pose(m, P))) return 0;
    if (!flag(ch, "get_Flied") || flag(ch, "get_Stored") || !flag(ch, "get_IsIdle") || obj(ch, "getCurrentTarget")) return 0;
    V b;
    if (!headset_back(m, b)) return 0;
    const double x = -(P.rx * b.x - P.fx * b.z), z = -(P.rz * b.x - P.fz * b.z), now = m.now();
    if (x * x + z * z > 0.04) {                             // not looking straight up or down
        const double want = std::atan2(x, z);
        if (!DRONE_SEEN || now - DRONE_T > 0.5) DRONE_YAW = want, DRONE_T = now, DRONE_SEEN = true;
        const double turn = wrap_angle(want - DRONE_YAW);
        DRONE_YAW += turn * (1 - std::exp(-(now - DRONE_T) / 0.35)), DRONE_T = now;
    }
    if (!DRONE_SEEN) return 0;
    Obj* go = obj(ch, "get_GameObject");
    Obj* tr = go ? obj(go, "get_Transform") : nullptr;
    if (tr == nullptr) return 0;
    const V at = position(tr);
    const V was = drone_ours(tr, at) ? DRONES[tr].was : at;
    const V set = { was.x + d * std::sin(DRONE_YAW), was.y, was.z + d * std::cos(DRONE_YAW) };
    set_pos(tr, set);
    if (DRONES.size() > 64) DRONES.clear();
    DRONES[tr] = { was, position(tr) };
    m.count("drone_n");
    return 0;
}

// hold(item driver, M): the chosen weapon stays in the hand.
int l_hold(lua_State* L) {
    Obj* driver = arg_obj(L, 1);
    luaL_checktype(L, 2, LUA_TTABLE);
    lua_settop(L, 2);
    lua_getfield(L, 2, "cfg");
    Lua m{ L, 2, 3 };
    if (driver == nullptr || !(m.on("hold_weapon") && m.on("enabled") && m.yes(2, "active") && m.playing())) return 0;
    auto f = driver->get_type_definition()->find_field("_ForceHoldWeaponSequence");
    Obj* unit = f ? *static_cast<Obj**>(f->get_data_raw(driver, false)) : nullptr;
    if (unit) { send(unit, "request", reinterpret_cast<void*>(static_cast<uintptr_t>(1))); m.count("hold_n"); }
    return 0;
}
