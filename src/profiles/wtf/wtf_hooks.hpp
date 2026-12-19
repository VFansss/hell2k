// SPDX-License-Identifier: MIT
// Mode-agnostic RAM & PRNG hook bridge for WTF: Work Time Fun (ULUS-10172 / hell2k).
// Works identically in both Zero-Build Pure Interpreter and Static Recomp AOT modes.

#pragma once

#include "psprecomp/guest_memory.hpp"

#include <cstdint>
#include <optional>

namespace hell2k {

inline constexpr std::uint32_t kOverlayBaseAddress = 0x09F19200u;

class WtfHooks {
public:
    void set_daily_seed(std::optional<std::uint32_t> seed) noexcept { daily_seed_ = seed; }
    [[nodiscard]] std::optional<std::uint32_t> daily_seed() const noexcept { return daily_seed_; }

    // Computes FNV-1a 64-bit fingerprint of the currently loaded minigame overlay at 0x09F19200.
    // Returns 0 if no overlay code is present (e.g. main menu / zeroed region).
    [[nodiscard]] std::uint64_t active_overlay_hash(const psprecomp::GuestMemory &mem) const noexcept;

    [[nodiscard]] std::optional<std::uint32_t> read_u32(const psprecomp::GuestMemory &mem, std::uint32_t addr) const noexcept;
    bool write_u32(psprecomp::GuestMemory &mem, std::uint32_t addr, std::uint32_t value) const noexcept;

private:
    std::optional<std::uint32_t> daily_seed_;
};

} // namespace hell2k
