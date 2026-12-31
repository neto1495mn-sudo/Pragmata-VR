// Quest controllers as a gamepad: what M.turn_hud, M.pick_weapon, M.read_quest, M.force_pad_mode, M.update_pad and
// M.plug_pad of mod/pragmata_vr.lua do (see the comments there). Included after pv_view.inl.
// State stays in the Lua table M (the menu, the hack and the weapon cross read it). Menu input, the hack's pace and the
// fingertip stay calls into the script.

enum : uint32_t { P_UP = 1, P_DOWN = 2, P_LEFT = 4, P_RIGHT = 8, P_Y = 16, P_A = 32 + 131072, P_X = 64, P_B = 128 + 262144,
    P_LB = 256, P_LT = 512, P_RB = 1024, P_RT = 2048, P_L3 = 4096, P_R3 = 8192, P_SELECT = 16384, P_START = 32768 };
uint32_t pad_bit(const std::string& n) {
    static const std::unordered_map<std::string, uint32_t> map = { { "up", P_UP }, { "down", P_DOWN }, { "left", P_LEFT },
        { "right", P_RIGHT }, { "Y", P_Y }, { "A", P_A }, { "X", P_X }, { "B", P_B }, { "LB", P_LB }, { "LT", P_LT },
        { "RB", P_RB }, { "RT", P_RT }, { "L3", P_L3 }, { "R3", P_R3 }, { "select", P_SELECT }, { "start", P_START } };
    auto it = map.find(n);
    return it == map.end() ? 0 : it->second;
}

// fields of a table at an absolute index
bool t_yes(lua_State* L, int t, const char* k) { lua_getfield(L, t, k); const bool b = lua_toboolean(L, -1) != 0; lua_pop(L, 1); return b; }
bool t_has(lua_State* L, int t, const char* k) { const bool b = lua_getfield(L, t, k) != LUA_TNIL; lua_pop(L, 1); return b; }
void t_flag(lua_State* L, int t, const char* k, bool v) { lua_pushboolean(L, v); lua_setfield(L, t, k); }
void t_num(lua_State* L, int t, const char* k, double v) { lua_pushnumber(L, v); lua_setfield(L, t, k); }
void t_int(lua_State* L, int t, const char* k, long long v) { lua_pushinteger(L, v); lua_setfield(L, t, k); }
void t_text(lua_State* L, int t, const char* k, const std::string& v) { if (v.empty()) lua_pushnil(L); else lua_pushstring(L, v.c_str()); lua_setfield(L, t, k); }
void t_nil(lua_State* L, int t, const char* k) { lua_pushnil(L); lua_setfield(L, t, k); }
std::string t_get_text(lua_State* L, int t, const char* k) {
    lua_getfield(L, t, k);
    std::string s = lua_type(L, -1) == LUA_TSTRING ? lua_tostring(L, -1) : "";
    lua_pop(L, 1);
    return s;
}
std::optional<double> t_opt(lua_State* L, int t, const char* k) {
    lua_getfield(L, t, k);
    std::optional<double> v;
    if (lua_isnumber(L, -1)) v = lua_tonumber(L, -1);
    lua_pop(L, 1);
    return v;
}
bool before(const std::optional<double>& until, double now) { return until && now < *until; }

// ---- reading the Quest controllers ----
// Leaves one value on the stack: the table of what is pressed, or nil.
void read_quest(Lua& m) {
    lua_State* L = m.L;
    const int top = lua_gettop(L);
    const auto none = [&]() { lua_settop(L, top); lua_pushnil(L); };
    if (lua_getfield(L, m.M, "sim") == LUA_TTABLE) return;  // simulated input, for tests
    lua_pop(L, 1);
    if (!vr(L, "get_left_joystick", 0)) return none();
    const int ls = lua_gettop(L);
    if (!vr(L, "get_right_joystick", 0)) return none();
    const int rs = lua_gettop(L);
    if (!vr(L, "get_controllers", 0)) return none();
    const int c = lua_gettop(L);
    if (luaL_len(L, c) < 2) return none();
    V p[2];
    for (int i = 0; i < 2; ++i) {
        lua_geti(L, c, i + 1);
        if (!vr(L, "get_position", 1)) return none();
        p[i] = read_xyz(L, -1);
    }
    if (pvm::len(p[0]) == 0 && pvm::len(p[1]) == 0) return none();     // asleep
    const auto action = [&](const char* get) { return vr(L, get, 0) ? lua_gettop(L) : 0; };
    const int trig = action("get_action_trigger"), grip = action("get_action_grip"), jc = action("get_action_joystick_click");
    const int ab = action("get_action_a_button"), bb = action("get_action_b_button");
    if (!trig || !grip || !jc || !ab || !bb) return none();
    const auto on = [&](int act, int src) {
        lua_pushvalue(L, act), lua_pushvalue(L, src);
        if (!vr(L, "is_action_active", 2)) return false;
        const bool b = lua_toboolean(L, -1) != 0;
        lua_pop(L, 1);
        return b;
    };
    bool menu = false;                                      // the left menu button arrives as a one shot "pause" flag
    if (m.on("quest") && vr(L, "should_handle_pause", 0)) {
        menu = lua_toboolean(L, -1) != 0;
        lua_pop(L, 1);
        if (menu) { lua_pushboolean(L, 0); if (vr(L, "set_handle_pause", 1)) lua_pop(L, 1); }
    }
    if (!vr(L, "get_left_stick_axis", 0)) return none();
    const double lx = field_num(L, lua_gettop(L), "x"), ly = field_num(L, lua_gettop(L), "y");
    if (!vr(L, "get_right_stick_axis", 0)) return none();
    const double rx = field_num(L, lua_gettop(L), "x"), ry = field_num(L, lua_gettop(L), "y");
    lua_createtable(L, 0, 16);
    const int q = lua_gettop(L);
    t_flag(L, q, "menu", menu);
    t_flag(L, q, "LT", on(grip, rs)), t_flag(L, q, "RT", on(trig, rs)), t_flag(L, q, "RB", on(trig, ls)), t_flag(L, q, "mod", on(grip, ls));
    t_flag(L, q, "L3", on(jc, ls)), t_flag(L, q, "R3", on(jc, rs)), t_flag(L, q, "X", on(ab, ls)), t_flag(L, q, "Y", on(bb, ls));
    t_flag(L, q, "A", on(ab, rs)), t_flag(L, q, "B", on(bb, rs));
    t_num(L, q, "lx", lx), t_num(L, q, "ly", ly), t_num(L, q, "rx", rx), t_num(L, q, "ry", ry);
    lua_replace(L, top + 1);
    lua_settop(L, top + 1);
}

// ---- weapon picker ----
std::string four_way(double x, double y, const std::string& was, double on, double off) {
    const double l = std::sqrt(x * x + y * y);
    if (l < (was.empty() ? on : off)) return {};
    const double ax = std::abs(x), ay = std::abs(y);
    bool upright = ay >= ax;
    if (was == "up" || was == "down") upright = ay * 1.3 >= ax; else if (!was.empty()) upright = ay >= ax * 1.3;
    if (upright) return y > 0 ? "up" : "down";
    return x > 0 ? "right" : "left";
}

struct Picked { double rx, ry; bool r3; std::string arrow; };

Picked pick_weapon(Lua& m, int q, double rx, double ry, double now) {
    lua_State* L = m.L;
    const int M = m.M, top = lua_gettop(L);
    const bool R3 = t_yes(L, q, "R3"), L3 = t_yes(L, q, "L3");
    const auto done = [&](Picked p) { lua_settop(L, top); return p; };
    if (!m.on("pick_weapon")) { set_nil(m, "pick"); return done({ rx, ry, R3, {} }); }
    std::string arrow = before(t_opt(L, M, "pick_until"), now) ? t_get_text(L, M, "pick_arrow") : "";
    if (R3 && L3) {
        lua_createtable(L, 0, 1);
        t_flag(L, lua_gettop(L), "off", true);
        lua_setfield(L, M, "pick");
        return done({ rx, ry, true, {} });
    }
    bool have = lua_getfield(L, M, "pick") == LUA_TTABLE;
    int k = lua_gettop(L);
    if (R3 && !have && m.playing()) {
        lua_pop(L, 1);
        lua_createtable(L, 0, 8);
        k = lua_gettop(L);
        t_num(L, k, "at", now);
        lua_pushvalue(L, k);
        lua_setfield(L, M, "pick");
        have = true;
    }
    const auto r3_until = t_opt(L, M, "r3_until");
    if (!have) return done({ rx, ry, (R3 && !m.yes(M, "active")) || before(r3_until, now), arrow });
    if (t_yes(L, k, "off")) {
        if (!R3) set_nil(m, "pick");
        return done({ rx, ry, false, {} });
    }
    if (!R3) {
        if (!t_yes(L, k, "done")) {
            t_flag(L, k, "done", true);
            const std::string dir = t_get_text(L, k, "dir");
            if (!dir.empty()) {
                t_text(L, M, "pick_arrow", dir);
                t_num(L, M, "pick_until", now + 0.1);
                arrow = dir;
                m.count("pick_n");
            } else if (now - m.num(k, "at") < 0.3) {
                t_num(L, M, "r3_until", now + 0.1);
            }
        }
        if (rx * rx + ry * ry < 0.09) set_nil(m, "pick");   // the camera waits for the stick to be let go
        return done({ 0, 0, before(t_opt(L, M, "r3_until"), now), arrow });
    }
    // The fingertip, seen from the eyes: how far it went to the right and up since R3 went down.
    double side = 0, up = 0;
    Levelled P;
    if (lua_getfield(L, M, "fingertip") != LUA_TFUNCTION) { lua_pop(L, 1); lua_getfield(L, M, "right_hand"); }
    if (lua_pcall(L, 0, 1, 0) == LUA_OK && lua_istable(L, -1) && get_pose(m, P)) {
        const V h = read_v(L, -1);
        const V d = { h.x - P.x, h.y - P.y, h.z - P.z };
        const V v = { d.x * P.rx + d.z * P.rz, d.y, d.x * P.fx + d.z * P.fz };     // in the game camera's axes
        if (lua_getfield(L, k, "a") != LUA_TTABLE) {
            lua_pop(L, 1);
            push_v(L, v);
            lua_pushvalue(L, -1);
            lua_setfield(L, k, "a");
        }
        const V a = read_v(L, -1);
        const double l = std::sqrt(a.x * a.x + a.z * a.z);
        if (l > 0.05) side = ((v.x - a.x) * a.z - (v.z - a.z) * a.x) / l;
        up = v.y - a.y;
    }
    const std::string was = t_get_text(L, k, "dir");
    const std::string stick = four_way(rx, ry, t_get_text(L, k, "stick"), 0.6, 0.35);
    t_text(L, k, "stick", stick);
    if (!stick.empty()) { t_text(L, k, "last", stick); t_num(L, k, "last_at", now); }
    const std::string hand = four_way(side, up, t_get_text(L, k, "hand"), 0.06, 0.045);
    t_text(L, k, "hand", hand);
    // A stick springs back while R3 is let go, so its direction counts a moment longer.
    const auto last_at = t_opt(L, k, "last_at");
    std::string dir = stick;
    if (dir.empty() && last_at && now - *last_at < 0.25) dir = t_get_text(L, k, "last");
    if (dir.empty()) dir = hand;
    t_text(L, k, "dir", dir);
    if (!dir.empty() && dir != was) {
        lua_pushnumber(L, 0), lua_pushnumber(L, 0.03), lua_pushnumber(L, 160), lua_pushnumber(L, 0.8);
        if (vr(L, "get_right_joystick", 0) && vr(L, "trigger_haptic_vibration", 5)) lua_pop(L, 1);
    }
    return done({ 0, 0, false, arrow });
}

// ---- the pad devices ----
Obj* pad_static(const char* name, const std::vector<void*>& args = NO_ARGS) {
    static void* pad = API::get()->get_native_singleton("via.hid.GamePad");
    auto m = API::get()->tdb()->find_method("via.hid.GamePad", name);
    if (m == nullptr || pad == nullptr) return nullptr;
    auto r = m->invoke(reinterpret_cast<Obj*>(pad), args);
    return r.exception_thrown ? nullptr : static_cast<Obj*>(r.ptr);
}
int pad_count() {
    static void* pad = API::get()->get_native_singleton("via.hid.GamePad");
    static auto m = API::get()->tdb()->find_method("via.hid.GamePad", "getConnectingDevicesCount");
    if (m == nullptr || pad == nullptr) return 0;
    return static_cast<int>(m->invoke(reinterpret_cast<Obj*>(pad), NO_ARGS).dword);
}
uint32_t bits_of(Obj* d, const char* name) { reframework::InvokeRet r{}; return invoke(d, name, r) ? r.dword : 0; }
void send_bits(Obj* d, const char* name, uint32_t v) { send(d, name, reinterpret_cast<void*>(static_cast<uintptr_t>(v))); }
void send_float(Obj* d, const char* name, double v) { void* a; memcpy(&a, &v, sizeof(a)); send(d, name, a); }  // as REFramework passes a Single
void send_axis(Obj* d, const char* name, const char* raw, double x, double y) {
    ARG[0] = static_cast<float>(x), ARG[1] = static_cast<float>(y), ARG[2] = 0, ARG[3] = 0;
    send(d, name, ARG);
    send(d, raw, ARG);
}

// pad(M) -> true when the whole UpdateHID work was done here
int l_pad(lua_State* L) {
    luaL_checktype(L, 1, LUA_TTABLE);
    lua_settop(L, 1);
    lua_checkstack(L, 60);
    lua_getfield(L, 1, "cfg");
    Lua m{ L, 1, 2 };
    const int M = 1;
    const auto handled = [&]() { lua_pushboolean(L, 1); return 1; };
    read_quest(m);
    int q = lua_gettop(L);
    bool have = lua_istable(L, q);
    if (have) {
        // Y + B opens and closes our own menu. While it is open (and until the buttons are let go) the game gets nothing.
        const bool both = t_yes(L, q, "Y") && t_yes(L, q, "B") && !t_yes(L, q, "mod");
        if (both && !t_yes(L, M, "combo")) t_flag(L, M, "menu_open", !t_yes(L, M, "menu_open"));
        if (both) t_flag(L, M, "combo", true);
        else if (t_yes(L, M, "combo") && !(t_yes(L, q, "Y") || t_yes(L, q, "B") || t_yes(L, q, "A"))) t_flag(L, M, "combo", false);
        if (t_yes(L, M, "menu_open")) {
            lua_getfield(L, M, "menu_input");
            lua_pushvalue(L, q);
            if (lua_pcall(L, 1, 0, 0) != LUA_OK) lua_pop(L, 1);
        }
        t_flag(L, M, "a_prev", t_yes(L, q, "A"));
        t_flag(L, M, "b_prev", t_yes(L, q, "B"));
    }
    if (have && (t_yes(L, M, "menu_open") || t_yes(L, M, "combo")) && m.on("quest")) {
        lua_createtable(L, 0, 0);
        lua_replace(L, q);
    }
    if (!m.on("quest")) have = false;
    if (!have) set_nil(m, "pick");                          // controllers asleep: forget a half made weapon choice
    const uint32_t prev = static_cast<uint32_t>(t_opt(L, M, "pad_prev").value_or(0));
    if (!have && prev == 0 && !t_has(L, M, "mod_t") && !t_yes(L, M, "stick")) return handled();
    double now = m.now();
    if (have) {
        t_num(L, M, "quest_t", now);
        static constexpr uint32_t MODE_PAD = 2674530006u;   // app.hid.DeviceDefinition.InputMode_GamePad_Hash
        Obj* ds = API::get()->get_managed_singleton("app.hid.DeviceSystem");
        auto f = ds ? ds->get_type_definition()->find_field("HIDInputModeHash") : nullptr;
        if (f) {
            auto mode = static_cast<uint32_t*>(f->get_data_raw(ds, false));
            if (*mode != MODE_PAD) { *mode = MODE_PAD; m.count("mode_n"); }
        }
    } else {
        lua_createtable(L, 0, 0);
        lua_replace(L, q);
    }
    uint32_t bits = 0;
    const auto yes = [&](const char* k) { return t_yes(L, q, k); };
    const auto add = [&](bool on, uint32_t bit) { if (on) bits |= bit; };
    double lx = t_opt(L, q, "lx").value_or(0), ly = t_opt(L, q, "ly").value_or(0);
    double rx = t_opt(L, q, "rx").value_or(0), ry = t_opt(L, q, "ry").value_or(0);
    const bool mod = yes("mod"), LT = yes("LT"), RT = yes("RT");
    if (mod && !t_has(L, M, "mod_t")) { t_num(L, M, "mod_t", now); t_flag(L, M, "chord", false); }
    // Menu button: wait a moment so that grip and button pressed together count as Select.
    const bool menu = yes("menu");
    if (menu && !t_yes(L, M, "menu_prev")) t_num(L, M, "menu_at", now);
    t_flag(L, M, "menu_prev", menu);
    if (auto at = t_opt(L, M, "menu_at"); at && now - *at >= 0.1) {
        t_nil(L, M, "menu_at");
        if (mod) { t_num(L, M, "select_until", now + 0.12); t_flag(L, M, "chord", true); }
        else t_num(L, M, "start_until", now + 0.12);
    }
    add(before(t_opt(L, M, "start_until"), now), P_START);
    add(before(t_opt(L, M, "select_until"), now), P_SELECT);
    t_flag(L, M, "aim_held", LT);
    const Picked pick = pick_weapon(m, q, rx, ry, now);
    rx = pick.rx, ry = pick.ry;
    add(!pick.arrow.empty(), pad_bit(pick.arrow));
    const auto ring_at = t_opt(L, M, "ring_at"), grid_at = t_opt(L, M, "grid_at");
    const bool ring = ring_at && now - *ring_at < 0.3;      // door lock (ui3500) instead of the grid
    const bool touching = m.on("hack_touch") && mod && LT && (ring || (grid_at && now - *grid_at < 0.3));
    t_flag(L, M, "touch_mode", touching);
    if (!touching) t_nil(L, M, "step_btn");
    lua_getfield(L, M, "hack_pace");
    lua_pushboolean(L, touching && !ring);
    if (lua_pcall(L, 1, 0, 0) != LUA_OK) lua_pop(L, 1);
    const char* faces[] = { "A", "B", "X", "Y" };
    if (touching) {
        t_flag(L, M, "chord", true);                        // letting the grip go must not count as a short press
        // Press until the cursor moves (or 0.06 s), let go for a moment, then the next square.
        std::string step = t_get_text(L, M, "step_btn");
        if (!step.empty()) {
            lua_getfield(L, M, "cell");
            lua_getfield(L, M, "step_from");
            const bool moved = !lua_rawequal(L, -1, -2);
            lua_pop(L, 2);
            if (moved || now >= t_opt(L, M, "step_until").value_or(0)) {
                t_nil(L, M, "step_btn");
                t_num(L, M, "step_next", now + (moved ? 0.012 : 0.03));
                step.clear();
            }
        } else if (const std::string dir = t_get_text(L, M, "finger_dir"); !dir.empty() && now >= t_opt(L, M, "step_next").value_or(0)) {
            step = dir;
            t_text(L, M, "step_btn", step);
            lua_getfield(L, M, "cell");
            lua_setfield(L, M, "step_from");
            t_num(L, M, "step_until", now + 0.06);
        }
        add(!step.empty(), pad_bit(step));
        if (ring && lua_getfield(L, M, "ring_tap") == LUA_TTABLE) {
            const int tap = lua_gettop(L);
            if (now < m.num(tap, "till")) add(true, pad_bit(t_get_text(L, tap, "btn")));
        }
        if (ring) lua_pop(L, 1);
        for (const char* n : faces) add(yes(n), pad_bit(n));
    } else if (mod) {
        if (!m.playing()) {
            add(ry > 0.6, P_UP), add(ry < -0.6, P_DOWN), add(rx < -0.6, P_LEFT), add(rx > 0.6, P_RIGHT);
            rx = 0, ry = 0;
        }
        add(yes("Y"), P_START), add(yes("X"), P_SELECT);
        if (bits != 0) t_flag(L, M, "chord", true);
    } else {
        // A button still held from a left grip combination must not act on its own.
        if (t_yes(L, M, "chord") && (yes("X") || yes("Y"))) { t_flag(L, q, "X", false); t_flag(L, q, "Y", false); }
        else if (t_yes(L, M, "chord") && !t_has(L, M, "mod_t")) t_flag(L, M, "chord", false);
        for (const char* n : faces) add(yes(n), pad_bit(n));
        if (auto t = t_opt(L, M, "mod_t")) {
            if (!t_yes(L, M, "chord") && now - *t < 0.35 && !m.playing()) t_num(L, M, "lb_until", now + 0.12);   // menus
            t_nil(L, M, "mod_t");
        }
    }
    add(mod && yes("A") && !touching, P_A), add(mod && yes("B") && !touching, P_B);
    add(before(t_opt(L, M, "lb_until"), now), P_LB);
    add(mod && !touching && m.playing(), P_LB);             // in game the left grip is LB itself, held as long as it is
    for (const char* n : { "LT", "RT", "RB", "L3" }) add(yes(n), pad_bit(n));
    add(pick.r3, P_R3);
    // A real pad also reports its sticks as virtual buttons; the menus are moved by those.
    if (lua_getfield(L, M, "virtual") != LUA_TTABLE) {
        lua_pop(L, 1);
        lua_createtable(L, 0, 2);
        lua_pushvalue(L, -1);
        lua_setfield(L, M, "virtual");
    }
    const int virt = lua_gettop(L);
    const auto virtual_stick = [&](const char* id, double x, double y, uint32_t up, uint32_t right, uint32_t down, uint32_t left) {
        const uint32_t was = static_cast<uint32_t>(t_opt(L, virt, id).value_or(0));
        const double l = std::sqrt(x * x + y * y);
        if (l < (was ? 0.35 : 0.5)) { t_nil(L, virt, id); return; }
        const double ax = std::abs(x), ay = std::abs(y);
        bool upright = ay >= ax;
        if (was == up || was == down) upright = ay * 1.3 >= ax; else if (was) upright = ay >= ax * 1.3;
        const uint32_t bit = upright ? (y > 0 ? up : down) : (x > 0 ? right : left);
        t_int(L, virt, id, bit);
        bits |= bit;
    };
    // With a real pad connected the game makes these buttons itself from the sticks written below.
    const int count = pad_count();
    const bool real = count > 0;
    if (real) { lua_createtable(L, 0, 0); lua_setfield(L, M, "virtual"); }
    else {
        virtual_stick("L", lx, ly, 0x100000, 0x200000, 0x400000, 0x800000);
        virtual_stick("R", rx, ry, 0x1000000, 0x2000000, 0x4000000, 0x8000000);
    }
    t_int(L, M, "pad_prev", bits);
    // In menus a held direction repeats: after 0.4 s, then every 0.1 s. Never while playing.
    const uint32_t dir = bits & (0x0FF00000u | P_UP | P_DOWN | P_LEFT | P_RIGHT);
    uint32_t rep = 0;
    const auto last = t_opt(L, M, "rep_dir");
    // A stalled game (turning DLSS on stutters for a second or two) is not a held stick. Only the time of normal
    // frames counts: what a frame takes beyond 25 ms pushes the repeat back.
    const double late = std::max(0.0, now - t_opt(L, M, "pad_seen").value_or(now) - 0.025);
    t_num(L, M, "pad_seen", now);
    double rep_at = t_opt(L, M, "rep_at").value_or(0) + late;
    if (dir == 0 || !last || dir != static_cast<uint32_t>(*last)) {
        t_int(L, M, "rep_dir", dir);
        rep_at = now + 0.4;
        t_num(L, M, "rep_at", rep_at);
    } else t_num(L, M, "rep_at", rep_at);
    if (dir != 0 && now >= rep_at) {
        t_num(L, M, "rep_at", now + 0.1);
        if (!m.playing()) { rep = dir; m.count("rep_n"); }
    }
    // A real pad reports a new press in ButtonRepeat too: the menus change a value left and right only by that.
    const uint32_t fresh = dir & ~prev;
    if (fresh != 0 && !m.playing()) rep |= fresh;
    if (ly > 0.3 && ly >= std::abs(lx)) t_num(L, M, "fwd_at", now);
    lua_getfield(L, M, "walk_look");
    lua_pushnumber(L, lx), lua_pushnumber(L, ly);
    if (lua_pcall(L, 2, 2, 0) == LUA_OK) { lx = lua_tonumber(L, -2), ly = lua_tonumber(L, -1); lua_pop(L, 2); }
    else lua_pop(L, 1);
    const bool left_stick = lx * lx + ly * ly > 0.02, right_stick = rx * rx + ry * ry > 0.02;
    std::vector<Obj*> devices = { pad_static("get_MergedDevice"), pad_static("get_LastInputDevice") };
    for (int i = 0; i < count && i < 8; ++i)
        devices.push_back(pad_static("getConnectingDevices", { reinterpret_cast<void*>(static_cast<uintptr_t>(i)) }));
    std::vector<Obj*> written;
    for (Obj* d : devices) {
        if (d == nullptr || std::find(written.begin(), written.end(), d) != written.end() || text(obj(d, "get_Name")) == "NullDevice") continue;
        written.push_back(d);
        send_bits(d, "set_Button", real ? bits_of(d, "get_Button") | bits : bits);
        send_bits(d, "set_ButtonDown", real ? bits_of(d, "get_ButtonDown") | (bits & ~prev) : bits & ~prev);
        send_bits(d, "set_ButtonUp", real ? bits_of(d, "get_ButtonUp") | (prev & ~bits) : prev & ~bits);
        send_bits(d, "set_ButtonRepeat", real ? bits_of(d, "get_ButtonRepeat") | rep : rep);
        if (LT || !real) send_float(d, "set_AnalogL", LT ? 1.0 : 0.0);
        if (RT || !real) send_float(d, "set_AnalogR", RT ? 1.0 : 0.0);
        if (left_stick || !real) send_axis(d, "set_AxisL", "set_RawAxisL", left_stick ? lx : 0, left_stick ? ly : 0);
        if (right_stick || !real) send_axis(d, "set_AxisR", "set_RawAxisR", right_stick ? rx : 0, right_stick ? ry : 0);
    }
    t_flag(L, M, "stick", left_stick || right_stick);
    m.count("pad_n");
    return handled();
}
