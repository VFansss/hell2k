// SPDX-License-Identifier: MIT
// Dynamic AOT overlay dispatcher for WTF: Work Time Fun (50 CodeWarrior MWo3 overlays at 0x09F19200).
// Identifies the active overlay in O(1) via its 256-byte code hash, dispatches registered PCs to
// native AOT units, and logs + falls back to psprecomp::interpret on any miss.

#pragma once

#include "psprecomp/runtime.hpp"

#include <cstddef>
#include <cstdint>

namespace hell2k {

inline constexpr std::uint32_t kOverlayAotBase = 0x09F19200u;
inline constexpr std::uint32_t kOverlayAotEnd = 0x09F39200u;
inline constexpr std::uint32_t kOverlayUnitShift = 14u; // 16384 bytes per AOT unit

struct OverlayAotEntry {
    const char *id;
    std::uint64_t code_hash;
    std::uint32_t code_size;
    const psprecomp::Runtime::RecompiledFunction *unit_fns;
    std::size_t unit_count;
    const std::uint64_t *valid_bits;
    std::size_t valid_words;
};

struct OverlayAotStats {
    std::uint64_t hits{0u};
    std::uint64_t misses{0u};
    const char *last_overlay_id{nullptr};
};

// Provided by work/generated/overlays/overlay_table.cpp when HELL2K_HAS_OVERLAY_AOT=1,
// or by the empty fallback in overlay_dispatch.cpp in Pure Interpreter builds.
const OverlayAotEntry *overlay_aot_entries(std::size_t &count_out) noexcept;

// Runtime missing-code handler: routes 0x09F19200+ to AOT overlay units when available,
// otherwise falls back seamlessly to psprecomp::interpret.
void dispatch_overlay_or_interpret(psprecomp::Runtime &rt, psprecomp::AllegrexContext &ctx);

// Diagnostic counters (useful for tests & profiling).
OverlayAotStats overlay_aot_stats() noexcept;
void reset_overlay_aot_stats() noexcept;

} // namespace hell2k
