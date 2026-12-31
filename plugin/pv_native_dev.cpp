// Development only, not shipped: the native functions as a Lua module that can be loaded into a running game with
// package.loadlib. The REFramework interface is found inside the already loaded pragmata_vr.dll.
#include <windows.h>
#include <cstdint>
#include <cstring>

extern "C" {
#include "lua.h"
#include "lauxlib.h"
}
#include "reframework/API.hpp"
#include "pv_native.h"

static bool readable(const void* p, size_t n) {
    MEMORY_BASIC_INFORMATION mbi{};
    if (!VirtualQuery(p, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT || (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD))) return false;
    return static_cast<const uint8_t*>(p) + n <= static_cast<const uint8_t*>(mbi.BaseAddress) + mbi.RegionSize;
}

static const REFrameworkPluginInitializeParam* find_param() {
    auto base = reinterpret_cast<uint8_t*>(GetModuleHandleW(L"pragmata_vr.dll"));
    const HMODULE ref = GetModuleHandleW(L"dinput8.dll");
    if (base == nullptr || ref == nullptr) return nullptr;
    auto nt = reinterpret_cast<IMAGE_NT_HEADERS*>(base + reinterpret_cast<IMAGE_DOS_HEADER*>(base)->e_lfanew);
    auto section = IMAGE_FIRST_SECTION(nt);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++section) {
        if (!(section->Characteristics & IMAGE_SCN_MEM_WRITE)) continue;
        auto p = reinterpret_cast<uint8_t**>(base + section->VirtualAddress);
        for (size_t k = 0; k < section->Misc.VirtualSize / sizeof(void*); ++k) {
            auto q = reinterpret_cast<const REFrameworkPluginInitializeParam*>(p[k]);
            if (!readable(q, sizeof(*q)) || q->reframework_module != ref) continue;
            if (readable(q->functions, sizeof(*q->functions)) && readable(q->sdk, sizeof(*q->sdk))) return q;
        }
    }
    return nullptr;
}

extern "C" __declspec(dllexport) int luaopen_pv_native(lua_State* L) {
    static const REFrameworkPluginInitializeParam* param{};
    if (param == nullptr) {
        param = find_param();
        if (param == nullptr) return luaL_error(L, "pvn: REFramework interface not found");
        reframework::API::initialize(param);
    }
    pv_native_register(L);
    return 1;
}
