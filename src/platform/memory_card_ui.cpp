// SPDX-License-Identifier: MIT
// Clean-room 480x272 RGBA8888 retro PSP-style overlay renderer for Memory Card Sync.
// Linear UX: Your Savegame -> Sync with another device -> Paired / Add new device (gamepad code picker) -> Compare & Receive.

#include "memory_card_ui.hpp"

#include <algorithm>
#include <array>
#include <cstdio>

namespace hell2k {

namespace {

constexpr std::uint32_t kBtnUp = 0x0010u;
constexpr std::uint32_t kBtnRight = 0x0020u;
constexpr std::uint32_t kBtnDown = 0x0040u;
constexpr std::uint32_t kBtnLeft = 0x0080u;
constexpr std::uint32_t kBtnStart = 0x0008u;
constexpr std::uint32_t kBtnCircle = 0x2000u;
constexpr std::uint32_t kBtnCross = 0x4000u;
constexpr std::uint32_t kBtnSquare = 0x8000u;

// Matches server CODE_ALPHABET (Crockford-like Base32 without ambiguous 0/O/1/I).
constexpr const char kCodeAlphabet[] = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
constexpr int kCodeAlphabetLen = 32;

enum ActionKind {
    kActGoDevices = 1,
    kActConnectPeer = 2,
    kActAddNewDevice = 3,
    kActBackHome = 4,
    kActRetryHealth = 5,
    kActRestoreBackup = 6,
    kActClose = 7,
    kActDisconnect = 8,
    kActAcceptPair = 9,
    kActReject = 10,
    kActRecvSave = 11,
};

struct Color {
    std::uint8_t r, g, b, a;
};

constexpr Color kBg{10, 14, 22, 246};
constexpr Color kCardBg{18, 24, 38, 252};
constexpr Color kCardSel{28, 52, 86, 255};
constexpr Color kBorder{52, 68, 98, 255};
constexpr Color kAccent{34, 184, 199, 255};
constexpr Color kText{238, 242, 250, 255};
constexpr Color kMuted{148, 160, 186, 255};
constexpr Color kOk{76, 194, 127, 255};
constexpr Color kWarn{240, 180, 76, 255};
constexpr Color kErr{255, 92, 92, 255};
constexpr Color kErrBg{58, 18, 24, 255};
constexpr Color kBarTrack{34, 44, 66, 255};
constexpr Color kBarJobs{34, 184, 199, 255};
constexpr Color kBarTrinkets{240, 180, 76, 255};
constexpr Color kBarTools{76, 194, 127, 255};

std::array<std::uint8_t, 7> glyph5x7_ascii(char c) noexcept {
    if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    switch (c) {
    case 'A': return {0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11};
    case 'B': return {0x1E, 0x11, 0x11, 0x1E, 0x11, 0x11, 0x1E};
    case 'C': return {0x0E, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0E};
    case 'D': return {0x1E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x1E};
    case 'E': return {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F};
    case 'F': return {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x10};
    case 'G': return {0x0E, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0F};
    case 'H': return {0x11, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11};
    case 'I': return {0x0E, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E};
    case 'J': return {0x07, 0x02, 0x02, 0x02, 0x12, 0x12, 0x0C};
    case 'K': return {0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11};
    case 'L': return {0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F};
    case 'M': return {0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11};
    case 'N': return {0x11, 0x19, 0x15, 0x13, 0x11, 0x11, 0x11};
    case 'O': return {0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E};
    case 'P': return {0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10, 0x10};
    case 'Q': return {0x0E, 0x11, 0x11, 0x11, 0x15, 0x12, 0x0D};
    case 'R': return {0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11};
    case 'S': return {0x0F, 0x10, 0x10, 0x0E, 0x01, 0x01, 0x1E};
    case 'T': return {0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04};
    case 'U': return {0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E};
    case 'V': return {0x11, 0x11, 0x11, 0x11, 0x11, 0x0A, 0x04};
    case 'W': return {0x11, 0x11, 0x11, 0x15, 0x15, 0x1B, 0x11};
    case 'X': return {0x11, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x11};
    case 'Y': return {0x11, 0x11, 0x0A, 0x04, 0x04, 0x04, 0x04};
    case 'Z': return {0x1F, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1F};
    case '0': return {0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E};
    case '1': return {0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E};
    case '2': return {0x0E, 0x11, 0x01, 0x06, 0x08, 0x10, 0x1F};
    case '3': return {0x1E, 0x01, 0x01, 0x0E, 0x01, 0x01, 0x1E};
    case '4': return {0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02};
    case '5': return {0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E};
    case '6': return {0x0E, 0x10, 0x1E, 0x11, 0x11, 0x11, 0x0E};
    case '7': return {0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08};
    case '8': return {0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E};
    case '9': return {0x0E, 0x11, 0x11, 0x0F, 0x01, 0x01, 0x0E};
    case ':': return {0x00, 0x04, 0x04, 0x00, 0x04, 0x04, 0x00};
    case '.': return {0x00, 0x00, 0x00, 0x00, 0x00, 0x06, 0x06};
    case ',': return {0x00, 0x00, 0x00, 0x00, 0x04, 0x04, 0x08};
    case '\'': return {0x04, 0x04, 0x08, 0x00, 0x00, 0x00, 0x00};
    case '-': return {0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00};
    case '_': return {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x1F};
    case '/': return {0x01, 0x02, 0x02, 0x04, 0x08, 0x08, 0x10};
    case '$': return {0x04, 0x0F, 0x14, 0x0E, 0x05, 0x1E, 0x04};
    case '%': return {0x19, 0x1A, 0x02, 0x04, 0x08, 0x0B, 0x13};
    case '!': return {0x04, 0x04, 0x04, 0x04, 0x04, 0x00, 0x04};
    case '?': return {0x0E, 0x11, 0x01, 0x06, 0x04, 0x00, 0x04};
    case '(': return {0x02, 0x04, 0x08, 0x08, 0x08, 0x04, 0x02};
    case ')': return {0x08, 0x04, 0x02, 0x02, 0x02, 0x04, 0x08};
    case '[': return {0x0E, 0x08, 0x08, 0x08, 0x08, 0x08, 0x0E};
    case ']': return {0x0E, 0x02, 0x02, 0x02, 0x02, 0x02, 0x0E};
    case '>': return {0x10, 0x08, 0x04, 0x02, 0x04, 0x08, 0x10};
    case '<': return {0x02, 0x04, 0x08, 0x10, 0x08, 0x04, 0x02};
    case '^': return {0x04, 0x0A, 0x11, 0x00, 0x00, 0x00, 0x00};
    case '&': return {0x0C, 0x12, 0x14, 0x08, 0x15, 0x12, 0x0D};
    case '+': return {0x00, 0x04, 0x04, 0x1F, 0x04, 0x04, 0x00};
    case '*': return {0x00, 0x15, 0x0E, 0x1F, 0x0E, 0x15, 0x00};
    default:  return {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
    }
}

struct Canvas {
    std::uint8_t *px;
    int w;
    int h;

    void put(int x, int y, Color c) const noexcept {
        if (x < 0 || x >= w || y < 0 || y >= h) return;
        const std::size_t idx = static_cast<std::size_t>((y * w + x) * 4);
        px[idx + 0] = c.r;
        px[idx + 1] = c.g;
        px[idx + 2] = c.b;
        px[idx + 3] = c.a;
    }

    void fill_rect(int x, int y, int rw, int rh, Color c) const noexcept {
        for (int yy = y; yy < y + rh; ++yy) {
            for (int xx = x; xx < x + rw; ++xx) put(xx, yy, c);
        }
    }

    void stroke_rect(int x, int y, int rw, int rh, Color c) const noexcept {
        for (int xx = x; xx < x + rw; ++xx) {
            put(xx, y, c);
            put(xx, y + rh - 1, c);
        }
        for (int yy = y; yy < y + rh; ++yy) {
            put(x, yy, c);
            put(x + rw - 1, yy, c);
        }
    }

    void draw_text(int x0, int y0, const std::string &text, Color c, int scale = 1, int max_chars = 80) const noexcept {
        int cx = x0;
        int drawn = 0;
        for (char ch : text) {
            if (drawn >= max_chars) break;
            const auto g = glyph5x7_ascii(ch);
            for (int row = 0; row < 7; ++row) {
                for (int col = 0; col < 5; ++col) {
                    if ((g[static_cast<std::size_t>(row)] & (1u << (4 - col))) != 0u) {
                        for (int sy = 0; sy < scale; ++sy) {
                            for (int sx = 0; sx < scale; ++sx) {
                                put(cx + col * scale + sx, y0 + row * scale + sy, c);
                            }
                        }
                    }
                }
            }
            cx += 6 * scale;
            ++drawn;
        }
    }
};

int clamp_pct(int num, int den) noexcept {
    if (den <= 0 || num <= 0) return 0;
    return std::clamp((num * 100 + den / 2) / den, 0, 100);
}

void draw_progress_row(const Canvas &cv, int x, int y, int w,
                       const char *label, int count, int total, Color bar_col,
                       int delta = 0, bool show_delta = false) {
    const int safe_total = total > 0 ? total : 1;
    const int pct = clamp_pct(count, safe_total);

    char left_buf[48];
    std::snprintf(left_buf, sizeof(left_buf), "%s %d/%d", label, count, safe_total);
    cv.draw_text(x, y, left_buf, kText, 1, 24);

    if (show_delta && delta != 0) {
        char dbuf[16];
        std::snprintf(dbuf, sizeof(dbuf), "%+d", delta);
        const int dw = static_cast<int>(std::string(dbuf).size()) * 6;
        cv.draw_text(x + w - 26 - dw - 4, y, dbuf, delta > 0 ? kOk : kErr, 1, 8);
    }

    char pct_buf[8];
    std::snprintf(pct_buf, sizeof(pct_buf), "%3d%%", pct);
    cv.draw_text(x + w - 24, y, pct_buf, bar_col, 1, 4);

    // Compact colored 0-100% progress bar right below the text row.
    const int bar_y = y + 9;
    cv.fill_rect(x, bar_y, w, 4, kBarTrack);
    const int fill_w = (w * pct) / 100;
    if (fill_w > 0) cv.fill_rect(x, bar_y, fill_w, 4, bar_col);
}

void draw_hero_save_card(const Canvas &cv, int x, int y, int w, int h,
                         const std::string &title, const SaveRecap &recap,
                         const std::string &empty_note,
                         const SaveDelta *delta = nullptr) {
    cv.fill_rect(x, y, w, h, kCardBg);
    cv.stroke_rect(x, y, w, h, kBorder);
    cv.draw_text(x + 8, y + 7, title, kAccent, 1, (w - 16) / 6);

    if (!recap.valid) {
        cv.draw_text(x + 8, y + 36, empty_note, kMuted, 1, (w - 16) / 6);
        return;
    }

    const std::string date_str = !recap.updated_at.empty()
                                     ? recap.updated_at
                                     : (!recap.latest_game_date.empty() ? recap.latest_game_date : "UNKNOWN");
    const int inner_w = w - 16;

    if (w >= 360) {
        // Wide hero card (Home screen): Player + Saved on row 1, Money on right.
        cv.draw_text(x + 8, y + 20, "SAVED: " + date_str + "  (" + recap.player_name + ")", kMuted, 1, 52);
        const std::string money_str = format_money_cents(recap.money);
        cv.draw_text(x + w - 8 - static_cast<int>(money_str.size()) * 6, y + 20, money_str, kOk, 1, 18);

        draw_progress_row(cv, x + 8, y + 36, inner_w, "JOBS    ",
                          recap.jobs_unlocked, recap.jobs_total > 0 ? recap.jobs_total : 40, kBarJobs);
        draw_progress_row(cv, x + 8, y + 56, inner_w, "TRINKETS",
                          recap.trinkets_owned_unique, recap.trinkets_total > 0 ? recap.trinkets_total : 255, kBarTrinkets);
        draw_progress_row(cv, x + 8, y + 76, inner_w, "TOOLS   ",
                          recap.tools_unlocked, recap.tools_total > 0 ? recap.tools_total : 10, kBarTools);
    } else {
        // Compact side-by-side comparison card (Connected screen):
        cv.draw_text(x + 8, y + 19, "SAVED: " + date_str, kMuted, 1, 34);
        const std::string money_str = format_money_cents(recap.money);
        cv.draw_text(x + 8, y + 31, money_str, kOk, 1, 16);
        if (delta && delta->money != 0) {
            const std::string md = format_money_delta(delta->money);
            cv.draw_text(x + w - 8 - static_cast<int>(md.size()) * 6, y + 31, md,
                         delta->money > 0 ? kOk : kErr, 1, 16);
        }
        draw_progress_row(cv, x + 8, y + 46, inner_w, "JOBS",
                          recap.jobs_unlocked, recap.jobs_total > 0 ? recap.jobs_total : 40, kBarJobs,
                          delta ? delta->jobs : 0, delta != nullptr);
        draw_progress_row(cv, x + 8, y + 66, inner_w, "TRNK",
                          recap.trinkets_owned_unique, recap.trinkets_total > 0 ? recap.trinkets_total : 255, kBarTrinkets,
                          delta ? delta->trinkets : 0, delta != nullptr);
        draw_progress_row(cv, x + 8, y + 86, inner_w, "TOOL",
                          recap.tools_unlocked, recap.tools_total > 0 ? recap.tools_total : 10, kBarTools,
                          delta ? delta->tools : 0, delta != nullptr);
    }
}

} // namespace

void MemoryCardOverlay::open(MemoryCardController &ctrl) {
    open_ = true;
    stage_ = UiStage::kHome;
    confirm_recv_ = false;
    confirm_restore_ = false;
    selected_ = 0;
    picker_slot_ = 0;
    code_slots_.fill(' ');
    prev_buttons_ = 0xFFFFFFFFu; // prevent initial Cross press from triggering immediately
    ctrl.clear_error();
    ctrl.refresh_local();
    ctrl.check_health_async();
}

void MemoryCardOverlay::close(MemoryCardController &ctrl) {
    ctrl.disconnect();
    open_ = false;
    stage_ = UiStage::kHome;
    confirm_recv_ = false;
    confirm_restore_ = false;
}

bool MemoryCardOverlay::is_in_pair_picker(const MemoryCardSnapshot &snap) const noexcept {
    return stage_ == UiStage::kPair &&
           (snap.phase == SyncPhase::kIdle || snap.phase == SyncPhase::kWaitingCode || snap.phase == SyncPhase::kConnecting);
}

std::string MemoryCardOverlay::current_code_string() const {
    std::string out;
    out.reserve(6u);
    for (char c : code_slots_) {
        if (c != ' ') out.push_back(c);
    }
    return out;
}

bool MemoryCardOverlay::code_complete() const noexcept {
    for (char c : code_slots_) {
        if (c == ' ') return false;
    }
    return true;
}

void MemoryCardOverlay::cycle_slot_char(int delta) {
    char &slot = code_slots_[static_cast<std::size_t>(picker_slot_)];
    if (slot == ' ') {
        slot = (delta >= 0) ? kCodeAlphabet[0] : kCodeAlphabet[kCodeAlphabetLen - 1];
        return;
    }
    int idx = 0;
    for (int i = 0; i < kCodeAlphabetLen; ++i) {
        if (kCodeAlphabet[i] == slot) { idx = i; break; }
    }
    idx = ((idx + delta) % kCodeAlphabetLen + kCodeAlphabetLen) % kCodeAlphabetLen;
    slot = kCodeAlphabet[idx];
}

std::vector<MemoryCardOverlay::ActionItem> MemoryCardOverlay::build_items(const MemoryCardSnapshot &snap) const {
    std::vector<ActionItem> items;
    const bool online = (snap.health == HealthState::kOnline);

    if (snap.phase == SyncPhase::kVerifySas) {
        items.push_back({"CONFIRM & PAIR PERMANENTLY", true, false, kActAcceptPair, ""});
        items.push_back({"CANCEL", true, false, kActReject, ""});
        return items;
    }

    if (snap.phase == SyncPhase::kWaitingPeerApprove || snap.phase == SyncPhase::kWaitingPaired) {
        items.push_back({"CANCEL", true, false, kActDisconnect, ""});
        return items;
    }

    if (snap.phase == SyncPhase::kConnected) {
        const SaveDelta d = compute_save_delta(snap.local_save, snap.remote_save);
        const bool can_recv = snap.remote_save.valid && snap.remote_meta_received && !d.identical && !snap.transfer_busy;
        std::string recv_label;
        bool is_danger = false;
        if (!snap.remote_meta_received) {
            recv_label = "READING REMOTE SAVE...";
        } else if (d.identical) {
            recv_label = "ALREADY IN SYNC (IDENTICAL SAVES)";
        } else if (!snap.remote_save.valid) {
            recv_label = "NO SAVE ON REMOTE DEVICE";
        } else if (confirm_recv_) {
            recv_label = "WARNING: OVERWRITE LOCAL SAVE? PRESS OK TO CONFIRM";
            is_danger = true;
        } else {
            recv_label = "RECEIVE SAVE FROM " + snap.peer_device;
            if (d.is_pure_upgrade) recv_label += " (NEWER)";
        }
        items.push_back({recv_label, can_recv, is_danger, kActRecvSave, ""});
        items.push_back({"DISCONNECT", true, false, kActDisconnect, ""});
        return items;
    }

    if (stage_ == UiStage::kDevices) {
        for (const auto &p : snap.paired_peers) {
            items.push_back({
                "SYNC WITH: " + p.name + (online ? "" : " [OFFLINE]"),
                online,
                false,
                kActConnectPeer,
                p.pair_id,
            });
        }
        items.push_back({online ? "+ ADD NEW DEVICE" : "+ ADD NEW DEVICE [OFFLINE]", online, false, kActAddNewDevice, ""});
        items.push_back({"BACK", true, false, kActBackHome, ""});
        return items;
    }

    // Home stage
    items.push_back({online ? "SYNC WITH ANOTHER DEVICE" : "SYNC WITH ANOTHER DEVICE [OFFLINE]", online, false, kActGoDevices, ""});
    if (!online) {
        items.push_back({"RETRY CONNECTION CHECK", snap.health != HealthState::kChecking, false, kActRetryHealth, ""});
    }
    if (snap.has_backup) {
        items.push_back({
            confirm_restore_ ? "CONFIRM RESTORE BACKUP? PRESS OK" : "RESTORE PREVIOUS SAFETY BACKUP",
            true,
            confirm_restore_,
            kActRestoreBackup,
            "",
        });
    }
    items.push_back({"CLOSE", true, false, kActClose, ""});
    return items;
}

void MemoryCardOverlay::on_move(int delta, MemoryCardController &ctrl) {
    const auto snap = ctrl.snapshot();
    if (is_in_pair_picker(snap)) {
        // Up (-1) cycles forward (A -> B -> ...), Down (+1) cycles backward (... -> 9 -> 8).
        cycle_slot_char(delta < 0 ? 1 : -1);
        return;
    }
    confirm_recv_ = false;
    confirm_restore_ = false;
    selected_ += delta;
}

void MemoryCardOverlay::on_horiz(int delta, MemoryCardController &ctrl) {
    const auto snap = ctrl.snapshot();
    if (!is_in_pair_picker(snap)) return;
    picker_slot_ = (picker_slot_ + delta + 6) % 6;
}

void MemoryCardOverlay::on_char(char ch, MemoryCardController &ctrl) {
    if (!open_) return;
    const auto snap = ctrl.snapshot();
    if (!is_in_pair_picker(snap)) return;
    if (ch >= 'a' && ch <= 'z') ch = static_cast<char>(ch - 'a' + 'A');
    const bool valid_char = (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9');
    if (!valid_char) return;
    code_slots_[static_cast<std::size_t>(picker_slot_)] = ch;
    if (picker_slot_ < 5) ++picker_slot_;
}

void MemoryCardOverlay::on_backspace() {
    if (!open_) return;
    if (code_slots_[static_cast<std::size_t>(picker_slot_)] != ' ') {
        code_slots_[static_cast<std::size_t>(picker_slot_)] = ' ';
    } else if (picker_slot_ > 0) {
        --picker_slot_;
        code_slots_[static_cast<std::size_t>(picker_slot_)] = ' ';
    }
}

bool MemoryCardOverlay::on_apply(MemoryCardController &ctrl) {
    if (!open_) return false;
    const auto snap = ctrl.snapshot();
    if (!is_in_pair_picker(snap)) return false;
    if (code_complete()) {
        ctrl.start_join_code(current_code_string());
    }
    return true;
}

void MemoryCardOverlay::on_confirm(MemoryCardController &ctrl) {
    if (!open_) return;
    const auto snap = ctrl.snapshot();

    if (is_in_pair_picker(snap)) {
        if (code_slots_[static_cast<std::size_t>(picker_slot_)] == ' ') {
            cycle_slot_char(1);
        } else if (picker_slot_ < 5) {
            ++picker_slot_;
        } else if (code_complete()) {
            ctrl.start_join_code(current_code_string());
        }
        return;
    }

    auto items = build_items(snap);
    if (items.empty()) return;
    selected_ = std::clamp(selected_, 0, static_cast<int>(items.size()) - 1);
    const auto &it = items[static_cast<std::size_t>(selected_)];
    if (!it.enabled) return;

    switch (it.kind) {
    case kActGoDevices:
        stage_ = UiStage::kDevices;
        selected_ = 0;
        confirm_restore_ = false;
        ctrl.clear_error();
        break;
    case kActBackHome:
        stage_ = UiStage::kHome;
        selected_ = 0;
        break;
    case kActAddNewDevice:
        stage_ = UiStage::kPair;
        picker_slot_ = 0;
        code_slots_.fill(' ');
        selected_ = 0;
        ctrl.start_create_code();
        break;
    case kActConnectPeer:
        ctrl.start_paired_connect(it.arg);
        break;
    case kActRetryHealth:
        ctrl.check_health_async();
        break;
    case kActRestoreBackup:
        if (!confirm_restore_) {
            confirm_restore_ = true;
        } else {
            confirm_restore_ = false;
            std::string err;
            (void)ctrl.restore_backup(err);
        }
        break;
    case kActClose:
        close(ctrl);
        break;
    case kActDisconnect:
        confirm_recv_ = false;
        ctrl.disconnect();
        stage_ = UiStage::kDevices;
        selected_ = 0;
        break;
    case kActAcceptPair:
        ctrl.approve_pairing(true); // Always pair permanently by default
        selected_ = 0;
        break;
    case kActReject:
        ctrl.reject_pairing();
        stage_ = UiStage::kDevices;
        selected_ = 0;
        break;
    case kActRecvSave: {
        const SaveDelta d = compute_save_delta(snap.local_save, snap.remote_save);
        if (d.is_pure_upgrade || confirm_recv_) {
            confirm_recv_ = false;
            ctrl.request_save();
        } else {
            confirm_recv_ = true;
        }
        break;
    }
    default:
        break;
    }
}

void MemoryCardOverlay::on_cancel(MemoryCardController &ctrl) {
    if (!open_) return;
    if (confirm_recv_ || confirm_restore_) {
        confirm_recv_ = confirm_restore_ = false;
        return;
    }
    const auto snap = ctrl.snapshot();
    if (snap.phase == SyncPhase::kVerifySas) {
        ctrl.reject_pairing();
        stage_ = UiStage::kDevices;
        selected_ = 0;
        return;
    }
    if (snap.phase != SyncPhase::kIdle) {
        ctrl.disconnect();
        stage_ = UiStage::kDevices;
        selected_ = 0;
        return;
    }
    if (stage_ == UiStage::kPair) {
        stage_ = UiStage::kDevices;
        selected_ = 0;
        return;
    }
    if (stage_ == UiStage::kDevices) {
        stage_ = UiStage::kHome;
        selected_ = 0;
        return;
    }
    close(ctrl);
}

void MemoryCardOverlay::step_buttons(std::uint32_t buttons, MemoryCardController &ctrl) {
    if (!open_) return;
    const std::uint32_t pressed = buttons & ~prev_buttons_;
    prev_buttons_ = buttons;

    const auto snap = ctrl.snapshot();
    if (snap.phase != last_phase_) {
        last_phase_ = snap.phase;
        selected_ = 0;
        confirm_recv_ = confirm_restore_ = false;
        if (snap.phase == SyncPhase::kIdle && stage_ == UiStage::kPair && !snap.error_message.empty()) {
            // Keep pair view open so the user sees the red error box and can fix their code.
        }
    }

    if (is_in_pair_picker(snap)) {
        if ((pressed & kBtnLeft) != 0u) on_horiz(-1, ctrl);
        if ((pressed & kBtnRight) != 0u) on_horiz(1, ctrl);
        if ((pressed & kBtnUp) != 0u) on_move(-1, ctrl);
        if ((pressed & kBtnDown) != 0u) on_move(1, ctrl);
        if ((pressed & kBtnSquare) != 0u) on_backspace();
        if ((pressed & kBtnStart) != 0u) on_apply(ctrl);
        if ((pressed & kBtnCross) != 0u) on_confirm(ctrl);
        if ((pressed & kBtnCircle) != 0u) on_cancel(ctrl);
        return;
    }

    auto items = build_items(snap);
    if (!items.empty()) {
        if ((pressed & kBtnUp) != 0u) on_move(-1, ctrl);
        if ((pressed & kBtnDown) != 0u) on_move(1, ctrl);
        const int n = static_cast<int>(items.size());
        selected_ = ((selected_ % n) + n) % n;
    }
    if ((pressed & kBtnCross) != 0u) on_confirm(ctrl);
    if ((pressed & kBtnCircle) != 0u) on_cancel(ctrl);
}

void MemoryCardOverlay::render(const MemoryCardSnapshot &snap, std::vector<std::uint8_t> &rgba_out) const {
    rgba_out.assign(static_cast<std::size_t>(kWidth * kHeight * 4), 0u);
    Canvas cv{rgba_out.data(), kWidth, kHeight};
    cv.fill_rect(0, 0, kWidth, kHeight, kBg);

    // Header bar
    cv.fill_rect(0, 0, kWidth, 24, kCardBg);
    cv.fill_rect(0, 23, kWidth, 1, kAccent);
    cv.draw_text(10, 8, "MEMORY CARD SYNC", kText, 1, 28);

    // Live Health Badge (top right) — relay URL intentionally hidden
    std::string htext = "CHECKING...";
    Color hcol = kWarn;
    if (snap.health == HealthState::kOnline) {
        htext = "ONLINE " + std::to_string(snap.health_latency_ms) + "MS";
        hcol = kOk;
    } else if (snap.health == HealthState::kOffline) {
        htext = "OFFLINE";
        hcol = kErr;
    }
    const int hw = static_cast<int>(htext.size()) * 6 + 14;
    const int hx = kWidth - hw - 8;
    cv.fill_rect(hx, 4, hw, 16, kBg);
    cv.stroke_rect(hx, 4, hw, 16, hcol);
    cv.fill_rect(hx + 4, 10, 4, 4, hcol);
    cv.draw_text(hx + 11, 9, htext, hcol, 1, 20);

    // ---- Main content panel (y=28..136) ----
    if (snap.phase == SyncPhase::kConnected) {
        const SaveDelta d = compute_save_delta(snap.local_save, snap.remote_save);
        draw_hero_save_card(cv, 10, 28, 226, 108,
                            "YOUR SAVE (" + snap.device_name + ")",
                            snap.local_save, "NO LOCAL SAVE");
        draw_hero_save_card(cv, 244, 28, 226, 108,
                            snap.peer_device.empty() ? "REMOTE DEVICE" : snap.peer_device,
                            snap.remote_save,
                            snap.remote_meta_received ? "NO SAVE ON REMOTE" : "READING REMOTE SAVE...",
                            (snap.remote_meta_received && snap.remote_save.valid) ? &d : nullptr);
    } else if (snap.phase == SyncPhase::kVerifySas || snap.phase == SyncPhase::kWaitingPeerApprove) {
        cv.fill_rect(10, 28, kWidth - 20, 108, kCardBg);
        cv.stroke_rect(10, 28, kWidth - 20, 108, kAccent);
        cv.draw_text(22, 38, "PAIRING WITH: " + snap.peer_device, kAccent, 1, 60);
        cv.draw_text(22, 54, "CHECK THAT THIS 4-DIGIT CODE MATCHES ON BOTH DEVICES:", kText, 1, 70);
        cv.draw_text(180, 74, snap.sas_code, kOk, 3, 6);
        cv.draw_text(22, 118, "DEVICES WILL STAY PAIRED PERMANENTLY.", kMuted, 1, 60);
    } else if (snap.phase == SyncPhase::kWaitingPaired) {
        cv.fill_rect(10, 28, kWidth - 20, 108, kCardBg);
        cv.stroke_rect(10, 28, kWidth - 20, 108, kBorder);
        cv.draw_text(22, 42, "CONNECTING TO " + snap.peer_device + "...", kAccent, 1, 60);
        cv.draw_text(22, 64, "OPEN MEMORY CARD SYNC ON " + snap.peer_device, kText, 1, 64);
        cv.draw_text(22, 78, "AND SELECT THIS DEVICE TO START SYNCING.", kMuted, 1, 64);
    } else if (is_in_pair_picker(snap)) {
        // Left box: auto-generated code for this device
        cv.fill_rect(10, 28, 220, 114, kCardBg);
        cv.stroke_rect(10, 28, 220, 114, kBorder);
        cv.draw_text(18, 36, "YOUR PAIRING CODE", kAccent, 1, 32);
        cv.draw_text(18, 52, "ENTER THIS ON OTHER DEVICE:", kMuted, 1, 33);
        const std::string code_show = snap.short_code.empty() ? "..." : snap.short_code;
        cv.draw_text(34, 72, code_show, kOk, 2, 10);
        cv.draw_text(18, 108, "WAITING FOR PEER (5 MIN)", kMuted, 1, 33);

        // Right box: gamepad + keyboard 6-slot code picker
        cv.fill_rect(238, 28, 232, 114, kCardBg);
        cv.stroke_rect(238, 28, 232, 114, kAccent);
        cv.draw_text(246, 36, "OR ENTER OTHER DEVICE CODE", kAccent, 1, 36);

        for (int i = 0; i < 6; ++i) {
            const int gap = (i >= 3) ? 10 : 0;
            const int sx = 248 + i * 33 + gap;
            const int sy = 62;
            const bool active = (i == picker_slot_);
            cv.fill_rect(sx, sy, 28, 32, active ? kCardSel : kBg);
            cv.stroke_rect(sx, sy, 28, 32, active ? kAccent : kBorder);
            if (active) {
                cv.draw_text(sx + 11, sy - 9, "^", kAccent, 1, 1);
                cv.draw_text(sx + 11, sy + 35, "V", kAccent, 1, 1);
            }
            const char ch = code_slots_[static_cast<std::size_t>(i)];
            const std::string s(1, ch == ' ' ? '_' : ch);
            cv.draw_text(sx + 9, sy + 9, s, ch == ' ' ? kMuted : kText, 2, 1);
        }
        cv.draw_text(347, 74, "-", kMuted, 1, 1);

        const bool ready = code_complete();
        cv.fill_rect(248, 114, 212, 20, ready ? Color{22, 64, 44, 255} : kBg);
        cv.stroke_rect(248, 114, 212, 20, ready ? kOk : kBorder);
        cv.draw_text(262, 120, ready ? "PRESS START / ENTER TO APPLY" : "FILL ALL 6 SLOTS TO APPLY",
                     ready ? kOk : kMuted, 1, 32);
    } else if (stage_ == UiStage::kDevices) {
        cv.fill_rect(10, 28, kWidth - 20, 108, kCardBg);
        cv.stroke_rect(10, 28, kWidth - 20, 108, kBorder);
        cv.draw_text(20, 38, "SYNC WITH ANOTHER DEVICE", kAccent, 1, 50);
        if (snap.paired_peers.empty()) {
            cv.draw_text(20, 62, "THIS DEVICE DOESN'T KNOW ANY OTHER DEVICES YET.", kText, 1, 70);
            cv.draw_text(20, 78, "SELECT '+ ADD NEW DEVICE' BELOW TO PAIR ONCE.", kMuted, 1, 70);
            cv.draw_text(20, 94, "AFTER PAIRING, BOTH DEVICES REMEMBER EACH OTHER.", kMuted, 1, 70);
        } else {
            cv.draw_text(20, 60, "SELECT A PAIRED DEVICE BELOW TO START SYNCING.", kText, 1, 70);
            cv.draw_text(20, 76, "OPEN MEMORY CARD SYNC ON BOTH DEVICES AND SELECT EACH OTHER.", kMuted, 1, 70);
        }
    } else {
        // Home hero card: "YOUR SAVEGAME (<device>)" with colored progress bars
        draw_hero_save_card(cv, 10, 28, kWidth - 20, 108,
                            "YOUR SAVEGAME (" + snap.device_name + ")",
                            snap.local_save, "NO LOCAL BH2000.BIN SAVE FOUND");
    }

    // ---- Dedicated Red-Bordered Error Box OR Neutral Status Strip (y=142..162) ----
    const bool has_err = !snap.error_message.empty();
    const int box_y = is_in_pair_picker(snap) ? 148 : 142;
    if (has_err) {
        cv.fill_rect(10, box_y, kWidth - 20, 22, kErrBg);
        cv.stroke_rect(10, box_y, kWidth - 20, 22, kErr);
        cv.stroke_rect(11, box_y + 1, kWidth - 22, 20, kErr);
        cv.draw_text(18, box_y + 7, "ERROR: " + snap.error_message, kErr, 1, 73);
    } else {
        cv.fill_rect(10, box_y, kWidth - 20, 18, kCardBg);
        cv.stroke_rect(10, box_y, kWidth - 20, 18, kBorder);
        const Color scol = snap.status_is_ok ? kOk : kText;
        cv.draw_text(16, box_y + 5, snap.status, scol, 1, 74);
    }

    // ---- Action list (hidden while in pair picker since picker owns controls) ----
    if (!is_in_pair_picker(snap)) {
        const auto items = build_items(snap);
        const int sel = items.empty() ? 0 : std::clamp(selected_, 0, static_cast<int>(items.size()) - 1);
        const int max_visible = 4;
        int start_idx = 0;
        if (sel >= max_visible) start_idx = sel - max_visible + 1;

        int y = has_err ? 170 : 166;
        for (int i = start_idx; i < static_cast<int>(items.size()) && i < start_idx + max_visible; ++i) {
            const auto &it = items[static_cast<std::size_t>(i)];
            const bool is_sel = (i == sel);
            const Color bg = it.danger ? kErrBg : (is_sel ? kCardSel : kCardBg);
            const Color bd = it.danger ? kErr : (is_sel ? kAccent : kBorder);
            cv.fill_rect(10, y, kWidth - 20, 19, bg);
            cv.stroke_rect(10, y, kWidth - 20, 19, bd);
            const Color tcol = !it.enabled ? kMuted : (it.danger ? kErr : (is_sel ? kText : Color{210, 218, 236, 255}));
            cv.draw_text(16, y + 6, (is_sel ? "> " : "  ") + it.label, tcol, 1, 72);
            y += 22;
        }
    }

    // Footer controls hint
    cv.fill_rect(0, kHeight - 16, kWidth, 16, kCardBg);
    cv.draw_text(10, kHeight - 11,
                 is_in_pair_picker(snap)
                     ? "L/R: SLOT  U/D: CHAR  Z/START: NEXT/APPLY  A/BKSP: DEL  X/ESC: BACK"
                     : "UP/DOWN: MOVE   Z/ENTER: SELECT   X/ESC: BACK   F2: TOGGLE",
                 kMuted, 1, 76);
}

} // namespace hell2k
