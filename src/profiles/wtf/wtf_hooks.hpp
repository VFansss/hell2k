// SPDX-License-Identifier: MIT
// Mode-agnostic RAM, SaveData & Improvement hook bridge for WTF: Work Time Fun (ULUS-10172 / hell2k).
// Keeps all game-specific enhancements isolated from recompiled code and generic PSPRecomp host layers.
// Works identically in both Zero-Build Pure Interpreter and Static Recomp AOT modes.

#pragma once

#include "psprecomp/guest_memory.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace psprecomp { class Runtime; }
namespace pspweb { class Kernel; }

namespace hell2k {

inline constexpr std::uint32_t kOverlayBaseAddress = 0x09F19200u;
// Static StartMenu instance inside ULUS-10172 v1.01 GameSingleton (0x09DF6760 + 0x000D17F4).
inline constexpr std::uint32_t kStartMenuAddress = 0x09EC7F54u;

struct WtfConfig {
    bool skip_intro = false;
    bool debug_mode = false;
    bool show_fps = true;
    bool simplify_system_menu = true;
    bool allow_fullscreen = false; // true on Desktop only; hidden on Android & Web
    bool fullscreen = false;
    int render_scale = 1;
};

// Offsets inside the live ULUS10172 SaveData buffer (0 = unmapped/disabled).
struct WtfSaveOffsets {
    std::uint32_t money_offset = 0u;
    std::uint32_t jobs_unlock_offset = 0u;
    std::uint32_t jobs_unlock_bytes = 0u;
    std::uint32_t tools_unlock_offset = 0u;
    std::uint32_t tools_unlock_bytes = 0u;
    std::uint32_t debug_money_value = 999999u;
};

class WtfHooks {
public:
    // Calibrated on ULUS-10172 v1.01: D3 (0..380) + Sony (380..750) + autosave cat (750..950) -> white WTF title (~1020).
    static constexpr int kIntroSkipFrames = 1020;

    void set_config(const WtfConfig &cfg) noexcept {
        config_ = cfg;
        intro_frames_remaining_ = cfg.skip_intro ? kIntroSkipFrames : 0;
        intro_frame_counter_ = 0;
    }
    // For a game already running: turning it off stops a skip in progress, turning it on waits for the next start.
    void set_skip_intro(bool enabled) noexcept {
        config_.skip_intro = enabled;
        if (!enabled) intro_frames_remaining_ = 0;
    }
    void set_debug_mode(bool enabled) noexcept { config_.debug_mode = enabled; }
    [[nodiscard]] const WtfConfig &config() const noexcept { return config_; }

    void set_save_offsets(const WtfSaveOffsets &offsets) noexcept { save_offsets_ = offsets; }
    [[nodiscard]] const WtfSaveOffsets &save_offsets() const noexcept { return save_offsets_; }

    void set_daily_seed(std::optional<std::uint32_t> seed) noexcept { daily_seed_ = seed; }
    [[nodiscard]] std::optional<std::uint32_t> daily_seed() const noexcept { return daily_seed_; }

    // Returns true while turbo-skipping the initial logo sequence.
    // Pulses Start/Cross periodically and stops early if the user presses any button.
    bool step_intro_skip(std::uint32_t user_buttons, std::uint32_t &injected_buttons) noexcept;
    [[nodiscard]] bool is_skipping_intro() const noexcept { return intro_frames_remaining_ > 0; }

    // Called cleanly by generic host savedata HLE whenever ULUS10172 loads/saves.
    void on_savedata_access(psprecomp::GuestMemory &mem, std::uint32_t addr, std::uint32_t size, bool is_load) noexcept;

    // Single-slot UX + custom System submenu options:
    //   Row 0 (anim 6): RES 1X..4X (cycles render scale live)
    //   Row 1 (anim 7): SKIP: OFF / ON (toggles skip_intro live)
    //   Row 2 (anim 8): SAVE SYNC (disabled in debug mode)
    //   Row 3 (anim 9): Change Profile (native Enter Profile screen)
    bool filter_system_menu_input(psprecomp::GuestMemory &mem, std::uint32_t &buttons) noexcept;
    bool step_system_menu_shortcut(psprecomp::GuestMemory &mem) noexcept;
    // Blocks unsupported menu confirmations in ULUS-10172 v1.01.
    bool install_unavailable_menu_hook(psprecomp::Runtime &runtime);
    void load_unavailable_feedback(pspweb::Kernel &kernel);
    bool step_unavailable_banner(pspweb::Kernel &kernel, std::vector<std::uint8_t> &rgba,
                                 int &width, int &height);
    static void composite_banner(std::uint8_t *frame, const std::uint8_t *banner, int height) noexcept;
    bool consume_config_changed() noexcept {
        const bool c = config_changed_;
        config_changed_ = false;
        return c;
    }
    bool consume_save_sync_requested() noexcept {
        const bool r = save_sync_requested_ && !config_.debug_mode;
        save_sync_requested_ = false;
        return r;
    }

    // Renders a clean-room WTF-styled top bar ("READING SAVEDATA...") into an RGBA8888 buffer.
    static void render_savedata_banner(int tick, std::vector<std::uint8_t> &rgba_out, int &w_out, int &h_out);

    // Secret Debug Mode triggers (active in main menu / HOME when no minigame overlay is loaded):
    // - Konami code on pad/keyboard: Up, Up, Down, Down, Left, Right, Left, Right, Circle, Cross
    // - Typing "debugpower" on desktop keyboard
    bool feed_konami_buttons(std::uint32_t user_buttons, bool in_main_menu) noexcept;
    bool feed_debug_char(char ch, bool in_main_menu) noexcept;

    // Applies debug money & unlock-all patches to the tracked SaveData buffer when debug_mode is on.
    bool apply_debug_patches(psprecomp::GuestMemory &mem) noexcept;

    [[nodiscard]] std::uint32_t savedata_addr() const noexcept { return savedata_addr_; }
    [[nodiscard]] std::uint32_t savedata_size() const noexcept { return savedata_size_; }

    // Computes FNV-1a 64-bit fingerprint of the currently loaded minigame overlay at 0x09F19200.
    // Returns 0 if no overlay code is present (e.g. main menu / zeroed region).
    [[nodiscard]] std::uint64_t active_overlay_hash(const psprecomp::GuestMemory &mem) const noexcept;

    // Detects the active minigame/tool overlay ID (e.g. "b70" for Eye Spy, "b04" for Pendemonium,
    // or "" in main menu) by scanning the loaded overlay region only when its fingerprint changes.
    [[nodiscard]] const std::string &detect_active_overlay_id(const psprecomp::GuestMemory &mem) noexcept;

    [[nodiscard]] std::optional<std::uint32_t> read_u32(const psprecomp::GuestMemory &mem, std::uint32_t addr) const noexcept;
    bool write_u32(psprecomp::GuestMemory &mem, std::uint32_t addr, std::uint32_t value) const noexcept;

private:
    WtfConfig config_{};
    WtfSaveOffsets save_offsets_{};
    std::optional<std::uint32_t> daily_seed_;
    int intro_frames_remaining_{0};
    int intro_frame_counter_{0};
    int sys_menu_pulse_{0};
    bool masked_start_tex_{false};
    bool config_changed_{false};
    bool save_sync_requested_{false};
    bool unavailable_requested_{false};
    int unavailable_frames_{0};
    int unavailable_face_width_{0};
    int unavailable_face_height_{0};
    std::vector<std::uint8_t> unavailable_face_;
    std::vector<std::int16_t> unavailable_sound_;
    bool stamped_debug_mode_{false};
    std::vector<std::uint32_t> start_tex_addrs_;
    std::uint32_t prev_sys_buttons_{0u};
    std::uint32_t prev_konami_buttons_{0u};
    std::size_t konami_pos_{0u};
    std::size_t debug_word_pos_{0u};
    std::uint32_t savedata_addr_{0u};
    std::uint32_t savedata_size_{0u};
    std::uint64_t last_overlay_hash_{0u};
    std::string active_overlay_id_;
};

} // namespace hell2k
