// SPDX-License-Identifier: MIT

#include "wtf_hooks.hpp"

#include <cstring>
#include <iostream>
#include <string>

namespace hell2k {

namespace {
constexpr std::uint32_t kPspStart = 0x0008u;
constexpr std::uint32_t kPspCross = 0x4000u;

std::uint32_t read_le32(const std::uint8_t *p) noexcept {
    std::uint32_t v = 0u;
    std::memcpy(&v, p, 4u);
    return v;
}

bool is_real_tbb_name(const std::uint8_t *body, std::uint32_t body_sz, std::uint32_t base_ptr,
                      std::uint32_t str_base, std::uint32_t ptr_val) noexcept {
    if (ptr_val < str_base) return false;
    const std::uint32_t rel = ptr_val - base_ptr;
    if (rel >= body_sz) return false;
    const std::uint8_t *s = body + rel;
    if (s[0] == 0u) return false;
    // Unused slots use UTF-8 fullwidth 'B' (EF BC A2).
    if (rel + 3u <= body_sz && s[0] == 0xEFu && s[1] == 0xBCu && s[2] == 0xA2u &&
        (rel + 3u == body_sz || s[3] == 0u)) {
        return false;
    }
    return true;
}

bool patch_bh2000_buffer(psprecomp::GuestMemory &mem, std::uint32_t addr, std::uint32_t size,
                         std::uint32_t debug_money) noexcept {
    if (size < 64u) return false;
    std::uint8_t *raw = mem.raw_pointer(addr, size);
    if (raw == nullptr) return false;
    const std::uint32_t ver = read_le32(raw + 0u);
    const std::uint32_t num_sec = read_le32(raw + 8u);
    if (ver != 100u || num_sec == 0u || num_sec > 32u) return false;

    bool patched = false;
    std::uint32_t pos = 16u;
    for (std::uint32_t s = 0u; s < num_sec && pos + 32u <= size; ++s) {
        char sec_name[17]{};
        std::memcpy(sec_name, raw + pos, 16u);
        const std::uint32_t sz1 = read_le32(raw + pos + 16u);
        const std::uint32_t body_off = pos + 32u;
        if (body_off + sz1 > size) break;

        const std::string name(sec_name);
        if ((name == "main_db" || name == "beit_db" || name == "dougu_db") &&
            sz1 >= 32u && std::memcmp(raw + body_off + 4u, "151\0", 4u) == 0) {
            const std::uint8_t *body = raw + body_off;
            const std::uint32_t base_ptr = read_le32(body + 0u);
            const std::uint32_t ncols = read_le32(body + 16u);
            const std::uint32_t str_off = 20u + ncols * 16u;
            if (ncols > 0u && ncols < 128u && str_off + 4u <= sz1) {
                int col_name = -1, col_money = -1, col_getyear = -1;
                for (std::uint32_t c = 0u; c < ncols; ++c) {
                    char cn[13]{};
                    std::memcpy(cn, body + 20u + c * 16u + 4u, 12u);
                    if (std::strcmp(cn, "name") == 0) col_name = static_cast<int>(c);
                    else if (std::strcmp(cn, "money") == 0) col_money = static_cast<int>(c);
                    else if (std::strcmp(cn, "getyear") == 0) col_getyear = static_cast<int>(c);
                }
                const std::uint32_t str_sz = read_le32(body + str_off);
                const std::uint32_t str_base = base_ptr + str_off + 4u;
                const std::uint32_t data_hdr = (str_off + 4u + str_sz + 3u) & ~3u;
                if (data_hdr + 20u <= sz1) {
                    const std::uint32_t nrows = read_le32(body + data_hdr + 16u);
                    const std::uint32_t rows_off = data_hdr + 20u;
                    const std::uint32_t stride = ncols * 4u;
                    if (rows_off + nrows * stride <= sz1) {
                        if (name == "main_db" && nrows > 0u && col_money >= 0) {
                            const std::uint32_t cell = addr + body_off + rows_off + static_cast<std::uint32_t>(col_money) * 4u;
                            mem.store32(cell, debug_money);
                            patched = true;
                        } else if ((name == "beit_db" || name == "dougu_db") && col_name >= 0 && col_getyear >= 0) {
                            for (std::uint32_t r = 0u; r < nrows; ++r) {
                                const std::uint32_t rbase = rows_off + r * stride;
                                const std::uint32_t nptr = read_le32(body + rbase + static_cast<std::uint32_t>(col_name) * 4u);
                                const std::uint32_t gy = read_le32(body + rbase + static_cast<std::uint32_t>(col_getyear) * 4u);
                                if (gy == 0u && is_real_tbb_name(body, sz1, base_ptr, str_base, nptr)) {
                                    mem.store32(addr + body_off + rbase + static_cast<std::uint32_t>(col_getyear) * 4u,
                                                20260101u);
                                    patched = true;
                                }
                            }
                        }
                    }
                }
            }
        }
        pos = (body_off + sz1 + 15u) & ~15u;
    }
    return patched;
}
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
    // Pulse Cross only after frame 860 (when "PRESS X TO SKIP" appears on the autosave cat screen),
    // stopping cleanly on the white WTF "Press start button" title screen at ~1020.
    if (intro_frame_counter_ >= 860) {
        const int phase = intro_frame_counter_ % 24;
        if (phase == 10 || phase == 11) {
            injected_buttons = kPspCross;
        }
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
    bool patched = patch_bh2000_buffer(mem, savedata_addr_, savedata_size_, save_offsets_.debug_money_value);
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
