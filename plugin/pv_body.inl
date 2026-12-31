// The body part of the mod: what M.update_gun (with M.hand_pose, the arm bones and the gun's weight and kick) and
// M.partner of mod/pragmata_vr.lua do. Included by pv_native.cpp after pv_gui.inl, inside its anonymous namespace.
// State the rest of the script reads (M.gun, M.held_name, M.hidden, M.hold, M.closed, M.still...) stays in the Lua table M.

using pvm::V;

pvm::State GUN_STATE;

// ---- engine calls with arguments ----
alignas(16) float ARG[4];
void* vec_arg(V v) { ARG[0] = static_cast<float>(v.x), ARG[1] = static_cast<float>(v.y), ARG[2] = static_cast<float>(v.z), ARG[3] = 0; return ARG; }
void* quat_arg(const pvm::R& r) {
    const pvm::Q q = pvm::quat(r);
    ARG[0] = static_cast<float>(q.x), ARG[1] = static_cast<float>(q.y), ARG[2] = static_cast<float>(q.z), ARG[3] = static_cast<float>(q.w);
    return ARG;
}
void send(Obj* o, const char* name, void* a) { reframework::InvokeRet r{}; invoke(o, name, r, { a }); }
void set_pos(Obj* j, V p) { send(j, "set_Position", vec_arg(p)); }
void set_rot(Obj* j, const pvm::R& r) { send(j, "set_Rotation", quat_arg(r)); }
void set_scale(Obj* j, double k) { send(j, "set_LocalScale", vec_arg({ k, k, k })); }
void set_flag(Obj* o, const char* name, bool v) { send(o, name, reinterpret_cast<void*>(static_cast<uintptr_t>(v))); }

V position(Obj* o, const char* name = "get_Position") { V3 v{}; vec(o, name, v); return { v.x, v.y, v.z }; }
pvm::R rot_of(Obj* j) { return { { position(j, "get_AxisX"), position(j, "get_AxisY"), position(j, "get_AxisZ") } }; }

Obj* joint(Obj* tr, const std::string& name) {
    static std::unordered_map<std::string, Obj*> names;
    Obj*& s = names[name];
    if (s == nullptr) {
        std::wstring w(name.begin(), name.end());
        s = API::get()->create_managed_string(w.c_str());
        if (s == nullptr) return nullptr;
        s->add_ref();                                       // kept for the whole game
    }
    reframework::InvokeRet r{};
    return invoke(tr, "getJointByName", r, { s }) ? static_cast<Obj*>(r.ptr) : nullptr;
}

// A joint of a child transform (the body's own skeleton).
Obj* joint_of_body(Obj* tr, const std::string& name) { return joint(tr, name); }

Obj* mesh_of(Obj* t) {
    static auto type = API::get()->tdb()->find_type("via.render.Mesh")->get_runtime_type();
    Obj* go = obj(t, "get_GameObject");
    if (go == nullptr) return nullptr;
    static auto get = go->get_type_definition()->find_method("getComponent(System.Type)");
    if (get == nullptr) return nullptr;
    auto r = get->invoke(go, { type });
    return r.exception_thrown ? nullptr : static_cast<Obj*>(r.ptr);
}

long long frame_count() {
    static auto m = API::get()->tdb()->find_method("via.Application", "get_FrameCount");
    static void* app = API::get()->get_native_singleton("via.Application");
    return static_cast<long long>(m->invoke(reinterpret_cast<Obj*>(app), NO_ARGS).dword);
}

// ---- Lua side ----
// M[name](...) with the arguments already pushed by `push`; leaves `results` values on the stack.
bool call_m(Lua& m, const char* name, int results) {
    if (lua_getfield(m.L, m.M, name) != LUA_TFUNCTION) { lua_pop(m.L, 1); return false; }
    if (lua_pcall(m.L, 0, results, 0) != LUA_OK) { lua_pop(m.L, 1); return false; }
    return true;
}

double m_number(Lua& m, const char* name, double d) {       // M[name]() as a number
    if (!call_m(m, name, 1)) return d;
    const double v = lua_isnumber(m.L, -1) ? lua_tonumber(m.L, -1) : d;
    lua_pop(m.L, 1);
    return v;
}

void push_v(lua_State* L, V v) {
    lua_createtable(L, 3, 0);
    const double a[3] = { v.x, v.y, v.z };
    for (int i = 0; i < 3; ++i) { lua_pushnumber(L, a[i]); lua_rawseti(L, -2, i + 1); }
}
void push_r(lua_State* L, const pvm::R& r) {
    lua_createtable(L, 3, 0);
    for (int i = 0; i < 3; ++i) { push_v(L, r.a[i]); lua_rawseti(L, -2, i + 1); }
}
V read_v(lua_State* L, int t) {                             // { x, y, z } as a list
    t = lua_absindex(L, t);
    double v[3];
    for (int i = 0; i < 3; ++i) { lua_rawgeti(L, t, i + 1); v[i] = lua_tonumber(L, -1); lua_pop(L, 1); }
    return { v[0], v[1], v[2] };
}
pvm::R read_r(lua_State* L, int t) {
    t = lua_absindex(L, t);
    pvm::R r;
    for (int i = 0; i < 3; ++i) { lua_rawgeti(L, t, i + 1); r.a[i] = read_v(L, -1); lua_pop(L, 1); }
    return r;
}
void set_text(Lua& m, const char* k, const char* v) { if (v) lua_pushstring(m.L, v); else lua_pushnil(m.L); lua_setfield(m.L, m.M, k); }
std::string get_text(Lua& m, const char* k) {
    lua_getfield(m.L, m.M, k);
    const char* s = lua_type(m.L, -1) == LUA_TSTRING ? lua_tostring(m.L, -1) : nullptr;
    std::string out = s ? s : "";
    lua_pop(m.L, 1);
    return out;
}
void set_nil(Lua& m, const char* k) { lua_pushnil(m.L); lua_setfield(m.L, m.M, k); }

// The script's own object for an engine object (M.gun.t / .go are used from Lua).
void push_object(lua_State* L, Obj* o) {
    lua_getglobal(L, "sdk");
    lua_getfield(L, -1, "to_managed_object");
    lua_pushinteger(L, static_cast<lua_Integer>(reinterpret_cast<uintptr_t>(o)));
    if (lua_pcall(L, 1, 1, 0) != LUA_OK) { lua_pop(L, 1); lua_pushnil(L); }
    lua_remove(L, -2);
}

// vrmod:name(args...) with `args` values on top of the stack; replaces them with one result.
bool vr(lua_State* L, const char* name, int args) {
    const int at = lua_gettop(L) - args;
    lua_getglobal(L, "vrmod");
    if (lua_isnil(L, -1)) { lua_settop(L, at); return false; }
    lua_getfield(L, -1, name);
    lua_insert(L, at + 1);                                  // function
    lua_insert(L, at + 2);                                  // self
    if (lua_pcall(L, args + 1, 1, 0) != LUA_OK) { lua_settop(L, at); return false; }
    return true;
}
double field_num(lua_State* L, int t, const char* k) {
    lua_getfield(L, t, k);
    const double v = lua_tonumber(L, -1);
    lua_pop(L, 1);
    return v;
}
V read_xyz(lua_State* L, int t) { t = lua_absindex(L, t); return { field_num(L, t, "x"), field_num(L, t, "y"), field_num(L, t, "z") }; }

struct Pose6 { V p; pvm::R r; };

pvm::Grip grip_cfg(Lua& m) { return { m.set("gun_pitch"), m.set("gun_x"), m.set("gun_y"), m.set("gun_z") }; }

// Controller in the world (1 = left, 2 = right). held = name of the weapon in the right hand, or empty.
bool hand_pose(Lua& m, int i, const std::string& held, Pose6& out) {
    lua_State* L = m.L;
    const int top = lua_gettop(L);
    const auto done = [&](bool ok) { lua_settop(L, top); return ok; };
    const char* sim = i == 2 ? "sim_hand" : "sim_left";     // simulated hands, for tests
    if (lua_getfield(L, m.M, sim) == LUA_TFUNCTION) {
        if (lua_pcall(L, 0, 2, 0) != LUA_OK || !lua_istable(L, -2) || !lua_istable(L, -1)) return done(false);
        out = { read_v(L, -2), read_r(L, -1) };
        return done(true);
    }
    lua_pop(L, 1);
    if (!vr(L, "get_controllers", 0)) return done(false);
    const int c = lua_gettop(L);
    if (luaL_len(L, c) < 2) return done(false);
    lua_geti(L, c, i);
    if (!vr(L, "get_position", 1)) return done(false);
    const V p = read_xyz(L, -1);
    if (lua_getfield(L, m.M, "still") != LUA_TTABLE) {
        lua_pop(L, 1);
        lua_createtable(L, 2, 0);
        lua_pushvalue(L, -1);
        lua_setfield(L, m.M, "still");
    }
    const int still = lua_gettop(L);
    if (p.x == 0 && p.y == 0 && p.z == 0) { lua_pushnil(L); lua_rawseti(L, still, i); return done(false); }  // asleep
    const double now = m.now();
    bool moved = true;
    if (lua_rawgeti(L, still, i) == LUA_TTABLE) {
        const int k = lua_gettop(L);
        const V q = read_xyz(L, k);
        moved = std::abs(p.x - q.x) + std::abs(p.y - q.y) + std::abs(p.z - q.z) > 0.002;
        if (!moved && now - m.num(k, "t") > 20) return done(false);     // left on the table
    }
    lua_pop(L, 1);
    if (moved) {
        lua_createtable(L, 0, 4);
        const int k = lua_gettop(L);
        m.put(k, "x", p.x), m.put(k, "y", p.y), m.put(k, "z", p.z), m.put(k, "t", now);
        lua_rawseti(L, still, i);
    }
    if (!vr(L, "get_standing_origin", 0)) return done(false);
    const V o = read_xyz(L, -1);
    lua_geti(L, c, i);
    if (!vr(L, "get_rotation", 1)) return done(false);
    const int mat = lua_gettop(L);
    pvm::R rot;
    for (int a = 0; a < 3; ++a) { lua_geti(L, mat, a); rot.a[a] = read_xyz(L, -1); lua_pop(L, 1); }
    if (!vr(L, "get_rotation_offset", 0)) return done(false);
    const int qt = lua_gettop(L);
    const double qw = field_num(L, qt, "w");
    const V qv = read_xyz(L, qt);
    V px, fx;                                               // M.pose: the levelled camera
    double rx, rz, ffx, ffz;
    V origin;
    if (lua_getfield(L, m.M, "pose") != LUA_TTABLE) return done(false);
    {
        const int q = lua_gettop(L);
        origin = read_xyz(L, q);
        rx = m.num(q, "rx"), rz = m.num(q, "rz"), ffx = m.num(q, "fx"), ffz = m.num(q, "fz");
    }
    // Tracking space to world: x = right, y = up, z = backwards of the levelled camera.
    const auto world = [&](V v) {
        const V t = pvm::cross(qv, v) * 2;
        const V r = v + t * qw + pvm::cross(qv, t);
        return V{ rx * r.x - ffx * r.z, r.y, rz * r.x - ffz * r.z };
    };
    V at = p;
    if (!held.empty()) {
        lua_geti(L, c, 1);
        if (!vr(L, "get_position", 1)) return done(false);
        const V l = read_xyz(L, -1);
        const bool has = l.x != 0 || l.y != 0 || l.z != 0;
        if (pvm::weigh(GUN_STATE, at, rot, held, has ? &l : nullptr, grip_cfg(m), m.set("gun_weight"), m.set("gun_kick"), frame_count(), now)) {
            lua_createtable(L, 0, 5);                       // M.weigh_state, for tests
            const int s = lua_gettop(L);
            m.put(s, "lag", GUN_STATE.lag), m.put(s, "two", GUN_STATE.two), m.put(s, "climb", GUN_STATE.climb), m.put(s, "procN", GUN_STATE.procN);
            lua_setfield(L, m.M, "weigh_state");
        }
    }
    const V d = world(at - o);
    const double f = m_number(m, "world_factor", 1.0);
    out.p = origin + d * f;
    out.r = { { world(rot.a[0]), world(rot.a[1]), world(rot.a[2]) } };
    return done(true);
}

// ---- the arms ----
void open_wrist(Lua& m, Obj* tr, const char* s) {
    lua_State* L = m.L;
    if (lua_getfield(L, m.M, "closed") != LUA_TTABLE || !m.yes(lua_gettop(L), s)) { lua_pop(L, 1); return; }
    lua_pushnil(L);
    lua_setfield(L, -2, s);
    lua_pop(L, 1);
    for (const char* part : { "_Forearm", "_Hand" }) {
        Obj* j = joint(tr, std::string(s) + part);
        if (j) set_scale(j, 1);
    }
}

// Two bone arm: puts the hand joint at T with rotation hr.
void bend_arm(Lua& m, Obj* tr, const std::string& s, V T, const pvm::R& hr) {
    Obj* up = joint(tr, s + "_UpperArm");
    Obj* fo = joint(tr, s + "_Forearm");
    Obj* ha = joint(tr, s + "_Hand");
    if (!up || !fo || !ha) return;
    const V S = position(up), E = position(fo), H = position(ha);
    const pvm::R Ru = rot_of(up), Rf = rot_of(fo);
    const double la = pvm::len(E - S), lb = pvm::len(H - E);
    lua_State* L = m.L;
    if (get_text(m, "hidden") == "body") {
        // Floating hands: the forearm bone is shrunk just behind the wrist, which closes the glove there.
        const double k = std::max(0.02, m.set("wrist_close"));
        const V e = T + hr.a[0] * (s == "R" ? m.set("wrist_back") : -m.set("wrist_back"));
        set_pos(fo, e);
        set_rot(fo, hr);
        set_scale(fo, k * m_number(m, "world_factor", 1.0));
        set_scale(ha, 1 / k);
        if (lua_getfield(L, m.M, "closed") != LUA_TTABLE) {
            lua_pop(L, 1);
            lua_createtable(L, 0, 2);
            lua_pushvalue(L, -1);
            lua_setfield(L, m.M, "closed");
        }
        lua_pushboolean(L, 1);
        lua_setfield(L, -2, s.c_str());
        lua_pop(L, 1);
        set_pos(ha, T);
        set_rot(ha, hr);
        return;
    }
    set_scale(fo, 1);
    set_scale(ha, 1);
    const V st = T - S;
    const double d = std::max(0.05, std::min(pvm::len(st), la + lb - 0.002));
    const V n = pvm::unit(st);
    V P{};                                                  // elbow: down and away from the body
    double rx = 1, rz = 0;
    if (lua_getfield(L, m.M, "pose") == LUA_TTABLE) rx = m.num(lua_gettop(L), "rx"), rz = m.num(lua_gettop(L), "rz");
    lua_pop(L, 1);
    const double k = s == "R" ? 0.5 : -0.5;
    V pole = { rx * k, -1, rz * k };
    pole = pole + n * -pvm::dot(pole, n);
    pole = pvm::len(pole) > 0.01 ? pvm::unit(pole) : V{ rx * k * 2, 0, rz * k * 2 };
    const double x = (d * d + la * la - lb * lb) / (2 * d);
    const double y = std::sqrt(std::max(0.0, la * la - x * x));
    const V E2 = S + n * x + pole * y;
    set_rot(up, pvm::swing(Ru, E - S, E2 - S));
    set_pos(fo, E2);
    set_rot(fo, pvm::swing(Rf, H - E, T - E2));
    set_pos(ha, T);
    set_rot(ha, hr);
}

// ---- both arms and the weapon ----
struct Held { Obj* t = nullptr; Obj* go = nullptr; std::string name; };

Held held_weapon(Obj* tr) {                                 // a visible "wp" child of the character on R_Wep
    for (Obj* c = obj(tr, "get_Child"); c != nullptr; c = obj(c, "get_Next")) {
        if (text(obj(c, "get_ParentJoint")) != "R_Wep") continue;
        Obj* go = obj(c, "get_GameObject");
        if (go == nullptr || !flag(go, "get_DrawSelf")) continue;
        const std::string name = name_of(go);
        if (name.rfind("wp", 0) == 0) return { c, go, name };
    }
    return {};
}

// gun(player transform address, M) -> true when done here
int l_gun(lua_State* L) {
    auto tr = reinterpret_cast<Obj*>(static_cast<uintptr_t>(luaL_checkinteger(L, 1)));
    luaL_checktype(L, 2, LUA_TTABLE);
    lua_settop(L, 2);
    lua_checkstack(L, 40);
    lua_getfield(L, 2, "cfg");                              // index 3
    Lua m{ L, 2, 3 };
    const auto done = [&](bool ok) { lua_pushboolean(L, ok); return 1; };
    if (tr == nullptr) return done(false);
    Obj* ha = joint(tr, "R_Hand");
    Obj* we = joint(tr, "R_Wep");
    if (!ha || !we) { set_nil(m, "gun"); return done(true); }
    const Held wp = held_weapon(tr);
    if (wp.name != get_text(m, "held_name")) {              // weapon changed: hide the stowed one now
        set_text(m, "held_name", wp.t ? wp.name.c_str() : nullptr);
        set_nil(m, "hidden");
    }
    // Hand relative to the weapon, as animated, so the fingers stay on the handle. Mirrored for the left hand.
    if (wp.t || !m.has(2, "hold")) {
        const pvm::R Rw = rot_of(we), Rh = rot_of(ha);
        const V p = pvm::inv(Rw, position(ha) - position(we));
        const pvm::R r = { { pvm::inv(Rw, Rh.a[0]), pvm::inv(Rw, Rh.a[1]), pvm::inv(Rw, Rh.a[2]) } };
        lua_createtable(L, 0, 2);
        push_v(L, p); lua_setfield(L, -2, "p");
        push_r(L, r); lua_setfield(L, -2, "r");
        lua_setfield(L, 2, "hold");
    }
    if (wp.t && get_text(m, "hidden") == "body") {          // it may be the object hidden while carried on the body
        Obj* mesh = mesh_of(wp.t);
        if (mesh && !flag(mesh, "get_DrawDefault")) set_flag(mesh, "set_DrawDefault", true);
    }
    lua_getfield(L, 2, "hold");
    lua_getfield(L, -1, "p");
    const V hp = read_v(L, -1);
    lua_getfield(L, -2, "r");
    const pvm::R hr = read_r(L, -1);
    lua_pop(L, 3);

    Pose6 g{};
    const bool gun_hand = m.on("gun_hand");
    const bool right = gun_hand && hand_pose(m, 2, wp.name, g);
    if (!(wp.t && right)) GUN_STATE.name.clear();
    const char* why = !gun_hand ? "off" : !right ? "controller asleep" : !wp.t ? "empty hand" : "ok";
    set_text(m, "gun_why", why);
    bool holds = false;
    if (right) {
        pvm::R W; V at;
        pvm::grip_frame(grip_cfg(m), g.p, g.r, 1, W, at);
        bend_arm(m, tr, "R", pvm::apply(W, hp) + at, pvm::mul(W, hr));
        if (wp.t) {
            holds = true;
            lua_createtable(L, 0, 5);
            push_v(L, at); lua_setfield(L, -2, "pos");
            push_r(L, W); lua_setfield(L, -2, "W");
            push_object(L, wp.t); lua_setfield(L, -2, "t");
            push_object(L, wp.go); lua_setfield(L, -2, "go");
            lua_pushstring(L, wp.name.c_str()); lua_setfield(L, -2, "name");
            lua_setfield(L, 2, "gun");
        }
    }
    if (!holds) set_nil(m, "gun");
    lua_pushnumber(L, holds ? GUN_STATE.two : 0), lua_setfield(L, 2, "two_hands");     // the other hand on the gun too
    if (!gun_hand || !right) open_wrist(m, tr, "R");

    const bool left_on = m.on("left_hand");
    const bool left = left_on && hand_pose(m, 1, {}, g);
    set_text(m, "left_why", !left_on ? "off" : !left ? "controller asleep" : "ok");
    if (!left) open_wrist(m, tr, "L");
    if (left) {
        // Mirror across the X of the weapon frame. The left hand bone is the mirror of the right one with its X reversed.
        pvm::R W; V at;
        pvm::grip_frame(grip_cfg(m), g.p, g.r, -1, W, at);
        const auto mir = [](V v, double k) { return V{ -v.x * k, v.y * k, v.z * k }; };
        bend_arm(m, tr, "L", pvm::apply(W, mir(hp, 1)) + at, pvm::mul(W, { { mir(hr.a[0], -1), mir(hr.a[1], 1), mir(hr.a[2], 1) } }));
    }
    return done(true);
}

// kick(M): a shot went off. drop(): nothing in the hand.
int l_kick(lua_State* L) {
    luaL_checktype(L, 1, LUA_TTABLE);
    lua_settop(L, 1);
    lua_getfield(L, 1, "cfg");
    Lua m{ L, 1, 2 };
    if (pvm::kick_shot(GUN_STATE, m.set("gun_kick"), m.now(), std::rand() / static_cast<double>(RAND_MAX))) m.count("kick_n");
    lua_pushnumber(L, GUN_STATE.two), lua_setfield(L, 1, "two_hands");      // for the vibration of the other hand
    return 0;
}
int l_drop(lua_State*) { GUN_STATE.name.clear(); return 0; }

// partner(player transform address or nil, hide, M): Diana's picture off and on. Her strand hair is switched by object.
// Keeps add_ref handles to every hidden component so Diana is always restored when she detaches from Hugh's back
// (cutscenes or walking on her own in gameplay) or when deactivate() runs even if player_transform() is nil.
struct PartnerPart { Obj* who; bool hair; bool was; };
std::vector<PartnerPart> PARTNER_HIDDEN;
Obj* PARTNER_ROOT = nullptr;

void partner_restore_all(lua_State* L, int m_idx) {
    for (auto& p : PARTNER_HIDDEN) {
        if (p.who) {
            if (flag(p.who, "get_Valid")) {
                set_flag(p.who, p.hair ? "set_DrawSelf" : "set_DrawDefault", p.was);
            }
            p.who->release();
        }
    }
    PARTNER_HIDDEN.clear();
    if (PARTNER_ROOT) { PARTNER_ROOT->release(); PARTNER_ROOT = nullptr; }
    if (L && m_idx > 0) {
        lua_pushnil(L);
        lua_setfield(L, m_idx, "partner_was");
    }
}

int l_partner(lua_State* L) {
    auto tr = lua_isnil(L, 1) ? nullptr : reinterpret_cast<Obj*>(static_cast<uintptr_t>(luaL_checkinteger(L, 1)));
    const bool hide = lua_toboolean(L, 2) != 0;
    luaL_checktype(L, 3, LUA_TTABLE);
    lua_settop(L, 3);
    lua_checkstack(L, 20);
    Obj* root = nullptr;
    for (Obj* c = tr ? obj(tr, "get_Child") : nullptr; c != nullptr && !root; c = obj(c, "get_Next")) {
        Obj* go = obj(c, "get_GameObject");
        if (go && name_of(go) == "ch05000") root = c;
    }
    // Restore immediately if hiding is off (cutscene/menu/disabled) OR Diana detached from Hugh's back (root == nullptr).
    if (!hide || !root) {
        if (!PARTNER_HIDDEN.empty() || PARTNER_ROOT != nullptr) partner_restore_all(L, 3);
        return 0;
    }
    if (PARTNER_ROOT != nullptr && PARTNER_ROOT != root) {
        partner_restore_all(L, 3);
    }
    if (PARTNER_ROOT == nullptr) {
        PARTNER_ROOT = root;
        PARTNER_ROOT->add_ref();
    }
    if (lua_getfield(L, 3, "partner_was") != LUA_TTABLE) {
        lua_pop(L, 1);
        lua_createtable(L, 0, 8);
        lua_pushvalue(L, -1);
        lua_setfield(L, 3, "partner_was");
    }
    const int was = lua_gettop(L);
    for (Obj* c = obj(root, "get_Child"); c != nullptr; c = obj(c, "get_Next")) {
        Obj* go = obj(c, "get_GameObject");
        if (go == nullptr) continue;
        const std::string name = name_of(go);
        const bool hair = name == "Hair_Strand";
        const char* get = hair ? "get_DrawSelf" : "get_DrawDefault";
        const char* set = hair ? "set_DrawSelf" : "set_DrawDefault";
        Obj* who = hair ? go : mesh_of(c);
        if (who == nullptr) continue;
        bool tracked = false;
        for (const auto& p : PARTNER_HIDDEN) {
            if (p.who == who) { tracked = true; break; }
        }
        if (!tracked) {
            const bool orig = flag(who, get);
            who->add_ref();
            PARTNER_HIDDEN.push_back({ who, hair, orig });
            lua_pushboolean(L, orig ? 1 : 0);
            lua_setfield(L, was, name.c_str());
        }
        if (flag(who, get)) set_flag(who, set, false);
    }
    return 0;
}
