// SPDX-License-Identifier: MIT
// In-game 480x272 RGBA8888 overlay UI for Memory Card Sync on SDL3 Desktop.
// Streamlined linear UX with full Gamepad + Keyboard navigation (including 6-slot code picker).

#pragma once

#include "memory_card_sync.hpp"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace hell2k {

class MemoryCardOverlay {
public:
    static constexpr int kWidth = 480;
    static constexpr int kHeight = 272;

    void open(MemoryCardController &ctrl);
    void close(MemoryCardController &ctrl);
    [[nodiscard]] bool is_open() const noexcept { return open_; }

    // Handles keyboard & gamepad actions when the overlay is open.
    void on_char(char ch, MemoryCardController &ctrl);
    void on_backspace();
    void on_confirm(MemoryCardController &ctrl);
    void on_cancel(MemoryCardController &ctrl);
    void on_move(int delta, MemoryCardController &ctrl);
    void on_horiz(int delta, MemoryCardController &ctrl);
    bool on_apply(MemoryCardController &ctrl);

    // Feeds PSP pad/arrow state (rising edges) when the overlay is open.
    void step_buttons(std::uint32_t buttons, MemoryCardController &ctrl);

    // Renders the 480x272 RGBA8888 overlay frame.
    void render(const MemoryCardSnapshot &snap, std::vector<std::uint8_t> &rgba_out) const;

private:
    enum class UiStage {
        kHome,
        kDevices,
        kPair,
    };

    struct ActionItem {
        std::string label;
        bool enabled = true;
        bool danger = false;
        int kind = 0; // internal action ID
        std::string arg;
    };

    [[nodiscard]] bool is_in_pair_picker(const MemoryCardSnapshot &snap) const noexcept;
    [[nodiscard]] std::string current_code_string() const;
    [[nodiscard]] bool code_complete() const noexcept;
    void cycle_slot_char(int delta);
    std::vector<ActionItem> build_items(const MemoryCardSnapshot &snap) const;

    bool open_ = false;
    UiStage stage_ = UiStage::kHome;
    bool confirm_recv_ = false;
    bool confirm_restore_ = false;
    int selected_ = 0;
    int picker_slot_ = 0;
    std::array<char, 6> code_slots_{{' ', ' ', ' ', ' ', ' ', ' '}};
    std::uint32_t prev_buttons_ = 0u;
    SyncPhase last_phase_ = SyncPhase::kIdle;
};

} // namespace hell2k
