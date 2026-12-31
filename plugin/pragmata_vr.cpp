// Pragmata VR as a REFramework plugin. The native functions are in pv_native.cpp. The scripts of mod/ are packed inside this DLL (scripts.h, made by tools/build_dll.sh)
// and run in REFramework's own Lua state, exactly as they did from reframework/autorun.
// If a file with the same name is put in reframework/autorun, that one is used instead: for trying changes without a build.
#include <windows.h>
#include <filesystem>
#include <string>

extern "C" {
#include "lua.h"
#include "lauxlib.h"
}
#include "reframework/API.hpp"
#include "pv_native.h"
#include "scripts.h"

static const REFrameworkPluginInitializeParam* g_ref{};

static bool replaced_by_file(const char* name) {
    wchar_t exe[MAX_PATH]{};
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    std::error_code ec;
    return std::filesystem::exists(std::filesystem::path(exe).parent_path() / "reframework" / "autorun" / name, ec);
}

static void on_lua_state_created(lua_State* L) {
    pv_native_register(L);                  // the scripts below look for it
    lua_pop(L, 1);
    for (const auto& s : SCRIPTS) {
        if (replaced_by_file(s.name)) {
            g_ref->functions->log_info("[Pragmata VR] %s found in autorun, the packed one stays off", s.name);
            continue;
        }
        const int top = lua_gettop(L);
        // The chunk is called what the file was, so error messages keep the same names and line numbers.
        const std::string chunk = std::string("=") + s.name;
        if (luaL_loadbufferx(L, (const char*)s.data, s.size, chunk.c_str(), "t") != LUA_OK || lua_pcall(L, 0, 0, 0) != LUA_OK) {
            const char* e = lua_tostring(L, -1);
            g_ref->functions->log_error("[Pragmata VR] %s: %s", s.name, e != nullptr ? e : "unknown error");
        } else {
            g_ref->functions->log_info("[Pragmata VR] %s running from the DLL (%s)", s.name, BUILD);
        }
        lua_settop(L, top);
    }
}

static void on_lua_state_destroyed(lua_State* L) {
    pv_native_restore_affinity();
    pv_native_on_lua_destroyed(L);
}

extern "C" __declspec(dllexport) void reframework_plugin_required_version(REFrameworkPluginVersion* v) {
    v->major = REFRAMEWORK_PLUGIN_VERSION_MAJOR;
    v->minor = REFRAMEWORK_PLUGIN_VERSION_MINOR;
    v->patch = REFRAMEWORK_PLUGIN_VERSION_PATCH;
}

extern "C" __declspec(dllexport) bool reframework_plugin_initialize(const REFrameworkPluginInitializeParam* param) {
    g_ref = param;
    reframework::API::initialize(param);
    pv_native_set_plugin(param);
    param->functions->on_lua_state_destroyed(on_lua_state_destroyed);
    param->functions->on_pre_gui_draw_element(pv_native_on_pre_gui_draw_element);
    param->functions->on_device_reset(pv_native_on_device_reset);
    return param->functions->on_lua_state_created(on_lua_state_created);
}

BOOL APIENTRY DllMain(HMODULE, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_DETACH) pv_native_restore_affinity();
    return TRUE;
}
