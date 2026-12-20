// SPDX-License-Identifier: MIT

#include "wtf_hooks.hpp"

#include <cstring>
#include <iostream>
#include <string>

namespace hell2k {

namespace {
constexpr std::uint32_t kPspUp = 0x0010u;
constexpr std::uint32_t kPspRight = 0x0020u;
constexpr std::uint32_t kPspDown = 0x0040u;
constexpr std::uint32_t kPspLeft = 0x0080u;
constexpr std::uint32_t kPspCircle = 0x2000u;
constexpr std::uint32_t kPspCross = 0x4000u;

constexpr std::uint32_t kKonamiSeq[10] = {
    kPspUp, kPspUp, kPspDown, kPspDown, kPspLeft, kPspRight, kPspLeft, kPspRight, kPspCircle, kPspCross,
};
constexpr const char *kDebugWord = "debugpower";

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

bool WtfHooks::filter_system_menu_input(const psprecomp::GuestMemory &mem, std::uint32_t &buttons) noexcept {
    if (!config_.simplify_system_menu) return false;
    if (!mem.contains(kStartMenuAddress, 72u)) return false;
    // StartMenu layout (ULUS-10172 v1.01):
    //   +52 u8  is_open, +56 u32 model_ptr (+112 anim: 6=Save, 7=Erase, 8=Change Profile, 9=Auto Save),
    //   +64 u8  in_system_submenu, +65 u8 in_autosave_submenu.
    if (mem.load8(kStartMenuAddress + 52u) != 1u || mem.load8(kStartMenuAddress + 64u) != 1u) {
        sys_menu_pulse_ = 0;
        return false;
    }
    const std::uint32_t model_ptr = mem.load32(kStartMenuAddress + 56u);
    if (model_ptr == 0u || !mem.contains(model_ptr + 112u, 4u)) return false;
    const std::uint32_t anim = mem.load32(model_ptr + 112u);

    // Block Up/Down so the user cannot move off Change Profile onto Save / Erase / Auto Save.
    buttons &= ~(kPspUp | kPspDown);
    if (anim == 6u || anim == 7u) {
        // Auto-step cursor down onto Change Profile (anim 8); block Cross until landed.
        buttons &= ~kPspCross;
        if ((++sys_menu_pulse_ & 1) != 0) buttons |= kPspDown;
        return true;
    }
    if (anim == 9u) {
        buttons &= ~kPspCross;
        if ((++sys_menu_pulse_ & 1) != 0) buttons |= kPspUp;
        return true;
    }
    sys_menu_pulse_ = 0;
    return anim == 8u;
}

// Erases a pixel rectangle (sets 4-bit CLUT nibble to 0 = transparent) inside a PSP-swizzled
// 152x80 4bpp texture (stride = 80 bytes = 5 16x8 blocks per row).
void clear_swizzled_4bpp_rect(std::uint8_t *pixels, int x0, int y0, int x1, int y1) noexcept {
    constexpr int kBlocksPerRow = 5; // stride 80 / 16
    for (int y = y0; y < y1; ++y) {
        const int by = y / 8;
        const int ly = y % 8;
        for (int x = x0; x < x1; ++x) {
            const int bx = (x / 2) / 16;
            const int lx = (x / 2) % 16;
            std::uint8_t &byte = pixels[(by * kBlocksPerRow + bx) * 128 + ly * 16 + lx];
            if ((x & 1) != 0) byte &= 0x0Fu;
            else byte &= 0xF0u;
        }
    }
}

// Finds the live 152x80 4bpp swizzled Start Menu texture (m99_tx010_001_start) in VRAM or RAM
// via its 64-byte FNV-1a fingerprint and blanks out the unused single-slot labels ("Auto Save",
// "Save", "Erase Data") to transparent (CLUT index 0).
bool mask_start_menu_texture(psprecomp::GuestMemory &mem) noexcept {
    constexpr std::uint64_t kStartTexHeadHash = 0x85F180594DF5F514ull;
    constexpr std::uint32_t kPixSize = 80u * 80u;
    auto scan_region = [&](std::uint32_t start, std::uint32_t size) -> bool {
        std::uint8_t *base = mem.raw_pointer(start, size);
        if (!base || size < kPixSize) return false;
        const std::uint32_t limit = size - kPixSize;
        bool patched = false;
        for (std::uint32_t off = 0u; off <= limit; off += 16u) {
            std::uint64_t h = 14695981039346656037ull;
            const std::uint8_t *p = base + off;
            for (std::uint32_t i = 0u; i < 64u; ++i) {
                h ^= p[i];
                h *= 1099511628211ull;
            }
            if (h != kStartTexHeadHash) continue;
            clear_swizzled_4bpp_rect(base + off, 40, 0, 124, 8);   // "Auto Save"
            clear_swizzled_4bpp_rect(base + off, 59, 45, 97, 53);  // "Save"
            clear_swizzled_4bpp_rect(base + off, 0, 54, 90, 62);   // "Erase Data"
            patched = true;
        }
        return patched;
    };
    const bool vram_hit = scan_region(0x04000000u, 0x00200000u);
    const bool ram_hit = scan_region(0x08B00000u, 0x01400000u);
    return vram_hit || ram_hit;
}

bool WtfHooks::step_system_menu_shortcut(psprecomp::GuestMemory &mem) noexcept {
    if (!config_.simplify_system_menu) return false;
    if (!mem.contains(kStartMenuAddress, 72u)) return false;
    if (!masked_start_tex_ && mem.load32(kStartMenuAddress + 56u) != 0u) {
        masked_start_tex_ = mask_start_menu_texture(mem);
    }
    if (mem.load8(kStartMenuAddress + 52u) != 1u || mem.load8(kStartMenuAddress + 64u) != 1u) return false;
    // Safety guard: never allow Save (5), Erase Data (6), or Auto Save submenu (+65) to trigger.
    bool clamped = false;
    const std::uint32_t pending = mem.load32(kStartMenuAddress + 4u);
    if (pending == 5u || pending == 6u) {
        mem.store32(kStartMenuAddress + 4u, 0u);
        clamped = true;
    }
    const std::uint32_t res = mem.load32(kStartMenuAddress + 0u);
    if (res == 5u || res == 6u) {
        mem.store32(kStartMenuAddress + 0u, 0u);
        clamped = true;
    }
    if (mem.load8(kStartMenuAddress + 65u) != 0u) {
        mem.store8(kStartMenuAddress + 65u, 0u);
        clamped = true;
    }
    return clamped;
}

bool WtfHooks::feed_konami_buttons(std::uint32_t user_buttons, bool in_main_menu) noexcept {
    const std::uint32_t pressed = user_buttons & ~prev_konami_buttons_;
    prev_konami_buttons_ = user_buttons;
    if (!in_main_menu) {
        konami_pos_ = 0u;
        return false;
    }
    constexpr std::uint32_t kTrackedMask = kPspUp | kPspDown | kPspLeft | kPspRight | kPspCircle | kPspCross;
    const std::uint32_t relevant = pressed & kTrackedMask;
    if (relevant == 0u) return false;
    if (relevant == kKonamiSeq[konami_pos_]) {
        ++konami_pos_;
        if (konami_pos_ >= 10u) {
            konami_pos_ = 0u;
            return true;
        }
        return false;
    }
    konami_pos_ = (relevant == kKonamiSeq[0]) ? 1u : 0u;
    return false;
}

bool WtfHooks::feed_debug_char(char ch, bool in_main_menu) noexcept {
    if (!in_main_menu) {
        debug_word_pos_ = 0u;
        return false;
    }
    if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
    if (ch < 'a' || ch > 'z') return false;
    if (ch == kDebugWord[debug_word_pos_]) {
        ++debug_word_pos_;
        if (kDebugWord[debug_word_pos_] == '\0') {
            debug_word_pos_ = 0u;
            return true;
        }
        return false;
    }
    debug_word_pos_ = (ch == kDebugWord[0]) ? 1u : 0u;
    return false;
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

const std::string &WtfHooks::detect_active_overlay_id(const psprecomp::GuestMemory &mem) noexcept {
    const std::uint64_t h = active_overlay_hash(mem);
    if (h == last_overlay_hash_) return active_overlay_id_;
    last_overlay_hash_ = h;
    active_overlay_id_.clear();
    if (h == 0u) return active_overlay_id_;

    // All 50 ULUS-10172 overlays embed ASCII identifiers like "hl_b70_" or "game/b04/" in .rodata.
    constexpr std::uint32_t kScanBytes = 88u * 1024u;
    const std::uint8_t *raw = mem.raw_pointer(kOverlayBaseAddress, kScanBytes);
    if (raw == nullptr) return active_overlay_id_;
    auto is_digit = [](std::uint8_t c) { return c >= '0' && c <= '9'; };
    for (std::uint32_t i = 0u; i + 8u < kScanBytes; ++i) {
        if (raw[i] == 'h' && raw[i + 1u] == 'l' && raw[i + 2u] == '_' && raw[i + 3u] == 'b' &&
            is_digit(raw[i + 4u]) && is_digit(raw[i + 5u]) && raw[i + 6u] == '_') {
            active_overlay_id_.assign(reinterpret_cast<const char *>(raw + i + 3u), 3u);
            return active_overlay_id_;
        }
        if (raw[i] == 'g' && raw[i + 1u] == 'a' && raw[i + 2u] == 'm' && raw[i + 3u] == 'e' &&
            raw[i + 4u] == '/' && raw[i + 5u] == 'b' && is_digit(raw[i + 6u]) && is_digit(raw[i + 7u]) &&
            raw[i + 8u] == '/') {
            active_overlay_id_.assign(reinterpret_cast<const char *>(raw + i + 5u), 3u);
            return active_overlay_id_;
        }
    }
    return active_overlay_id_;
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
