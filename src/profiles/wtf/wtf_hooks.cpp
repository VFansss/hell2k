// SPDX-License-Identifier: MIT

#include "wtf_hooks.hpp"

namespace hell2k {

std::uint64_t WtfHooks::active_overlay_hash(const psprecomp::GuestMemory &mem) const noexcept {
    if (!mem.contains(kOverlayBaseAddress, 256u)) return 0u;
    std::uint64_t hash = 14695981039346656037ull;
    bool any_nonzero = false;
    for (std::uint32_t i = 0u; i < 256u; i += 4u) {
        const std::uint32_t word = mem.load32(kOverlayBaseAddress + i);
        if (word != 0u) any_nonzero = true;
        hash ^= static_cast<std::uint64_t>(word);
        hash *= 1099511628211ull;
    }
    return any_nonzero ? hash : 0u;
}

std::optional<std::uint32_t> WtfHooks::read_u32(const psprecomp::GuestMemory &mem, std::uint32_t addr) const noexcept {
    if ((addr & 3u) != 0u || !mem.contains(addr, 4u)) return std::nullopt;
    return mem.load32(addr);
}

bool WtfHooks::write_u32(psprecomp::GuestMemory &mem, std::uint32_t addr, std::uint32_t value) const noexcept {
    if ((addr & 3u) != 0u || !mem.contains(addr, 4u)) return false;
    mem.store32(addr, value);
    return true;
}

} // namespace hell2k
