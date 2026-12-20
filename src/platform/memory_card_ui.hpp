// SPDX-License-Identifier: MIT
// In-game 480x272 RGBA8888 overlay UI for Memory Card Sync on SDL3 Desktop.

#pragma once

#include "memory_card_sync.hpp"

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

    // Handles keyboard characters when typing a 6-char room code.
    void on_char(char ch, MemoryCardController &ctrl);
    void on_backspace();
    void on_confirm(MemoryCardController &ctrl);
    void on_cancel(MemoryCardController &ctrl);
    void on_move(int delta);

    // Feeds PSP pad/arrow state (rising edges) when the overlay is open.
    void step_buttons(std::uint32_t buttons, MemoryCardController &ctrl);

    // Renders the 480x272 RGBA8888 overlay frame.
    void render(const MemoryCardSnapshot &snap, std::vector<std::uint8_t> &rgba_out) const;

private:
    struct ActionItem {
        std::string label;
        bool enabled = true;
        int kind = 0; // internal action ID
        std::string arg;
    };

    std::vector<ActionItem> build_items(const MemoryCardSnapshot &snap) const;

    bool open_ = false;
    bool typing_code_ = false;
    bool confirm_send_ = false;
    bool confirm_recv_ = false;
    bool confirm_restore_ = false;
    int selected_ = 0;
    std::string code_input_;
    std::uint32_t prev_buttons_ = 0u;
    SyncPhase last_phase_ = SyncPhase::kIdle;
};

} // namespace hell2k
