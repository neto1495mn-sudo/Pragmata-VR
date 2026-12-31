// The GUI part of the mod: what M.gui of mod/pragmata_vr.lua does for every element of every eye, except the hacking
// screens, which stay in Lua. Included by pv_native.cpp, inside its anonymous namespace.
// Nothing here raises a Lua error: on anything unexpected the element is left as it is.
// State and settings are the Lua table M itself, so both sides always agree.

using Obj = API::ManagedObject;
struct V3 { double x, y, z; };
struct Frame { double r[3], u[3], f[3], c[3]; double dist_mul = 1.0; };

// ---- engine calls, resolved by the object's own type, as Lua does ----
API::Method* find(Obj* o, const char* name) {
    static std::unordered_map<void*, std::unordered_map<std::string, API::Method*>> cache;
    auto type = o->get_type_definition();
    if (type == nullptr) return nullptr;
    auto& by_name = cache[type];
    auto it = by_name.find(name);
    if (it != by_name.end()) return it->second;
    auto m = type->find_method(name);
    by_name.emplace(name, m);
    return m;
}

bool invoke(Obj* o, const char* name, reframework::InvokeRet& out, const std::vector<void*>& args = NO_ARGS) {
    if (o == nullptr) return false;
    auto m = find(o, name);
    if (m == nullptr) return false;
    out = m->invoke(o, args);
    return !out.exception_thrown;
}

Obj* obj(Obj* o, const char* name) {
    reframework::InvokeRet r{};
    return invoke(o, name, r) ? static_cast<Obj*>(r.ptr) : nullptr;
}

bool flag(Obj* o, const char* name) { reframework::InvokeRet r{}; return invoke(o, name, r) && r.byte != 0; }
int integer(Obj* o, const char* name) { reframework::InvokeRet r{}; return invoke(o, name, r) ? static_cast<int>(r.dword) : -1; }

bool vec(Obj* o, const char* name, V3& v) {
    reframework::InvokeRet r{};
    if (!invoke(o, name, r)) return false;
    float f[3];
    memcpy(f, r.bytes.data(), sizeof(f));
    v = { f[0], f[1], f[2] };
    return true;
}

// System.String: length at 0x10, UTF-16 from 0x14. Names here are plain ASCII.
std::string text(Obj* s) {
    if (s == nullptr) return {};
    auto p = reinterpret_cast<const uint8_t*>(s);
    const int len = *reinterpret_cast<const int*>(p + 0x10);
    if (len <= 0 || len >= 160) return {};
    auto w = reinterpret_cast<const wchar_t*>(p + 0x14);
    std::string out(len, '?');
    for (int i = 0; i < len; ++i) if (w[i] < 128) out[i] = static_cast<char>(w[i]);
    return out;
}

std::string name_of(Obj* o) { return text(obj(o, "get_Name")); }

// First of c and its next siblings with that name.
Obj* sibling(Obj* c, const char* name) {
    while (c != nullptr && name_of(c) != name) c = obj(c, "get_Next");
    return c;
}
Obj* child(Obj* c, const char* name) { return sibling(obj(c, "get_Child"), name); }

// ---- the Lua table M (absolute stack index) ----
struct Lua {
    lua_State* L;
    int M, cfg;

    bool has(int t, const char* k) { const bool b = lua_getfield(L, t, k) != LUA_TNIL; lua_pop(L, 1); return b; }
    bool yes(int t, const char* k) { lua_getfield(L, t, k); const bool b = lua_toboolean(L, -1) != 0; lua_pop(L, 1); return b; }
    double num(int t, const char* k, double d = 0.0) {
        lua_getfield(L, t, k);
        const double v = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : d;
        lua_pop(L, 1);
        return v;
    }
    bool on(const char* k) { return yes(cfg, k); }
    double set(const char* k) { return num(cfg, k); }

    void put(int t, const char* k, double v) { lua_pushnumber(L, v); lua_setfield(L, t, k); }
    void count(const char* k) {
        lua_getfield(L, M, k);
        const lua_Integer n = lua_tointeger(L, -1);
        lua_pop(L, 1);
        lua_pushinteger(L, n + 1);
        lua_setfield(L, M, k);
    }

    bool xyz(const char* k, V3& v) {                        // M[k] = { x, y, z }
        if (lua_getfield(L, M, k) != LUA_TTABLE) { lua_pop(L, 1); return false; }
        const int t = lua_gettop(L);
        v = { num(t, "x"), num(t, "y"), num(t, "z") };
        lua_pop(L, 1);
        return true;
    }
    void list(int t, const char* k, double* v, int n) {     // t[k] = { v1, v2, ... }
        lua_getfield(L, t, k);
        for (int i = 0; i < n; ++i) {
            lua_rawgeti(L, -1, i + 1);
            v[i] = lua_tonumber(L, -1);
            lua_pop(L, 1);
        }
        lua_pop(L, 1);
    }
    void put_list(int t, const char* k, const double* v, int n) {
        lua_createtable(L, n, 0);
        for (int i = 0; i < n; ++i) { lua_pushnumber(L, v[i]); lua_rawseti(L, -2, i + 1); }
        lua_setfield(L, t, k);
    }
    bool frame(const char* k, Frame& f, double* t = nullptr) {   // M[k] = { r, u, f, c, t, far }
        if (lua_getfield(L, M, k) != LUA_TTABLE) { lua_pop(L, 1); return false; }
        const int at = lua_gettop(L);
        list(at, "r", f.r, 3), list(at, "u", f.u, 3), list(at, "f", f.f, 3), list(at, "c", f.c, 3);
        f.dist_mul = num(at, "far", 1.0);
        if (t != nullptr) *t = num(at, "t", -1e9);
        lua_pop(L, 1);
        return true;
    }
    double now() {                                          // the same clock the script uses
        lua_getglobal(L, "os");
        lua_getfield(L, -1, "clock");
        const double v = lua_pcall(L, 0, 1, 0) == LUA_OK ? lua_tonumber(L, -1) : 0.0;
        lua_pop(L, 2);
        return v;
    }
    bool playing() {
        if (lua_getfield(L, M, "playing") != LUA_TFUNCTION) { lua_pop(L, 1); return false; }
        const bool b = lua_pcall(L, 0, 1, 0) == LUA_OK && lua_toboolean(L, -1) != 0;
        lua_pop(L, 1);
        return b;
    }
};

// ---- what is being drawn right now ----
struct Ctx {
    Lua m;
    Obj* el;
    int offset;                     // of the world matrix in a transform
    double eye[3];
    double time;
    float* world(Obj* t) const { return reinterpret_cast<float*>(reinterpret_cast<uint8_t*>(t) + offset); }
};

bool head_frame(Ctx& k, Frame& h) {
    lua_State* L = k.m.L;
    void* camera = primary_camera(L);
    const Mat v = view_matrix(L, camera);
    double b[3], at[3];
    for (int i = 0; i < 3; ++i) {
        h.r[i] = v.m[i * 4], h.u[i] = v.m[i * 4 + 1], b[i] = v.m[i * 4 + 2];
        at[i] = v.m[12 + i] + k.eye[i];
    }
    for (int i = 0; i < 3; ++i) h.f[i] = -b[i];
    for (int i = 0; i < 3; ++i) h.c[i] = -(h.r[i] * at[0] + h.u[i] * at[1] + b[i] * at[2]);
    h.dist_mul = 1.0;
    lua_createtable(L, 0, 4);                               // M.head_seen: the pad code reads it
    const int t = lua_gettop(L);
    k.m.put_list(t, "r", h.r, 3), k.m.put_list(t, "u", h.u, 3), k.m.put_list(t, "f", h.f, 3), k.m.put_list(t, "c", h.c, 3);
    lua_setfield(L, k.m.M, "head_seen");
    return true;
}

// The same frame without the head's tilt: flat things stay upright in the world instead of rolling with the head.
Frame level(const Frame& h) {
    Frame o = h;
    double x = -h.f[2], z = h.f[0];
    if (x * x + z * z < 0.04) x = h.r[0], z = h.r[2];
    const double l = std::sqrt(x * x + z * z);
    o.r[0] = x / l, o.r[1] = 0, o.r[2] = z / l;
    o.u[0] = o.r[1] * h.f[2] - o.r[2] * h.f[1], o.u[1] = o.r[2] * h.f[0] - o.r[0] * h.f[2], o.u[2] = o.r[0] * h.f[1] - o.r[1] * h.f[0];
    return o;
}

Pose make(const double* r, const double* u, const double* f, const double* p, double s) {
    Pose q;
    for (int i = 0; i < 3; ++i) q.right[i] = r[i], q.up[i] = u[i], q.fwd[i] = f[i], q.pos[i] = p[i];
    q.s = s;
    return q;
}

void put_world(Ctx& k, Obj* t, const double* r, const double* u, const double* f, const double* p, double s) {
    store(k.world(t), make(r, u, f, p, s));
}

void put_gui(Ctx& k, Obj* t, const double* r, const double* u, const double* f, const double* p, double s) {
    to_gui(k.m.L, k.world(t), make(r, u, f, p, s));
}

// ---- screen texts and menus ----
const char* prompt_kind(const std::string& name) {
    return name == "ui3010Gui" ? "type" : name == "ui2020Gui" ? "scale_type" : nullptr;
}

struct Spot { double x, y; };

std::optional<Spot> prompt_anchor(Ctx& k, const std::string& name) {
    const char* last = prompt_kind(name);
    Obj* c = obj(obj(k.el, "get_View"), "get_Child");
    for (const char* part : { "main", "layout", last }) {
        c = sibling(c, part);
        if (c == nullptr) return {};
        if (part != last) c = obj(c, "get_Child");
    }
    if (c == nullptr || !flag(c, "get_ActualVisible")) return {};
    V3 g;
    if (!vec(c, "get_GlobalPosition", g)) return {};
    lua_State* L = k.m.L;
    if (name == "ui3010Gui") {
        lua_createtable(L, 0, 3);
        const int t = lua_gettop(L);
        k.m.put(t, "x", g.x), k.m.put(t, "y", g.y), k.m.put(t, "t", k.time);
        lua_setfield(L, k.m.M, "prompt");
        return Spot{ g.x, g.y };
    }
    std::optional<Spot> out;
    if (lua_getfield(L, k.m.M, "prompt") == LUA_TTABLE) {
        const int q = lua_gettop(L);
        const double x = k.m.num(q, "x"), y = k.m.num(q, "y");
        if (k.time - k.m.num(q, "t", -1e9) < 0.2 && std::abs(x - g.x) < 80 && std::abs(y - g.y) < 150) out = Spot{ x, y };
    }
    lua_pop(L, 1);
    return out;
}

// Scale that makes a 1920 x 1080 panel at distance d reach the edges of the headset's view.
void view_scale(Ctx& k, double d, double& sx, double& sy) {
    const Mat p = projection_matrix(k.m.L, primary_camera(k.m.L));
    sx = (1 + std::abs(p.m[8])) / p.m[0] * d / 9.6;
    sy = (1 + std::abs(p.m[9])) / p.m[5] * d / 5.4;
}

bool digits(const std::string& s, size_t from, size_t n) {
    for (size_t i = from; i < from + n; ++i) if (i >= s.size() || s[i] < '0' || s[i] > '9') return false;
    return true;
}
bool is_menu(const std::string& s) { return s.size() == 9 && s.rfind("ui5", 0) == 0 && digits(s, 3, 3) && s.compare(6, 3, "Gui") == 0; }
bool is_panel(const std::string& s, char last) {            // ui21<digit><last>Gui
    return s.size() == 9 && s.rfind("ui21", 0) == 0 && digits(s, 4, 1) && s[5] == last && s.compare(6, 3, "Gui") == 0;
}
bool is_ui21(const std::string& s) { return s.size() == 9 && s.rfind("ui21", 0) == 0 && digits(s, 4, 2) && s.compare(6, 3, "Gui") == 0; }
bool is_reticle(const std::string& s) { return s == "ui2001Gui" || s == "ui2004Gui" || s == "ui2005Gui" || s == "ui2006Gui"; }
bool is_marker(const std::string& s) {
    return s == "ui3200Gui" || s == "ui3201Gui" || s == "ui3202Gui" || s == "ui3203Gui" || s == "ui3204Gui" || s == "ui3205Gui" || s == "ui4001Gui";
}
bool is_hack_screen(const std::string& s) { return s == "ui3400Gui" || s == "ui3510Gui" || s == "ui3500Gui"; }
// World screens that are objects of the scene (door lock hologram, hack mark): never pulled to the headset.
bool is_scene_screen(const std::string& s) { return s == "ui3300Gui" || s == "ui6050Gui"; }

std::optional<double> lock_text(Ctx& k, const std::string& name, Obj* t) {
    Frame h;
    head_frame(k, h);
    const float* m = k.world(t);
    double s = std::sqrt(static_cast<double>(m[4]) * m[4] + static_cast<double>(m[5]) * m[5] + static_cast<double>(m[6]) * m[6]);
    const double dx = m[12] - h.c[0], dy = m[13] - h.c[1], dz = m[14] - h.c[2];
    if (dx * dx + dy * dy + dz * dz > 2.25 || s < 1e-6) return {};
    double d = k.m.set("text_dist");
    const bool fade = name.find("Fade") != std::string::npos;
    Frame flat;
    double flat_t = -1e9;
    bool hung = false;                                      // hanging on a frame of the room, not on the headset
    // Shelter menus: still in the room, beside Hugh, with everything drawn along with them.
    if (k.m.on("menu_side") && k.m.frame("flat", flat, &flat_t) && k.time - flat_t < 0.2) {
        const bool menu = is_menu(name);
        if (menu) k.m.put(k.m.M, "side_at", k.time);
        if (name == "ui5120Gui") k.m.put(k.m.M, "fw_at", k.time);
        if (menu || (!fade && k.time - k.m.num(k.m.M, "side_at", -1e9) < 0.2)) {
            h = flat, d *= flat.dist_mul, hung = true;
            k.m.count("side_n");
        }
    }
    // Pause and facility menus in first person: in the room, upright, where the head was looking when they opened.
    if (k.m.yes(k.m.M, "active")) {
        lua_State* L = k.m.L;
        Frame p;
        double pt = -1e9;
        const bool had = k.m.frame("pause", p, &pt);
        if ((is_menu(name) || (had && k.time - pt < 0.3)) && !k.m.playing()) {
            if (had && k.time - pt <= 0.3) {
                lua_getfield(L, k.m.M, "pause");
                k.m.put(lua_gettop(L), "t", k.time);
                lua_pop(L, 1);
            } else {
                double fx = h.f[0], fz = h.f[2];
                const double l = std::sqrt(fx * fx + fz * fz);
                if (l > 0.2) {
                    fx /= l, fz /= l;
                    const double r[3] = { -fz, 0, fx }, u[3] = { 0, 1, 0 }, f[3] = { fx, 0, fz };
                    lua_createtable(L, 0, 5);
                    const int n = lua_gettop(L);
                    k.m.put_list(n, "r", r, 3), k.m.put_list(n, "u", u, 3), k.m.put_list(n, "f", f, 3), k.m.put_list(n, "c", h.c, 3);
                    k.m.put(n, "t", k.time);
                    lua_setfield(L, k.m.M, "pause");
                }
            }
        }
        if (k.m.frame("pause", p, &pt) && k.time - pt < 0.2 && !fade) h = p, hung = true;
    }
    if (!hung && !fade) h = level(h);                       // fades keep the tilt, to cover the whole view
    if (fade) {                                             // fades must cover everything
        double sx, sy, r[3], u[3], c[3];
        view_scale(k, d, sx, sy);
        for (int i = 0; i < 3; ++i) r[i] = h.r[i] * sx * 1.15, u[i] = h.u[i] * sy * 1.15, c[i] = h.c[i] + h.f[i] * d;
        put_world(k, t, r, u, h.f, c, 1);
        k.m.count("fade_n");
        return {};
    }
    s = s * d * k.m.set("text_size");
    double x = 0, y = 0;
    if (prompt_kind(name) != nullptr) {
        if (auto g = prompt_anchor(k, name)) {
            s = s / k.m.set("text_size") * k.m.set("prompt_size");
            x = -0.24 * d - (g->x - 960) * 0.01 * s;
            y = -0.34 * d + (g->y - 540) * 0.01 * s;
        }
    }
    double c[3];
    for (int i = 0; i < 3; ++i) c[i] = h.c[i] + h.f[i] * d + h.r[i] * x + h.u[i] * y;
    put_world(k, t, h.r, h.u, h.f, c, s);
    k.m.count("text_n");
    lua_State* L = k.m.L;
    if (lua_getfield(L, k.m.M, "texts") != LUA_TTABLE) {
        lua_pop(L, 1);
        lua_newtable(L);
        lua_pushvalue(L, -1);
        lua_setfield(L, k.m.M, "texts");
    }
    lua_getfield(L, -1, name.c_str());
    const lua_Integer seen = lua_tointeger(L, -1);
    lua_pop(L, 1);
    lua_pushinteger(L, seen + 1);
    lua_setfield(L, -2, name.c_str());
    lua_pop(L, 1);
    return s;
}

// Enemy bar, damage number and the other marks: put on their point in the world, at its own depth.
bool place_marker(Ctx& k, Obj* t) {
    V3 w;
    if (!vec(t, "get_LocalPosition", w) || (w.x == 0 && w.y == 0 && w.z == 0)) return false;
    Frame raw;
    head_frame(k, raw);
    const Frame h = level(raw);
    const double d[3] = { w.x - h.c[0], w.y - h.c[1], w.z - h.c[2] };
    const double l = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    const float* m = k.world(t);
    double s = std::sqrt(static_cast<double>(m[4]) * m[4] + static_cast<double>(m[5]) * m[5] + static_cast<double>(m[6]) * m[6]);
    Obj* c = child(obj(k.el, "get_View"), "main");
    if (c == nullptr || s < 1e-6 || l < 0.2 || l > 500) return false;
    s = s * l * k.m.set("text_size");
    V3 q;
    if (!vec(c, "get_Position", q)) return false;
    const double x = (q.x - 960) * 0.01 * s, y = (540 - q.y) * 0.01 * s, p[3] = { w.x, w.y, w.z };
    double at[3];
    for (int i = 0; i < 3; ++i) at[i] = p[i] - h.r[i] * x - h.u[i] * y;
    put_world(k, t, h.r, h.u, h.f, at, s);
    k.m.count("marker_n");
    return true;
}

void set_size(Obj* c, double w, double h) {
    reframework::InvokeRet z{};
    if (!invoke(c, "get_Size", z)) return;
    float size[4]{};
    memcpy(size, z.bytes.data(), sizeof(float) * 2);
    size[0] = static_cast<float>(w), size[1] = static_cast<float>(h);
    reframework::InvokeRet r{};
    invoke(c, "set_Size", r, std::vector<void*>{ size });
}

// "System Error" after death (ui0200): picture and blur reach the edges of the view. No s: the flat size is put back.
void fill_back(Ctx& k, std::optional<double> s) {
    Obj* layout = child(child(obj(k.el, "get_View"), "main"), "layout");
    Obj* blur = child(child(layout, "bg"), "blur");
    Obj* tex = child(child(layout, "message"), "tex_bg");
    if (blur == nullptr || tex == nullptr) return;
    double w = 1920, h = 1080;
    if (s) {
        double sx, sy;
        view_scale(k, k.m.set("text_dist"), sx, sy);
        w *= std::max(1.0, sx / *s), h *= std::max(1.0, sy / *s);
    }
    set_size(blur, w, h);
    set_size(tex, std::max(w, h / 0.5625), std::max(h, w * 0.5625));
    float at[4] = { static_cast<float>(960 - w / 2), static_cast<float>(540 - h / 2), 0, 0 };
    reframework::InvokeRet r{};
    invoke(blur, "set_Position", r, std::vector<void*>{ at });
    lua_State* L = k.m.L;
    if (s) {
        lua_createtable(L, 0, 2);
        k.m.put(lua_gettop(L), "w", w), k.m.put(lua_gettop(L), "h", h);
    } else {
        lua_pushnil(L);
    }
    lua_setfield(L, k.m.M, "back");
}

// Low life warning (ui2030): red borders stretched to the edges of the headset's view.
void fill_view(Ctx& k, Obj* t) {
    Frame h;
    head_frame(k, h);
    const double d = k.m.set("text_dist");
    double sx, sy, r[3], u[3], c[3];
    view_scale(k, d, sx, sy);
    for (int i = 0; i < 3; ++i) r[i] = h.r[i] * sx, u[i] = h.u[i] * sy, c[i] = h.c[i] + h.f[i] * d;
    put_world(k, t, r, u, h.f, c, 1);
    k.m.count("fill_n");
}

// ---- panels ----
struct Body { double x, y, z, fx, fz, rx, rz; };

bool body(Ctx& k, Body& p) {
    lua_State* L = k.m.L;
    if (lua_getfield(L, k.m.M, "pose") != LUA_TTABLE) { lua_pop(L, 1); return false; }
    const int t = lua_gettop(L);
    p = { k.m.num(t, "x"), k.m.num(t, "y"), k.m.num(t, "z"), k.m.num(t, "fx"), k.m.num(t, "fz"), k.m.num(t, "rx"), k.m.num(t, "rz") };
    lua_pop(L, 1);
    return true;
}

// The weapon cross (ui2150) at the place where the right hand was when R3 went down, turned to the eyes.
void place_cross(Ctx& k, Obj* t) {
    lua_State* L = k.m.L;
    double a[3]{}, cross[3]{};
    Body P;
    if (!body(k, P)) return;
    if (lua_getfield(L, k.m.M, "pick") != LUA_TTABLE) { lua_pop(L, 1); return; }
    k.m.list(lua_gettop(L), "a", a, 3);
    lua_pop(L, 1);
    k.m.list(k.m.M, "cross", cross, 3);
    Frame h;
    head_frame(k, h);
    const double at[3] = { P.x + P.rx * a[0] + P.fx * a[2], P.y + a[1], P.z + P.rz * a[0] + P.fz * a[2] };
    double n[3] = { at[0] - h.c[0], at[1] - h.c[1], at[2] - h.c[2] };
    const double l = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    for (double& v : n) v /= l;
    const double hl = std::sqrt(n[0] * n[0] + n[2] * n[2]);
    if (!(hl >= 0.05)) return;
    const double r[3] = { -n[2] / hl, 0, n[0] / hl };
    const double u[3] = { r[1] * n[2] - r[2] * n[1], r[2] * n[0] - r[0] * n[2], r[0] * n[1] - r[1] * n[0] };
    const double s = 0.06 * k.m.set("pick_size");
    const double x = (cross[0] - 960) * 0.01 * s, y = -(cross[1] - 540) * 0.01 * s, z = cross[2] * 0.01 * s;
    double o[3];
    for (int i = 0; i < 3; ++i) o[i] = at[i] - (r[i] * x + u[i] * y + n[i] * z);
    put_gui(k, t, r, u, n, o, s);
    k.m.count("cross_n");
}

struct Depth { double z, side, turned; };

// How deep a status panel is drawn, on which side, and how much the game already turns it. Looked up every 60 draws.
Depth depth(Ctx& k, const std::string& name) {
    lua_State* L = k.m.L;
    const int top = lua_gettop(L);
    if (lua_getfield(L, k.m.M, "depth") != LUA_TTABLE) {
        lua_pop(L, 1);
        lua_newtable(L);
        lua_pushvalue(L, -1);
        lua_setfield(L, k.m.M, "depth");
    }
    const int all = lua_gettop(L);
    const bool known = lua_getfield(L, all, name.c_str()) == LUA_TTABLE;
    const int entry = lua_gettop(L);
    const lua_Integer n = known ? static_cast<lua_Integer>(k.m.num(entry, "n")) : 0;
    Depth d{ 0, 0, 0 };
    if (known && n % 60 != 0) {
        d = { k.m.num(entry, "z"), k.m.num(entry, "side"), k.m.num(entry, "turned") };
        k.m.put(entry, "n", static_cast<double>(n + 1));
    } else {
        Obj* c = obj(obj(k.el, "get_View"), "get_Child");
        for (const char* part : { "layout", "offset", "over" }) c = sibling(obj(c, "get_Child"), part);
        if (c != nullptr) {
            V3 g;
            if (vec(c, "get_GlobalPosition", g)) d.z = g.z * 0.01;
            Obj* normal = child(c, "normal");
            Obj* pic = obj(normal, "get_Child");
            const std::string first = pic != nullptr ? name_of(pic) : std::string{};
            d.side = !first.empty() && first[0] == 'L' ? -1 : !first.empty() && first[0] == 'R' ? 1 : 0;
            V3 rot;
            if (d.side != 0 && vec(normal, "get_Rotation", rot)) d.turned = rot.y * 3.14159265358979323846 / 180.0;
        }
        lua_createtable(L, 0, 4);
        const int t = lua_gettop(L);
        k.m.put(t, "n", 1), k.m.put(t, "z", d.z), k.m.put(t, "side", d.side), k.m.put(t, "turned", d.turned);
        lua_setfield(L, all, name.c_str());
    }
    lua_settop(L, top);
    return d;
}

// still: frame of the room to hang on (shelter menus), or nullptr.
void place_hud(Ctx& k, const std::string& name, Obj* t, const Frame* still) {
    if (name == "ui2150Gui" && k.m.yes(k.m.M, "pick_open")) {
        lua_State* L = k.m.L;
        bool anchored = false;
        if (lua_getfield(L, k.m.M, "pick") == LUA_TTABLE) anchored = k.m.has(lua_gettop(L), "a");
        lua_pop(L, 1);
        if (anchored) { place_cross(k, t); return; }
    }
    const Depth d = depth(k, name);
    const double dist = k.m.set("hud_dist") * (still != nullptr ? still->dist_mul : 1.0);
    const double s = k.m.set("hud_size") * dist / 14.84;
    const double depth_k = dist - d.z * s;
    Body p{};
    if (!body(k, p) && still == nullptr && !k.m.on("hud_lock")) return;
    // Curved: the side pieces go around the head, at the same distance as the middle one and facing the eyes.
    const auto curved = [&](const double* r, const double* u, const double* f, const double* c) {
        const double x = d.side * 6.8 * s;
        const double a = x / dist;
        const double ca = std::cos(a), sa = std::sin(a), cb = std::cos(a - d.turned), sb = std::sin(a - d.turned);
        double r2[3], f2[3], o[3];
        for (int i = 0; i < 3; ++i) {
            r2[i] = r[i] * cb - f[i] * sb, f2[i] = f[i] * cb + r[i] * sb;
            o[i] = c[i] + (f[i] * ca + r[i] * sa) * dist - r2[i] * x - f2[i] * d.z * s;
        }
        put_gui(k, t, r2, u, f2, o, s);
    };
    const bool bend = k.m.on("hud_curve") && d.side != 0;
    if (k.m.on("hud_lock") || still != nullptr) {
        Frame h;
        if (still != nullptr) h = *still; else head_frame(k, h);
        double c[3];
        if (still != nullptr && d.side < 0) {               // life bar: under the menu, or it covers Diana's face
            const double x = 11.0 * s, y = -0.12 * dist;
            for (int i = 0; i < 3; ++i) c[i] = h.c[i] + h.r[i] * x + h.u[i] * y + h.f[i] * depth_k;
            put_gui(k, t, h.r, h.u, h.f, c, s);
            return;
        }
        if (bend) { curved(h.r, h.u, h.f, h.c); return; }
        for (int i = 0; i < 3; ++i) c[i] = h.c[i] + h.f[i] * depth_k;
        put_gui(k, t, h.r, h.u, h.f, c, s);
        return;
    }
    const double turn = k.m.num(k.m.M, "hud_turn", 0.0);
    const double cs = std::cos(turn), sn = std::sin(turn);
    const double fx = p.fx * cs + p.rx * sn, fz = p.fz * cs + p.rz * sn, rx = p.rx * cs - p.fx * sn, rz = p.rz * cs - p.fz * sn;
    const double r[3] = { rx, 0, rz }, u[3] = { 0, 1, 0 }, f[3] = { fx, 0, fz };
    if (bend) {
        const double c[3] = { p.x, p.y, p.z };
        curved(r, u, f, c);
        return;
    }
    const double c[3] = { p.x + fx * depth_k, p.y, p.z + fz * depth_k };
    put_gui(k, t, r, u, f, c, s);
}

// ui21x1 are drawn into textures shown by the ui21x0 panels: keep them that way.
void keep_texture(Ctx& k, Obj* t) {
    Obj* v = obj(k.el, "get_View");
    if (integer(v, "get_ViewType") != 1) return;
    reframework::InvokeRet r{};
    invoke(v, "set_ViewType", r, std::vector<void*>{ nullptr });    // 0
    invoke(v, "set_Detonemap", r, std::vector<void*>{ nullptr });   // false
    float* m = k.world(t);
    for (int i = 0; i < 16; ++i) m[i] = i % 5 == 0 ? 1.0f : 0.0f;
    k.m.count("tex_n");
}

// The reticle at the point aimed at (or at the fingertip), turned to the eyes.
void place_reticle(Ctx& k, Obj* t, const double* at) {
    Body p;
    V3 a;
    if (!body(k, p)) return;
    if (at != nullptr) a = { at[0], at[1], at[2] };
    else if (!k.m.xyz("aim", a)) return;
    const double d[3] = { a.x - p.x, a.y - p.y, a.z - p.z };
    const double l = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    const double h = std::sqrt(d[0] * d[0] + d[2] * d[2]);
    if (l < (at != nullptr ? 0.1 : 0.3) || h < 0.05) return;
    const double n[3] = { d[0] / l, d[1] / l, d[2] / l };
    const double r[3] = { -d[2] / h, 0, d[0] / h };
    const double u[3] = { -r[2] * n[1], r[2] * n[0] - r[0] * n[2], r[0] * n[1] };
    const double reach = std::min(l, 40.0);
    const double c[3] = { p.x + n[0] * reach, p.y + n[1] * reach, p.z + n[2] * reach };
    put_world(k, t, r, u, n, c, k.m.set("reticle_size") * reach / (at != nullptr ? 3 : 12));
    k.m.count("ret_n");
}

bool hack_gui(Ctx& k, const std::string& name, Obj* go, Obj* t);   // plugin/pv_hack.inl

// gui(element address, M, eye x, y, z) -> true when the element is done here, false for Lua to handle it.
int l_gui(lua_State* L) {
    auto el = reinterpret_cast<Obj*>(static_cast<uintptr_t>(luaL_checkinteger(L, 1)));
    luaL_checktype(L, 2, LUA_TTABLE);
    const double ex = luaL_checknumber(L, 3), ey = luaL_checknumber(L, 4), ez = luaL_checknumber(L, 5);
    lua_settop(L, 5);
    lua_checkstack(L, 20);
    lua_getfield(L, 2, "cfg");                              // index 6
    Ctx k{ { L, 2, 6 }, el, 0, { ex, ey, ez }, 0 };
    k.offset = static_cast<int>(k.m.num(2, "wm_off"));
    const auto done = [&](bool handled) { lua_pushboolean(L, handled); return 1; };
    if (el == nullptr || k.offset == 0) return done(false);
    Obj* go = obj(el, "get_GameObject");
    if (go == nullptr) return done(false);
    const std::string name = name_of(go);
    Obj* t = obj(go, "get_Transform");
    if (t == nullptr) return done(false);
    k.time = k.m.now();
    if (name == "ui4000Gui") return done(hack_gui(k, name, go, t));
    const bool enabled = k.m.on("enabled"), lock = k.m.on("text_lock");
    if (name == "ui0200Gui" && k.m.has(2, "back") && !(lock && enabled)) fill_back(k, {});
    bool mark = is_marker(name);
    if (name == "ui2020Gui" && lock) mark = !prompt_anchor(k, name);   // only the one with a text has the fixed spot
    if (mark && enabled && place_marker(k, t)) return done(true);
    if (name == "ui2030Gui" && lock && enabled) { fill_view(k, t); return done(true); }
    if (is_scene_screen(name)) return done(true);
    // Texts are locked in cutscenes and menus too, when the first person view is off.
    if (lock && enabled && !is_reticle(name) && !is_ui21(name) && !is_hack_screen(name)) {
        const auto s = lock_text(k, name, t);
        if (name == "ui0200Gui" && s) fill_back(k, s);
        return done(true);
    }
    if (is_hack_screen(name)) return done(hack_gui(k, name, go, t));
    const bool active = k.m.yes(2, "active");
    // Shelter menus: what is left of the status panels stays with the menu.
    if (!active && k.m.on("menu_side") && k.m.on("hud") && enabled) {
        Frame flat;
        double flat_t = -1e9;
        if (k.m.frame("flat", flat, &flat_t) && k.time - flat_t < 0.2 && k.time - k.m.num(2, "side_at", -1e9) < 0.2) {
            if (is_panel(name, '1')) keep_texture(k, t);
            else if (is_panel(name, '0') && integer(obj(el, "get_View"), "get_ViewType") == 1) {
                place_hud(k, name, t, &flat);
                k.m.count("side_hud");
            }
            return done(true);
        }
    }
    if (!active || !k.m.has(2, "pose") || !k.m.yes(2, "hand")) return done(true);
    if (is_reticle(name)) {
        double tip[3];
        if (name == "ui2004Gui" && k.m.yes(2, "dot") && k.m.has(2, "tip")) {
            k.m.list(2, "tip", tip, 3);
            place_reticle(k, t, tip);
        } else if (k.m.on("reticle") && k.m.has(2, "aim")) {
            place_reticle(k, t, nullptr);
        }
    } else if (is_panel(name, '1')) {
        keep_texture(k, t);
    } else if (k.m.on("hud") && is_panel(name, '0') && integer(obj(el, "get_View"), "get_ViewType") == 1) {
        // The status panels sit right behind the hacking screen: hide them while it is open.
        if (k.m.on("hack") && k.time - k.m.num(2, "hack_at", -1e9) < 0.3) {
            float* m = k.world(t);
            for (int i = 0; i < 12; ++i) m[i] = 0.0f;
            k.m.count("hid_n");
        } else {
            place_hud(k, name, t, nullptr);
            k.m.count("hud_n");
        }
    }
    return done(true);
}
