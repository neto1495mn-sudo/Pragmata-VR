// CPU-gated process affinity optimization:
// Detects the exact CPU brand string (via CPUID) and physical/logical core topology (via GetLogicalProcessorInformationEx).
// Applies mask 0x555554 (11 physical cores, excluding CPU 0/1 and HT siblings) ONLY when an Intel Xeon E5-2670 v3
// with 12 physical cores and 24 logical threads (2-way SMT per core) is verified.
// On any other CPU or topology, leaves the process's original affinity untouched.
// Always preserves the original process affinity mask so it can be restored cleanly at any time.

namespace pv_aff {

constexpr DWORD_PTR TARGET_MASK = 0x555554ULL; // CPUs 2, 4, 6, 8, 10, 12, 14, 16, 18, 20, 22

struct CpuAffinityState {
    std::mutex mtx;
    bool initialized{ false };
    bool eligible{ false };
    bool applied{ false };
    bool logged_once{ false };
    int physical_cores{ 0 };
    int logical_threads{ 0 };
    DWORD_PTR original_mask{ 0 };
    DWORD_PTR system_mask{ 0 };
    std::string brand;
};

CpuAffinityState g_aff{};

inline int popcount_u64(uint64_t x) {
    int c = 0;
    while (x) { x &= (x - 1); ++c; }
    return c;
}

inline std::string read_cpu_brand() {
    int regs[4]{};
    __cpuid(regs, static_cast<int>(0x80000000u));
    if (static_cast<uint32_t>(regs[0]) < 0x80000004u) return {};
    char buf[49]{};
    for (int i = 0; i < 3; ++i) {
        __cpuid(regs, static_cast<int>(0x80000002u + i));
        memcpy(buf + i * 16, regs, 16);
    }
    buf[48] = '\0';
    std::string s(buf);
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.erase(s.begin());
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t')) s.pop_back();
    return s;
}

inline bool is_xeon_e5_2670_v3_brand(const std::string& brand) {
    if (brand.find("Intel") == std::string::npos) return false;
    if (brand.find("Xeon") == std::string::npos) return false;
    const size_t pos = brand.find("E5-2670 v3");
    if (pos == std::string::npos) return false;
    // Ensure "E5-2670 v3" is not a prefix of another token (must end string or be followed by space/'@').
    const size_t end = pos + 10;
    if (end < brand.size() && brand[end] != ' ' && brand[end] != '@') return false;
    return true;
}

inline bool query_topology(int& out_cores, int& out_threads, bool& out_target_layout_ok) {
    out_cores = 0;
    out_threads = 0;
    out_target_layout_ok = false;

    DWORD len = 0;
    GetLogicalProcessorInformationEx(RelationProcessorCore, nullptr, &len);
    if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || len == 0) return false;

    std::vector<uint8_t> buf(len);
    auto* info = reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(buf.data());
    if (!GetLogicalProcessorInformationEx(RelationProcessorCore, info, &len)) return false;

    int cores = 0;
    int threads = 0;
    bool all_group0_2way = true;
    bool core0_excluded = false;
    int target_distinct_cores = 0;

    size_t offset = 0;
    while (offset < len) {
        auto* cur = reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(buf.data() + offset);
        if (cur->Size == 0) break;
        if (cur->Relationship == RelationProcessorCore) {
            ++cores;
            if (cur->Processor.GroupCount != 1 || cur->Processor.GroupMask[0].Group != 0) {
                all_group0_2way = false;
            } else {
                const uint64_t cmask = static_cast<uint64_t>(cur->Processor.GroupMask[0].Mask);
                const int ct = popcount_u64(cmask);
                threads += ct;
                if (ct != 2) all_group0_2way = false;
                if (cmask == 0x3ULL) {
                    if ((cmask & TARGET_MASK) == 0) core0_excluded = true;
                } else {
                    const int hit = popcount_u64(cmask & TARGET_MASK);
                    if (hit == 1) ++target_distinct_cores;
                }
            }
        }
        offset += cur->Size;
    }

    out_cores = cores;
    out_threads = threads;
    out_target_layout_ok = (cores == 12 && threads == 24 && all_group0_2way && core0_excluded &&
                            target_distinct_cores == 11 && popcount_u64(TARGET_MASK) == 11);
    return true;
}

inline void ensure_initialized_locked() {
    if (g_aff.initialized) return;
    g_aff.initialized = true;
    g_aff.brand = read_cpu_brand();

    DWORD_PTR proc_mask = 0, sys_mask = 0;
    const bool got_mask = GetProcessAffinityMask(GetCurrentProcess(), &proc_mask, &sys_mask) != 0;
    if (got_mask) {
        g_aff.original_mask = proc_mask;
        g_aff.system_mask = sys_mask;
    }

    bool layout_ok = false;
    const bool got_topo = query_topology(g_aff.physical_cores, g_aff.logical_threads, layout_ok);

    g_aff.eligible = got_mask && got_topo && layout_ok
        && is_xeon_e5_2670_v3_brand(g_aff.brand)
        && ((TARGET_MASK & g_aff.system_mask) == TARGET_MASK);

    if (g_plugin_ref && g_plugin_ref->functions && !g_aff.logged_once) {
        g_aff.logged_once = true;
        g_plugin_ref->functions->log_info(
            "[Pragmata VR] CPU detected: '%s' (%dC/%dT), orig_affinity=0x%llX, eligible=%s",
            g_aff.brand.c_str(), g_aff.physical_cores, g_aff.logical_threads,
            static_cast<unsigned long long>(g_aff.original_mask),
            g_aff.eligible ? "true (Xeon E5-2670 v3 -> 0x555554)" : "false (keeping original affinity)");
    }
}

inline bool set_enabled(bool enable) {
    std::scoped_lock lk(g_aff.mtx);
    ensure_initialized_locked();
    if (!g_aff.eligible) {
        // Strictly never modify affinity on any other CPU or topology.
        return false;
    }
    if (enable) {
        if (!g_aff.applied) {
            if (SetProcessAffinityMask(GetCurrentProcess(), TARGET_MASK) != 0) {
                g_aff.applied = true;
                if (g_plugin_ref && g_plugin_ref->functions) {
                    g_plugin_ref->functions->log_info(
                        "[Pragmata VR] Applied CPU affinity 0x%llX (orig=0x%llX)",
                        static_cast<unsigned long long>(TARGET_MASK),
                        static_cast<unsigned long long>(g_aff.original_mask));
                }
            }
        }
        return g_aff.applied;
    } else {
        if (g_aff.applied && g_aff.original_mask != 0) {
            if (SetProcessAffinityMask(GetCurrentProcess(), g_aff.original_mask) != 0) {
                g_aff.applied = false;
                if (g_plugin_ref && g_plugin_ref->functions) {
                    g_plugin_ref->functions->log_info(
                        "[Pragmata VR] Restored original CPU affinity 0x%llX",
                        static_cast<unsigned long long>(g_aff.original_mask));
                }
            }
        }
        return g_aff.applied;
    }
}

inline void restore() {
    set_enabled(false);
}

// Lua binding: pvn.cpu_affinity([enable_bool])
// Returns: applied (bool), eligible (bool), brand (string), cores (int), threads (int), cur_mask (int), orig_mask (int)
int l_cpu_affinity(lua_State* L) {
    if (lua_gettop(L) >= 1 && !lua_isnil(L, 1)) {
        set_enabled(lua_toboolean(L, 1) != 0);
    }
    std::scoped_lock lk(g_aff.mtx);
    ensure_initialized_locked();
    DWORD_PTR cur_mask = g_aff.original_mask, sys_mask = 0;
    GetProcessAffinityMask(GetCurrentProcess(), &cur_mask, &sys_mask);

    lua_pushboolean(L, g_aff.applied ? 1 : 0);
    lua_pushboolean(L, g_aff.eligible ? 1 : 0);
    lua_pushstring(L, g_aff.brand.c_str());
    lua_pushinteger(L, g_aff.physical_cores);
    lua_pushinteger(L, g_aff.logical_threads);
    lua_pushinteger(L, static_cast<lua_Integer>(cur_mask));
    lua_pushinteger(L, static_cast<lua_Integer>(g_aff.original_mask));
    return 7;
}

} // namespace pv_aff

void pv_native_restore_affinity() {
    pv_aff::restore();
}
