// SPDX-License-Identifier: MIT
// Clean-room 480x272 RGBA8888 retro PSP-style overlay renderer for Memory Card Sync.

#include "memory_card_ui.hpp"

#include <algorithm>
#include <array>
#include <cstdio>

namespace hell2k {

namespace {

constexpr std::uint32_t kBtnUp = 0x0010u;
constexpr std::uint32_t kBtnDown = 0x0040u;
constexpr std::uint32_t kBtnCircle = 0x2000u;
constexpr std::uint32_t kBtnCross = 0x4000u;

enum ActionKind {
    kActCreateCode = 1,
    kActJoinCode = 2,
    kActConnectPeer = 3,
    kActRetryHealth = 4,
    kActRestoreBackup = 5,
    kActClose = 6,
    kActDisconnect = 7,
    kActAcceptPair = 8,
    kActAcceptOnce = 9,
    kActReject = 10,
    kActSendSave = 11,
    kActRecvSave = 12,
};

struct Color {
    std::uint8_t r, g, b, a;
};

constexpr Color kBg{11, 15, 24, 244};
constexpr Color kCardBg{18, 24, 38, 250};
constexpr Color kCardSel{28, 52, 86, 255};
constexpr Color kBorder{52, 68, 98, 255};
constexpr Color kAccent{34, 184, 199, 255};
constexpr Color kText{238, 242, 250, 255};
constexpr Color kMuted{148, 160, 186, 255};
constexpr Color kOk{76, 194, 127, 255};
constexpr Color kWarn{240, 180, 76, 255};
constexpr Color kErr{255, 107, 107, 255};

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
    case '-': return {0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00};
    case '_': return {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x1F};
    case '/': return {0x01, 0x02, 0x02, 0x04, 0x08, 0x08, 0x10};
    case '$': return {0x04, 0x0F, 0x14, 0x0E, 0x05, 0x1E, 0x04};
    case '!': return {0x04, 0x04, 0x04, 0x04, 0x04, 0x00, 0x04};
    case '?': return {0x0E, 0x11, 0x01, 0x06, 0x04, 0x00, 0x04};
    case '(': return {0x02, 0x04, 0x08, 0x08, 0x08, 0x04, 0x02};
    case ')': return {0x08, 0x04, 0x02, 0x02, 0x02, 0x04, 0x08};
    case '[': return {0x0E, 0x08, 0x08, 0x08, 0x08, 0x08, 0x0E};
    case ']': return {0x0E, 0x02, 0x02, 0x02, 0x02, 0x02, 0x0E};
    case '>': return {0x10, 0x08, 0x04, 0x02, 0x04, 0x08, 0x10};
    case '<': return {0x02, 0x04, 0x08, 0x10, 0x08, 0x04, 0x02};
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

std::string format_money(std::uint32_t v) {
    std::string raw = std::to_string(v);
    std::string out;
    int cnt = 0;
    for (int i = static_cast<int>(raw.size()) - 1; i >= 0; --i) {
        if (cnt > 0 && cnt % 3 == 0) out.push_back(',');
        out.push_back(raw[static_cast<std::size_t>(i)]);
        ++cnt;
    }
    std::reverse(out.begin(), out.end());
    return "$" + out;
}

void draw_save_card(const Canvas &cv, int x, int y, int w, int h,
                    const std::string &title, const std::string &subtitle,
                    const SaveRecap &recap, const std::string &empty_note,
                    const std::string &big_highlight_label = "",
                    const std::string &big_highlight_val = "") {
    cv.fill_rect(x, y, w, h, kCardBg);
    cv.stroke_rect(x, y, w, h, kBorder);
    cv.draw_text(x + 8, y + 7, title, kAccent, 1, 20);
    if (!subtitle.empty()) {
        cv.draw_text(x + w - 8 - static_cast<int>(std::min<std::size_t>(subtitle.size(), 16u)) * 6,
                     y + 7, subtitle, kMuted, 1, 16);
    }

    if (!big_highlight_val.empty()) {
        cv.draw_text(x + 8, y + 26, big_highlight_label, kMuted, 1, 34);
        cv.draw_text(x + 12, y + 44, big_highlight_val, kAccent, 2, 14);
        return;
    }

    if (!recap.valid) {
        cv.draw_text(x + 8, y + 34, empty_note, kMuted, 1, 34);
        return;
    }

    cv.draw_text(x + 8, y + 22, recap.player_name, kText, 1, 22);
    const std::string date_str = !recap.updated_at.empty()
                                     ? recap.updated_at
                                     : (!recap.latest_game_date.empty() ? recap.latest_game_date : "UNKNOWN DATE");
    cv.draw_text(x + 8, y + 34, "DATE: " + date_str, kMuted, 1, 34);

    char line1[64];
    std::snprintf(line1, sizeof(line1), "MONEY: %s", format_money(recap.money).c_str());
    cv.draw_text(x + 8, y + 48, line1, kOk, 1, 34);

    char line2[64];
    std::snprintf(line2, sizeof(line2), "JOBS: %d/%d   TOOLS: %d/%d",
                  recap.jobs_unlocked, recap.jobs_total > 0 ? recap.jobs_total : 40,
                  recap.tools_unlocked, recap.tools_total > 0 ? recap.tools_total : 10);
    cv.draw_text(x + 8, y + 60, line2, kText, 1, 34);

    char line3[64];
    std::snprintf(line3, sizeof(line3), "TRINKETS: %d/%d (%d TOT)",
                  recap.trinkets_owned_unique,
                  recap.trinkets_total > 0 ? recap.trinkets_total : 255,
                  recap.trinkets_owned_total);
    cv.draw_text(x + 8, y + 72, line3, kText, 1, 34);

    if (!recap.sha256_hex.empty()) {
        cv.draw_text(x + 8, y + 86, "SHA: " + recap.sha256_hex.substr(0, 12), kMuted, 1, 24);
    }
}

} // namespace

void MemoryCardOverlay::open(MemoryCardController &ctrl) {
    open_ = true;
    typing_code_ = false;
    confirm_send_ = false;
    confirm_recv_ = false;
    confirm_restore_ = false;
    selected_ = 0;
    code_input_.clear();
    prev_buttons_ = 0xFFFFFFFFu; // prevent initial Cross press from triggering immediately
    ctrl.refresh_local();
    ctrl.check_health_async();
}

void MemoryCardOverlay::close(MemoryCardController &ctrl) {
    ctrl.disconnect();
    open_ = false;
    typing_code_ = false;
    confirm_send_ = false;
    confirm_recv_ = false;
    confirm_restore_ = false;
}

std::vector<MemoryCardOverlay::ActionItem> MemoryCardOverlay::build_items(const MemoryCardSnapshot &snap) const {
    std::vector<ActionItem> items;
    const bool online = (snap.health == HealthState::kOnline);

    if (snap.phase == SyncPhase::kIdle) {
        items.push_back({online ? "CREATE 6-CHAR CODE" : "CREATE 6-CHAR CODE [OFFLINE]", online, kActCreateCode, ""});
        std::string code_disp = code_input_;
        while (code_disp.size() < 6u) code_disp.push_back('_');
        std::string join_lbl = "JOIN CODE: [" + code_disp.substr(0, 3) + "-" + code_disp.substr(3, 3) + "]";
        if (typing_code_) join_lbl += " (TYPE NOW)";
        else if (!online) join_lbl += " [OFFLINE]";
        items.push_back({join_lbl, online, kActJoinCode, ""});

        for (std::size_t i = 0; i < std::min<std::size_t>(snap.paired_peers.size(), 2u); ++i) {
            const auto &p = snap.paired_peers[i];
            items.push_back({
                "CONNECT PAIRED: " + p.name + (online ? "" : " [OFFLINE]"),
                online,
                kActConnectPeer,
                p.pair_id,
            });
        }
        items.push_back({"RETRY HEALTH CHECK", snap.health != HealthState::kChecking, kActRetryHealth, ""});
        if (snap.has_backup) {
            items.push_back({
                confirm_restore_ ? "CONFIRM RESTORE BACKUP? (PRESS OK)" : "RESTORE PREVIOUS LOCAL BACKUP",
                true,
                kActRestoreBackup,
                "",
            });
        }
        items.push_back({"CLOSE MEMORY CARD", true, kActClose, ""});
        return items;
    }

    if (snap.phase == SyncPhase::kVerifySas) {
        items.push_back({"ACCEPT & PAIR (REMEMBER DEVICE)", true, kActAcceptPair, ""});
        items.push_back({"ACCEPT (ONE-TIME TRANSFER ONLY)", true, kActAcceptOnce, ""});
        items.push_back({"REJECT CONNECTION", true, kActReject, ""});
        return items;
    }

    if (snap.phase == SyncPhase::kConnected) {
        const bool same = snap.local_save.valid && snap.remote_save.valid &&
                          !snap.local_save.sha256_hex.empty() &&
                          snap.local_save.sha256_hex == snap.remote_save.sha256_hex;
        const bool can_send = snap.local_save.valid && snap.remote_meta_received && !same && !snap.transfer_busy;
        const bool can_recv = snap.remote_save.valid && snap.remote_meta_received && !same && !snap.transfer_busy;
        items.push_back({
            confirm_send_ ? "CONFIRM OVERWRITE REMOTE SAVE? (OK)" : (same ? "ALREADY IN SYNC (IDENTICAL)" : "SEND LOCAL SAVE -> REMOTE"),
            can_send,
            kActSendSave,
            "",
        });
        items.push_back({
            confirm_recv_ ? "CONFIRM OVERWRITE LOCAL SAVE? (OK)" : "RECEIVE REMOTE SAVE -> LOCAL",
            can_recv,
            kActRecvSave,
            "",
        });
        items.push_back({"DISCONNECT", true, kActDisconnect, ""});
        return items;
    }

    items.push_back({"CANCEL / DISCONNECT", true, kActDisconnect, ""});
    return items;
}

void MemoryCardOverlay::on_move(int delta) {
    typing_code_ = false;
    confirm_send_ = false;
    confirm_recv_ = false;
    confirm_restore_ = false;
    selected_ += delta;
}

void MemoryCardOverlay::on_char(char ch, MemoryCardController &ctrl) {
    if (!open_) return;
    if (ch >= 'a' && ch <= 'z') ch = static_cast<char>(ch - 'a' + 'A');
    const bool valid_char = (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9');
    if (!valid_char) return;
    const auto snap = ctrl.snapshot();
    if (snap.phase != SyncPhase::kIdle || snap.health != HealthState::kOnline) return;
    selected_ = 1; // focus Join Code row automatically when typing!
    typing_code_ = true;
    if (code_input_.size() < 6u) code_input_.push_back(ch);
}

void MemoryCardOverlay::on_backspace() {
    if (!open_) return;
    if (!code_input_.empty()) code_input_.pop_back();
}

void MemoryCardOverlay::on_confirm(MemoryCardController &ctrl) {
    if (!open_) return;
    const auto snap = ctrl.snapshot();
    auto items = build_items(snap);
    if (items.empty()) return;
    selected_ = std::clamp(selected_, 0, static_cast<int>(items.size()) - 1);
    const auto &it = items[static_cast<std::size_t>(selected_)];
    if (!it.enabled) return;

    switch (it.kind) {
    case kActCreateCode:
        typing_code_ = false;
        ctrl.start_create_code();
        break;
    case kActJoinCode:
        if (code_input_.size() == 6u) {
            typing_code_ = false;
            ctrl.start_join_code(code_input_);
        } else {
            typing_code_ = true;
        }
        break;
    case kActConnectPeer:
        typing_code_ = false;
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
        confirm_send_ = false;
        confirm_recv_ = false;
        ctrl.disconnect();
        selected_ = 0;
        break;
    case kActAcceptPair:
        ctrl.approve_pairing(true);
        selected_ = 0;
        break;
    case kActAcceptOnce:
        ctrl.approve_pairing(false);
        selected_ = 0;
        break;
    case kActReject:
        ctrl.reject_pairing();
        selected_ = 0;
        break;
    case kActSendSave:
        if (snap.remote_save.valid && !confirm_send_) {
            confirm_send_ = true;
        } else {
            confirm_send_ = false;
            ctrl.send_save();
        }
        break;
    case kActRecvSave:
        if (snap.local_save.valid && !confirm_recv_) {
            confirm_recv_ = true;
        } else {
            confirm_recv_ = false;
            ctrl.request_save();
        }
        break;
    default:
        break;
    }
}

void MemoryCardOverlay::on_cancel(MemoryCardController &ctrl) {
    if (!open_) return;
    if (confirm_send_ || confirm_recv_ || confirm_restore_) {
        confirm_send_ = confirm_recv_ = confirm_restore_ = false;
        return;
    }
    if (typing_code_) {
        typing_code_ = false;
        return;
    }
    const auto snap = ctrl.snapshot();
    if (snap.phase != SyncPhase::kIdle) {
        if (snap.phase == SyncPhase::kVerifySas) ctrl.reject_pairing();
        else ctrl.disconnect();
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
        confirm_send_ = confirm_recv_ = confirm_restore_ = false;
    }

    auto items = build_items(snap);
    if (!items.empty()) {
        if ((pressed & kBtnUp) != 0u) on_move(-1);
        if ((pressed & kBtnDown) != 0u) on_move(1);
        const int n = static_cast<int>(items.size());
        selected_ = ((selected_ % n) + n) % n;
    }
    if ((pressed & kBtnCross) != 0u && !typing_code_) on_confirm(ctrl);
    if ((pressed & kBtnCircle) != 0u && !typing_code_) on_cancel(ctrl);
}

void MemoryCardOverlay::render(const MemoryCardSnapshot &snap, std::vector<std::uint8_t> &rgba_out) const {
    rgba_out.assign(static_cast<std::size_t>(kWidth * kHeight * 4), 0u);
    Canvas cv{rgba_out.data(), kWidth, kHeight};
    cv.fill_rect(0, 0, kWidth, kHeight, kBg);

    // Header bar
    cv.fill_rect(0, 0, kWidth, 24, kCardBg);
    cv.fill_rect(0, 23, kWidth, 1, kAccent);
    cv.draw_text(10, 8, "MEMORY CARD SYNC (E2EE)", kText, 1, 30);

    // Live Health Badge (top right)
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

    // Side-by-side save cards
    draw_save_card(cv, 10, 30, 225, 100, "THIS PC", snap.device_name, snap.local_save, "NO LOCAL BH2000.BIN SAVE");

    if (snap.phase == SyncPhase::kWaitingCode) {
        draw_save_card(cv, 245, 30, 225, 100, "PAIRING CODE", "5 MIN TTL",
                       SaveRecap{}, "", "ENTER ON OTHER DEVICE:", snap.short_code);
    } else if (snap.phase == SyncPhase::kVerifySas || snap.phase == SyncPhase::kWaitingPeerApprove) {
        draw_save_card(cv, 245, 30, 225, 100, "VERIFY PEER", snap.peer_device,
                       SaveRecap{}, "", "CHECK 4-DIGIT CODE MATCHES:", snap.sas_code);
    } else if (snap.phase == SyncPhase::kConnected) {
        draw_save_card(cv, 245, 30, 225, 100, "REMOTE DEVICE", snap.peer_device, snap.remote_save,
                       snap.remote_meta_received ? "NO SAVE ON REMOTE DEVICE" : "READING REMOTE SAVE...");
    } else {
        draw_save_card(cv, 245, 30, 225, 100, "REMOTE DEVICE",
                       snap.phase == SyncPhase::kWaitingPaired ? "WAITING..." : "NOT CONNECTED",
                       SaveRecap{}, "CREATE/JOIN A CODE OR PAIR");
    }

    // Status strip
    cv.fill_rect(10, 136, kWidth - 20, 18, kCardBg);
    cv.stroke_rect(10, 136, kWidth - 20, 18, kBorder);
    const Color scol = snap.status_is_error ? kErr : (snap.status_is_ok ? kOk : kText);
    cv.draw_text(16, 141, snap.status, scol, 1, 74);

    // Action list
    const auto items = build_items(snap);
    const int sel = items.empty() ? 0 : std::clamp(selected_, 0, static_cast<int>(items.size()) - 1);
    const int max_visible = 5;
    int start_idx = 0;
    if (sel >= max_visible) start_idx = sel - max_visible + 1;

    int y = 160;
    for (int i = start_idx; i < static_cast<int>(items.size()) && i < start_idx + max_visible; ++i) {
        const auto &it = items[static_cast<std::size_t>(i)];
        const bool is_sel = (i == sel);
        cv.fill_rect(10, y, kWidth - 20, 17, is_sel ? kCardSel : kCardBg);
        cv.stroke_rect(10, y, kWidth - 20, 17, is_sel ? kAccent : kBorder);
        const Color tcol = !it.enabled ? kMuted : (is_sel ? kText : Color{210, 218, 236, 255});
        cv.draw_text(16, y + 5, (is_sel ? "> " : "  ") + it.label, tcol, 1, 72);
        y += 19;
    }

    // Footer controls hint
    cv.fill_rect(0, kHeight - 16, kWidth, 16, kCardBg);
    cv.draw_text(10, kHeight - 11,
                 typing_code_ ? "TYPE 6-CHAR CODE  BACKSPACE: DEL  ENTER: JOIN  ESC: CANCEL"
                              : "UP/DN: MOVE   Z/ENTER: SELECT   X/ESC: BACK   F2: TOGGLE",
                 kMuted, 1, 76);
}

} // namespace hell2k
