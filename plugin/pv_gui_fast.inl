// Lock-free, multi-thread-safe C++ fast path for REFramework's native on_pre_gui_draw_element plugin callback.
// Runs directly from APIProxy::on_pre_gui_draw_element on engine worker threads WITHOUT acquiring ScriptRunner's
// global Lua execution mutex (m_execution_mutex), using a per-eye POD snapshot captured once per eye on MainThread.
// Rare hacking/objective screens (ui4000, ui3400, ui3510, ui3500) or cfg.native == false fall back cleanly to Lua
// via lock_lua() -> PVR.gui_ptr(addr) -> unlock_lua().

const REFrameworkPluginInitializeParam* g_plugin_ref = nullptr;
std::atomic<lua_State*> g_lua_state{ nullptr };

struct GuiMethods {
    API::Method* comp_get_go{};
    API::Method* go_get_name{};
    API::Method* go_get_transform{};
    API::Method* gui_get_view{};
    API::Method* view_get_view_type{};
    API::Method* view_set_view_type{};
    API::Method* view_set_detonemap{};
    API::Method* tr_get_local_pos{};
    API::Method* sm_get_main_view{};
    API::Method* sv_get_primary_cam{};
    API::Method* cam_get_view_mat{};
    API::Method* cam_get_proj_mat{};
    API::Method* gm_get_gui_cam{};
    API::Method* gcam_get_proj_mat{};
    void* scene_mgr{};
    bool ready{};
};
GuiMethods GM{};

bool init_gui_methods() {
    if (GM.ready) return true;
    const auto& api = API::get();
    if (!api) return false;
    auto* tdb = api->tdb();
    if (!tdb) return false;
    GM.comp_get_go       = tdb->find_method("via.Component", "get_GameObject");
    GM.go_get_name       = tdb->find_method("via.GameObject", "get_Name");
    GM.go_get_transform  = tdb->find_method("via.GameObject", "get_Transform");
    GM.gui_get_view      = tdb->find_method("via.gui.GUI", "get_View");
    GM.view_get_view_type = tdb->find_method("via.gui.View", "get_ViewType");
    GM.view_set_view_type = tdb->find_method("via.gui.View", "set_ViewType");
    GM.view_set_detonemap = tdb->find_method("via.gui.View", "set_Detonemap");
    GM.tr_get_local_pos  = tdb->find_method("via.Transform", "get_LocalPosition");
    GM.sm_get_main_view  = tdb->find_method("via.SceneManager", "get_MainView");
    GM.sv_get_primary_cam = tdb->find_method("via.SceneView", "get_PrimaryCamera");
    GM.cam_get_view_mat  = tdb->find_method("via.Camera", "get_ViewMatrix");
    GM.cam_get_proj_mat  = tdb->find_method("via.Camera", "get_ProjectionMatrix");
    GM.gm_get_gui_cam    = tdb->find_method("app.GuiManager", "get_GuiCamera");
    GM.gcam_get_proj_mat = tdb->find_method("via.gui.GUICamera", "get_ProjectionMatrix");
    GM.scene_mgr         = api->get_native_singleton("via.SceneManager");
    GM.ready = (GM.comp_get_go && GM.go_get_name && GM.go_get_transform && GM.gui_get_view &&
                GM.view_get_view_type && GM.tr_get_local_pos && GM.sm_get_main_view &&
                GM.sv_get_primary_cam && GM.cam_get_view_mat && GM.cam_get_proj_mat && GM.scene_mgr);
    return GM.ready;
}

// Thread-safe dynamic method lookup for GUI tree nodes (Control / Panel / Rect / Texture).
std::shared_mutex g_mt_method_mtx;
std::unordered_map<void*, std::unordered_map<std::string, API::Method*>> g_mt_method_cache;

API::Method* find_mt(Obj* o, const char* name) {
    if (!o) return nullptr;
    auto* type = o->get_type_definition();
    if (!type) return nullptr;
    {
        std::shared_lock lk(g_mt_method_mtx);
        auto it = g_mt_method_cache.find(type);
        if (it != g_mt_method_cache.end()) {
            auto jt = it->second.find(name);
            if (jt != it->second.end()) return jt->second;
        }
    }
    API::Method* m = type->find_method(name);
    {
        std::unique_lock lk(g_mt_method_mtx);
        g_mt_method_cache[type][name] = m;
    }
    return m;
}

inline Obj* fast_obj(Obj* o, API::Method* m) {
    if (!o || !m) return nullptr;
    auto r = m->invoke(o, NO_ARGS);
    return r.exception_thrown ? nullptr : static_cast<Obj*>(r.ptr);
}

inline int fast_int(Obj* o, API::Method* m) {
    if (!o || !m) return -1;
    auto r = m->invoke(o, NO_ARGS);
    return r.exception_thrown ? -1 : static_cast<int>(r.dword);
}

inline bool fast_vec_m(Obj* o, API::Method* m, V3& v) {
    if (!o || !m) return false;
    auto r = m->invoke(o, NO_ARGS);
    if (r.exception_thrown) return false;
    float f[3];
    memcpy(f, r.bytes.data(), sizeof(f));
    v = { f[0], f[1], f[2] };
    return true;
}

inline bool fast_invoke(Obj* o, const char* name, reframework::InvokeRet& out, const std::vector<void*>& args = NO_ARGS) {
    if (!o) return false;
    API::Method* m = find_mt(o, name);
    if (!m) return false;
    out = m->invoke(o, args);
    return !out.exception_thrown;
}

inline Obj* fast_obj_name(Obj* o, const char* name) {
    reframework::InvokeRet r{};
    return fast_invoke(o, name, r) ? static_cast<Obj*>(r.ptr) : nullptr;
}

inline bool fast_flag(Obj* o, const char* name) {
    reframework::InvokeRet r{};
    return fast_invoke(o, name, r) && r.byte != 0;
}

inline bool fast_vec(Obj* o, const char* name, V3& v) {
    reframework::InvokeRet r{};
    if (!fast_invoke(o, name, r)) return false;
    float f[3];
    memcpy(f, r.bytes.data(), sizeof(f));
    v = { f[0], f[1], f[2] };
    return true;
}

inline std::string fast_name_of(Obj* o) { return text(fast_obj_name(o, "get_Name")); }

Obj* fast_sibling(Obj* c, const char* name) {
    while (c != nullptr && fast_name_of(c) != name) c = fast_obj_name(c, "get_Next");
    return c;
}
Obj* fast_child(Obj* c, const char* name) { return fast_sibling(fast_obj_name(c, "get_Child"), name); }

// Per-eye POD snapshot published by MainThread in post-BeginRendering.
struct GuiSnap {
    bool compare{};
    bool hmd_active{};
    bool native{};
    bool enabled{};
    bool text_lock{};
    bool menu_side{};
    bool hud{};
    bool hud_curve{};
    bool hud_lock{};
    bool reticle{};
    bool hack{};
    bool active{};
    bool playing{};
    bool loading{};
    bool has_pose{};
    bool has_hand{};
    bool has_aim{};
    bool dot{};
    bool has_tip{};
    bool has_flat{};
    bool pick_open{};
    bool has_pick_a{};
    bool has_cross{};
    bool has_cam{};
    bool has_gui_proj{};

    int wm_off{};
    double time{};
    double text_dist{ 1.4 };
    double text_size{ 0.85 };
    double prompt_size{ 1.5 };
    double hud_dist{ 2.0 };
    double hud_size{ 0.8 };
    double pick_size{ 1.0 };
    double reticle_size{ 0.6 };
    double hud_turn{};
    double hack_at{ -1e9 };
    double flat_t{ -1e9 };
    double eye[3]{};
    double tip[3]{};
    double pick_a[3]{};
    double cross[3]{};
    V3 aim{};
    Body pose{};
    Frame flat{};

    Mat cam_view{};
    Mat cam_proj{};
    Mat gui_proj{};
    Frame head{};
    Frame head_lvl{};
};

GuiSnap g_snaps[4]{};
std::atomic<uint32_t> g_snap_seq{ 0 };
std::atomic<bool> g_snap_ready{ false };

// Mutable cross-element GUI runtime state (replaces per-element Lua table writes).
struct GuiRuntime {
    std::mutex mtx;
    bool has_prompt{};
    double prompt_x{}, prompt_y{}, prompt_t{ -1e9 };
    bool has_pause{};
    Frame pause{};
    double pause_t{ -1e9 };
    bool has_load{};
    Frame load{};
    double load_t{ -1e9 };
    double side_at{ -1e9 };
    double fw_at{ -1e9 };
    struct DepthRec { Depth d; int n; };
    std::unordered_map<std::string, DepthRec> depths;

    std::atomic<bool> has_back{ false };
    std::atomic<int> fade_n{ 0 };
    std::atomic<int> text_n{ 0 };
    std::atomic<int> marker_n{ 0 };
    std::atomic<int> fill_n{ 0 };
    std::atomic<int> cross_n{ 0 };
    std::atomic<int> tex_n{ 0 };
    std::atomic<int> ret_n{ 0 };
    std::atomic<int> hud_n{ 0 };
    std::atomic<int> hid_n{ 0 };
    std::atomic<int> side_n{ 0 };
    std::atomic<int> side_hud{ 0 };
    std::atomic<int> fast_gui_n{ 0 };
    std::atomic<int> slow_gui_n{ 0 };

    void reset() {
        std::scoped_lock lk(mtx);
        has_prompt = false;
        prompt_t = -1e9;
        has_pause = false;
        pause_t = -1e9;
        has_load = false;
        load_t = -1e9;
        side_at = -1e9;
        fw_at = -1e9;
        depths.clear();
        has_back.store(false, std::memory_order_relaxed);
    }
};
GuiRuntime g_gui_rt{};

inline float* snap_world(const GuiSnap& s, Obj* t) {
    return reinterpret_cast<float*>(reinterpret_cast<uint8_t*>(t) + s.wm_off);
}

void fast_view_scale(const GuiSnap& s, double d, double& sx, double& sy) {
    sx = (1.0 + std::abs(s.cam_proj.m[8])) / s.cam_proj.m[0] * d / 9.6;
    sy = (1.0 + std::abs(s.cam_proj.m[9])) / s.cam_proj.m[5] * d / 5.4;
}

void fast_to_gui(const GuiSnap& s, float* m, Pose q) {
    if (!s.has_gui_proj) return;
    const Mat& v = s.cam_view;
    const Mat& h = s.cam_proj;
    const Mat& g = s.gui_proj;
    const double hx = h.m[0], hy = h.m[5], h2x = h.m[8], h2y = h.m[9], gx = g.m[0], gy = g.m[5];
    const auto take = [&](double (&p)[3], double w) {
        double c[3];
        for (int i = 0; i < 3; ++i) c[i] = v.m[i] * p[0] + v.m[4 + i] * p[1] + v.m[8 + i] * p[2] + v.m[12 + i] * w;
        p[0] = (hx * c[0] + h2x * c[2]) / gx;
        p[1] = (hy * c[1] + h2y * c[2]) / gy;
        p[2] = c[2];
    };
    take(q.right, 0.0); take(q.up, 0.0); take(q.fwd, 0.0); take(q.pos, 1.0);
    store(m, q);
}

std::optional<Spot> fast_prompt_anchor(Obj* el, const GuiSnap& s, const std::string& name) {
    const char* last = prompt_kind(name);
    Obj* c = fast_obj_name(fast_obj(el, GM.gui_get_view), "get_Child");
    for (const char* part : { "main", "layout", last }) {
        c = fast_sibling(c, part);
        if (c == nullptr) return {};
        if (part != last) c = fast_obj_name(c, "get_Child");
    }
    if (c == nullptr || !fast_flag(c, "get_ActualVisible")) return {};
    V3 g;
    if (!fast_vec(c, "get_GlobalPosition", g)) return {};
    std::scoped_lock lk(g_gui_rt.mtx);
    if (name == "ui3010Gui") {
        g_gui_rt.has_prompt = true;
        g_gui_rt.prompt_x = g.x;
        g_gui_rt.prompt_y = g.y;
        g_gui_rt.prompt_t = s.time;
        return Spot{ g.x, g.y };
    }
    if (g_gui_rt.has_prompt && s.time - g_gui_rt.prompt_t < 0.2 &&
        std::abs(g_gui_rt.prompt_x - g.x) < 80.0 && std::abs(g_gui_rt.prompt_y - g.y) < 150.0) {
        return Spot{ g_gui_rt.prompt_x, g_gui_rt.prompt_y };
    }
    return {};
}

std::optional<double> fast_lock_text(Obj* el, const GuiSnap& s, const std::string& name, Obj* t) {
    Frame h = s.head;
    const float* m = snap_world(s, t);
    double sc = std::sqrt(static_cast<double>(m[4]) * m[4] + static_cast<double>(m[5]) * m[5] + static_cast<double>(m[6]) * m[6]);
    const double dx = m[12] - h.c[0], dy = m[13] - h.c[1], dz = m[14] - h.c[2];
    if (dx * dx + dy * dy + dz * dz > 2.25 || sc < 1e-6) return {};
    double d = s.text_dist;
    const bool fade = name.find("Fade") != std::string::npos;
    bool hung = false;
    bool use_head_lvl = false;

    if (s.menu_side && s.has_flat && s.time - s.flat_t < 0.2) {
        const bool menu = is_menu(name);
        double side_at = -1e9;
        {
            std::scoped_lock lk(g_gui_rt.mtx);
            if (menu) g_gui_rt.side_at = s.time;
            if (name == "ui5120Gui") g_gui_rt.fw_at = s.time;
            side_at = g_gui_rt.side_at;
        }
        if (menu || (!fade && s.time - side_at < 0.2)) {
            h = s.flat;
            d *= s.flat.dist_mul;
            hung = true;
            g_gui_rt.side_n.fetch_add(1, std::memory_order_relaxed);
        }
    }

    if (s.active) {
        std::scoped_lock lk(g_gui_rt.mtx);
        const bool had = g_gui_rt.has_pause;
        const double pt = g_gui_rt.pause_t;
        if ((is_menu(name) || (had && s.time - pt < 0.3)) && !s.playing) {
            if (had && s.time - pt <= 0.3) {
                g_gui_rt.pause_t = s.time;
            } else {
                double fx = h.f[0], fz = h.f[2];
                const double l = std::sqrt(fx * fx + fz * fz);
                if (l > 0.2) {
                    fx /= l; fz /= l;
                    Frame np{};
                    np.r[0] = -fz; np.r[1] = 0; np.r[2] = fx;
                    np.u[0] = 0;   np.u[1] = 1; np.u[2] = 0;
                    np.f[0] = fx;  np.f[1] = 0; np.f[2] = fz;
                    np.c[0] = h.c[0]; np.c[1] = h.c[1]; np.c[2] = h.c[2];
                    np.dist_mul = 1.0;
                    g_gui_rt.pause = np;
                    g_gui_rt.pause_t = s.time;
                    g_gui_rt.has_pause = true;
                }
            }
        }
        if (g_gui_rt.has_pause && s.time - g_gui_rt.pause_t < 0.2 && !fade) {
            h = g_gui_rt.pause;
            hung = true;
        }
    }

    if (name == "ui0210Gui") {
        std::scoped_lock lk(g_gui_rt.mtx);
        if (g_gui_rt.has_load && s.time - g_gui_rt.load_t <= 0.5) {
            g_gui_rt.load_t = s.time;
        } else {
            double fx = h.f[0], fz = h.f[2];
            const double l = std::sqrt(fx * fx + fz * fz);
            if (l > 0.2) {
                fx /= l; fz /= l;
                Frame nl{};
                nl.r[0] = -fz; nl.r[1] = 0; nl.r[2] = fx;
                nl.u[0] = 0;   nl.u[1] = 1; nl.u[2] = 0;
                nl.f[0] = fx;  nl.f[1] = 0; nl.f[2] = fz;
                nl.c[0] = h.c[0]; nl.c[1] = h.c[1]; nl.c[2] = h.c[2];
                nl.dist_mul = 1.0;
                g_gui_rt.load = nl;
                g_gui_rt.load_t = s.time;
                g_gui_rt.has_load = true;
            }
        }
        if (g_gui_rt.has_load) {
            h = g_gui_rt.load;
            hung = true;
        }
    }

    if (!hung && !fade) {
        h = s.head_lvl;
        use_head_lvl = true;
    }
    (void)use_head_lvl;
    if (fade) {
        double sx, sy, r[3], u[3], c[3];
        fast_view_scale(s, d, sx, sy);
        for (int i = 0; i < 3; ++i) r[i] = h.r[i] * sx * 1.15, u[i] = h.u[i] * sy * 1.15, c[i] = h.c[i] + h.f[i] * d;
        store(snap_world(s, t), make(r, u, h.f, c, 1.0));
        g_gui_rt.fade_n.fetch_add(1, std::memory_order_relaxed);
        return {};
    }
    sc = sc * d * s.text_size;
    double x = 0, y = 0;
    if (prompt_kind(name) != nullptr) {
        if (auto g = fast_prompt_anchor(el, s, name)) {
            sc = sc / s.text_size * s.prompt_size;
            x = -0.24 * d - (g->x - 960.0) * 0.01 * sc;
            y = -0.34 * d + (g->y - 540.0) * 0.01 * sc;
        }
    }
    double c[3];
    for (int i = 0; i < 3; ++i) c[i] = h.c[i] + h.f[i] * d + h.r[i] * x + h.u[i] * y;
    store(snap_world(s, t), make(h.r, h.u, h.f, c, sc));
    g_gui_rt.text_n.fetch_add(1, std::memory_order_relaxed);
    return sc;
}

bool fast_place_marker(Obj* el, const GuiSnap& s, Obj* t) {
    V3 w;
    if (!fast_vec_m(t, GM.tr_get_local_pos, w) || (w.x == 0 && w.y == 0 && w.z == 0)) return false;
    const Frame& h = s.head_lvl;
    const double d[3] = { w.x - h.c[0], w.y - h.c[1], w.z - h.c[2] };
    const double l = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    const float* m = snap_world(s, t);
    double sc = std::sqrt(static_cast<double>(m[4]) * m[4] + static_cast<double>(m[5]) * m[5] + static_cast<double>(m[6]) * m[6]);
    Obj* c = fast_child(fast_obj(el, GM.gui_get_view), "main");
    if (c == nullptr || sc < 1e-6 || l < 0.2 || l > 500.0) return false;
    sc = sc * l * s.text_size;
    V3 q;
    if (!fast_vec(c, "get_Position", q)) return false;
    const double x = (q.x - 960.0) * 0.01 * sc, y = (540.0 - q.y) * 0.01 * sc;
    const double p[3] = { w.x, w.y, w.z };
    double at[3];
    for (int i = 0; i < 3; ++i) at[i] = p[i] - h.r[i] * x - h.u[i] * y;
    store(snap_world(s, t), make(h.r, h.u, h.f, at, sc));
    g_gui_rt.marker_n.fetch_add(1, std::memory_order_relaxed);
    return true;
}

void fast_set_size(Obj* c, double w, double h) {
    reframework::InvokeRet z{};
    if (!fast_invoke(c, "get_Size", z)) return;
    float size[4]{};
    memcpy(size, z.bytes.data(), sizeof(float) * 2);
    size[0] = static_cast<float>(w); size[1] = static_cast<float>(h);
    reframework::InvokeRet r{};
    fast_invoke(c, "set_Size", r, std::vector<void*>{ size });
}

void fast_fill_back(Obj* el, const GuiSnap& s, std::optional<double> sc) {
    Obj* layout = fast_child(fast_child(fast_obj(el, GM.gui_get_view), "main"), "layout");
    Obj* blur = fast_child(fast_child(layout, "bg"), "blur");
    Obj* tex = fast_child(fast_child(layout, "message"), "tex_bg");
    if (blur == nullptr || tex == nullptr) return;
    double w = 1920.0, h = 1080.0;
    if (sc) {
        double sx, sy;
        fast_view_scale(s, s.text_dist, sx, sy);
        w *= std::max(1.0, sx / *sc); h *= std::max(1.0, sy / *sc);
    }
    fast_set_size(blur, w, h);
    fast_set_size(tex, std::max(w, h / 0.5625), std::max(h, w * 0.5625));
    float at[4] = { static_cast<float>(960.0 - w / 2.0), static_cast<float>(540.0 - h / 2.0), 0.0f, 0.0f };
    reframework::InvokeRet r{};
    fast_invoke(blur, "set_Position", r, std::vector<void*>{ at });
    g_gui_rt.has_back.store(sc.has_value(), std::memory_order_relaxed);
}

void fast_fill_view(const GuiSnap& s, Obj* t) {
    const Frame& h = s.head;
    const double d = s.text_dist;
    double sx, sy, r[3], u[3], c[3];
    fast_view_scale(s, d, sx, sy);
    for (int i = 0; i < 3; ++i) r[i] = h.r[i] * sx, u[i] = h.u[i] * sy, c[i] = h.c[i] + h.f[i] * d;
    store(snap_world(s, t), make(r, u, h.f, c, 1.0));
    g_gui_rt.fill_n.fetch_add(1, std::memory_order_relaxed);
}

void fast_place_cross(const GuiSnap& s, Obj* t) {
    if (!s.has_pose || !s.has_pick_a || !s.has_cross) return;
    const Body& P = s.pose;
    const double* a = s.pick_a;
    const double* cross = s.cross;
    const Frame& h = s.head;
    const double at[3] = { P.x + P.rx * a[0] + P.fx * a[2], P.y + a[1], P.z + P.rz * a[0] + P.fz * a[2] };
    double n[3] = { at[0] - h.c[0], at[1] - h.c[1], at[2] - h.c[2] };
    const double l = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    if (l < 1e-6) return;
    for (double& v : n) v /= l;
    const double hl = std::sqrt(n[0] * n[0] + n[2] * n[2]);
    if (!(hl >= 0.05)) return;
    const double r[3] = { -n[2] / hl, 0.0, n[0] / hl };
    const double u[3] = { r[1] * n[2] - r[2] * n[1], r[2] * n[0] - r[0] * n[2], r[0] * n[1] - r[1] * n[0] };
    const double sc = 0.06 * s.pick_size;
    const double x = (cross[0] - 960.0) * 0.01 * sc, y = -(cross[1] - 540.0) * 0.01 * sc, z = cross[2] * 0.01 * sc;
    double o[3];
    for (int i = 0; i < 3; ++i) o[i] = at[i] - (r[i] * x + u[i] * y + n[i] * z);
    fast_to_gui(s, snap_world(s, t), make(r, u, n, o, sc));
    g_gui_rt.cross_n.fetch_add(1, std::memory_order_relaxed);
}

Depth fast_depth(Obj* el, const std::string& name) {
    {
        std::scoped_lock lk(g_gui_rt.mtx);
        auto it = g_gui_rt.depths.find(name);
        if (it != g_gui_rt.depths.end() && it->second.n % 60 != 0) {
            it->second.n++;
            return it->second.d;
        }
    }
    Depth d{ 0.0, 0.0, 0.0 };
    Obj* c = fast_obj_name(fast_obj(el, GM.gui_get_view), "get_Child");
    for (const char* part : { "layout", "offset", "over" }) c = fast_sibling(fast_obj_name(c, "get_Child"), part);
    if (c != nullptr) {
        V3 g;
        if (fast_vec(c, "get_GlobalPosition", g)) d.z = g.z * 0.01;
        Obj* normal = fast_child(c, "normal");
        Obj* pic = fast_obj_name(normal, "get_Child");
        const std::string first = pic != nullptr ? fast_name_of(pic) : std::string{};
        d.side = !first.empty() && first[0] == 'L' ? -1.0 : !first.empty() && first[0] == 'R' ? 1.0 : 0.0;
        V3 rot;
        if (d.side != 0.0 && fast_vec(normal, "get_Rotation", rot)) d.turned = rot.y * 3.14159265358979323846 / 180.0;
    }
    {
        std::scoped_lock lk(g_gui_rt.mtx);
        g_gui_rt.depths[name] = { d, 1 };
    }
    return d;
}

void fast_place_hud(Obj* el, const GuiSnap& s, const std::string& name, Obj* t, const Frame* still) {
    if (name == "ui2150Gui" && s.pick_open && s.has_pick_a) {
        fast_place_cross(s, t);
        return;
    }
    const Depth d = fast_depth(el, name);
    const double dist = s.hud_dist * (still != nullptr ? still->dist_mul : 1.0);
    const double sc = s.hud_size * dist / 14.84;
    const double depth_k = dist - d.z * sc;
    if (!s.has_pose && still == nullptr && !s.hud_lock) return;
    const auto curved = [&](const double* r, const double* u, const double* f, const double* c) {
        const double x = d.side * 6.8 * sc;
        const double a = x / dist;
        const double ca = std::cos(a), sa = std::sin(a), cb = std::cos(a - d.turned), sb = std::sin(a - d.turned);
        double r2[3], f2[3], o[3];
        for (int i = 0; i < 3; ++i) {
            r2[i] = r[i] * cb - f[i] * sb; f2[i] = f[i] * cb + r[i] * sb;
            o[i] = c[i] + (f[i] * ca + r[i] * sa) * dist - r2[i] * x - f2[i] * d.z * sc;
        }
        fast_to_gui(s, snap_world(s, t), make(r2, u, f2, o, sc));
    };
    const bool bend = s.hud_curve && d.side != 0.0;
    if (s.hud_lock || still != nullptr) {
        const Frame& h = (still != nullptr) ? *still : s.head;
        double c[3];
        if (still != nullptr && d.side < 0.0) {
            const double x = 11.0 * sc, y = -0.12 * dist;
            for (int i = 0; i < 3; ++i) c[i] = h.c[i] + h.r[i] * x + h.u[i] * y + h.f[i] * depth_k;
            fast_to_gui(s, snap_world(s, t), make(h.r, h.u, h.f, c, sc));
            return;
        }
        if (bend) { curved(h.r, h.u, h.f, h.c); return; }
        for (int i = 0; i < 3; ++i) c[i] = h.c[i] + h.f[i] * depth_k;
        fast_to_gui(s, snap_world(s, t), make(h.r, h.u, h.f, c, sc));
        return;
    }
    const Body& p = s.pose;
    const double turn = s.hud_turn;
    const double cs = std::cos(turn), sn = std::sin(turn);
    const double fx = p.fx * cs + p.rx * sn, fz = p.fz * cs + p.rz * sn;
    const double rx = p.rx * cs - p.fx * sn, rz = p.rz * cs - p.fz * sn;
    const double r[3] = { rx, 0.0, rz }, u[3] = { 0.0, 1.0, 0.0 }, f[3] = { fx, 0.0, fz };
    if (bend) {
        const double c[3] = { p.x, p.y, p.z };
        curved(r, u, f, c);
        return;
    }
    const double c[3] = { p.x + fx * depth_k, p.y, p.z + fz * depth_k };
    fast_to_gui(s, snap_world(s, t), make(r, u, f, c, sc));
}

void fast_keep_texture(Obj* el, const GuiSnap& s, Obj* t) {
    Obj* v = fast_obj(el, GM.gui_get_view);
    if (!v || fast_int(v, GM.view_get_view_type) != 1) return;
    if (GM.view_set_view_type) GM.view_set_view_type->invoke(v, std::vector<void*>{ nullptr });
    if (GM.view_set_detonemap) GM.view_set_detonemap->invoke(v, std::vector<void*>{ nullptr });
    float* m = snap_world(s, t);
    for (int i = 0; i < 16; ++i) m[i] = (i % 5 == 0) ? 1.0f : 0.0f;
    g_gui_rt.tex_n.fetch_add(1, std::memory_order_relaxed);
}

void fast_place_reticle(const GuiSnap& s, Obj* t, const double* at) {
    if (!s.has_pose) return;
    const Body& p = s.pose;
    V3 a;
    if (at != nullptr) a = { at[0], at[1], at[2] };
    else if (s.has_aim) a = s.aim;
    else return;
    const double d[3] = { a.x - p.x, a.y - p.y, a.z - p.z };
    const double l = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    const double h = std::sqrt(d[0] * d[0] + d[2] * d[2]);
    if (l < (at != nullptr ? 0.1 : 0.3) || h < 0.05) return;
    const double n[3] = { d[0] / l, d[1] / l, d[2] / l };
    const double r[3] = { -d[2] / h, 0.0, d[0] / h };
    const double u[3] = { -r[2] * n[1], r[2] * n[0] - r[0] * n[2], r[0] * n[1] };
    const double reach = std::min(l, 40.0);
    const double c[3] = { p.x + n[0] * reach, p.y + n[1] * reach, p.z + n[2] * reach };
    store(snap_world(s, t), make(r, u, n, c, s.reticle_size * reach / (at != nullptr ? 3.0 : 12.0)));
    g_gui_rt.ret_n.fetch_add(1, std::memory_order_relaxed);
}

void call_lua_gui(void* el) {
    if (!g_plugin_ref || !g_plugin_ref->functions) return;
    g_plugin_ref->functions->lock_lua();
    lua_State* L = g_lua_state.load(std::memory_order_acquire);
    if (L != nullptr) {
        const int top = lua_gettop(L);
        lua_getglobal(L, "PVR");
        if (lua_istable(L, -1)) {
            lua_getfield(L, -1, "gui_ptr");
            if (lua_isfunction(L, -1)) {
                lua_pushinteger(L, static_cast<lua_Integer>(reinterpret_cast<uintptr_t>(el)));
                if (lua_pcall(L, 1, 0, 0) != LUA_OK) {
                    const char* e = lua_tostring(L, -1);
                    if (e) {
                        lua_pushstring(L, e);
                        lua_setfield(L, -3, "gui_err");
                    }
                }
            }
        }
        lua_settop(L, top);
    }
    g_plugin_ref->functions->unlock_lua();
}

// gui_snapshot(M, eye_x, eye_y, eye_z, hmd_active): called ONCE per eye on MainThread in post-BeginRendering.
int l_gui_snapshot(lua_State* L) {
    luaL_checktype(L, 1, LUA_TTABLE);
    const double ex = luaL_checknumber(L, 2);
    const double ey = luaL_checknumber(L, 3);
    const double ez = luaL_checknumber(L, 4);
    const bool hmd  = lua_toboolean(L, 5) != 0;
    lua_settop(L, 5);
    lua_checkstack(L, 24);
    if (!init_gui_methods()) return 0;

    lua_getfield(L, 1, "cfg"); // index 6
    if (!lua_istable(L, 6)) return 0;
    Lua m{ L, 1, 6 };

    // 1) Sync back runtime state & counters from previous eye into Lua M.
    {
        double side_at = -1e9, fw_at = -1e9;
        {
            std::scoped_lock lk(g_gui_rt.mtx);
            side_at = g_gui_rt.side_at;
            fw_at = g_gui_rt.fw_at;
        }
        if (side_at > -1e8) m.put(1, "side_at", side_at);
        if (fw_at > -1e8) m.put(1, "fw_at", fw_at);
    }
    const auto flush_cnt = [&](const char* k, std::atomic<int>& a) {
        const int d = a.exchange(0, std::memory_order_relaxed);
        if (d > 0) {
            lua_getfield(L, 1, k);
            const lua_Integer cur = lua_tointeger(L, -1);
            lua_pop(L, 1);
            lua_pushinteger(L, cur + d);
            lua_setfield(L, 1, k);
        }
    };
    flush_cnt("fade_n", g_gui_rt.fade_n);
    flush_cnt("text_n", g_gui_rt.text_n);
    flush_cnt("marker_n", g_gui_rt.marker_n);
    flush_cnt("fill_n", g_gui_rt.fill_n);
    flush_cnt("cross_n", g_gui_rt.cross_n);
    flush_cnt("tex_n", g_gui_rt.tex_n);
    flush_cnt("ret_n", g_gui_rt.ret_n);
    flush_cnt("hud_n", g_gui_rt.hud_n);
    flush_cnt("hid_n", g_gui_rt.hid_n);
    flush_cnt("side_n", g_gui_rt.side_n);
    flush_cnt("side_hud", g_gui_rt.side_hud);
    flush_cnt("fast_gui_n", g_gui_rt.fast_gui_n);
    flush_cnt("slow_gui_n", g_gui_rt.slow_gui_n);

    // 2) Capture current eye snapshot.
    GuiSnap s{};
    s.compare      = m.yes(1, "compare");
    s.hmd_active   = hmd;
    s.wm_off       = static_cast<int>(m.num(1, "wm_off"));
    s.time         = m.now();
    s.native       = m.on("native");
    s.enabled      = m.on("enabled");
    s.text_lock    = m.on("text_lock");
    s.text_dist    = m.set("text_dist");
    s.text_size    = m.set("text_size");
    s.prompt_size  = m.set("prompt_size");
    s.menu_side    = m.on("menu_side");
    s.hud          = m.on("hud");
    s.hud_dist     = m.set("hud_dist");
    s.hud_size     = m.set("hud_size");
    s.hud_curve    = m.on("hud_curve");
    s.hud_lock     = m.on("hud_lock");
    s.pick_size    = m.set("pick_size");
    s.reticle      = m.on("reticle");
    s.reticle_size = m.set("reticle_size");
    s.hack         = m.on("hack");
    s.active       = m.yes(1, "active");
    s.playing      = m.playing();
    s.loading      = m.yes(1, "load_active");
    s.has_hand     = m.yes(1, "hand");
    s.has_aim      = m.xyz("aim", s.aim);
    s.dot          = m.yes(1, "dot");
    s.has_tip      = m.has(1, "tip");
    if (s.has_tip) m.list(1, "tip", s.tip, 3);
    s.has_flat     = m.frame("flat", s.flat, &s.flat_t);
    s.pick_open    = m.yes(1, "pick_open");
    if (lua_getfield(L, 1, "pick") == LUA_TTABLE) {
        const int pt = lua_gettop(L);
        if (m.has(pt, "a")) {
            s.has_pick_a = true;
            m.list(pt, "a", s.pick_a, 3);
        }
    }
    lua_pop(L, 1);
    if (lua_getfield(L, 1, "cross") == LUA_TTABLE) {
        s.has_cross = true;
        lua_pop(L, 1);
        m.list(1, "cross", s.cross, 3);
    } else {
        lua_pop(L, 1);
    }
    if (lua_getfield(L, 1, "pose") == LUA_TTABLE) {
        const int pt = lua_gettop(L);
        s.has_pose = true;
        s.pose = { m.num(pt, "x"), m.num(pt, "y"), m.num(pt, "z"), m.num(pt, "fx"), m.num(pt, "fz"), m.num(pt, "rx"), m.num(pt, "rz") };
    }
    lua_pop(L, 1);
    s.hud_turn = m.num(1, "hud_turn", 0.0);
    s.hack_at  = m.num(1, "hack_at", -1e9);
    s.eye[0] = ex; s.eye[1] = ey; s.eye[2] = ez;

    // 3) Read camera & GUI projection matrices ONCE per eye.
    if (hmd && !s.compare && s.wm_off > 0) {
        Obj* main_view = fast_obj(reinterpret_cast<Obj*>(GM.scene_mgr), GM.sm_get_main_view);
        Obj* cam = fast_obj(main_view, GM.sv_get_primary_cam);
        if (cam) {
            auto rv = GM.cam_get_view_mat->invoke(cam, NO_ARGS);
            auto rp = GM.cam_get_proj_mat->invoke(cam, NO_ARGS);
            if (!rv.exception_thrown && !rp.exception_thrown) {
                memcpy(s.cam_view.m, rv.bytes.data(), sizeof(s.cam_view.m));
                memcpy(s.cam_proj.m, rp.bytes.data(), sizeof(s.cam_proj.m));
                s.has_cam = true;
                double b[3], at[3];
                for (int i = 0; i < 3; ++i) {
                    s.head.r[i] = s.cam_view.m[i * 4];
                    s.head.u[i] = s.cam_view.m[i * 4 + 1];
                    b[i]        = s.cam_view.m[i * 4 + 2];
                    at[i]       = s.cam_view.m[12 + i] + s.eye[i];
                }
                for (int i = 0; i < 3; ++i) s.head.f[i] = -b[i];
                for (int i = 0; i < 3; ++i) s.head.c[i] = -(s.head.r[i] * at[0] + s.head.u[i] * at[1] + b[i] * at[2]);
                s.head.dist_mul = 1.0;
                s.head_lvl = level(s.head);

                // Keep M.head_seen fresh once per eye for update_pad (instead of allocating 5 Lua tables per GUI element).
                lua_createtable(L, 0, 4);
                const int ht = lua_gettop(L);
                m.put_list(ht, "r", s.head.r, 3);
                m.put_list(ht, "u", s.head.u, 3);
                m.put_list(ht, "f", s.head.f, 3);
                m.put_list(ht, "c", s.head.c, 3);
                lua_setfield(L, 1, "head_seen");
            }
        }
        Obj* gm = API::get()->get_managed_singleton("app.GuiManager");
        Obj* gcam = fast_obj(gm, GM.gm_get_gui_cam);
        if (gcam && GM.gcam_get_proj_mat) {
            auto rg = GM.gcam_get_proj_mat->invoke(gcam, NO_ARGS);
            if (!rg.exception_thrown) {
                memcpy(s.gui_proj.m, rg.bytes.data(), sizeof(s.gui_proj.m));
                s.has_gui_proj = true;
            }
        }
    }

    const uint32_t next = g_snap_seq.load(std::memory_order_relaxed) + 1;
    g_snaps[next & 3] = s;
    g_snap_seq.store(next, std::memory_order_release);
    g_snap_ready.store(true, std::memory_order_release);
    return 0;
}

} // anonymous namespace

bool pv_native_on_pre_gui_draw_element(void* element, void*) {
    if (!element || !g_snap_ready.load(std::memory_order_acquire)) return true;
    const GuiSnap s = g_snaps[g_snap_seq.load(std::memory_order_acquire) & 3];
    if (s.compare) return true;

    Obj* el = reinterpret_cast<Obj*>(element);
    if (!s.hmd_active || s.wm_off == 0) {
        if (g_gui_rt.has_back.load(std::memory_order_relaxed)) {
            Obj* go = fast_obj(el, GM.comp_get_go);
            if (go && text(fast_obj(go, GM.go_get_name)) == "ui0200Gui") {
                fast_fill_back(el, s, {});
            }
        }
        return true;
    }

    if (!s.native || !s.has_cam) {
        g_gui_rt.slow_gui_n.fetch_add(1, std::memory_order_relaxed);
        call_lua_gui(element);
        return true;
    }

    Obj* go = fast_obj(el, GM.comp_get_go);
    if (!go) return true;
    const std::string name = text(fast_obj(go, GM.go_get_name));
    if (name == "ui4000Gui" || is_hack_screen(name)) {
        g_gui_rt.slow_gui_n.fetch_add(1, std::memory_order_relaxed);
        call_lua_gui(element);
        return true;
    }

    Obj* t = fast_obj(go, GM.go_get_transform);
    if (!t) return true;
    g_gui_rt.fast_gui_n.fetch_add(1, std::memory_order_relaxed);

    if (name == "ui0200Gui" && g_gui_rt.has_back.load(std::memory_order_relaxed) && !(s.text_lock && s.enabled)) {
        fast_fill_back(el, s, {});
    }

    bool mark = is_marker(name);
    if (name == "ui2020Gui" && s.text_lock) mark = !fast_prompt_anchor(el, s, name);
    if (mark && s.enabled && fast_place_marker(el, s, t)) return true;
    if (name == "ui2030Gui" && s.text_lock && s.enabled) { fast_fill_view(s, t); return true; }
    if (is_scene_screen(name)) return true;

    if (s.text_lock && s.enabled && !is_reticle(name) && !is_ui21(name)) {
        const auto sc = fast_lock_text(el, s, name, t);
        if (name == "ui0200Gui" && sc) fast_fill_back(el, s, sc);
        return true;
    }

    if (!s.active && s.menu_side && s.hud && s.enabled && s.has_flat && s.time - s.flat_t < 0.2) {
        double side_at = -1e9;
        {
            std::scoped_lock lk(g_gui_rt.mtx);
            side_at = g_gui_rt.side_at;
        }
        if (s.time - side_at < 0.2) {
            if (is_panel(name, '1')) fast_keep_texture(el, s, t);
            else if (is_panel(name, '0') && fast_int(fast_obj(el, GM.gui_get_view), GM.view_get_view_type) == 1) {
                fast_place_hud(el, s, name, t, &s.flat);
                g_gui_rt.side_hud.fetch_add(1, std::memory_order_relaxed);
            }
            return true;
        }
    }

    if (s.loading && (is_reticle(name) || is_panel(name, '0'))) {
        float* m = snap_world(s, t);
        for (int i = 0; i < 12; ++i) m[i] = 0.0f;
        return true;
    }

    if (!s.active || !s.has_pose || !s.has_hand) return true;
    if (is_reticle(name)) {
        if (name == "ui2004Gui" && s.dot && s.has_tip) fast_place_reticle(s, t, s.tip);
        else if (s.reticle && s.has_aim) fast_place_reticle(s, t, nullptr);
    } else if (is_panel(name, '1')) {
        fast_keep_texture(el, s, t);
    } else if (s.hud && is_panel(name, '0') && fast_int(fast_obj(el, GM.gui_get_view), GM.view_get_view_type) == 1) {
        if (s.hack && s.time - s.hack_at < 0.3) {
            float* m = snap_world(s, t);
            for (int i = 0; i < 12; ++i) m[i] = 0.0f;
            g_gui_rt.hid_n.fetch_add(1, std::memory_order_relaxed);
        } else {
            fast_place_hud(el, s, name, t, nullptr);
            g_gui_rt.hud_n.fetch_add(1, std::memory_order_relaxed);
        }
    }
    return true;
}

void pv_native_set_plugin(const void* param) {
    g_plugin_ref = static_cast<const REFrameworkPluginInitializeParam*>(param);
}

void pv_native_on_lua_destroyed(lua_State* L) {
    if (g_lua_state.load(std::memory_order_acquire) == L) {
        g_lua_state.store(nullptr, std::memory_order_release);
    }
    g_snap_ready.store(false, std::memory_order_release);
    g_gui_rt.reset();
}
