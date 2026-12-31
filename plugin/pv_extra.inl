// What runs all the time besides hands, view and pad: hiding the body, the characters' size, the game's own cameras,
// death view, recentring, render size, upscaler restart, black screen fix, infinite health and the security lasers.
// Same behaviour as the functions of the same name in mod/pragmata_vr.lua (see the comments there).
// Included after pv_pad.inl. State the script reads stays in the Lua table M.

API::Method* static_method(const char* type, const char* name) { return API::get()->tdb()->find_method(type, name); }
Obj* native_singleton(const char* name) { return reinterpret_cast<Obj*>(API::get()->get_native_singleton(name)); }

Obj* current_scene() {
    static auto m = static_method("via.SceneManager", "get_CurrentScene");
    static auto sm = native_singleton("via.SceneManager");
    if (!m || !sm) return nullptr;
    auto r = m->invoke(sm, NO_ARGS);
    return r.exception_thrown ? nullptr : static_cast<Obj*>(r.ptr);
}
Obj* runtime_type(const char* name) {
    auto t = API::get()->tdb()->find_type(name);
    return t ? t->get_runtime_type() : nullptr;
}
Obj* call1(Obj* o, const char* name, void* a) {
    reframework::InvokeRet r{};
    return invoke(o, name, r, { a }) ? static_cast<Obj*>(r.ptr) : nullptr;
}
int array_length(Obj* a) { return a ? std::max(0, integer(a, "get_Length")) : 0; }
Obj* array_at(Obj* a, int i) { return call1(a, "GetValue(System.Int32)", reinterpret_cast<void*>(static_cast<uintptr_t>(i))); }
std::vector<Obj*> find_components(const char* type) {
    std::vector<Obj*> out;
    Obj* scene = current_scene();
    Obj* rt = runtime_type(type);
    if (!scene || !rt) return out;
    Obj* a = call1(scene, "findComponents(System.Type)", rt);
    const int n = array_length(a);
    for (int i = 0; i < n; ++i) if (Obj* c = array_at(a, i)) out.push_back(c);
    return out;
}
Obj* component(Obj* go, Obj* rt) {
    if (!go || !rt) return nullptr;
    auto m = go->get_type_definition()->find_method("getComponent(System.Type)");
    if (!m) return nullptr;
    auto r = m->invoke(go, { rt });
    return r.exception_thrown ? nullptr : static_cast<Obj*>(r.ptr);
}
template <typename T> T* field_at(Obj* o, const char* name) {
    if (!o) return nullptr;
    auto f = o->get_type_definition()->find_field(name);
    return f ? static_cast<T*>(f->get_data_raw(o, false)) : nullptr;
}
Obj* object_field(Obj* o, const char* name) { auto p = field_at<Obj*>(o, name); return p ? *p : nullptr; }
// A number returned by a getter, whatever its type in the game.
double number_of(Obj* o, const char* name) {
    if (!o) return 0;
    auto m = find(o, name);
    if (!m) return 0;
    auto r = m->invoke(o, NO_ARGS);
    auto t = m->get_return_type();
    const std::string type = t ? t->get_full_name() : "";
    if (type == "System.Single") return r.f;
    if (type == "System.Double") return r.d;
    return static_cast<int32_t>(r.dword);
}
void set_bool(Obj* o, const char* name, bool v) { set_flag(o, name, v); }

// ---- body parts shown ----
void draw_default(Obj* mesh, bool v) { if (mesh) set_flag(mesh, "set_DrawDefault", v); }
Obj* child_of(Obj* tr, const char* name) {
    for (Obj* c = tr ? obj(tr, "get_Child") : nullptr; c != nullptr; c = obj(c, "get_Next")) {
        Obj* go = obj(c, "get_GameObject");
        if (go && name_of(go) == name) return c;
    }
    return nullptr;
}
Obj* mesh_at(Obj* t) { return t ? mesh_of(t) : nullptr; }

// hidden(player transform, mode "none" | "head" | "body", M)
int l_hidden(lua_State* L) {
    Obj* tr = arg_obj(L, 1);
    const std::string mode = luaL_checkstring(L, 2);
    luaL_checktype(L, 3, LUA_TTABLE);
    lua_settop(L, 3);
    lua_checkstack(L, 30);
    lua_getfield(L, 3, "cfg");
    Lua m{ L, 3, 4 };
    if (!tr) return 0;
    const auto table = [&](const char* key) {
        if (lua_getfield(L, 3, key) != LUA_TTABLE) {
            lua_pop(L, 1);
            lua_createtable(L, 0, 8);
            lua_pushvalue(L, -1);
            lua_setfield(L, 3, key);
        }
        return lua_gettop(L);
    };
    const int was = table("mat_was"), stowed = table("stowed");
    Obj* mesh = mesh_at(child_of(tr, "Body"));
    if (mesh) {
        const int n = integer(mesh, "get_MaterialNum");
        std::vector<std::string> names;
        bool has_hand = false;
        for (int i = 0; i < n; ++i) {
            names.push_back(text(call1(mesh, "getMaterialName", reinterpret_cast<void*>(static_cast<uintptr_t>(i)))));
            const auto& s = names.back();
            if (s.size() >= 5 && s.compare(s.size() - 5, 5, "_Hand") == 0) has_hand = true;
        }
        for (int i = 0; i < n; ++i) {
            const std::string& name = names[i];
            const bool head = name == "ch0000_00_HeadGimic" || name == "ch0000_00_Head";
            const bool hand = name.size() >= 5 && name.compare(name.size() - 5, 5, "_Hand") == 0;
            const bool hide = (mode != "none" && head) || (mode == "body" && has_hand && !hand);
            const bool kept = lua_getfield(L, was, name.c_str()) != LUA_TNIL;
            const bool value = lua_toboolean(L, -1) != 0;
            lua_pop(L, 1);
            const auto enable = [&](bool v) {
                reframework::InvokeRet r{};
                invoke(mesh, "setMaterialsEnable", r, { reinterpret_cast<void*>(static_cast<uintptr_t>(i)), reinterpret_cast<void*>(static_cast<uintptr_t>(v)) });
            };
            if (hide) {
                if (!kept) {
                    reframework::InvokeRet r{};
                    const bool now_on = head || (invoke(mesh, "getMaterialsEnable", r, { reinterpret_cast<void*>(static_cast<uintptr_t>(i)) }) && r.byte != 0);
                    lua_pushboolean(L, now_on);
                    lua_setfield(L, was, name.c_str());
                }
                enable(false);
            } else if (kept) {
                enable(value);
                lua_pushnil(L);
                lua_setfield(L, was, name.c_str());
            }
        }
    }
    for (const char* part : { "Head", "ch01000_face" }) draw_default(mesh_at(child_of(tr, part)), mode == "none");
    // Waist pack and the weapons carried on the body.
    Obj* body_tr = child_of(tr, "Body");
    for (Obj* t : { body_tr ? child_of(body_tr, "Hip_Carry") : nullptr, child_of(tr, "Hip_CarryDummy") }) {
        if (!t) continue;
        draw_default(mesh_at(t), mode != "body");
        for (Obj* c = obj(t, "get_Child"); c != nullptr; c = obj(c, "get_Next")) draw_default(mesh_at(c), mode != "body");
    }
    // Weapons stowed on the back arms: everything "wp" not in the hand.
    for (Obj* c = obj(tr, "get_Child"); c != nullptr; c = obj(c, "get_Next")) {
        const std::string name = name_of(obj(c, "get_GameObject"));
        if (!(name.size() > 2 && name.rfind("wp", 0) == 0 && name[2] >= '0' && name[2] <= '9')) continue;
        const bool off = mode == "body" && text(obj(c, "get_ParentJoint")) != "R_Wep";
        for (Obj* part = c; part != nullptr; part = part == c ? obj(c, "get_Child") : obj(part, "get_Next")) {
            Obj* pm = mesh_at(part);
            const std::string key = name_of(obj(part, "get_GameObject"));
            const bool ours = lua_getfield(L, stowed, key.c_str()) != LUA_TNIL;
            lua_pop(L, 1);
            if (pm && off && flag(pm, "get_DrawDefault")) {
                draw_default(pm, false);
                lua_pushboolean(L, 1);
                lua_setfield(L, stowed, key.c_str());
            } else if (pm && !off && ours) {
                draw_default(pm, true);
                lua_pushnil(L);
                lua_setfield(L, stowed, key.c_str());
            }
        }
    }
    set_text(m, "hidden", mode.c_str());
    return 0;
}

// ---- size of the characters ----
struct Sized { V was; };
std::unordered_map<Obj*, Sized> SCALED;                    // transforms held with add_ref

// scale(player transform, k, M)
int l_scale(lua_State* L) {
    Obj* own = arg_obj(L, 1);
    const double k = luaL_checknumber(L, 2);
    if (std::abs(k - 1) < 0.001) {
        for (auto& [tr, s] : SCALED) { send(tr, "set_LocalScale", vec_arg(s.was)); tr->release(); }
        SCALED.clear();
        return 0;
    }
    std::unordered_map<Obj*, Sized> seen;
    for (Obj* core : find_components("app.CharacterCore")) {
        Obj* go = obj(core, "get_GameObject");
        Obj* tr = go ? obj(go, "get_Transform") : nullptr;
        if (!tr) continue;
        auto it = SCALED.find(tr);
        if (obj(tr, "get_Parent") == own) {                 // Diana on the back: grows with the player
            if (it != SCALED.end()) send(tr, "set_LocalScale", vec_arg(it->second.was));
            continue;
        }
        Sized s;
        if (it != SCALED.end()) s = it->second;
        else { s.was = position(tr, "get_LocalScale"); tr->add_ref(); }
        seen[tr] = s;
        send(tr, "set_LocalScale", vec_arg(s.was * k));
    }
    for (auto& [tr, s] : SCALED) if (!seen.count(tr)) tr->release();
    SCALED.swap(seen);
    return 0;
}

// ---- headset ----
// watch(now, M): recentre by itself a few seconds after the headset is picked up from rest. F9 stays with the script.
int l_watch(lua_State* L) {
    const double now = luaL_checknumber(L, 1);
    luaL_checktype(L, 2, LUA_TTABLE);
    lua_settop(L, 2);
    lua_checkstack(L, 20);
    lua_getfield(L, 2, "cfg");
    Lua m{ L, 2, 3 };
    V p;
    if (!headset_position(L, "get_position", p)) return 0;
    V old{};
    double since = 0;
    bool have = lua_getfield(L, 2, "rest") == LUA_TTABLE;
    if (have) { const int t = lua_gettop(L); old = read_xyz(L, t); since = m.num(t, "t"); }
    lua_pop(L, 1);
    if (!have || std::abs(p.x - old.x) + std::abs(p.y - old.y) + std::abs(p.z - old.z) > 0.01) {
        if (have && now - since > 15) t_num(L, 2, "recenter_at", now + 5);
        lua_createtable(L, 0, 4);
        const int t = lua_gettop(L);
        m.put(t, "x", p.x), m.put(t, "y", p.y), m.put(t, "z", p.z), m.put(t, "t", now);
        lua_setfield(L, 2, "rest");
    }
    if (const auto at = t_opt(L, 2, "recenter_at"); at && now > *at) {
        t_nil(L, 2, "recenter_at");
        m_call(m, "recenter");
    }
    return 0;
}

// ---- death and the game's own cameras ----
Obj* LIFE_AT = nullptr;
Obj* LIFE_HP = nullptr;

bool dead(Obj* tr) {
    if (LIFE_AT != tr) {
        static auto type = runtime_type("app.CharacterUpdater");
        Obj* up = component(obj(tr, "get_GameObject"), type);
        Obj* hp = up ? obj(up, "get_HitPoint") : nullptr;
        if (LIFE_HP) LIFE_HP->release();
        LIFE_HP = hp, LIFE_AT = hp ? tr : nullptr;
        if (hp) hp->add_ref();
    }
    return LIFE_HP && number_of(LIFE_HP, "get_CurrentHitPoint") <= 0;
}

// hold_view(player transform, camera transform, M) -> true while the view is held at death
int l_hold_view(lua_State* L) {
    Obj* tr = arg_obj(L, 1);
    Obj* ctr = arg_obj(L, 2);
    luaL_checktype(L, 3, LUA_TTABLE);
    lua_settop(L, 3);
    lua_checkstack(L, 20);
    lua_getfield(L, 3, "cfg");
    Lua m{ L, 3, 4 };
    const auto done = [&](bool v) { lua_pushboolean(L, v); return 1; };
    if (!tr || !ctr || !dead(tr)) { set_nil(m, "fallen"); return done(false); }
    if (lua_getfield(L, 3, "fallen") != LUA_TTABLE) {
        lua_pop(L, 1);
        if (!m.yes(3, "active") || lua_getfield(L, 3, "pose") != LUA_TTABLE) return done(false);
        lua_pushvalue(L, -1);
        lua_setfield(L, 3, "fallen");
    }
    const int h = lua_gettop(L);
    const double yaw = std::atan2(-m.num(h, "fx"), -m.num(h, "fz"));
    Obj* joint = first_joint(ctr);
    if (!joint) return done(false);
    set_pos(joint, read_xyz(L, h));
    set_yaw(joint, yaw);
    lua_pushvalue(L, h);
    lua_setfield(L, 3, "pose");
    m.count("hold_n");
    return done(true);
}

// level(player transform, camera transform, camera controller's type, M): the game's own cameras, kept level.
int l_level(lua_State* L) {
    Obj* tr = arg_obj(L, 1);
    Obj* ctr = arg_obj(L, 2);
    const std::string kind = luaL_checkstring(L, 3);
    luaL_checktype(L, 4, LUA_TTABLE);
    lua_settop(L, 4);
    lua_checkstack(L, 30);
    lua_getfield(L, 4, "cfg");
    Lua m{ L, 4, 5 };
    Obj* joint = tr && ctr ? first_joint(ctr) : nullptr;
    if (!joint) return 0;
    const V z = position(joint, "get_AxisZ");
    double x = z.x, k = z.z;
    if (std::abs(z.y) > 0.97) {                             // straight down or up: the top of the picture says where it faces
        const V y = position(joint, "get_AxisY");
        const double side = z.y > 0 ? -1 : 1;
        x = y.x * side, k = y.z * side;
    }
    const double yaw = std::atan2(x, k);
    set_yaw(joint, yaw);
    if (kind == "app.EventCameraController") { m.count("flat_n"); return 0; }
    V p = position(joint);
    const V root = position(tr);
    if (!((p.x - root.x) * (p.x - root.x) + (p.z - root.z) * (p.z - root.z) < 144 && std::abs(p.y - root.y) < 5)) { m.count("flat_n"); return 0; }
    double height = 1.65;
    if (lua_getfield(L, 4, "stand") == LUA_TTABLE) {
        const int s = lua_gettop(L);
        lua_getfield(L, s, "at");
        if (reinterpret_cast<Obj*>(static_cast<uintptr_t>(lua_tointeger(L, -1))) == tr) height = m.num(s, "up", 1.65);
        lua_pop(L, 1);
    }
    lua_pop(L, 1);
    p.y = root.y + height + m.set("up");
    set_pos(joint, p);
    // The view before the headset moves it: menus hang here instead of following the head (lock_text).
    const double now = m.now(), sn = std::sin(yaw), cs = std::cos(yaw);
    double c[3] = { p.x, p.y, p.z }, r[3] = { cs, 0, -sn }, u[3] = { 0, 1, 0 }, f[3] = { -sn, 0, -cs }, far_ = 1;
    // The firmware updater has its list on the right: on the weapon page the menu swings left, over Diana (see the script).
    const auto fw_at = t_opt(L, 4, "fw_at");
    if (fw_at && now - *fw_at < 0.3) {
        double a = 0, t = now;
        bool left = false;
        if (lua_getfield(L, 4, "swing") == LUA_TTABLE) { const int w = lua_gettop(L); a = m.num(w, "a"), t = m.num(w, "t"), left = t_yes(L, w, "left"); }
        lua_pop(L, 1);
        const double xx = root.x - p.x, z2 = root.z - p.z;
        const double side = std::atan2(xx * r[0] + z2 * r[2], xx * f[0] + z2 * f[2]) * 180 / pvm::PI;
        if (side > 6) left = true; else if (side < 0) left = false;
        a += ((left ? 1 : 0) - a) * (1 - std::exp(-std::min(now - t, 0.1) / 0.2));
        lua_createtable(L, 0, 4);
        const int w = lua_gettop(L);
        m.put(w, "a", a), m.put(w, "t", now), m.put(w, "side", side), t_flag(L, w, "left", left);
        lua_setfield(L, 4, "swing");
        const double R[3] = { r[0], r[1], r[2] }, F[3] = { f[0], f[1], f[2] };
        const double back = m.num(4, "fw_back") * a, right = m.num(4, "fw_right") * a, turn = m.num(4, "fw_turn") * pvm::PI / 180 * a;
        p.x = p.x - F[0] * back + R[0] * right, p.z = p.z - F[2] * back + R[2] * right;
        set_pos(joint, p);
        set_yaw(joint, yaw + turn);
        c[0] = p.x, c[1] = p.y, c[2] = p.z;
        const double sw = 58 * pvm::PI / 180 * a, ca = std::cos(sw), sa = std::sin(sw);
        const double r1[3] = { R[0] * ca + F[0] * sa, 0, R[2] * ca + F[2] * sa }, f1[3] = { F[0] * ca - R[0] * sa, 0, F[2] * ca - R[2] * sa };
        far_ = 1 + 0.25 * a;
        const double D = m.set("text_dist") * far_, X = 0.38 * D, b = 20 * pvm::PI / 180 * a, cb = std::cos(b), sb = std::sin(b);
        const double r2[3] = { r1[0] * cb - f1[0] * sb, 0, r1[2] * cb - f1[2] * sb }, f2[3] = { f1[0] * cb + r1[0] * sb, 0, f1[2] * cb + r1[2] * sb };
        for (int i = 0; i < 3; i += 2) c[i] = c[i] + (f1[i] - f2[i]) * D + (r1[i] - r2[i]) * X;
        for (int i = 0; i < 3; ++i) r[i] = r2[i], f[i] = f2[i];
    } else {
        set_nil(m, "swing");
    }
    lua_createtable(L, 0, 6);
    const int flat = lua_gettop(L);
    m.put(flat, "t", now), m.put_list(flat, "c", c, 3), m.put_list(flat, "r", r, 3), m.put_list(flat, "u", u, 3), m.put_list(flat, "f", f, 3), m.put(flat, "far", far_);
    lua_setfield(L, 4, "flat");
    m.count("flat_n");
    return 0;
}

// ---- render size, upscaler, black screen ----
// res(M): render at cfg.res_scale of what the headset asks for.
int l_res(lua_State* L) {
    luaL_checktype(L, 1, LUA_TTABLE);
    lua_settop(L, 1);
    lua_getfield(L, 1, "cfg");
    Lua m{ L, 1, 2 };
    static auto main_view = static_method("via.SceneManager", "get_MainView");
    static auto sm = native_singleton("via.SceneManager");
    if (!main_view || !sm) return 0;
    auto view = reinterpret_cast<uint8_t*>(main_view->invoke(sm, NO_ARGS).ptr);
    if (!view) return 0;
    uint8_t* addr = *reinterpret_cast<uint8_t**>(view + 0x10);   // the window, a native object
    if (!addr) return 0;
    const uint32_t* hmd = reinterpret_cast<const uint32_t*>(addr + 0x60);
    float* cur = reinterpret_cast<float*>(addr + 0xA0);
    const float* full = reinterpret_cast<const float*>(addr + 0xA8);
    const uint32_t w = hmd[0], h = hmd[1];
    if (w < 320 || w > 8192 || h < 320 || h > 8192 || full[0] != static_cast<float>(w) || full[1] != static_cast<float>(h)) return 0;
    t_int(L, 1, "hmd_w", w), t_int(L, 1, "hmd_h", h);
    double k = std::max(50.0, std::min(100.0, m.set("res_scale"))) / 100;
    if (const auto until = t_opt(L, 1, "kick_until"); until && m.now() < *until) k *= 0.95;
    const float tw = static_cast<float>(std::floor(w * k + 0.5)), th = static_cast<float>(std::floor(h * k + 0.5));
    if (cur[0] != tw || cur[1] != th) { cur[0] = tw, cur[1] = th; t_flag(L, 1, "res_wrote", true); }
    const std::string res = std::to_string(static_cast<int>(tw)) + "x" + std::to_string(static_cast<int>(th));
    set_text(m, "res", res.c_str());
    return 0;
}

// upscaler(now, M): after a change of render size, restart the upscaler so the engine clears/rebuilds render targets.
// When UpscalingAlgorithm is None (EnableUpscaling is false), pulse FSR1 (3) for >=0.3 s and >=3 frames then restore.
int l_upscaler(lua_State* L) {
    const double now = luaL_checknumber(L, 1);
    luaL_checktype(L, 2, LUA_TTABLE);
    lua_settop(L, 2);
    static auto get = static_method("via.render.UpscalingInterface", "get_EnableUpscaling");
    static auto set = static_method("via.render.UpscalingInterface", "set_EnableUpscaling");
    static auto get_alg = static_method("via.render.UpscalingInterface", "getUpscalingAlgorithm");
    static auto set_alg = static_method("via.render.UpscalingInterface", "setUpscalingAlgorithm");
    if (!get || !set) return 0;
    lua_getfield(L, 2, "res");
    lua_getfield(L, 2, "res_seen");
    const bool changed = !lua_rawequal(L, -1, -2);
    lua_pop(L, 2);
    const bool force = t_yes(L, 2, "up_force");
    if (changed || force || (t_yes(L, 2, "res_wrote") && now - t_opt(L, 2, "up_last").value_or(-9) > 5)) {
        t_num(L, 2, "up_at", now + 0.3), t_num(L, 2, "up_last", now);
        lua_getfield(L, 2, "res");
        lua_setfield(L, 2, "res_seen");
        t_nil(L, 2, "res_wrote");
        t_nil(L, 2, "up_force");
    }
    // A screen made again leaves the HUD layer uncleared (trails): one restart. A restart makes the screen again, so
    // ResetGuard (pv_reset_guard.h) is what keeps this from looping. up_auto counts the automatic ones.
    static ResetGuard guard;
    const bool waiting = t_opt(L, 2, "up_at").has_value(), running = t_opt(L, 2, "up_off").has_value();
    if (guard.tick(now, g_screen_resets.load(), waiting, running)) {
        t_num(L, 2, "up_at", now + 0.3), t_num(L, 2, "up_last", now);
        t_int(L, 2, "up_auto", static_cast<long long>(t_opt(L, 2, "up_auto").value_or(0)) + 1);
    }
    const auto off = t_opt(L, 2, "up_off"), at = t_opt(L, 2, "up_at");
    if (off) {
        const long long frames = static_cast<long long>(t_opt(L, 2, "up_frames").value_or(0)) + 1;
        t_int(L, 2, "up_frames", frames);
        if (now >= *off + 0.3 && frames >= 3) {
            if (t_yes(L, 2, "up_pulse")) {
                set->invoke(nullptr, { nullptr });
                if (set_alg) {
                    const uintptr_t orig = static_cast<uintptr_t>(static_cast<long long>(t_opt(L, 2, "up_orig_alg").value_or(0)));
                    set_alg->invoke(nullptr, { reinterpret_cast<void*>(orig) });
                }
            } else {
                set->invoke(nullptr, { reinterpret_cast<void*>(static_cast<uintptr_t>(1)) });
            }
            t_nil(L, 2, "up_off");
            t_nil(L, 2, "up_frames");
            t_nil(L, 2, "up_pulse");
            t_nil(L, 2, "up_orig_alg");
            t_int(L, 2, "up_n", static_cast<long long>(t_opt(L, 2, "up_n").value_or(0)) + 1);
        }
    } else if (at && now >= *at) {
        if (get->invoke(nullptr, NO_ARGS).byte != 0) {
            t_nil(L, 2, "up_at");
            t_num(L, 2, "up_off", now);
            t_int(L, 2, "up_frames", 0);
            t_flag(L, 2, "up_pulse", false);
            set->invoke(nullptr, { nullptr });
        } else if (get_alg && set_alg) {
            const uint32_t alg = get_alg->invoke(nullptr, NO_ARGS).dword;
            if (alg == 0 || now >= *at + 2.0) {
                t_nil(L, 2, "up_at");
                t_num(L, 2, "up_off", now);
                t_int(L, 2, "up_frames", 0);
                t_flag(L, 2, "up_pulse", true);
                t_int(L, 2, "up_orig_alg", static_cast<long long>(alg));
                set_alg->invoke(nullptr, { reinterpret_cast<void*>(static_cast<uintptr_t>(3)) }); // FSR1
                set->invoke(nullptr, { reinterpret_cast<void*>(static_cast<uintptr_t>(1)) });
            }
        }
    }
    return 0;
}

// health(M): infinite health, the game's own flags plus a refill.
int l_health(lua_State* L) {
    const double now = luaL_checknumber(L, 1);
    luaL_checktype(L, 2, LUA_TTABLE);
    lua_settop(L, 2);
    lua_getfield(L, 2, "cfg");
    Lua m{ L, 2, 3 };
    const bool god = m.on("god"), was = t_yes(L, 2, "god_on");
    if (!god && !was) return 0;
    if (god && was && now - t_opt(L, 2, "god_t").value_or(0) < 0.25) return 0;
    t_num(L, 2, "god_t", now);
    Obj* cm = API::get()->get_managed_singleton("app.CharacterManager");
    Obj* h = cm ? obj(cm, "getPlayerHandle()") : nullptr;
    static auto type = runtime_type("app.CharacterUpdater");
    Obj* up = h ? component(obj(h, "get_GameObject"), type) : nullptr;
    Obj* hp = up ? obj(up, "get_HitPoint") : nullptr;
    if (!hp) return 0;
    set_bool(hp, "set_NoDamage", god);
    set_bool(hp, "set_Immortal", god);
    t_flag(L, 2, "god_on", god);
    if (god && number_of(hp, "get_CurrentHitPoint") < number_of(hp, "get_DefaultHitPoint")) obj(h, "recoveryHitPointFull");
    return 0;
}

// lasers(now, M): a beam that died while the laser keeps hurting is lit again by the game's own method.
// Cache discovered laser components and rescan the scene only every 5 s so rooms without lasers cost ~0 ms.
struct Try { int n; double t; };
struct LaserEntry { Obj* b; const char* light; };
std::unordered_map<Obj*, Try> LASERS;
std::vector<LaserEntry> LASER_CACHE;
double LASER_T = 0;
double LASER_SCAN_T = -10.0;

int l_lasers(lua_State* L) {
    const double now = luaL_checknumber(L, 1);
    luaL_checktype(L, 2, LUA_TTABLE);
    lua_settop(L, 2);
    if (now - LASER_T < 0.5) return 0;
    LASER_T = now;
    Lua m{ L, 2, 2 };
    const std::pair<const char*, const char*> types[] = {
        { "app.sm32_037_10ObjectBehavior", "putLaser" }, { "app.sm90_200_00", "turnOnLaser" }, { "app.sm90_200_20", "putLaser" } };
    if (now - LASER_SCAN_T >= 5.0) {
        LASER_SCAN_T = now;
        for (auto& e : LASER_CACHE) if (e.b) e.b->release();
        LASER_CACHE.clear();
        for (const auto& [type, light] : types) {
            for (Obj* b : find_components(type)) {
                b->add_ref();
                LASER_CACHE.push_back({ b, light });
            }
        }
    }
    for (auto itc = LASER_CACHE.begin(); itc != LASER_CACHE.end(); ) {
        Obj* b = itc->b;
        const char* light = itc->light;
        if (!b || !flag(b, "get_Valid")) {
            if (b) b->release();
            itc = LASER_CACHE.erase(itc);
            continue;
        }
        ++itc;
        Obj* go = obj(b, "get_GameObject");
        auto attack = field_at<uint8_t>(b, "_IsRegisterAttack");
        auto requested = field_at<uint8_t>(b, "_IsRequestedEffect");
        if (!go || !flag(go, "get_Draw") || !flag(go, "get_Update") || !attack || !*attack || !requested || !*requested) continue;
        Obj* e = object_field(b, "_EffectContainers");
        const int n = array_length(e);
        bool any_dead = false;
        for (int i = 0; i < n && !any_dead; ++i) {
            Obj* k = array_at(e, i);
            auto done = field_at<uint8_t>(k, "IsFinished");
            auto killed = field_at<uint8_t>(k, "IsFinishedFromKillAll");
            any_dead = !k || (done && *done) || (killed && *killed);
        }
        if (!any_dead) continue;
        auto it = LASERS.find(b);
        if (it != LASERS.end() && now - it->second.t > 12) { LASERS.erase(it); it = LASERS.end(); }
        if (it == LASERS.end() || (now - it->second.t >= 1.5 && it->second.n < 5)) {
            LASERS[b] = { (it != LASERS.end() ? it->second.n : 0) + 1, now };
            for (int i = 0; i < n; ++i) {               // surviving beams first, so lighting again does not double them
                Obj* k = array_at(e, i);
                auto done = field_at<uint8_t>(k, "IsFinished");
                if (k && done && !*done) obj(k, "killAll");
            }
            *requested = 0;
            obj(b, light);
            m.count("laser_n");
        }
    }
    return 0;
}
