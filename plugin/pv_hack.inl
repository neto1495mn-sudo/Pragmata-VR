// Hacking screens and objective indicators: what M.gui's remaining branches do in mod/pragmata_vr.lua (M.objectives,
// place_hack, M.hack_corner, hack_camera, clear_plates, M.finger, M.finger_ring, M.path_add, M.path_next), plus M.beam,
// M.finger_dot and the three hacking aim hooks. See the comments there. Included after pv_extra.inl.
// On with cfg.native_hack (the screens themselves must be in C++ too). State the script reads stays in the table M.

Obj* element_at(Obj* array, int i, int j) {
    reframework::InvokeRet r{};
    return invoke(array, "Get", r, { reinterpret_cast<void*>(static_cast<uintptr_t>(i)), reinterpret_cast<void*>(static_cast<uintptr_t>(j)) }) ? static_cast<Obj*>(r.ptr) : nullptr;
}
int length_of(Obj* array, int d) {
    reframework::InvokeRet r{};
    return invoke(array, "GetLength", r, { reinterpret_cast<void*>(static_cast<uintptr_t>(d)) }) ? static_cast<int>(r.dword) : 0;
}
bool matrix_of(Obj* o, float (&m)[16]) {
    reframework::InvokeRet r{};
    if (!invoke(o, "get_WorldMatrix", r)) return false;
    memcpy(m, r.bytes.data(), sizeof(m));
    return true;
}
bool point_of(Obj* o, const char* name, V& out) { V3 v; if (!o || !vec(o, name, v)) return false; out = { v.x, v.y, v.z }; return true; }
void send_text(Obj* o, const char* name, const char* value) {
    static std::unordered_map<std::string, Obj*> strings;
    Obj*& s = strings[value];
    if (s == nullptr) {
        const std::string v = value;
        const std::wstring w(v.begin(), v.end());
        s = API::get()->create_managed_string(w.c_str());
        if (s == nullptr) return;
        s->add_ref();
    }
    send(o, name, s);
}
void send_vec4(Obj* o, const char* name, double x, double y, double z, double w) {
    ARG[0] = static_cast<float>(x), ARG[1] = static_cast<float>(y), ARG[2] = static_cast<float>(z), ARG[3] = static_cast<float>(w);
    send(o, name, ARG);
}
Obj* behaviour_control(Obj* go) {
    static auto type = runtime_type("app.GuiBehaviorV2");
    return object_field(component(go, type), "<_Control>k__BackingField");
}
void haptic(lua_State* L, double time, double amp, bool left, double freq = 160) {
    const int top = lua_gettop(L);
    lua_pushnumber(L, 0), lua_pushnumber(L, time), lua_pushnumber(L, freq), lua_pushnumber(L, amp);
    if (vr(L, left ? "get_left_joystick" : "get_right_joystick", 0) && vr(L, "trigger_haptic_vibration", 5)) lua_pop(L, 1);
    lua_settop(L, top);
}

// ---- objective indicators (ui4000) ----
constexpr double EDGE_X = 0.70, EDGE_Y = 0.53;
bool objectives(Ctx& k, Obj* go, Obj* t) {
    lua_State* L = k.m.L;
    const int top = lua_gettop(L);
    // The dictionary's enumerator is a struct: the script lists the icons (M.icons), the rest is done here.
    if (lua_getfield(L, k.m.M, "icons") != LUA_TFUNCTION) { lua_settop(L, top); return false; }
    lua_pushinteger(L, static_cast<lua_Integer>(reinterpret_cast<uintptr_t>(behaviour_control(go))));
    if (lua_pcall(L, 1, 1, 0) != LUA_OK || !lua_istable(L, -1)) { lua_settop(L, top); return false; }
    std::vector<Obj*> list;
    const int n = static_cast<int>(luaL_len(L, -1));
    for (int i = 1; i <= n; ++i) {
        lua_rawgeti(L, -1, i);
        list.push_back(reinterpret_cast<Obj*>(static_cast<uintptr_t>(lua_tointeger(L, -1))));
        lua_pop(L, 1);
    }
    lua_settop(L, top);
    Frame raw;
    head_frame(k, raw);
    const Frame h = level(raw);
    const float* m = k.world(t);
    const double len = std::sqrt(static_cast<double>(m[4]) * m[4] + static_cast<double>(m[5]) * m[5] + static_cast<double>(m[6]) * m[6]);
    if (len < 1e-6) return true;
    struct Icon { Obj* o; double x, y; bool inside; };
    std::vector<Icon> icons;
    double d = 20;                                          // the panel hangs as far as the nearest target in view
    for (Obj* icon : list) {
        V w;
        if (!point_of(icon, "get_WorldPos", w)) continue;
        const double v[3] = { w.x - h.c[0], w.y - h.c[1], w.z - h.c[2] };
        double x = 0, y = 0, z = 0;
        for (int i = 0; i < 3; ++i) x += v[i] * h.r[i], y += v[i] * h.u[i], z += v[i] * h.f[i];
        const bool inside = z > 0 && (x / z / EDGE_X) * (x / z / EDGE_X) + (y / z / EDGE_Y) * (y / z / EDGE_Y) <= 1;
        if (inside) {
            x /= z, y /= z;
            d = std::min(d, z);
        } else {
            if (z < 0) {
                y *= 0.3;                                   // behind: say "turn", not "look down"
                if (std::abs(x) < 0.1 && std::abs(y) < 0.1) x = 1;
            }
            const double q = 1 / std::sqrt((x / EDGE_X) * (x / EDGE_X) + (y / EDGE_Y) * (y / EDGE_Y));
            x *= q, y *= q;
        }
        icons.push_back({ icon, x, y, inside });
    }
    d = std::max(2.0, d);
    const double s = len * d * k.m.set("text_size");
    const double unit = d / (0.01 * s);                     // panel pixels for one unit of tangent
    double c[3];
    for (int i = 0; i < 3; ++i) c[i] = h.c[i] + h.f[i] * d;
    put_world(k, t, h.r, h.u, h.f, c, s);
    for (const Icon& a : icons) {
        const double px = 960 + a.x * unit, py = 540 - a.y * unit;
        set_pos(object_field(a.o, "PnlParent"), { px, py, 0 });
        Obj* side = object_field(a.o, "PnlArrow01");
        Obj* down = object_field(a.o, "PnlArrow00");
        Obj* on = a.inside ? down : side;
        Obj* off = a.inside ? side : down;
        if (text(obj(on, "get_PlayState")) != "DEFAULT") send_text(on, "set_PlayState", "DEFAULT");
        if (text(obj(off, "get_PlayState")) != "DISABLE") send_text(off, "set_PlayState", "DISABLE");
        if (!a.inside) send(side, "set_Rotation", vec_arg({ 0, 0, std::atan2(py - 540, px - 960) * 180 / pvm::PI }));
    }
    k.m.count("objective_n");
    return true;
}

// ---- where the hacking screen hangs ----
struct V2x { double x, y; };
struct Hack { bool set = false; V c, r, u, n, R, F, q; double s = 1; };
Hack HK;
struct Still { bool set = false, held = false; double seen = 0; std::optional<double> free_; V at[2], from[2]; bool has_from = false; };
Still STILL;

void hack_corner(Ctx& k, const Body& p, const Frame& h, double now, V& offset, V& away) {
    const double side = -0.26 + (k.m.set("hack_right") + 0.10), up = -0.08 + (k.m.set("hack_up") - 0.20), fwd = 0.50 + (k.m.set("hack_fwd") - 0.30);
    double w[3], e[3];
    for (int i = 0; i < 3; ++i) e[i] = h.r[i] * side + h.u[i] * up + h.f[i] * fwd, w[i] = h.c[i] + e[i];
    w[0] -= p.x, w[1] -= p.y, w[2] -= p.z;
    // kept in the axes of the game's camera, so that a still screen moves along with the player
    const auto into = [&](const double* v) { return V{ v[0] * p.rx + v[2] * p.rz, v[1], v[0] * p.fx + v[2] * p.fz }; };
    const auto out = [&](const V& v) { return V{ p.rx * v.x + p.fx * v.z, v.y, p.rz * v.x + p.fz * v.z }; };
    const V goal[2] = { into(w), into(e) };
    const bool touch = k.m.yes(k.m.M, "touch_mode");
    const bool recent = STILL.set && now - STILL.seen < 0.3;
    if (recent && (touch || !k.m.on("hud_lock"))) STILL.free_.reset();
    else if (recent && (STILL.held || (STILL.free_ && now - *STILL.free_ < 0.3))) {
        if (!STILL.free_) STILL.free_ = now;
        const double b = std::min(1.0, (now - *STILL.free_) / 0.3);
        if (!STILL.has_from) STILL.from[0] = STILL.at[0], STILL.from[1] = STILL.at[1], STILL.has_from = true;
        for (int n = 0; n < 2; ++n) STILL.at[n] = STILL.from[n] + (goal[n] - STILL.from[n]) * b;
    } else {
        STILL.free_.reset(), STILL.has_from = false, STILL.at[0] = goal[0], STILL.at[1] = goal[1];
    }
    STILL.set = true, STILL.held = touch, STILL.seen = now;
    if (STILL.held) STILL.has_from = false;
    offset = out(STILL.at[0]), away = out(STILL.at[1]);
}

void put_vec(Ctx& k, int t, const char* key, const V& v) { const double a[3] = { v.x, v.y, v.z }; k.m.put_list(t, key, a, 3); }

void place_hack(Ctx& k, Obj* root, Obj* t, double width) {
    if (!root) return;
    lua_State* L = k.m.L;
    k.m.put(k.m.M, "hack_at", k.time);
    float w[16];
    if (!matrix_of(root, w)) return;
    Body p;
    if (!body(k, p)) return;
    const bool fixed = k.m.on("hack_fixed");
    double h[3] = { 0, 0, 0 };
    if (fixed) h[0] = -0.20 + (k.m.set("hack_right") + 0.10), h[1] = -0.08 + (k.m.set("hack_up") - 0.20), h[2] = 0.50 + (k.m.set("hack_fwd") - 0.30);
    else k.m.list(k.m.M, "hand", h, 3);
    const V q = { w[12], w[13], w[14] };
    const double phi = std::atan2(-w[2], w[0]);             // the game tilts the grid; undo it
    V tx = { p.rx * h[0] + p.fx * h[2], h[1], p.rz * h[0] + p.fz * h[2] };
    V e = tx;
    if (fixed) { Frame head; head_frame(k, head); hack_corner(k, p, head, k.time, tx, e); }
    const double l = pvm::len(e);
    const V n = e * (1 / l);                                // from the eyes to the grid
    const double hl = std::sqrt(n.x * n.x + n.z * n.z);
    const V r = { -n.z / hl, 0, n.x / hl };
    const V u = pvm::cross(r, n);
    const double cs = std::cos(phi), sn = std::sin(phi);
    const V F = n * cs - r * sn, R = r * cs + n * sn;
    const double s = k.m.set("hack_size") / width;
    const double dx = (q.x - 960) * 0.01 * s, dy = -(q.y - 540) * 0.01 * s, dz = q.z * 0.01 * s;
    const V c = V{ p.x, p.y, p.z } + tx;
    HK = { true, c, r, u, n, R, F, q, s };
    lua_createtable(L, 0, 9);
    const int hk = lua_gettop(L);
    put_vec(k, hk, "c", c), put_vec(k, hk, "r", r), put_vec(k, hk, "u", u), put_vec(k, hk, "n", n), put_vec(k, hk, "R", R), put_vec(k, hk, "F", F), put_vec(k, hk, "q", q);
    k.m.put(hk, "s", s), k.m.put(hk, "t", k.time);
    lua_setfield(L, k.m.M, "hk");
    const V o = c - (R * dx + u * dy + F * dz);
    const double ra[3] = { R.x, R.y, R.z }, ua[3] = { u.x, u.y, u.z }, fa[3] = { F.x, F.y, F.z }, oa[3] = { o.x, o.y, o.z };
    if (k.m.on("hand_over")) put_world(k, t, ra, ua, fa, oa, s);
    else put_gui(k, t, ra, ua, fa, oa, s);
}

// View +0x1B0: 0x200 = drawn by the game's own HUD camera, 0x8 = depth test.
void hack_camera(Ctx& k) {
    Obj* v = obj(k.el, "get_View");
    if (!v) return;
    uint32_t& bits = *reinterpret_cast<uint32_t*>(reinterpret_cast<uint8_t*>(v) + 0x1b0);
    const uint32_t want = k.m.on("hand_over") ? ((bits & ~0x200u) | 0x8u) : ((bits | 0x200u) & ~0x8u);
    if (want != bits) bits = want;
}

// The game's own tree of the two button screens: main > layout > puzzle; the shades beside it are hidden.
Obj* buttons_root(Ctx& k) {
    Obj* layout = child(child(obj(k.el, "get_View"), "main"), "layout");
    Obj* puzzle = nullptr;
    for (Obj* c = obj(layout, "get_Child"); c != nullptr; c = obj(c, "get_Next")) {
        const std::string n = name_of(c);
        if (n == "puzzle") puzzle = c;
        else if (n == "rect_" || n == "rect_1" || n == "VFXtex" || n == "bg") set_flag(c, "set_Visible", false);
    }
    return puzzle;
}
Obj* grid_root(Obj* go) { return object_field(object_field(behaviour_control(go), "_LayoutGui"), "_Root"); }

// The dark plates behind the grid hide the hand: switched off while hand_front.
std::unordered_map<Obj*, std::vector<Obj*>> PLATES;
void walk_plates(Obj* c, int depth, std::vector<Obj*>& found) {
    for (; c != nullptr; c = obj(c, "get_Next")) {
        const std::string n = name_of(c);
        if (n == "bk" || n == "blur" || n == "bg" || n == "BG") { c->add_ref(); found.push_back(c); }
        else if (depth < 3 && (n == "main" || n == "layout" || n == "puzzle")) walk_plates(obj(c, "get_Child"), depth + 1, found);
    }
}
void clear_plates(Ctx& k) {
    Obj* view = obj(k.el, "get_View");
    if (!view) return;
    auto it = PLATES.find(view);
    if (it == PLATES.end()) {
        std::vector<Obj*> found;
        walk_plates(obj(view, "get_Child"), 0, found);
        view->add_ref();
        it = PLATES.emplace(view, std::move(found)).first;
    }
    const bool off = k.m.on("hand_front");
    for (Obj* c : it->second) if (flag(c, "get_ForceInvisible") != off) set_flag(c, "set_ForceInvisible", off);
}

// ---- touch ----
struct Cell { Obj* at; double x, y; };
std::vector<Cell> PATH_;
std::optional<V2x> LAST_POINT;
std::vector<Obj*> FADED;
Obj* MARKED = nullptr;
Obj* RED = nullptr;                             // the square the finger jumped to
void* WRONG = nullptr;                          // its address while the finger is on it

// The player draws the path square by square: only a square beside the last one (not diagonal) is taken, nothing is
// filled in for a jump. Returns nothing between squares; else whether the square under b was refused, and that square.
std::optional<std::pair<bool, Cell>> path_add(std::vector<Cell>& path, const std::vector<Cell>& cells, const Cell& cur, V2x a, V2x b, double step) {
    const auto push = [&](const Cell& c) {
        if (c.at == cur.at) { path.clear(); return; }
        for (size_t i = 0; i < path.size(); ++i)
            if (path[i].at == c.at) { path.resize(i + 1); return; }          // went back: undo the detour
        path.push_back(c);
    };
    const auto find_cell = [&](double x, double y, double reach) -> const Cell* {
        const Cell* hit = nullptr;
        double best = reach;
        for (const Cell& c : cells) {
            const double d = std::max(std::abs(c.x - x), std::abs(c.y - y));
            if (d < best) best = d, hit = &c;
        }
        return hit;
    };
    const int n = std::max(1, static_cast<int>(std::ceil(std::max(std::abs(b.x - a.x), std::abs(b.y - a.y)) / (step * 0.2))));
    const Cell* c = nullptr;
    for (int i = 1; i <= n; ++i) {
        const double x = a.x + (b.x - a.x) * i / n, y = a.y + (b.y - a.y) * i / n;
        c = find_cell(x, y, step * 0.42);
        const Cell last = path.empty() ? cur : path.back();
        if (c && c->at != last.at && std::abs(c->x - last.x) + std::abs(c->y - last.y) < step * 1.5) push(*c);
    }
    if (!c) return std::nullopt;
    return std::make_pair(c->at != (path.empty() ? cur : path.back()).at, *c);
}
// The square the finger jumped to turns red (nullptr: none does). Every square has a hidden red layer of the game's
// own, "pre_decrease": it is shown with its rectangle made solid (via.Color is 0xAABBGGRR, alpha 0 in the game).
void set_color(Obj* o, uint32_t rgba) {
    ARG[0] = 0;
    std::memcpy(ARG, &rgba, sizeof(rgba));
    send(o, "set_Color", ARG);
}
void mark_wrong(Obj* panel) {
    if (RED && RED != panel) {
        if (Obj* layer = child(RED, "pre_decrease")) {
            if (Obj* rect = obj(layer, "get_Child")) set_color(rect, 0x002C00EA);
            set_flag(layer, "set_Visible", false);
        }
        RED->release();
        RED = nullptr;
    }
    if (!panel) return;
    Obj* layer = child(panel, "pre_decrease");
    Obj* rect = layer ? obj(layer, "get_Child") : nullptr;
    if (!rect) return;
    set_flag(layer, "set_Visible", true);
    set_color(rect, 0xC82C00EA);
    if (!RED) { panel->add_ref(); RED = panel; }
}
const char* path_next(std::vector<Cell>& path, const Cell& cur, double& dx, double& dy) {
    for (size_t i = path.size(); i-- > 0;)
        if (path[i].at == cur.at) { path.erase(path.begin(), path.begin() + i + 1); break; }
    dx = dy = 0;
    if (path.empty()) return nullptr;
    dx = path[0].x - cur.x, dy = path[0].y - cur.y;
    if (std::abs(dx) > std::abs(dy)) return dx > 0 ? "B" : "X";
    return dy > 0 ? "Y" : "A";
}

// The left index finger: joints F2 and F3 of the body's own skeleton.
bool index_finger(Ctx& k, V& a, V& b, Obj*& body_tr) {
    lua_State* L = k.m.L;
    Obj* tr = nullptr;
    if (lua_getfield(L, k.m.M, "player") == LUA_TFUNCTION && lua_pcall(L, 0, 1, 0) == LUA_OK) tr = reinterpret_cast<Obj*>(static_cast<uintptr_t>(lua_tointeger(L, -1)));
    lua_pop(L, 1);
    body_tr = tr ? child_of(tr, "Body") : nullptr;
    if (!body_tr) return false;
    Obj* j2 = joint(body_tr, "L_IndexF2");
    Obj* j3 = joint(body_tr, "L_IndexF3");
    return point_of(j2, "get_Position", a) && point_of(j3, "get_Position", b);
}

void finger_ring(Ctx& k, Obj* go) {
    lua_State* L = k.m.L;
    k.m.put(k.m.M, "ring_at", k.time);
    const auto forget = [&]() { lua_pushnil(L); lua_setfield(L, k.m.M, "ring_touch"); };
    Obj* c = behaviour_control(go);
    Obj* param = object_field(c, "_Param");
    V a, b;
    Obj* body_tr = nullptr;
    Body eye;
    if (!param || !HK.set || !body(k, eye) || !index_finger(k, a, b, body_tr) || !k.m.yes(k.m.M, "touch_mode")) return forget();
    const int n = integer(param, "get_CurrentCircle");
    if (n < 0 || n >= integer(param, "get_CircleNum")) return;
    Obj* commands = obj(param, "get_InputCommands");
    Obj* boxed = call1(commands, "GetValue(System.Int32)", reinterpret_cast<void*>(static_cast<uintptr_t>(n)));
    auto value = field_at<int32_t>(boxed, "value__");
    if (!value) return;
    const int way = *value;
    Obj* part = object_field(c, "_PuzzlePanel");
    const std::string first = n == 0 ? "PNL_Puzzle" : "PNL_Puzzle" + std::to_string(n);
    for (const char* name : { first.c_str(), "circle", "button", "circle" }) part = part ? child(part, name) : nullptr;
    V g, o;
    if (!part || !point_of(part, "get_GlobalPosition", g) || !point_of(obj(part, "get_Parent"), "get_GlobalPosition", o)) return;
    const double rb = pvm::len(g - o) * 0.01 * HK.s;
    const double bx = way == 1 ? rb : way == 3 ? -rb : 0, by = way == 0 ? rb : way == 2 ? -rb : 0;
    const V e = { eye.x, eye.y, eye.z };
    const V tip = b + (b - a) * k.m.set("tip");
    const V d = tip - e, plane = HK.c - e;
    const double down = pvm::dot(d, HK.n), far_ = pvm::dot(plane, HK.n), depth = down - far_;
    if (down <= 0.05 || depth < -0.30) return forget();
    const double tl[3] = { tip.x, tip.y, tip.z };
    k.m.put_list(k.m.M, "tip", tl, 3);
    k.m.put(k.m.M, "tip_at", k.time), k.m.put(k.m.M, "near_at", k.time);
    const V h = d * (far_ / down) - plane;
    const double x = pvm::dot(h, HK.r), y = pvm::dot(h, HK.u), rf = std::sqrt(x * x + y * y);
    const double off = std::acos(std::max(-1.0, std::min(1.0, (x * bx + y * by) / std::max(1e-6, rb * rf)))) * 180 / pvm::PI;
    const bool over = rb > 0.005 && rf > rb * 0.6 && rf < rb * 1.4 + 0.01 && off < 55;
    if (depth < -0.03 || depth > 0.10) return forget();
    bool touching = false;
    if (lua_getfield(L, k.m.M, "ring_touch") == LUA_TTABLE) {
        const int T = lua_gettop(L);
        const double tx = x - k.m.num(T, "x"), ty = y - k.m.num(T, "y");
        touching = !(tx * tx + ty * ty > 0.015 * 0.015 && n > k.m.num(T, "n"));     // solved or failed: lift first
    }
    lua_pop(L, 1);
    if (touching || !over) return;
    lua_createtable(L, 0, 3);
    const int T = lua_gettop(L);
    k.m.put(T, "x", x), k.m.put(T, "y", y), k.m.put(T, "n", n);
    lua_setfield(L, k.m.M, "ring_touch");
    static const char* BTN[] = { "Y", "B", "A", "X" };
    lua_createtable(L, 0, 2);
    const int tap = lua_gettop(L);
    lua_pushstring(L, BTN[way & 3]);
    lua_setfield(L, tap, "btn");
    k.m.put(tap, "till", k.time + 0.08);
    lua_setfield(L, k.m.M, "ring_tap");
    k.m.count("ring_taps");
    haptic(L, 0.05, 0.8, true);
}

// World offset of a grid square from the grid's root, where place_hack put it.
bool square_offset(Obj* panel, V& out) {
    float q[16];
    if (!matrix_of(panel, q)) return false;
    const double X = (q[12] - HK.q.x) * 0.01 * HK.s, Y = -(q[13] - HK.q.y) * 0.01 * HK.s, Z = (q[14] - HK.q.z) * 0.01 * HK.s;
    out = HK.R * X + HK.u * Y + HK.F * Z;
    return true;
}

void finger(Ctx& k, Obj* go) {
    lua_State* L = k.m.L;
    const auto nil = [&](const char* key) { lua_pushnil(L); lua_setfield(L, k.m.M, key); };
    nil("finger_dir");
    std::vector<Cell> cells;
    std::vector<std::pair<Obj*, bool>> squares;
    std::optional<V2x> point;
    Obj* hit = nullptr;
    double depth = 0;
    V a, b;
    Obj* body_tr = nullptr;
    const bool fingers = index_finger(k, a, b, body_tr);
    Obj* c = behaviour_control(go);
    Obj* cursor = object_field(c, "_CursorGuiCurr");
    Obj* target = object_field(object_field(cursor, "<_Target>k__BackingField"), "_Root");
    Obj* grids = object_field(object_field(c, "_Grids"), "_Grids");
    Body eye;
    if (HK.set && body(k, eye) && fingers && grids && k.m.yes(k.m.M, "aim_held")) {
        const V e = { eye.x, eye.y, eye.z };
        const V tip = b + (b - a) * k.m.set("tip");           // how far past the last joint the fingertip is
        const V d = tip - e, plane = HK.c - e;
        const double down = pvm::dot(d, HK.n);
        depth = down - pvm::dot(plane, HK.n);               // negative: finger in front of the panel
        if (down > 0.05 && depth > -0.30) {
            const double tl[3] = { tip.x, tip.y, tip.z };
            k.m.put_list(k.m.M, "tip", tl, 3);
            k.m.put(k.m.M, "tip_at", k.time), k.m.put(k.m.M, "near_at", k.time);
            const V h = d * (pvm::dot(plane, HK.n) / down) - plane;
            const double hx = pvm::dot(h, HK.r), hy = pvm::dot(h, HK.u);
            double best = 0.55 * 0.9 * HK.s;                // squares are 0.9 m apart at scale 1
            point = V2x{ hx, hy };
            std::vector<V2x> hand;                          // where the hand's joints fall on the panel
            if (k.m.on("hand_front")) {
                std::vector<std::string> names = { "L_Hand" };
                for (const char* f : { "Thumb", "Index", "Middle", "Ring", "Pinky" })
                    for (int i = 1; i <= 3; ++i) names.push_back(std::string("L_") + f + "F" + std::to_string(i));
                const double far_ = pvm::dot(plane, HK.n);
                for (const auto& name : names) {
                    V w;
                    if (!point_of(joint(body_tr, name), "get_Position", w)) continue;
                    const V dj = w - e;
                    const double dn = pvm::dot(dj, HK.n);
                    if (dn <= 0.05) continue;
                    const V hj = dj * (far_ / dn) - plane;
                    hand.push_back({ pvm::dot(hj, HK.r), pvm::dot(hj, HK.u) });
                }
            }
            const double reach = 0.5 * 0.9 * HK.s + 0.012;  // half a square plus the thickness of a finger
            const int rows = length_of(grids, 0), cols = length_of(grids, 1);
            for (int i = 0; i < rows; ++i) {
                for (int j = 0; j < cols; ++j) {
                    Obj* panel = object_field(element_at(grids, i, j), "_Root");
                    V w;
                    if (!panel || !flag(panel, "get_Visible") || !square_offset(panel, w)) continue;
                    const double px = pvm::dot(w, HK.r), py = pvm::dot(w, HK.u);
                    bool over = false;
                    for (const V2x& q : hand) if (std::abs(q.x - px) < reach && std::abs(q.y - py) < reach) { over = true; break; }
                    squares.push_back({ panel, over });
                    cells.push_back({ panel, px, py });
                    double dist = std::max(std::abs(px - hx), std::abs(py - hy));
                    if (MARKED == panel) dist -= 0.12 * 0.9 * HK.s;    // the marked square holds on
                    if (dist < best) best = dist, hit = panel;
                }
            }
        }
    }
    // Squares over the hand fade out, the one under the fingertip stays half visible, the rest come back.
    std::vector<Obj*> faded;
    for (const auto& [panel, over] : squares) {
        if (!over) continue;
        panel->add_ref();
        faded.push_back(panel);
        send_vec4(panel, "set_ColorScale", 1, 1, 1, hit == panel ? 0.5 : k.m.set("covered"));
    }
    for (Obj* panel : FADED) {
        if (std::find(faded.begin(), faded.end(), panel) == faded.end()) send_vec4(panel, "set_ColorScale", 1, 1, 1, 1);
        panel->release();
    }
    FADED.swap(faded);
    k.m.put(k.m.M, "fade_n", static_cast<double>(FADED.size()));
    // Colour: only the square under the finger.
    if (MARKED && MARKED != hit) {
        send(MARKED, "set_ColorOffset", vec_arg({ 0, 0, 0 }));
        MARKED->release();
        MARKED = nullptr;
    }
    if (hit && k.m.on("hack_mark")) {
        send(hit, "set_ColorOffset", vec_arg({ 0.1, 0.8, 0.9 }));
        if (!MARKED) { hit->add_ref(); MARKED = hit; }
        k.m.count("mark_n");
    }
    // Touch: buzz on reaching the panel, a tick on each cursor step, and the direction to press.
    double near_ = -0.03, far_ = 0.06;
    const bool was = k.m.yes(k.m.M, "touching");
    if (was) near_ = -0.05, far_ = 0.10;
    const bool touch_mode = k.m.yes(k.m.M, "touch_mode");
    const bool on = k.m.on("hack_touch") && touch_mode && point && target && depth >= near_ && depth <= far_;
    const auto touch_table = [&](double dx, double dy) {
        lua_createtable(L, 0, 3);
        const int t = lua_gettop(L);
        k.m.put(t, "depth", depth), k.m.put(t, "dx", dx), k.m.put(t, "dy", dy);
        lua_setfield(L, k.m.M, "touch");
    };
    touch_table(0, 0);
    if (on) k.m.put(k.m.M, "on_at", k.time);
    const bool draining = !on && touch_mode && target && !PATH_.empty() && k.time - k.m.num(k.m.M, "on_at", 0) < 0.6;
    if (!on && !draining) {
        lua_pushboolean(L, 0);
        lua_setfield(L, k.m.M, "touching");
        nil("cell");
        PATH_.clear(), LAST_POINT.reset();
        WRONG = nullptr;
        mark_wrong(nullptr);
        return;
    }
    lua_getfield(L, k.m.M, "cell");
    Obj* cell = reinterpret_cast<Obj*>(static_cast<uintptr_t>(lua_tointeger(L, -1)));
    lua_pop(L, 1);
    if (on && !was) { haptic(L, 0.05, 0.6, true); k.m.count("buzz_n"); }
    else if (cell && cell != target) { haptic(L, 0.025, 1.0, true); k.m.count("buzz_n"); }
    if (cell != target) k.m.put(k.m.M, "moved_at", k.time);
    lua_pushboolean(L, on);
    lua_setfield(L, k.m.M, "touching");
    lua_pushinteger(L, static_cast<lua_Integer>(reinterpret_cast<uintptr_t>(target)));
    lua_setfield(L, k.m.M, "cell");
    V from;
    if (!square_offset(target, from)) return;
    const Cell cur = { target, pvm::dot(from, HK.r), pvm::dot(from, HK.u) };
    if (PATH_.empty()) k.m.put(k.m.M, "moved_at", k.time);
    if (on) {
        const auto under = path_add(PATH_, cells, cur, LAST_POINT ? *LAST_POINT : *point, *point, 0.9 * HK.s);
        LAST_POINT = point;
        if (under) {                                       // between two squares the last answer stands
            if (under->first && !WRONG) {                  // skipped a square: one long, low shake
                haptic(L, 0.3, 1.0, true, 40);
                k.m.count("wrong_n");
            }
            WRONG = under->first ? under->second.at : nullptr;
        }
    } else LAST_POINT.reset(), WRONG = nullptr;
    Obj* red = nullptr;
    for (const Cell& c : cells) if (c.at == WRONG) red = reinterpret_cast<Obj*>(c.at);
    mark_wrong(red);
    // The cursor refuses a square (a wall, or its own trail): the drawing stops there, the finger has to go back.
    if (!PATH_.empty() && k.time - k.m.num(k.m.M, "moved_at", k.time) > 0.4) {
        PATH_.clear();
        k.m.put(k.m.M, "moved_at", k.time);
    }
    double dx, dy;
    if (const char* dir = path_next(PATH_, cur, dx, dy)) {
        lua_pushstring(L, dir);
        lua_setfield(L, k.m.M, "finger_dir");
    }
    touch_table(dx, dy);
}

// true when the element was handled here
bool hack_gui(Ctx& k, const std::string& name, Obj* go, Obj* t) {
    if (!k.m.on("native_hack")) return false;
    const bool active = k.m.yes(k.m.M, "active");
    if (name == "ui4000Gui") {
        if (!(active && k.m.on("text_lock") && k.m.on("enabled"))) return false;   // the script decides the rest
        return objectives(k, go, t);
    }
    if (!active || !k.m.has(k.m.M, "pose") || !k.m.yes(k.m.M, "hand")) return true;
    if (!k.m.on("hack")) return true;
    if (name == "ui3400Gui") {
        place_hack(k, grid_root(go), t, 4.2);
        k.m.count("hack_n");
        clear_plates(k);
        // "Damage up" flash: its particles do not shrink with the panel and showed as a big ball over the damage number.
        if (Obj* burst = child(child(child(obj(k.el, "get_View"), "main"), "layout"), "VFXtex"))
            if (!flag(burst, "get_ForceInvisible")) set_flag(burst, "set_ForceInvisible", true);
        k.m.put(k.m.M, "grid_at", k.time);
        finger(k, go);
        hack_camera(k);
    } else if (name == "ui3510Gui") {
        place_hack(k, buttons_root(k), t, 5.2);
        clear_plates(k);
        hack_camera(k);
        k.m.count("btn_n");
    } else if (name == "ui3500Gui") {
        place_hack(k, buttons_root(k), t, 6.6);
        hack_camera(k);
        k.m.count("ring_n");
        finger_ring(k, go);
    }
    return true;
}

// ---- the beam ----
Obj* BEAM_LINE = nullptr;
double BEAM_T = 0;
int l_beam(lua_State* L) {
    luaL_checktype(L, 1, LUA_TTABLE);
    lua_settop(L, 1);
    lua_checkstack(L, 20);
    lua_getfield(L, 1, "cfg");
    Lua m{ L, 1, 2 };
    if (lua_getfield(L, 1, "hk") != LUA_TTABLE || !(m.on("enabled") && m.yes(1, "active") && m.on("hack") && m.on("beam_panel"))) return 0;
    const int hk = lua_gettop(L);
    const double now = m.now();
    if (now - m.num(hk, "t") > 3) return 0;                 // place of an old panel
    if (now - BEAM_T > 1) {
        BEAM_T = now;
        const auto all = find_components("app.Ch05000Updater");
        Obj* line = all.empty() ? nullptr : obj(all[0], "get_LineEffectController");
        if (BEAM_LINE) BEAM_LINE->release();
        BEAM_LINE = line;
        if (line) line->add_ref();
    }
    if (!BEAM_LINE) return 0;
    auto state = field_at<int32_t>(BEAM_LINE, "_State");
    if (!state || *state != 1) return 0;                    // 1: hacking
    Obj* aim = object_field(BEAM_LINE, "_AimObjectController");
    Obj* go = object_field(aim, "_AimObject");
    auto to = field_at<float>(aim, "_CurrentTargetPos");
    if (!go || !to) return 0;
    Obj* t = obj(go, "get_Transform");
    double c[3], n[3];
    m.list(hk, "c", c, 3), m.list(hk, "n", n, 3);
    const double x = c[0] + n[0] * 0.05, y = c[1] + n[1] * 0.05, z = c[2] + n[2] * 0.05;
    set_pos(t, { x, y, z });
    const double dx = to[0] - x, dy = to[1] - y, dz = to[2] - z, l = std::sqrt(dx * dx + dy * dy + dz * dz);
    if (l < 0.05 || dz / l < -0.9999) return 0;
    const double w = 1 + dz / l;                            // shortest turn from +Z to the target
    const double q = std::sqrt(w * w + (dx * dx + dy * dy) / (l * l));
    ARG[0] = static_cast<float>(-dy / l / q), ARG[1] = static_cast<float>(dx / l / q), ARG[2] = 0, ARG[3] = static_cast<float>(w / q);
    send(t, "set_Rotation", ARG);
    m.count("beam_n");
    return 0;
}

// ---- the mark on the fingertip (the game's centre dot) ----
int l_finger_dot(lua_State* L) {
    luaL_checktype(L, 1, LUA_TTABLE);
    lua_settop(L, 1);
    lua_checkstack(L, 20);
    lua_getfield(L, 1, "cfg");
    Lua m{ L, 1, 2 };
    static Obj* go = nullptr;
    static Obj* main_ = nullptr;
    static bool draw = false;
    static std::string state;
    static double looked = 0;
    const double now = m.now();
    const bool on = m.on("enabled") && m.yes(1, "active") && m.on("hack_mark") && now - m.num(1, "tip_at", -1e9) < 0.2;
    if (on && !go && now - looked > 0.5) {
        looked = now;
        for (Obj* g : find_components("via.gui.GUI")) {
            Obj* o = obj(g, "get_GameObject");
            if (!o || name_of(o) != "ui2004Gui") continue;
            if (Obj* c = child(obj(g, "get_View"), "main")) {
                o->add_ref(), c->add_ref();
                go = o, main_ = c, draw = flag(o, "get_DrawSelf"), state = text(obj(c, "get_PlayState"));
                lua_pushboolean(L, 1);
                lua_setfield(L, 1, "dot");                  // the screens code asks whether the dot is ours
            }
            break;
        }
    }
    if (!go) return 0;
    if (on) {
        if (!flag(go, "get_DrawSelf")) set_flag(go, "set_DrawSelf", true);
        if (text(obj(main_, "get_PlayState")) != "DEFAULT") send_text(main_, "set_PlayState", "DEFAULT");
    } else {
        Obj* o = go;
        Obj* c = main_;
        go = main_ = nullptr;
        lua_pushnil(L);
        lua_setfield(L, 1, "dot");
        send_text(c, "set_PlayState", state.c_str());
        set_flag(o, "set_DrawSelf", draw);
        o->release(), c->release();
    }
    return 0;
}

// ---- hacking aims with the weapon ----
struct HackView { V c, m; pvm::R Rc, Rg; };
bool hack_view(Lua& m, HackView& v) {
    if (!(m.yes(m.M, "active") && m.on("hack_aim"))) return false;
    V pos;
    pvm::R W;
    Obj* t = nullptr;
    Obj* go = nullptr;
    if (!get_gun(m, pos, W, t, go)) return false;
    static auto primary = static_method("via.SceneManager", "get_MainView");
    static auto sm = native_singleton("via.SceneManager");
    if (!primary || !sm) return false;
    Obj* view = static_cast<Obj*>(primary->invoke(sm, NO_ARGS).ptr);
    Obj* cam = obj(view, "get_PrimaryCamera");
    Obj* ct = obj(obj(cam, "get_GameObject"), "get_Transform");
    if (!ct) return false;
    lua_State* L = m.L;
    if (lua_getfield(L, m.M, "gun_muzzle") != LUA_TFUNCTION || lua_pcall(L, 0, 1, 0) != LUA_OK) { lua_pop(L, 1); return false; }
    v.m = read_xyz(L, -1);
    lua_pop(L, 1);
    const V back = W.a[2] * -1.0;
    V right = pvm::cross(V{ 0, 1, 0 }, back);
    right = pvm::len(right) > 0.05 ? right * (1 / pvm::len(right)) : W.a[0] * -1.0;
    v.c = position(ct);
    v.Rc = rot_of(ct);
    v.Rg = { { right, pvm::cross(back, right), back } };
    return true;
}
V apply_(const pvm::R& R, V v) { return R.a[0] * v.x + R.a[1] * v.y + R.a[2] * v.z; }
V inv_(const pvm::R& R, V v) { return { pvm::dot(R.a[0], v), pvm::dot(R.a[1], v), pvm::dot(R.a[2], v) }; }

// frustum(ret address, M): the cone of the hack search, turned from the camera to the weapon.
int l_frustum(lua_State* L) {
    auto f = reinterpret_cast<float*>(static_cast<uintptr_t>(luaL_checkinteger(L, 1)));
    luaL_checktype(L, 2, LUA_TTABLE);
    lua_settop(L, 2);
    lua_checkstack(L, 20);
    lua_getfield(L, 2, "cfg");
    Lua m{ L, 2, 3 };
    HackView v;
    if (!f || !hack_view(m, v)) return 0;
    // Plane 4 looks along the camera. If it does not, this is not the cone we know: leave it alone.
    if (pvm::dot(V{ f[16], f[17], f[18] }, v.Rc.a[2]) > -0.999) { m.count("hack_skip"); return 0; }
    float out[24];
    for (int i = 0; i < 6; ++i) {
        const V n = { f[i * 4], f[i * 4 + 1], f[i * 4 + 2] };
        const V q = apply_(v.Rg, inv_(v.Rc, n));
        out[i * 4] = static_cast<float>(q.x), out[i * 4 + 1] = static_cast<float>(q.y), out[i * 4 + 2] = static_cast<float>(q.z);
        out[i * 4 + 3] = static_cast<float>(f[i * 4 + 3] + pvm::dot(n, v.c) - pvm::dot(q, v.m));
    }
    memcpy(f, out, sizeof(out));
    m.count("hack_turned");
    return 0;
}

// hack_point(ret address, x, y, z, M): the screen point of a world position, as the weapon sees it.
int l_hack_point(lua_State* L) {
    auto q = reinterpret_cast<float*>(static_cast<uintptr_t>(luaL_checkinteger(L, 1)));
    const V at = { luaL_checknumber(L, 2), luaL_checknumber(L, 3), luaL_checknumber(L, 4) };
    luaL_checktype(L, 5, LUA_TTABLE);
    lua_settop(L, 5);
    lua_checkstack(L, 20);
    lua_getfield(L, 5, "cfg");
    Lua m{ L, 5, 6 };
    HackView v;
    if (!q || !hack_view(m, v)) return 0;
    static auto primary = static_method("via.SceneManager", "get_MainView");
    static auto sm = native_singleton("via.SceneManager");
    Obj* view = static_cast<Obj*>(primary->invoke(sm, NO_ARGS).ptr);
    reframework::InvokeRet r{};
    if (!invoke(view, "get_Size", r)) return 0;
    float size[2];
    memcpy(size, r.bytes.data(), sizeof(size));
    const V l = inv_(v.Rg, at - v.m);
    const double z = std::max(0.01, -l.z);
    q[0] = static_cast<float>(size[0] / 2 + size[1] * l.x / z);
    q[1] = static_cast<float>(size[1] / 2 - size[1] * l.y / z);
    return 0;
}
