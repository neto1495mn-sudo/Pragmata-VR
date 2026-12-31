// Native part of the Pragmata VR mod: the screen placement sums that run for every GUI element of every eye.
// The Lua script keeps all the decisions and calls these; without them it does the same sums itself.
#define NOMINMAX
#include <windows.h>
#include <intrin.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <thread>
#pragma comment(lib, "ole32.lib")
#include <cmath>
#include <cstdint>
#include <algorithm>
#include <atomic>
#include <mutex>
#include <optional>
#include <shared_mutex>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

extern "C" {
#include "lua.h"
#include "lauxlib.h"
}
#include "reframework/API.hpp"
#include "pv_native.h"
#include "pv_reset_guard.h"

using reframework::API;

#include "pv_math.inl"

namespace {
const std::vector<void*> NO_ARGS{};
struct Mat { float m[16]; };                // column major, as the engine hands it over: m[column * 4 + row]

API::Method* method(lua_State* L, const char* type, const char* name) {
    auto m = API::get()->tdb()->find_method(type, name);
    if (m == nullptr) luaL_error(L, "pvn: method %s.%s not found", type, name);
    return m;
}

void* call(lua_State* L, API::Method* m, void* obj) {
    auto r = m->invoke(reinterpret_cast<API::ManagedObject*>(obj), NO_ARGS);
    if (r.exception_thrown || r.ptr == nullptr) luaL_error(L, "pvn: %s returned nothing", m->get_name());
    return r.ptr;
}

Mat matrix(lua_State* L, API::Method* m, void* obj) {
    auto r = m->invoke(reinterpret_cast<API::ManagedObject*>(obj), NO_ARGS);
    if (r.exception_thrown) luaL_error(L, "pvn: %s failed", m->get_name());
    Mat out;
    memcpy(out.m, r.bytes.data(), sizeof(out.m));
    return out;
}

void* primary_camera(lua_State* L) {
    static auto main_view = method(L, "via.SceneManager", "get_MainView");
    static auto primary = method(L, "via.SceneView", "get_PrimaryCamera");
    static void* manager = API::get()->get_native_singleton("via.SceneManager");
    return call(L, primary, call(L, main_view, manager));
}

Mat view_matrix(lua_State* L, void* camera) {
    static auto m = method(L, "via.Camera", "get_ViewMatrix");
    return matrix(L, m, camera);
}

Mat projection_matrix(lua_State* L, void* camera) {
    static auto m = method(L, "via.Camera", "get_ProjectionMatrix");
    return matrix(L, m, camera);
}

uint8_t* address(lua_State* L, int i) {
    auto a = reinterpret_cast<uint8_t*>(static_cast<uintptr_t>(luaL_checkinteger(L, i)));
    if (a == nullptr) luaL_error(L, "pvn: null address");
    return a;
}

// name(element) -> name of its GameObject, address of that GameObject's transform
int l_name(lua_State* L) {
    static auto game_object = method(L, "via.Component", "get_GameObject");
    static auto name = method(L, "via.GameObject", "get_Name");
    static auto transform = method(L, "via.GameObject", "get_Transform");
    void* go = call(L, game_object, address(L, 1));
    auto str = static_cast<uint8_t*>(call(L, name, go));          // System.String: length at 0x10, UTF-16 from 0x14
    const int len = *reinterpret_cast<int*>(str + 0x10);
    char utf8[512];
    const int n = len > 0 && len < 160 ? WideCharToMultiByte(CP_UTF8, 0, reinterpret_cast<wchar_t*>(str + 0x14), len, utf8, sizeof(utf8), nullptr, nullptr) : 0;
    lua_pushlstring(L, utf8, n);
    lua_pushinteger(L, static_cast<lua_Integer>(reinterpret_cast<uintptr_t>(call(L, transform, go))));
    return 2;
}

// head(eye x, y, z) -> right, up, forward, position (12 numbers) of the headset as drawn now, moved back to the
// middle of the head so that both eyes agree on the distance.
int l_head(lua_State* L) {
    const Mat v = view_matrix(L, primary_camera(L));
    const double e[3] = { luaL_checknumber(L, 1), luaL_checknumber(L, 2), luaL_checknumber(L, 3) };
    double r[3], u[3], b[3], at[3];
    for (int i = 0; i < 3; ++i) {
        r[i] = v.m[i * 4], u[i] = v.m[i * 4 + 1], b[i] = v.m[i * 4 + 2];
        at[i] = v.m[12 + i] + e[i];
    }
    for (int i = 0; i < 3; ++i) lua_pushnumber(L, r[i]);
    for (int i = 0; i < 3; ++i) lua_pushnumber(L, u[i]);
    for (int i = 0; i < 3; ++i) lua_pushnumber(L, -b[i]);
    for (int i = 0; i < 3; ++i) lua_pushnumber(L, -(r[i] * at[0] + u[i] * at[1] + b[i] * at[2]));
    return 12;
}

// lens() -> projection[0].x, projection[1].y, projection[2].x, projection[2].y of the eye being drawn
int l_lens(lua_State* L) {
    const Mat p = projection_matrix(L, primary_camera(L));
    lua_pushnumber(L, p.m[0]);
    lua_pushnumber(L, p.m[5]);
    lua_pushnumber(L, p.m[8]);
    lua_pushnumber(L, p.m[9]);
    return 4;
}

// read(transform, world matrix offset) -> position x, y, z and scale of the matrix drawn for it
int l_read(lua_State* L) {
    const float* m = reinterpret_cast<const float*>(address(L, 1) + luaL_checkinteger(L, 2));
    lua_pushnumber(L, m[12]);
    lua_pushnumber(L, m[13]);
    lua_pushnumber(L, m[14]);
    const double a = m[4], b = m[5], c = m[6];
    lua_pushnumber(L, std::sqrt(a * a + b * b + c * c));
    return 4;
}

struct Pose { double right[3], up[3], fwd[3], pos[3], s; };

Pose pose(lua_State* L) {                                   // arguments 3..15
    Pose q;
    for (int i = 0; i < 3; ++i) {
        q.right[i] = luaL_checknumber(L, 3 + i), q.up[i] = luaL_checknumber(L, 6 + i);
        q.fwd[i] = luaL_checknumber(L, 9 + i), q.pos[i] = luaL_checknumber(L, 12 + i);
    }
    q.s = luaL_checknumber(L, 15);
    return q;
}

void store(float* m, const Pose& q) {
    for (int i = 0; i < 3; ++i) {
        m[i] = static_cast<float>(-q.right[i] * q.s);
        m[4 + i] = static_cast<float>(q.up[i] * q.s);
        m[8 + i] = static_cast<float>(q.fwd[i] * q.s);
        m[12 + i] = static_cast<float>(q.pos[i]);
    }
    m[3] = m[7] = m[11] = 0.0f;
    m[15] = 1.0f;
}

// write(transform, offset, right xyz, up xyz, forward xyz, position xyz, scale)
int l_write(lua_State* L) {
    float* m = reinterpret_cast<float*>(address(L, 1) + luaL_checkinteger(L, 2));
    store(m, pose(L));
    return 0;
}

// For what the game's own GuiCamera draws: takes the wanted world pose to the eye being drawn, then undoes the
// difference between the two lenses.
void to_gui(lua_State* L, float* m, Pose q) {
    void* camera = primary_camera(L);
    const Mat v = view_matrix(L, camera), h = projection_matrix(L, camera);
    static auto gui_camera = method(L, "app.GuiManager", "get_GuiCamera");
    void* manager = API::get()->get_managed_singleton("app.GuiManager");
    if (manager == nullptr) return;
    static auto gui_lens = method(L, "via.gui.GUICamera", "get_ProjectionMatrix");   // its own, not via.Camera's
    const Mat g = matrix(L, gui_lens, call(L, gui_camera, manager));
    const double hx = h.m[0], hy = h.m[5], h2x = h.m[8], h2y = h.m[9], gx = g.m[0], gy = g.m[5];
    const auto take = [&](double (&p)[3], double w) {
        double c[3];
        for (int i = 0; i < 3; ++i) c[i] = v.m[i] * p[0] + v.m[4 + i] * p[1] + v.m[8 + i] * p[2] + v.m[12 + i] * w;
        p[0] = (hx * c[0] + h2x * c[2]) / gx, p[1] = (hy * c[1] + h2y * c[2]) / gy, p[2] = c[2];
    };
    take(q.right, 0.0), take(q.up, 0.0), take(q.fwd, 0.0), take(q.pos, 1.0);
    store(m, q);
}

// write_gui(...): as write, through to_gui.
int l_write_gui(lua_State* L) {
    float* m = reinterpret_cast<float*>(address(L, 1) + luaL_checkinteger(L, 2));
    to_gui(L, m, pose(L));
    return 0;
}

#include "pv_gui.inl"
#include "pv_body.inl"
#include "pv_view.inl"
#include "pv_pad.inl"
// Times the screen (swapchain) was made again. l_upscaler hands it to ResetGuard.
namespace { std::atomic<int> g_screen_resets{ 0 }; }
#include "pv_extra.inl"
#include "pv_hack.inl"
#include "pv_audio.inl"
#include "pv_world.inl"
#include "pv_gui_fast.inl"
#include "pv_affinity.inl"

namespace {
const luaL_Reg FUNCTIONS[] = {
    { "name", l_name }, { "head", l_head }, { "lens", l_lens }, { "read", l_read },
    { "write", l_write }, { "write_gui", l_write_gui }, { "gui", l_gui }, { "gui_snapshot", l_gui_snapshot },
    { "gun", l_gun }, { "kick", l_kick }, { "drop", l_drop }, { "partner", l_partner },
    { "view", l_view }, { "face", l_face }, { "unface", l_unface }, { "walk", l_walk }, { "linear", l_linear },
    { "eye_begin", l_eye_begin }, { "eye_end", l_eye_end }, { "muzzle", l_muzzle }, { "shell", l_shell }, { "aim", l_aim },
    { "drone_back", l_drone_back }, { "drone_front", l_drone_front }, { "hold", l_hold },
    { "pad", l_pad },
    { "hidden", l_hidden }, { "scale", l_scale }, { "watch", l_watch }, { "hold_view", l_hold_view }, { "level", l_level },
    { "res", l_res }, { "upscaler", l_upscaler }, { "health", l_health }, { "lasers", l_lasers },
    { "beam", l_beam }, { "finger_dot", l_finger_dot }, { "frustum", l_frustum }, { "hack_point", l_hack_point },
    { "turn_hud", l_turn_hud }, { "pace", l_pace }, { "pick_show", l_pick_show }, { "pick_paint", l_pick_paint }, { "point", l_point },
    { "fingertip", l_fingertip }, { "ui2120", l_ui2120 }, { "falls", l_falls }, { "fall_free", l_fall_free }, { "title_room", l_title_room }, { "black", l_black }, { "cpu_affinity", pv_aff::l_cpu_affinity }, { "sound_level", l_sound_level },
    { nullptr, nullptr },
};
}

void pv_native_on_device_reset() { g_screen_resets.fetch_add(1); }

void pv_native_register(lua_State* L) {
    g_lua_state.store(L, std::memory_order_release);
    luaL_newlib(L, FUNCTIONS);
    lua_pushboolean(L, g_plugin_ref != nullptr ? 1 : 0);
    lua_setfield(L, -2, "gui_hook");
    lua_pushvalue(L, -1);
    lua_setglobal(L, "pvn");
}
