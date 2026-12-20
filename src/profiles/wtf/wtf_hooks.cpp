// SPDX-License-Identifier: MIT

#include "wtf_hooks.hpp"

#include <iostream>

namespace hell2k {

namespace {
constexpr std::uint32_t kPspStart = 0x0008u;
constexpr std::uint32_t kPspCross = 0x4000u;
} // namespace

bool WtfHooks::step_intro_skip(std::uint32_t user_buttons, std::uint32_t &injected_buttons) noexcept {
    injected_buttons = 0u;
    if (intro_frames_remaining_ <= 0) return false;
    if (user_buttons != 0u) {
        intro_frames_remaining_ = 0;
        return false;
    }
    --intro_frames_remaining_;
    ++intro_frame_counter_;
    // Pulse Start/Cross briefly every 24 frames to dismiss skippable splash screens cleanly.
    const int phase = intro_frame_counter_ % 24;
    if (phase == 10 || phase == 11) {
        injected_buttons = kPspStart | kPspCross;
    }
    return true;
}

void WtfHooks::on_savedata_access(psprecomp::GuestMemory &mem, std::uint32_t addr, std::uint32_t size,
                                  bool is_load) noexcept {
    if (addr == 0u || size == 0u) return;
    const bool first_seen = (savedata_addr_ != addr || savedata_size_ != size);
    savedata_addr_ = addr;
    savedata_size_ = size;
    if (first_seen && config_.debug_mode) {
        std::cerr << "[wtf-debug] captured SaveData buffer at 0x" << std::hex << addr << " (" << std::dec << size
                  << " bytes, " << (is_load ? "load" : "save") << ")\n";
    }
    if (config_.debug_mode && is_load) {
        (void)apply_debug_patches(mem);
    }
}

bool WtfHooks::apply_debug_patches(psprecomp::GuestMemory &mem) noexcept {
    if (!config_.debug_mode || savedata_addr_ == 0u || savedata_size_ == 0u) return false;
    bool patched = false;
    if (save_offsets_.money_offset != 0u && save_offsets_.money_offset + 4u <= savedata_size_) {
        patched |= write_u32(mem, savedata_addr_ + save_offsets_.money_offset, save_offsets_.debug_money_value);
    }
    if (save_offsets_.jobs_unlock_offset != 0u &&
        save_offsets_.jobs_unlock_offset + save_offsets_.jobs_unlock_bytes <= savedata_size_) {
        for (std::uint32_t i = 0u; i < save_offsets_.jobs_unlock_bytes; ++i) {
            const std::uint32_t a = savedata_addr_ + save_offsets_.jobs_unlock_offset + i;
            if (mem.contains(a, 1u)) {
                mem.store8(a, 0xFFu);
                patched = true;
            }
        }
    }
    if (save_offsets_.tools_unlock_offset != 0u &&
        save_offsets_.tools_unlock_offset + save_offsets_.tools_unlock_bytes <= savedata_size_) {
        for (std::uint32_t i = 0u; i < save_offsets_.tools_unlock_bytes; ++i) {
            const std::uint32_t a = savedata_addr_ + save_offsets_.tools_unlock_offset + i;
            if (mem.contains(a, 1u)) {
                mem.store8(a, 0xFFu);
                patched = true;
            }
        }
    }
    return patched;
}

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
