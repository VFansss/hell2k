// SPDX-License-Identifier: MIT

#include "wtf_hooks.hpp"
#include "kernel.hpp"
#include "psprecomp/runtime.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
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

bool patch_tbb_table(psprecomp::GuestMemory &mem, std::uint32_t table_addr, std::uint32_t max_bytes,
                     std::uint32_t debug_money, bool require_known_schema) noexcept {
    if (max_bytes < 48u) return false;
    const std::uint8_t *body = mem.raw_pointer(table_addr, max_bytes);
    if (body == nullptr || std::memcmp(body + 4u, "151\0", 4u) != 0) return false;
    const std::uint32_t base_ptr = read_le32(body + 0u);
    const std::uint32_t ncols = read_le32(body + 16u);
    if (ncols < 2u || ncols > 64u) return false;
    const std::uint32_t str_off = 20u + ncols * 16u;
    if (str_off + 4u > max_bytes) return false;

    int col_name = -1, col_money = -1, col_getyear = -1;
    for (std::uint32_t c = 0u; c < ncols; ++c) {
        char cn[13]{};
        std::memcpy(cn, body + 20u + c * 16u + 4u, 12u);
        if (std::strcmp(cn, "name") == 0) col_name = static_cast<int>(c);
        else if (std::strcmp(cn, "money") == 0) col_money = static_cast<int>(c);
        else if (std::strcmp(cn, "getyear") == 0) col_getyear = static_cast<int>(c);
    }
    if (col_money < 0 && !(col_name >= 0 && col_getyear >= 0)) return false;

    const std::uint32_t str_sz = read_le32(body + str_off);
    if (str_sz > 256u * 1024u) return false;
    const std::uint32_t str_base = base_ptr + str_off + 4u;
    const std::uint32_t data_hdr = (str_off + 4u + str_sz + 3u) & ~3u;
    if (data_hdr + 20u > max_bytes) return false;
    const std::uint32_t nrows = read_le32(body + data_hdr + 16u);
    if (nrows == 0u || nrows > 256u) return false;
    const std::uint32_t rows_off = data_hdr + 20u;
    const std::uint32_t stride = ncols * 4u;
    if (rows_off + nrows * stride > max_bytes) return false;

    bool patched = false;
    if (col_money >= 0 && (!require_known_schema || nrows <= 4u)) {
        const std::uint32_t cell = table_addr + rows_off + static_cast<std::uint32_t>(col_money) * 4u;
        mem.store32(cell, debug_money);
        patched = true;
    }
    if (col_name >= 0 && col_getyear >= 0 && (!require_known_schema || (nrows >= 8u && nrows <= 128u))) {
        for (std::uint32_t r = 0u; r < nrows; ++r) {
            const std::uint32_t rbase = rows_off + r * stride;
            const std::uint32_t nptr = read_le32(body + rbase + static_cast<std::uint32_t>(col_name) * 4u);
            const std::uint32_t gy = read_le32(body + rbase + static_cast<std::uint32_t>(col_getyear) * 4u);
            if (gy == 0u && is_real_tbb_name(body, max_bytes, base_ptr, str_base, nptr)) {
                mem.store32(table_addr + rbase + static_cast<std::uint32_t>(col_getyear) * 4u, 20260101u);
                patched = true;
            }
        }
    }
    return patched;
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
        if (name == "main_db" || name == "beit_db" || name == "dougu_db") {
            patched |= patch_tbb_table(mem, addr + body_off, sz1, debug_money, false);
        }
        pos = (body_off + sz1 + 15u) & ~15u;
    }
    return patched;
}

bool patch_live_ram_tbb_tables(psprecomp::GuestMemory &mem, std::uint32_t debug_money) noexcept {
    constexpr std::uint32_t kStart = 0x08A00000u;
    constexpr std::uint32_t kSize = 0x01500000u; // up to 0x09F00000 (below overlay region)
    const std::uint8_t *base = mem.raw_pointer(kStart, kSize);
    if (base == nullptr) return false;
    bool patched = false;
    for (std::uint32_t off = 4u; off + 44u < kSize; off += 4u) {
        if (base[off] == '1' && base[off + 1u] == '5' && base[off + 2u] == '1' && base[off + 3u] == '\0') {
            const std::uint32_t table_off = off - 4u;
            const std::uint32_t avail = std::min<std::uint32_t>(kSize - table_off, 128u * 1024u);
            patched |= patch_tbb_table(mem, kStart + table_off, avail, debug_money, true);
        }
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

// Clean-room 5x7 bitmap font (each row is a 5-bit mask, bit 4 = leftmost pixel).
std::array<std::uint8_t, 7> glyph5x7(char c) noexcept {
    switch (c) {
    case 'A': return {0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11};
    case 'C': return {0x0E, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0E};
    case 'D': return {0x1E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x1E};
    case 'E': return {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F};
    case 'F': return {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x10};
    case 'G': return {0x0E, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0F};
    case 'H': return {0x11, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11};
    case 'I': return {0x0E, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E};
    case 'K': return {0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11};
    case 'L': return {0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F};
    case 'N': return {0x11, 0x19, 0x15, 0x13, 0x11, 0x11, 0x11};
    case 'O': return {0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E};
    case 'P': return {0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10, 0x10};
    case 'R': return {0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11};
    case 'S': return {0x0F, 0x10, 0x10, 0x0E, 0x01, 0x01, 0x1E};
    case 'T': return {0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04};
    case 'U': return {0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E};
    case 'V': return {0x11, 0x11, 0x11, 0x11, 0x11, 0x0A, 0x04};
    case 'X': return {0x11, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x11};
    case 'Y': return {0x11, 0x11, 0x0A, 0x04, 0x04, 0x04, 0x04};
    case 'd': return {0x01, 0x01, 0x0F, 0x11, 0x11, 0x11, 0x0F};
    case 'e': return {0x00, 0x00, 0x0E, 0x11, 0x1F, 0x10, 0x0F};
    case 'i': return {0x04, 0x00, 0x0C, 0x04, 0x04, 0x04, 0x0E};
    case 'l': return {0x0C, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E};
    case 'm': return {0x00, 0x00, 0x1A, 0x15, 0x15, 0x15, 0x15};
    case 'n': return {0x00, 0x00, 0x1E, 0x11, 0x11, 0x11, 0x11};
    case 'o': return {0x00, 0x00, 0x0E, 0x11, 0x11, 0x11, 0x0E};
    case 'p': return {0x00, 0x00, 0x1E, 0x11, 0x11, 0x1E, 0x10};
    case 't': return {0x04, 0x04, 0x0F, 0x04, 0x04, 0x04, 0x03};
    case 'y': return {0x00, 0x00, 0x11, 0x11, 0x11, 0x0F, 0x1E};
    case '1': return {0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E};
    case '2': return {0x0E, 0x11, 0x01, 0x06, 0x08, 0x10, 0x1F};
    case '3': return {0x1E, 0x01, 0x01, 0x0E, 0x01, 0x01, 0x1E};
    case '4': return {0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02};
    case ':': return {0x00, 0x04, 0x04, 0x00, 0x04, 0x04, 0x00};
    case '.': return {0x00, 0x00, 0x00, 0x00, 0x00, 0x06, 0x06};
    default:  return {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
    }
}

void set_swizzled_4bpp_pixel(std::uint8_t *pixels, int x, int y, std::uint8_t ci) noexcept {
    if (x < 0 || x >= 152 || y < 0 || y >= 80) return;
    constexpr int kBlocksPerRow = 5; // stride 80 / 16
    const int by = y / 8, ly = y % 8;
    const int bx = (x / 2) / 16, lx = (x / 2) % 16;
    std::uint8_t &byte = pixels[(by * kBlocksPerRow + bx) * 128 + ly * 16 + lx];
    if ((x & 1) != 0) byte = static_cast<std::uint8_t>((byte & 0x0Fu) | ((ci & 0x0Fu) << 4u));
    else byte = static_cast<std::uint8_t>((byte & 0xF0u) | (ci & 0x0Fu));
}

void draw_text_swizzled_4bpp(std::uint8_t *pixels, int x0, int y0, const char *text, std::uint8_t ci) noexcept {
    int cx = x0;
    for (const char *p = text; *p != '\0'; ++p) {
        if (*p == ' ') {
            cx += 3;
            continue;
        }
        if (*p == ':') {
            set_swizzled_4bpp_pixel(pixels, cx + 1, y0 + 1, ci);
            set_swizzled_4bpp_pixel(pixels, cx + 1, y0 + 2, ci);
            set_swizzled_4bpp_pixel(pixels, cx + 1, y0 + 4, ci);
            set_swizzled_4bpp_pixel(pixels, cx + 1, y0 + 5, ci);
            cx += 3;
            continue;
        }
        const auto g = glyph5x7(*p);
        for (int row = 0; row < 7; ++row) {
            for (int col = 0; col < 5; ++col) {
                if ((g[static_cast<std::size_t>(row)] & (1u << (4 - col))) != 0u) {
                    set_swizzled_4bpp_pixel(pixels, cx + col, y0 + row, ci);
                }
            }
        }
        cx += 6;
    }
}

void clear_swizzled_4bpp_rect(std::uint8_t *pixels, int x0, int y0, int x1, int y1) noexcept {
    for (int y = y0; y < y1; ++y) {
        for (int x = x0; x < x1; ++x) {
            set_swizzled_4bpp_pixel(pixels, x, y, 0u);
        }
    }
}

void stamp_system_menu_labels(std::uint8_t *pixels, const WtfConfig &cfg) noexcept {
    clear_swizzled_4bpp_rect(pixels, 59, 45, 97, 53);  // Row 0 ("Save") -> "RES nX"
    clear_swizzled_4bpp_rect(pixels, 0, 54, 90, 62);   // Row 1 ("Erase Data") -> "SKIP INTRO: ON/OFF"
    clear_swizzled_4bpp_rect(pixels, 0, 63, 120, 72);  // Row 2 ("Change Profile") -> "SAVE SYNC"
    clear_swizzled_4bpp_rect(pixels, 40, 0, 124, 8);   // Row 3 ("Auto Save") -> "CHANGE PROFILE"

    char res_buf[16];
    std::snprintf(res_buf, sizeof(res_buf), "RES %dX", std::clamp(cfg.render_scale, 1, 4));
    draw_text_swizzled_4bpp(pixels, 60, 45, res_buf, 15u);
    draw_text_swizzled_4bpp(pixels, 1, 54, cfg.skip_intro ? "SKIP INTRO: ON" : "SKIP INTRO: OFF", 15u);
    draw_text_swizzled_4bpp(pixels, 1, 63, cfg.debug_mode ? "SAVE SYNC OFF" : "SAVE SYNC", 15u);
    draw_text_swizzled_4bpp(pixels, 42, 0, "CHANGE PROFILE", 15u);
}

// Finds all live copies of the 152x80 4bpp swizzled Start Menu texture (m99_tx010_001_start)
// in VRAM and RAM via its 64-byte FNV-1a fingerprint and stamps our custom System submenu labels.
std::vector<std::uint32_t> find_and_stamp_start_menu_texture(psprecomp::GuestMemory &mem,
                                                             const WtfConfig &cfg) noexcept {
    constexpr std::uint64_t kStartTexHeadHash = 0x85F180594DF5F514ull;
    constexpr std::uint32_t kPixSize = 80u * 80u;
    std::vector<std::uint32_t> found_addrs;
    auto scan_region = [&](std::uint32_t start, std::uint32_t size) {
        std::uint8_t *base = mem.raw_pointer(start, size);
        if (!base || size < kPixSize) return;
        const std::uint32_t limit = size - kPixSize;
        for (std::uint32_t off = 0u; off <= limit; off += 16u) {
            std::uint64_t h = 14695981039346656037ull;
            const std::uint8_t *p = base + off;
            for (std::uint32_t i = 0u; i < 64u; ++i) {
                h ^= p[i];
                h *= 1099511628211ull;
            }
            if (h != kStartTexHeadHash) continue;
            stamp_system_menu_labels(base + off, cfg);
            found_addrs.push_back(start + off);
        }
    };
    scan_region(0x04000000u, 0x00200000u);
    scan_region(0x08B00000u, 0x01400000u);
    return found_addrs;
}

bool WtfHooks::filter_system_menu_input(psprecomp::GuestMemory &mem, std::uint32_t &buttons) noexcept {
    if (!config_.simplify_system_menu) return false;
    if (!mem.contains(kStartMenuAddress, 72u)) return false;
    // StartMenu layout (ULUS-10172 v1.01):
    //   +52 u8  is_open, +56 u32 model_ptr (+112 anim: 6=RES, 7=SKIP, 8=Change Profile, 9=hidden),
    //   +64 u8  in_system_submenu, +65 u8 in_autosave_submenu.
    const std::uint32_t newly_pressed = buttons & ~prev_sys_buttons_;
    prev_sys_buttons_ = buttons;
    if (mem.load8(kStartMenuAddress + 52u) != 1u || mem.load8(kStartMenuAddress + 64u) != 1u) {
        sys_menu_pulse_ = 0;
        return false;
    }
    const std::uint32_t model_ptr = mem.load32(kStartMenuAddress + 56u);
    if (model_ptr == 0u || !mem.contains(model_ptr + 112u, 4u)) return false;
    const std::uint32_t anim = mem.load32(model_ptr + 112u);

    if (anim == 9u) {
        // Row 3 ("CHANGE PROFILE"): trigger native Change Profile (result 7 = CEditProfile)
        // without ever entering the PSP Auto Save submenu.
        sys_menu_pulse_ = 0;
        if ((newly_pressed & kPspCross) != 0u) {
            mem.store32(kStartMenuAddress + 4u, 7u);
            mem.store32(kStartMenuAddress + 0u, 7u);
            mem.store8(kStartMenuAddress + 64u, 0u);
            mem.store8(kStartMenuAddress + 65u, 0u);
        }
        buttons &= ~kPspCross;
        return true;
    }
    sys_menu_pulse_ = 0;
    if (anim == 8u) {
        // Row 2 ("SAVE SYNC"): intercept Cross to open cross-platform Memory Card Sync menu
        // instead of launching Change Profile, while keeping Up/Down navigation intact.
        if ((newly_pressed & kPspCross) != 0u && !config_.debug_mode) {
            save_sync_requested_ = true;
        }
        buttons &= ~kPspCross;
        return true;
    }
    if (anim == 6u || anim == 7u) {
        // Intercept Cross on Row 0 (RES) and Row 1 (SKIP) so Save / Erase Data never trigger.
        if ((newly_pressed & kPspCross) != 0u) {
            if (anim == 6u) {
                config_.render_scale = (config_.render_scale % 4) + 1;
            } else {
                config_.skip_intro = !config_.skip_intro;
            }
            for (std::uint32_t addr : start_tex_addrs_) {
                if (std::uint8_t *pix = mem.raw_pointer(addr, 80u * 80u)) {
                    stamp_system_menu_labels(pix, config_);
                }
            }
            config_changed_ = true;
        }
        buttons &= ~kPspCross;
        return true;
    }
    return false;
}

bool WtfHooks::step_system_menu_shortcut(psprecomp::GuestMemory &mem) noexcept {
    if (!config_.simplify_system_menu) return false;
    if (!mem.contains(kStartMenuAddress, 72u)) return false;
    if (!masked_start_tex_ && mem.load32(kStartMenuAddress + 56u) != 0u) {
        start_tex_addrs_ = find_and_stamp_start_menu_texture(mem, config_);
        masked_start_tex_ = !start_tex_addrs_.empty();
        stamped_debug_mode_ = config_.debug_mode;
    }
    if (masked_start_tex_ && stamped_debug_mode_ != config_.debug_mode) {
        for (std::uint32_t addr : start_tex_addrs_) {
            if (auto *pix = mem.raw_pointer(addr, 80u * 80u)) {
                stamp_system_menu_labels(pix, config_);
            }
        }
        stamped_debug_mode_ = config_.debug_mode;
        config_changed_ = true;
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

bool WtfHooks::install_unavailable_menu_hook(psprecomp::Runtime &runtime) {
    constexpr std::uint32_t kPressedQuerySlot = 0x08A091E0u;
    constexpr std::uint32_t kPressedQuery = 0x08950114u;
    constexpr std::uint32_t kMenuHook = 0x08800104u;
    auto &mem = runtime.memory();
    if (mem.load32(kPressedQuerySlot) != kPressedQuery ||
        mem.load32(0x089AFC7Cu) != 0x5040002Bu ||
        mem.load32(0x089AFF38u) != 0x50400029u ||
        mem.load32(0x089D1138u) != 0x10400003u) {
        return false;
    }

    // Replace the virtual call target, which both the interpreter and generated code read from RAM.
    runtime.register_function(kMenuHook, +[](psprecomp::Runtime &rt, psprecomp::AllegrexContext &ctx) {
        rt.invoke_import("hell2k.wtf", kMenuHook, ctx);
    }, "wtf_unavailable_menu");
    runtime.register_hle("hell2k.wtf", kMenuHook, [this](psprecomp::Runtime &rt, psprecomp::AllegrexContext &ctx) {
        const auto &memory = rt.memory();
        const auto caller = ctx.gpr[31];
        const bool blocked = ctx.gpr[5] == kPspCross &&
            (caller == 0x089AFC7Cu || caller == 0x089AFF38u ||
             (caller == 0x089D1138u && memory.load32(0x08A0216Cu) == 2u));
        if (!blocked) {
            ctx.pc = kPressedQuery;
            return;
        }

        const auto pad = ctx.gpr[4];
        // The original Cross query requires enabled input, a new press, and no held press.
        if ((memory.load32(pad + 8u) & 0x10000u) == 0u &&
            (memory.load16(pad + 24u) & kPspCross) == 0u &&
            (memory.load16(pad + 20u) & kPspCross) != 0u) {
            unavailable_requested_ = true;
        }
        ctx.gpr[2] = 0u;
        ctx.pc = caller;
    });
    mem.store32(kPressedQuerySlot, kMenuHook);
    return true;
}

bool WtfHooks::step_unavailable_banner(pspweb::Kernel &kernel, std::vector<std::uint8_t> &rgba,
                                       int &width, int &height) {
    constexpr int kDuration = 150;
    if (unavailable_requested_) {
        unavailable_requested_ = false;
        kernel.play_host_sound(unavailable_sound_);
        unavailable_frames_ = kDuration;
    }
    if (unavailable_frames_ == 0) return false;
    const int tick = kDuration - unavailable_frames_--;
    width = 480;
    height = 272;
    rgba.assign(static_cast<std::size_t>(width * height * 4), 0);

    const int face_w = unavailable_face_width_;
    const int travel = std::min({tick * 8, (kDuration - tick) * 8, face_w});
    for (int y = 0; y < unavailable_face_height_; ++y) {
        const auto src = static_cast<std::size_t>(y * face_w * 4);
        const auto dst = static_cast<std::size_t>((y * width + width - travel) * 4);
        std::copy_n(unavailable_face_.data() + src, travel * 4, rgba.data() + dst);
    }

    constexpr char kMessage[] = "Not implemented yet";
    constexpr int kTextWidth = (sizeof(kMessage) - 1) * 6 - 1;
    constexpr int kTextX = (480 - kTextWidth) / 2;
    constexpr int kTextY = 208;
    auto pixel = [&](int x, int y, const std::array<std::uint8_t, 4> &color) {
        std::copy(color.begin(), color.end(), rgba.begin() + (y * width + x) * 4);
    };
    for (int y = kTextY - 7; y < kTextY + 14; ++y) {
        for (int x = kTextX - 12; x < kTextX + kTextWidth + 12; ++x) {
            const bool edge = y == kTextY - 7 || y == kTextY + 13 ||
                x == kTextX - 12 || x == kTextX + kTextWidth + 11;
            pixel(x, y, edge ? std::array<std::uint8_t, 4>{240, 244, 255, 255}
                             : std::array<std::uint8_t, 4>{14, 18, 34, 245});
        }
    }
    for (int i = 0; kMessage[i] != '\0'; ++i) {
        const auto glyph = glyph5x7(kMessage[i]);
        for (int row = 0; row < 7; ++row) {
            for (int col = 0; col < 5; ++col) {
                if ((glyph[row] & (1u << (4 - col))) != 0u)
                    pixel(kTextX + i * 6 + col, kTextY + row, {245, 248, 255, 255});
            }
        }
    }
    return true;
}

void WtfHooks::composite_banner(std::uint8_t *frame, const std::uint8_t *banner, int height) noexcept {
    for (int i = 0; i < 480 * height * 4; i += 4) {
        const int alpha = banner[i + 3];
        for (int c = 0; c < 3; ++c)
            frame[i + c] = static_cast<std::uint8_t>((banner[i + c] * alpha + frame[i + c] * (255 - alpha)) / 255);
    }
}

void WtfHooks::render_savedata_banner(int tick, std::vector<std::uint8_t> &rgba_out, int &w_out, int &h_out) {
    constexpr int kW = 480;
    constexpr int kH = 22;
    w_out = kW;
    h_out = kH;
    rgba_out.resize(static_cast<std::size_t>(kW * kH * 4));
    auto put_px = [&](int x, int y, std::uint8_t r, std::uint8_t g, std::uint8_t b, std::uint8_t a) {
        if (x < 0 || x >= kW || y < 0 || y >= kH) return;
        const std::size_t idx = static_cast<std::size_t>((y * kW + x) * 4);
        rgba_out[idx + 0] = r;
        rgba_out[idx + 1] = g;
        rgba_out[idx + 2] = b;
        rgba_out[idx + 3] = a;
    };
    // Authentic WTF-style dark top bar with crisp white bottom rule.
    for (int y = 0; y < kH; ++y) {
        for (int x = 0; x < kW; ++x) {
            if (y == kH - 1) put_px(x, y, 240, 244, 255, 255);
            else if (y == kH - 2) put_px(x, y, 42, 64, 150, 245);
            else put_px(x, y, 14, 18, 34, 232);
        }
    }
    // Pulsing LED-green status square on the left.
    const bool pulse = ((tick / 15) & 1) == 0;
    for (int y = 7; y < 13; ++y) {
        for (int x = 14; x < 20; ++x) {
            put_px(x, y, pulse ? 90 : 40, pulse ? 245 : 140, pulse ? 120 : 65, 255);
        }
    }
    const int dots = (tick / 18) % 4;
    std::string label = "READING SAVEDATA";
    for (int i = 0; i < dots; ++i) label.push_back('.');
    int cx = 28;
    for (char ch : label) {
        const auto g = glyph5x7(ch);
        for (int row = 0; row < 7; ++row) {
            for (int col = 0; col < 5; ++col) {
                if ((g[static_cast<std::size_t>(row)] & (1u << (4 - col))) != 0u) {
                    put_px(cx + col, 7 + row, 245, 248, 255, 255);
                }
            }
        }
        cx += 6;
    }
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
    if (!config_.debug_mode) return false;
    bool patched = patch_live_ram_tbb_tables(mem, save_offsets_.debug_money_value);
    if (savedata_addr_ == 0u || savedata_size_ == 0u) return patched;
    patched |= patch_bh2000_buffer(mem, savedata_addr_, savedata_size_, save_offsets_.debug_money_value);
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
