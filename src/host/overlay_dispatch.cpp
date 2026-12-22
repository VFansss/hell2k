// SPDX-License-Identifier: MIT

#include "overlay_dispatch.hpp"
#include "jit_engine.hpp"
#include "psprecomp/interpreter.hpp"

#include <cstdio>
#include <cstring>
#include <unordered_set>

namespace hell2k {

namespace {

thread_local std::uint64_t g_cached_tag0 = 0u;
thread_local std::uint64_t g_cached_tag1 = 0u;
thread_local const OverlayAotEntry *g_cached_entry = nullptr;
thread_local bool g_cache_valid = false;
thread_local OverlayAotStats g_stats{};
thread_local std::unordered_set<std::uint64_t> g_logged_misses;

std::uint64_t compute_overlay_hash(const std::uint8_t *raw256) noexcept {
    std::uint64_t h = 14695981039346656037ull;
    for (std::uint32_t off = 0u; off < 256u; off += 4u) {
        std::uint32_t w = 0u;
        std::memcpy(&w, raw256 + off, 4u);
        h ^= static_cast<std::uint64_t>(w);
        h *= 1099511628211ull;
    }
    return h;
}

const OverlayAotEntry *resolve_active_overlay(const psprecomp::GuestMemory &mem) noexcept {
    std::size_t count = 0u;
    const OverlayAotEntry *entries = overlay_aot_entries(count);
    if (entries == nullptr || count == 0u) return nullptr;

    const std::uint8_t *raw = mem.raw_pointer(kOverlayAotBase, 256u);
    if (raw == nullptr) return nullptr;

    std::uint64_t t0 = 0u, t1 = 0u;
    std::memcpy(&t0, raw, 8u);
    std::memcpy(&t1, raw + 64u, 8u);
    if (g_cache_valid && t0 == g_cached_tag0 && t1 == g_cached_tag1) {
        return g_cached_entry;
    }

    const std::uint64_t hash = compute_overlay_hash(raw);
    const OverlayAotEntry *found = nullptr;
    for (std::size_t i = 0u; i < count; ++i) {
        if (entries[i].code_hash == hash) {
            found = &entries[i];
            break;
        }
    }
    g_cached_tag0 = t0;
    g_cached_tag1 = t1;
    g_cached_entry = found;
    g_cache_valid = true;
    if (found != nullptr) {
        g_stats.last_overlay_id = found->id;
    }
    return found;
}

inline bool is_valid_entry_pc(const OverlayAotEntry &e, std::uint32_t pc) noexcept {
    if (pc < kOverlayAotBase || ((pc - kOverlayAotBase) & 3u) != 0u) return false;
    const std::uint32_t idx = (pc - kOverlayAotBase) >> 2u;
    const std::size_t word_idx = static_cast<std::size_t>(idx >> 6u);
    if (word_idx >= e.valid_words) return false;
    return ((e.valid_bits[word_idx] >> (idx & 63u)) & 1ull) != 0ull;
}

} // namespace

void dispatch_overlay_or_interpret(psprecomp::Runtime &rt, psprecomp::AllegrexContext &ctx) {
    const std::uint32_t pc = ctx.pc;
    if (pc >= kOverlayAotBase && pc < kOverlayAotEnd) {
        const OverlayAotEntry *ov = resolve_active_overlay(rt.memory());
        if (ov != nullptr) {
            if (is_valid_entry_pc(*ov, pc)) {
                const std::size_t unit_idx = static_cast<std::size_t>((pc - kOverlayAotBase) >> kOverlayUnitShift);
                if (unit_idx < ov->unit_count && ov->unit_fns[unit_idx] != nullptr) {
                    ++g_stats.hits;
                    ov->unit_fns[unit_idx](rt, ctx);
                    return;
                }
            }
            ++g_stats.misses;
            const std::uint64_t miss_key = (ov->code_hash << 32u) ^ static_cast<std::uint64_t>(pc);
            if (g_logged_misses.insert(miss_key).second) {
                std::fprintf(stderr, "[overlay-aot] miss ov=%s pc=0x%08X -> interpreter\n", ov->id, pc);
            }
        }
    }
    pspvjit::execute_jit_or_interpret(rt, ctx);
}

OverlayAotStats overlay_aot_stats() noexcept { return g_stats; }

void reset_overlay_aot_stats() noexcept {
    g_stats = OverlayAotStats{};
    g_cache_valid = false;
    g_cached_entry = nullptr;
    g_logged_misses.clear();
}

} // namespace hell2k
