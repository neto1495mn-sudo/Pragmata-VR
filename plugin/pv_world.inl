// The rest that runs by itself while playing: M.turn_hud, M.hack_pace, M.pick_show, M.pick_paint, M.point_hand,
// M.fingertip, M.update_ui2120, M.update_falls and the checks of M.title_room (see the comments in mod/pragmata_vr.lua).
// Included after pv_hack.inl. Falls, title room and item panel go with cfg.native_extra, the rest with cfg.native_pad.

Obj* player_tr(lua_State* L, int M) {                       // M.player()
    Obj* tr = nullptr;
    if (lua_getfield(L, M, "player") == LUA_TFUNCTION && lua_pcall(L, 0, 1, 0) == LUA_OK)
        tr = reinterpret_cast<Obj*>(static_cast<uintptr_t>(lua_tointeger(L, -1)));
    lua_pop(L, 1);
    return tr;
}
#define WORLD_FN(M_AT) luaL_checktype(L, M_AT, LUA_TTABLE); lua_settop(L, M_AT); lua_checkstack(L, 30); lua_getfield(L, M_AT, "cfg"); Lua m{ L, M_AT, M_AT + 1 }

// turn_hud(dt, M): the walking HUD follows the head's turn slowly.
int l_turn_hud(lua_State* L) {
    const double dt = luaL_checknumber(L, 1);
    WORLD_FN(2);
    if (!m.on("hud_walk")) { m.put(2, "hud_turn", 0); return 0; }
    const double turn = m.num(2, "hud_turn");
    m.put(2, "hud_turn", turn);
    const auto fwd = t_opt(L, 2, "fwd_at");
    if (!fwd || m.now() - *fwd > 0.1) return 0;
    if (!vr(L, "is_hmd_active", 0)) return 0;
    const bool active = lua_toboolean(L, -1) != 0;
    lua_pop(L, 1);
    V v;
    if (!active || !headset_back(m, v) || v.x * v.x + v.z * v.z < 0.04) return 0;
    const double d = wrap_angle(std::atan2(-v.x, v.z) - turn);
    m.put(2, "hud_turn", turn + d * (1 - std::exp(-dt / 0.2)));
    return 0;
}

// pace(fast, M): shorter cooldown of the hacking cursor while the finger draws.
int l_pace(lua_State* L) {
    const bool fast = lua_toboolean(L, 1) != 0;
    WORLD_FN(2);
    if (!fast && !m.has(2, "pace_old")) return 0;
    Obj* hm = API::get()->get_managed_singleton("app.HackingManager");
    auto v = field_at<float>(object_field(hm, "_SnakePuzzleCommonUserData"), "_MoveCoolTime");
    if (!v) return 0;
    if (fast) {
        if (*v > 0.05f) { m.put(2, "pace_old", *v); *v = 0.03f; }
    } else {
        *v = static_cast<float>(m.num(2, "pace_old"));
        t_nil(L, 2, "pace_old");
    }
    return 0;
}

// pick_show(M): the game's weapon cross held open while the picker is.
int l_pick_show(lua_State* L) {
    WORLD_FN(1);
    bool on = false;
    if (lua_getfield(L, 1, "pick") == LUA_TTABLE) {
        const int k = lua_gettop(L);
        on = !t_yes(L, k, "off") && !t_yes(L, k, "done") && m.now() - m.num(k, "at") > 0.12;
    }
    lua_pop(L, 1);
    t_flag(L, 1, "pick_open", on);
    const bool had = m.has(1, "slots_was");
    if (!on && !had) return 0;
    Obj* gm = API::get()->get_managed_singleton("app.GuiManager");
    if (!gm) return 0;
    if (on) {
        if (!had) t_flag(L, 1, "slots_was", flag(gm, "get_IsAlwaysOpenWeaponHudSubSlotOption"));
        set_flag(gm, "set_IsAlwaysOpenWeaponHudSubSlotOption", true);
        if (Obj* hud = API::get()->get_managed_singleton("app.HudManager")) obj(hud, "requestOpenHudStageNoBattle");
    } else {
        set_flag(gm, "set_IsAlwaysOpenWeaponHudSubSlotOption", t_yes(L, 1, "slots_was"));
        t_nil(L, 1, "slots_was");
    }
    return 0;
}

// pick_paint(cross address, M): the blue of the weapon cross follows the finger.
std::string PAINT_WAS[4];
bool PAINTED = false;
int l_pick_paint(lua_State* L) {
    Obj* cross = arg_obj(L, 1);
    WORLD_FN(2);
    int want = -1;
    if (t_yes(L, 2, "pick_open") && lua_getfield(L, 2, "pick") == LUA_TTABLE) {
        const std::string dir = t_get_text(L, lua_gettop(L), "dir");
        want = dir == "up" ? 0 : dir == "right" ? 1 : dir == "left" ? 2 : dir == "down" ? 3 : -1;
    }
    if (want < 0 && !PAINTED) return 0;
    Obj* list = object_field(cross, "_CursorPanelList");
    if (!list) return 0;
    if (!PAINTED) for (auto& s : PAINT_WAS) s.clear();
    PAINTED = true;
    for (int i = 0; i < 4; ++i) {
        Obj* c = call1(list, "get_Item", reinterpret_cast<void*>(static_cast<uintptr_t>(i)));
        const std::string is = text(obj(c, "get_PlayState"));
        std::string to = PAINT_WAS[i];
        if (want >= 0) {
            if (to.empty()) PAINT_WAS[i] = is;
            to = i == want ? "SELECT" : "DEFAULT";
        }
        if (!to.empty() && is != to) send_text(c, "set_PlayState", to.c_str());
    }
    if (want < 0) PAINTED = false;
    m.count("paint_n");
    return 0;
}

// point(side "L" | "R", M): a pointing hand, on the character's own skeleton.
int l_point(lua_State* L) {
    const std::string side = luaL_optstring(L, 1, "L");
    WORLD_FN(2);
    Obj* tr = player_tr(L, 2);
    if (!tr) return 0;
    const double turn = side == "L" ? -1 : 1;
    struct Finger { const char* name; int angles[3]; };
    const Finger fingers[] = { { "Index", { 4, 2, 2 } }, { "Middle", { 75, 86, 86 } }, { "Ring", { 78, 92, 85 } }, { "Pinky", { 88, 93, 72 } } };
    for (const Finger& f : fingers) {
        for (int i = 0; i < 3; ++i) {
            Obj* j = joint(tr, side + "_" + f.name + "F" + std::to_string(i + 1));
            if (!j) continue;
            const double a = turn * f.angles[i] * pvm::PI / 180 / 2;
            ARG[0] = 0, ARG[1] = 0, ARG[2] = static_cast<float>(std::sin(a)), ARG[3] = static_cast<float>(std::cos(a));
            send(j, "set_LocalRotation", ARG);
        }
    }
    return 0;
}

// fingertip(M) -> { x, y, z } of the right index fingertip, or nil.
int l_fingertip(lua_State* L) {
    WORLD_FN(1);
    Pose6 h;
    if (!hand_pose(m, 2, get_text(m, "held_name"), h)) { lua_pushnil(L); return 1; }
    pvm::R W;
    V at;
    pvm::grip_frame(grip_cfg(m), h.p, h.r, 1, W, at);
    const double f = m_number(m, "world_factor", 1) * m_number(m, "char_factor", 1);    // the size the hand is drawn at
    push_v(L, h.p + W.a[0] * (-0.034 * f) + W.a[1] * (0.049 * f) + W.a[2] * (0.128 * f));
    return 1;
}

// ---- item counters panel (ui2120) ----
void request(const char* method, Obj* go, bool value, uintptr_t layer) {
    static std::unordered_map<std::string, API::Method*> found;
    auto& f = found[method];
    if (!f) f = static_method("app.GameObjectExtension", method);
    if (f && go) f->invoke(nullptr, { go, reinterpret_cast<void*>(static_cast<uintptr_t>(value)), reinterpret_cast<void*>(layer), nullptr });
}
Obj* UI2120 = nullptr;
bool UI2120_HIDDEN = false;
double UI2120_T = 0;
// ui2120(now, M)
int l_ui2120(lua_State* L) {
    const double now = luaL_checknumber(L, 1);
    WORLD_FN(2);
    const bool want = m.on("hide_ui2120");
    if (UI2120 && !flag(UI2120, "get_Valid")) { UI2120->release(); UI2120 = nullptr; UI2120_HIDDEN = false; }
    if (!UI2120) {
        if (now - UI2120_T < 1.0) return 0;
        UI2120_T = now;
        for (Obj* g : find_components("via.gui.GUI")) {
            Obj* go = obj(g, "get_GameObject");
            if (go && name_of(go) == "ui2120Gui") { go->add_ref(); UI2120 = go; UI2120_HIDDEN = false; break; }
        }
    }
    if (UI2120 && UI2120_HIDDEN != want) {
        request("requestSetDraw", UI2120, !want, 0x40000000);
        UI2120_HIDDEN = want;
    }
    return 0;
}

// ---- enemies that fall through an unloaded floor ----
struct Faller { double x, y, z; bool held; };
std::unordered_map<Obj*, Faller> FALLS;                     // enemy updaters held with add_ref
double FALL_T = 0;
void fall_hold(Obj* c, Faller& e, bool on) {
    request("requestSetUpdate", obj(c, "get_GameObject"), !on, 0x40000000);
    e.held = on;
}
void free_falls() {
    for (auto& [c, e] : FALLS) { if (e.held) fall_hold(c, e, false); c->release(); }
    FALLS.clear();
}
int l_fall_free(lua_State*) { free_falls(); return 0; }
double floor_below(lua_State* L, int M, const Faller& e) {  // M.trace from 1 m above to 9 m below
    lua_getfield(L, M, "trace");
    vector3(L, { e.x, e.y + 1, e.z });
    vector3(L, { e.x, e.y - 9, e.z });
    lua_pushnumber(L, 10);
    lua_pushstring(L, "^ch");
    const double d = lua_pcall(L, 4, 1, 0) == LUA_OK ? lua_tonumber(L, -1) : 10;
    lua_pop(L, 1);
    return d;
}
// falls(now, M)
int l_falls(lua_State* L) {
    const double now = luaL_checknumber(L, 1);
    WORLD_FN(2);
    if (!m.on("visit") || !m.yes(2, "active")) {            // loading: the game reuses the bodies
        if (!FALLS.empty()) free_falls();
        return 0;
    }
    if (now - FALL_T < 0.5 || !m.playing()) return 0;
    FALL_T = now;
    Obj* own = player_tr(L, 2);
    if (!own) return 0;
    const V me = position(own);
    std::unordered_map<Obj*, Faller> keep;
    for (Obj* c : find_components("app.EnemyUpdater")) {
        Obj* go = obj(c, "get_GameObject");
        Obj* tr = obj(go, "get_Transform");
        if (!tr) continue;
        const V q = position(tr);
        auto it = FALLS.find(c);
        bool known = it != FALLS.end();
        Faller e = known ? it->second : Faller{};
        // moved far at once or put away by the game: the same body is used for another enemy later
        if (known && ((q.x - e.x) * (q.x - e.x) + (q.z - e.z) * (q.z - e.z) > 100 || !flag(go, "get_Draw"))) {
            if (e.held) fall_hold(c, e, false);
            known = false;
        }
        if (!(known && e.held) && !(flag(go, "get_Update") && (q.x != 0 || q.z != 0))) continue;   // the others wait in the reserve
        if (!known) e = { q.x, q.y, q.z, false };
        const bool far_ = (q.x - me.x) * (q.x - me.x) + (q.z - me.z) * (q.z - me.z) > 1600;
        const bool low = q.y < e.y - 0.3;
        if (e.held || (far_ && low)) {
            const double down = floor_below(L, 2, e);
            const bool floor = down < 10;
            if (floor && e.held) {                          // never let it go inside the floor
                set_pos(tr, { e.x, std::max(e.y, e.y + 1 - down + 0.02), e.z });
                fall_hold(c, e, false);
                m.count("fall_back");
            } else if (floor) {
                e.x = q.x, e.y = q.y, e.z = q.z;            // it went down by itself
            } else if (!e.held && q.y < e.y - 1.5) {
                fall_hold(c, e, true);
                set_pos(tr, { e.x, e.y, e.z });
                m.count("fall_n");
            }
        } else {
            e.x = q.x, e.y = q.y, e.z = q.z;
        }
        keep[c] = e;
    }
    for (auto& [c, e] : keep) if (!FALLS.count(c)) c->add_ref();
    for (auto& [c, e] : FALLS) if (!keep.count(c)) c->release();
    FALLS.swap(keep);
    return 0;
}

// ---- title screen ----
double ROOM_AT = 0;
// title_room(now, M): the checks; the black panels are built by the script (M.room_build).
int l_title_room(lua_State* L) {
    const double now = luaL_checknumber(L, 1);
    WORLD_FN(2);
    if (now - ROOM_AT < 0.5) return 0;
    ROOM_AT = now;
    bool here = false, vr_on = false;
    if (vr(L, "is_hmd_active", 0)) { vr_on = lua_toboolean(L, -1) != 0; lua_pop(L, 1); }
    if (vr_on) {
        // Recentre once as soon as the HMD delivers a live pose on game startup (centres boot logos too).
        if (!t_yes(L, 2, "boot_recenter")) {
            V h{};
            const double seen = t_opt(L, 2, "boot_hmd_at").value_or(now);
            if (!t_opt(L, 2, "boot_hmd_at")) m.put(2, "boot_hmd_at", seen);
            if (headset_position(L, "get_position", h) &&
                ((std::abs(h.x) + std::abs(h.y) + std::abs(h.z) > 0.001) || now - seen > 2.0)) {
                m_call(m, "recenter");
                t_flag(L, 2, "boot_recenter", true);
            }
        }
        static auto primary = static_method("via.SceneManager", "get_MainView");
        static auto sm = native_singleton("via.SceneManager");
        Obj* view = primary && sm ? static_cast<Obj*>(primary->invoke(sm, NO_ARGS).ptr) : nullptr;
        Obj* ct = obj(obj(obj(view, "get_PrimaryCamera"), "get_GameObject"), "get_Transform");
        if (ct) {
            const V c = position(ct);
            if ((c.x + 19.69) * (c.x + 19.69) + (c.y - 1.28) * (c.y - 1.28) + (c.z + 4.78) * (c.z + 4.78) < 1) {
                static Obj* name = nullptr;
                if (!name) { name = API::get()->create_managed_string(L"sm76_042_10"); if (name) name->add_ref(); }
                here = name && call1(current_scene(), "findGameObject(System.String)", name) != nullptr;
            }
        }
    }
    // Without a player nothing else recentres: recentre when the title screen comes up, once more when fade/upscaler
    // settle so the fixed title view starts centred in front of the user, and keep watching F9 / desk pickup.
    if (here) {
        if (!t_yes(L, 2, "at_title")) {
            m_call(m, "recenter");
            t_flag(L, 2, "title_settled", false);
            m.put(2, "title_since", now);
            if (!t_opt(L, 2, "up_off") && now - t_opt(L, 2, "up_last").value_or(-9) > 2.0) t_flag(L, 2, "up_force", true);
        }
        if (!t_yes(L, 2, "title_settled")) {
            const double since = t_opt(L, 2, "title_since").value_or(now);
            const bool up_busy = t_opt(L, 2, "up_off").has_value() || t_opt(L, 2, "up_at").has_value() || t_yes(L, 2, "up_force");
            Obj* fm = API::get()->get_managed_singleton("app.FadeManager");
            const bool fading = fm && (flag(fm, "isFadeAnyBusy") || flag(fm, "isCompletedFadeOutAny"));
            if ((!up_busy && !fading && now - since >= 0.5) || now - since >= 4.0) {
                m_call(m, "recenter");
                t_flag(L, 2, "title_settled", true);
            }
        }
        lua_getfield(L, 2, "watch_headset");
        lua_pushnumber(L, now);
        if (lua_pcall(L, 1, 0, 0) != LUA_OK) lua_pop(L, 1);
        V h, o;
        if (headset_position(L, "get_position", h) && headset_position(L, "get_standing_origin", o)) {
            if (std::abs(h.y - o.y) > 0.25 || (h.x - o.x) * (h.x - o.x) + (h.z - o.z) * (h.z - o.z) > 0.1225) {
                const double off = t_opt(L, 2, "off_at").value_or(now);
                m.put(2, "off_at", off);
                if (now - off > 2) { t_nil(L, 2, "off_at"); m_call(m, "recenter"); }
            } else {
                t_nil(L, 2, "off_at");
            }
        }
    } else {
        t_nil(L, 2, "title_settled");
        t_nil(L, 2, "title_since");
    }
    t_flag(L, 2, "at_title", here);
    here = here && m.on("title_room");
    if (lua_getfield(L, 2, "curtains") == LUA_TTABLE) {     // the game unloaded the scene with them?
        const int c = lua_gettop(L);
        if (lua_geti(L, c, 1) != LUA_TNIL) {
            lua_getfield(L, -1, "call");
            lua_pushvalue(L, -2);
            lua_pushstring(L, "get_Valid");
            if (lua_pcall(L, 2, 1, 0) != LUA_OK || !lua_toboolean(L, -1)) t_nil(L, 2, "curtains");
        }
    }
    lua_settop(L, 3);
    if (!here) {
        if (m.has(2, "curtains")) m_call(m, "room_close");
    } else if (!m.has(2, "curtains")) {
        m_call(m, "room_build");
    }
    return 0;
}

// black(now, M): a short change of render size a few times after a load (the picture could stay black).
int l_black(lua_State* L) {
    const double now = luaL_checknumber(L, 1);
    WORLD_FN(2);
    Obj* tr = player_tr(L, 2);
    const lua_Integer at = static_cast<lua_Integer>(reinterpret_cast<uintptr_t>(tr));
    lua_getfield(L, 2, "player_at");
    const bool same = lua_isnumber(L, -1) && lua_tointeger(L, -1) == at;
    lua_pop(L, 1);
    const auto kicks = [&](std::initializer_list<double> after) {
        lua_createtable(L, static_cast<int>(after.size()), 0);
        int i = 0;
        for (double a : after) { lua_pushnumber(L, now + a); lua_rawseti(L, -2, ++i); }
        lua_setfield(L, 2, "kicks");
    };
    if (!same) {
        lua_pushinteger(L, at);
        lua_setfield(L, 2, "player_at");
        // The full series only for the first load after the game starts; later one, behind the dark of the loading screen.
        t_nil(L, 2, "kicks"), t_nil(L, 2, "kick_dark");
        if (at != 0 && t_yes(L, 2, "loaded_once")) m.put(2, "kick_dark", now);
        else if (at != 0) { t_flag(L, 2, "loaded_once", true); kicks({ 1, 4, 9 }); }
    }
    if (const auto since = t_opt(L, 2, "kick_dark")) {
        Obj* fade = API::get()->get_managed_singleton("app.FadeManager");
        const bool dark = fade && flag(fade, "isCompletedFadeOutAny");
        if (dark || now - *since > 1) {
            t_nil(L, 2, "kick_dark");
            kicks({ 0 });
            if (dark) m.count("kick_hid");
        }
    }
    if (m.on("fix_black")) { t_flag(L, 3, "fix_black", false); kicks({ 0 }); }
    if (lua_getfield(L, 2, "kicks") == LUA_TTABLE) {
        const int list = lua_gettop(L);
        for (lua_Integer i = luaL_len(L, list); i >= 1; --i) {
            lua_rawgeti(L, list, i);
            const bool due = now >= lua_tonumber(L, -1);
            lua_pop(L, 1);
            if (!due) continue;
            const lua_Integer n = luaL_len(L, list);
            for (lua_Integer j = i; j < n; ++j) { lua_rawgeti(L, list, j + 1); lua_rawseti(L, list, j); }
            lua_pushnil(L);
            lua_rawseti(L, list, n);
            m.put(2, "kick_until", now + 0.3);
            m.count("kick_n");
        }
    }
    return 0;
}
