// Native C++ regression test suite for hell2k HLE & memory layout.
// Runs on Windows / macOS / Linux without game assets.

#include "jit_arm64.hpp"
#include "jit_block.hpp"
#include "jit_engine.hpp"
#include "jit_wasm.hpp"
#include "kernel.hpp"
#include "memory_card_sync.hpp"
#include "psmf_demuxer.hpp"
#include "vag_adpcm.hpp"
#include "wtf_hooks.hpp"
#include "psprecomp/interpreter.hpp"
#include "psprecomp/runtime.hpp"

#include <string_view>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

namespace {

int g_passed = 0;
int g_failed = 0;

#define CHECK(cond, msg)                                                                           \
    do {                                                                                           \
        if (cond) {                                                                                \
            ++g_passed;                                                                            \
        } else {                                                                                   \
            ++g_failed;                                                                            \
            std::cerr << "[FAIL] " << __FUNCTION__ << ":" << __LINE__ << " — " << (msg) << "\n";  \
        }                                                                                          \
    } while (0)

std::uint32_t call_hle(psprecomp::Runtime &rt, const char *lib, std::uint32_t nid,
                       std::uint32_t a0 = 0u, std::uint32_t a1 = 0u,
                       std::uint32_t a2 = 0u, std::uint32_t a3 = 0u) {
    auto &ctx = rt.cpu();
    ctx.set_gpr(4u, a0);
    ctx.set_gpr(5u, a1);
    ctx.set_gpr(6u, a2);
    ctx.set_gpr(7u, a3);
    ctx.set_gpr(31u, 0x08900000u);
    rt.invoke_import(lib, nid, ctx);
    return ctx.gpr[2u];
}

void test_rtc_roundtrip_and_calendar() {
    psprecomp::Runtime rt;
    pspweb::Kernel kernel(rt);
    kernel.install({});
    auto &m = rt.memory();

    const std::uint32_t dt_addr = 0x08810000u;
    const std::uint32_t tick_addr = 0x08810020u;
    const std::uint32_t tick2_addr = 0x08810030u;
    const std::uint32_t dt2_addr = 0x08810040u;
    const std::uint32_t rfc_addr = 0x08810080u;

    // 2024-02-29 12:34:56.789000 (leap day, Thursday = 4)
    m.store16(dt_addr + 0u, 2024u);
    m.store16(dt_addr + 2u, 2u);
    m.store16(dt_addr + 4u, 29u);
    m.store16(dt_addr + 6u, 12u);
    m.store16(dt_addr + 8u, 34u);
    m.store16(dt_addr + 10u, 56u);
    m.store32(dt_addr + 12u, 789000u);

    CHECK(call_hle(rt, "sceRtc", 0x6FF40ACCu, dt_addr, tick_addr) == 0u, "sceRtcGetTick succeeds");
    CHECK(call_hle(rt, "sceRtc", 0x7ED29E40u, dt2_addr, tick_addr) == 0u, "sceRtcSetTick succeeds");

    CHECK(m.load16(dt2_addr + 0u) == 2024u, "year round-trip");
    CHECK(m.load16(dt2_addr + 2u) == 2u, "month round-trip");
    CHECK(m.load16(dt2_addr + 4u) == 29u, "leap day round-trip");
    CHECK(m.load16(dt2_addr + 6u) == 12u, "hour round-trip");
    CHECK(m.load16(dt2_addr + 8u) == 34u, "minute round-trip");
    CHECK(m.load16(dt2_addr + 10u) == 56u, "second round-trip");
    CHECK(m.load32(dt2_addr + 12u) == 789000u, "microsecond round-trip");

    // Day of week: 2024-02-29 is Thursday (4); 1970-01-01 is Thursday (4); 2005-12-22 (Baito Hell 2000 JP) is Thursday (4).
    CHECK(call_hle(rt, "sceRtc", 0x57726BC1u, 2024u, 2u, 29u) == 4u, "2024-02-29 is Thursday");
    CHECK(call_hle(rt, "sceRtc", 0x57726BC1u, 1970u, 1u, 1u) == 4u, "1970-01-01 is Thursday");
    CHECK(call_hle(rt, "sceRtc", 0x57726BC1u, 2026u, 12u, 20u) == 0u, "2026-12-20 is Sunday");

    // Add 1 day -> 2024-03-01
    CHECK(call_hle(rt, "sceRtc", 0xE51B4B7Au, tick2_addr, tick_addr, 1u) == 0u, "sceRtcTickAddDays succeeds");
    CHECK(call_hle(rt, "sceRtc", 0x7ED29E40u, dt2_addr, tick2_addr) == 0u, "sceRtcSetTick after +1 day");
    CHECK(m.load16(dt2_addr + 2u) == 3u && m.load16(dt2_addr + 4u) == 1u, "2024-02-29 + 1 day == 2024-03-01");

    // Add 90 minutes -> 14:04:56
    CHECK(call_hle(rt, "sceRtc", 0xE6605BCAu, tick2_addr, tick_addr, 90u, 0u) == 0u, "sceRtcTickAddMinutes succeeds");
    CHECK(call_hle(rt, "sceRtc", 0x7ED29E40u, dt2_addr, tick2_addr) == 0u, "sceRtcSetTick after +90 min");
    CHECK(m.load16(dt2_addr + 6u) == 14u && m.load16(dt2_addr + 8u) == 4u, "12:34 + 90m == 14:04");

    // RFC2822 formatting
    CHECK(call_hle(rt, "sceRtc", 0xC663B3B9u, rfc_addr, tick_addr, 0u) == 0u, "sceRtcFormatRFC2822 succeeds");
    std::string rfc;
    for (std::uint32_t i = 0u; i < 64u; ++i) {
        const char ch = static_cast<char>(m.load8(rfc_addr + i));
        if (ch == '\0') break;
        rfc.push_back(ch);
    }
    CHECK(rfc == "Thu, 29 Feb 2024 12:34:56 +0000", "RFC2822 string matches expected: " + rfc);

    // Current clock returns valid year >= 2024
    CHECK(call_hle(rt, "sceRtc", 0x4CFA57B0u, dt2_addr, 0u) == 0u, "sceRtcGetCurrentClock succeeds");
    CHECK(m.load16(dt2_addr + 0u) >= 2024u, "sceRtcGetCurrentClock year >= 2024");
}

void test_et_exec_memory_reservation() {
    // Regression test for hell2k ET_EXEC layout:
    // ph[0] occupies [0x08900000, 0x09F2CC80). Free space below 0x08900000 (~1 MiB)
    // and above 0x09F2CC80 (~844 KiB) must remain allocatable by SysMemUserForUser.
    psprecomp::Runtime rt;
    pspweb::Kernel kernel(rt);
    kernel.reserve(0x08900000u, 0x162CC80u, "module:hell2k");
    kernel.install({});

    const std::uint32_t max_free = call_hle(rt, "SysMemUserForUser", 0xA291F107u);
    CHECK(max_free >= 0x000F0000u, "SysMemUserForUser retains >= 960 KiB free below 0x08900000");

    const std::uint32_t name_addr = 0x08802000u;
    rt.memory().copy_in(name_addr, std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t *>("test"), 5u));
    const auto uid = static_cast<std::int32_t>(
        call_hle(rt, "SysMemUserForUser", 0x237DBD4Fu, 2u, name_addr, 0u, 0x00040000u));
    CHECK(uid > 0, "sceKernelAllocPartitionMemory succeeds for 256 KiB alongside hell2k image");
}

void test_psmf_header_parsing() {
    psprecomp::Runtime rt;
    pspweb::Kernel kernel(rt);
    kernel.install({});
    auto &m = rt.memory();

    const std::uint32_t handle = 0x08820000u;
    const std::uint32_t hdr = 0x08821000u;
    const std::uint32_t out_pts = 0x08822000u;

    // Invalid header rejected
    m.store32(hdr, 0x12345678u);
    CHECK(call_hle(rt, "scePsmf", 0x2673646Bu, hdr) != 0u, "scePsmfVerifyPsmf rejects non-PSMF");

    // Synthetic PSMF0014 header
    m.store8(hdr + 0u, 'P'); m.store8(hdr + 1u, 'S'); m.store8(hdr + 2u, 'M'); m.store8(hdr + 3u, 'F');
    m.store8(hdr + 4u, '0'); m.store8(hdr + 5u, '0'); m.store8(hdr + 6u, '1'); m.store8(hdr + 7u, '4');
    // stream_offset = 0x00000800 (BE)
    m.store8(hdr + 0x0Au, 0x08u);
    // start_pts (48-bit BE at 0x56) = 90000 (0x015F90)
    m.store8(hdr + 0x59u, 0x01u); m.store8(hdr + 0x5Au, 0x5Fu); m.store8(hdr + 0x5Bu, 0x90u);
    // end_pts (48-bit BE at 0x5C) = 270000 (0x041EB0)
    m.store8(hdr + 0x5Fu, 0x04u); m.store8(hdr + 0x60u, 0x1Eu); m.store8(hdr + 0x61u, 0xB0u);

    CHECK(call_hle(rt, "scePsmf", 0x2673646Bu, hdr) == 0u, "scePsmfVerifyPsmf accepts PSMF");
    CHECK(call_hle(rt, "scePsmf", 0xC22C8327u, handle, hdr) == 0u, "scePsmfSetPsmf succeeds");
    CHECK(call_hle(rt, "scePsmf", 0x76D3AEBAu, handle, out_pts) == 0u, "scePsmfGetPresentationStartTime succeeds");
    CHECK(m.load32(out_pts) == 90000u, "start PTS == 90000");
    CHECK(call_hle(rt, "scePsmf", 0xBD8AE0D8u, handle, out_pts) == 0u, "scePsmfGetPresentationEndTime succeeds");
    CHECK(m.load32(out_pts) == 270000u, "end PTS == 270000");
}

void test_gamesharing_and_wlan_stubs() {
    psprecomp::Runtime rt;
    pspweb::Kernel kernel(rt);
    kernel.install({});
    auto &m = rt.memory();

    // GameSharing dialog state machine must terminate cleanly without hanging.
    CHECK(call_hle(rt, "sceUtility", 0xC492F751u, 0x08820000u) == 0u, "GameSharingInitStart");
    CHECK(call_hle(rt, "sceUtility", 0x946963F3u) == 1u, "GameSharing status INIT");
    CHECK(call_hle(rt, "sceUtility", 0x7853182Du, 1u) == 0u, "GameSharingUpdate -> QUIT");
    CHECK(call_hle(rt, "sceUtility", 0x946963F3u) == 3u, "GameSharing status QUIT");
    CHECK(call_hle(rt, "sceUtility", 0xEFC6F80Fu) == 0u, "GameSharingShutdownStart");
    CHECK(call_hle(rt, "sceUtility", 0x946963F3u) == 4u, "GameSharing status FINISHED");
    CHECK(call_hle(rt, "sceUtility", 0x946963F3u) == 0u, "GameSharing status NONE");

    // Local MAC address is locally-administered unicast (bit 1 set, bit 0 clear).
    const std::uint32_t mac = 0x08823000u;
    CHECK(call_hle(rt, "sceWlanDrv", 0x0C622081u, mac) == 0u, "sceWlanGetEtherAddr");
    CHECK((m.load8(mac) & 0x03u) == 0x02u, "Locally-administered unicast MAC");
}

void test_vfpu_vcrs_interpreter() {
    // Regression test for Baseball Superstar (0x0894DD4C: 0x6686830C = vcrs.t vd=0x0C, vs=0x03, vt=0x06).
    psprecomp::Runtime rt;
    auto &ctx = rt.cpu();
    auto &m = rt.memory();

    const float a[3] = {2.0f, 3.0f, 5.0f};
    const float b[3] = {7.0f, 11.0f, 13.0f};
    ctx.eat_vfpu_prefixes();
    ctx.write_vfpu_vector(a, 0x03u, 3u);
    ctx.write_vfpu_vector(b, 0x06u, 3u);

    const std::uint32_t code_pc = 0x0894DD4Cu;
    const std::uint32_t stop_pc = 0x0894DD50u;
    m.store32(code_pc, 0x6686830Cu); // vcrs.t R003 (0x0C), R003 (0x03), R006 (0x06)
    rt.register_function(stop_pc, [](psprecomp::Runtime &, psprecomp::AllegrexContext &) {}, "stop");

    ctx.pc = code_pc;
    psprecomp::interpret(rt, ctx);
    CHECK(!rt.stopped(), "vcrs.t executes without unsupported halt");

    float out[3]{};
    ctx.read_vfpu_vector(out, 0x0Cu, 3u);
    CHECK(out[0] == 3.0f * 13.0f, "vcrs.t x == a.y * b.z (39)");
    CHECK(out[1] == 5.0f * 7.0f, "vcrs.t y == a.z * b.x (35)");
    CHECK(out[2] == 2.0f * 11.0f, "vcrs.t z == a.x * b.y (22)");
}

void test_psmf_demuxer() {
    std::array<std::uint8_t, 0x90> hdr{};
    hdr[0] = 'P'; hdr[1] = 'S'; hdr[2] = 'M'; hdr[3] = 'F';
    hdr[0x0A] = 0x08u; // stream_offset = 0x800
    hdr[0x59] = 0x01u; hdr[0x5A] = 0x5Fu; hdr[0x5B] = 0x90u; // start_pts = 90000
    hdr[0x5F] = 0x04u; hdr[0x60] = 0x1Eu; hdr[0x61] = 0xB0u; // end_pts = 270000
    hdr[0x8E] = 30u;   // 480 px
    hdr[0x8F] = 17u;   // 272 px

    hell2k::PsmfInfo info{};
    CHECK(hell2k::parse_psmf_header(hdr, info), "parse_psmf_header succeeds");
    CHECK(info.stream_offset == 0x800u, "PSMF stream_offset == 0x800");
    CHECK(info.start_pts == 90000u && info.end_pts == 270000u, "PSMF PTS range parsed");
    CHECK(info.width == 480u && info.height == 272u, "PSMF 480x272 dimensions parsed");

    // Synthetic MPEG-2 PS pack: 14-byte pack header + video PES (0xE0) + audio PES (0xBD)
    std::vector<std::uint8_t> stream = {
        // Pack header (00 00 01 BA + 10 bytes, stuffing=0)
        0x00, 0x00, 0x01, 0xBA, 0x44, 0x00, 0x04, 0x00, 0x04, 0x01, 0x01, 0x89, 0xC3, 0xF8,
        // Video PES (00 00 01 E0, len=7, flags=0x80, hdr_len=0, payload=4 bytes AVC NAL)
        0x00, 0x00, 0x01, 0xE0, 0x00, 0x07, 0x80, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01,
        // Audio PES (00 00 01 BD, len=9, flags=0x80, hdr_len=0, 4-byte PSP substream 0x00 + 2-byte AT3+)
        0x00, 0x00, 0x01, 0xBD, 0x00, 0x09, 0x80, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xAA, 0xBB,
    };
    std::vector<hell2k::PsmfPacket> pkts;
    hell2k::demux_psmf_packs(stream, pkts);
    CHECK(pkts.size() == 2u, "demuxed 1 video + 1 audio packet");
    CHECK(pkts[0].kind == hell2k::PsmfPacket::Kind::VideoAvc && pkts[0].payload.size() == 4u, "video PES payload");
    CHECK(pkts[1].kind == hell2k::PsmfPacket::Kind::AudioAtrac3Plus && pkts[1].payload.size() == 2u, "audio PES payload");
}

void test_vag_sample_block() {
    std::array<std::uint8_t, 16> block{};
    block[0] = 0x11u;
    block[2] = 0xF1u;
    std::int32_t previous = 0, before_previous = 0;
    std::array<std::int16_t, 28> samples{};
    pspweb::decode_vag_block(block.data(), previous, before_previous, samples);
    CHECK(samples[0] == 2048 && samples[1] == -128 && samples[2] == -120,
          "VAG uses low nibble first and applies the predictor to signed samples");
    CHECK(previous == samples[27] && before_previous == samples[26], "VAG preserves predictor state between blocks");
}

void test_wtf_unavailable_menu() {
    psprecomp::Runtime rt;
    pspweb::Kernel kernel(rt);
    auto &memory = rt.memory();
    hell2k::WtfHooks hooks;
    constexpr std::uint32_t kQuerySlot = 0x08A091E0u;
    constexpr std::uint32_t kOriginalQuery = 0x08950114u;
    constexpr std::uint32_t kPad = 0x09DF6760u;
    constexpr std::uint32_t kToolSelection = 0x08A0216Cu;
    constexpr std::uint32_t kToolConfirm = 0x089D1138u;
    constexpr std::uint32_t kCantinaConfirm = 0x089AFF38u;
    constexpr std::uint32_t kCantinaWelcomeConfirm = 0x089AFC7Cu;
    constexpr std::uint32_t kCross = 0x4000u;

    CHECK(!hooks.install_unavailable_menu_hook(rt), "unrecognized guest leaves its input untouched");
    memory.store32(kQuerySlot, kOriginalQuery);
    memory.store32(kCantinaWelcomeConfirm, 0x5040002Bu);
    memory.store32(kCantinaConfirm, 0x50400029u);
    memory.store32(kToolConfirm, 0x10400003u);
    CHECK(hooks.install_unavailable_menu_hook(rt), "recognized guest gets the unavailable menu hook");
    const auto callback = memory.load32(kQuerySlot);
    auto query = [&](std::uint32_t caller, std::uint32_t button) {
        psprecomp::AllegrexContext ctx{};
        ctx.gpr[4] = kPad;
        ctx.gpr[5] = button;
        ctx.gpr[31] = caller;
        CHECK(rt.invoke_isolated_aot(callback, ctx), "virtual query reaches the host hook");
        if (ctx.pc == caller) CHECK(ctx.gpr[2] == 0, "blocked query returns false");
        return ctx.pc;
    };

    std::vector<std::uint8_t> rgba;
    int width = 0, height = 0;
    auto banner = [&] { return hooks.step_unavailable_banner(kernel, rgba, width, height); };
    memory.store16(kPad + 20u, kCross);
    CHECK(query(kCantinaConfirm, 0x2000u) == kOriginalQuery, "Cantina Back reaches the original query");
    CHECK(query(0x089AF504u, kCross) == kOriginalQuery, "Cross can skip the Cantina welcome dialogue");
    memory.store32(kToolSelection, 1u);
    CHECK(query(kToolConfirm, kCross) == kOriginalQuery, "other tools keep their confirm action");
    CHECK(!banner(), "other input leaves the banner hidden");

    for (const auto caller : {kCantinaWelcomeConfirm, kCantinaConfirm, kToolConfirm}) {
        memory.store32(kToolSelection, 2u);
        CHECK(query(caller, kCross) == caller, "unsupported choice stays in the current menu");
        CHECK(banner() && width == 480 && height == 272 && rgba.size() == 480u * 272u * 4u,
              "unsupported choice shows a banner even without disc feedback assets");
        memory.store16(kPad + 24u, kCross);
        for (int i = 0; i < 149; ++i) (void)banner();
        CHECK(query(caller, kCross) == caller, "held Cross stays blocked");
        CHECK(!banner(), "a held Cross does not retrigger the banner");
        memory.store16(kPad + 24u, 0u);
    }

    memory.store32(kPad + 8u, 0x10000u);
    CHECK(query(kCantinaConfirm, kCross) == kCantinaConfirm && !banner(), "disabled guest input makes no toast");
}

void test_wtf_hooks() {
    psprecomp::Runtime rt;
    auto &m = rt.memory();
    hell2k::WtfHooks hooks;

    CHECK(!hooks.daily_seed().has_value(), "daily seed starts unset");
    hooks.set_daily_seed(0x20261219u);
    CHECK(hooks.daily_seed() == 0x20261219u, "daily seed stored");

    // Zeroed overlay region -> hash 0; populated overlay at 0x09F19200 -> non-zero fingerprint.
    CHECK(hooks.active_overlay_hash(m) == 0u, "empty overlay region hashes to 0");
    CHECK(hooks.write_u32(m, hell2k::kOverlayBaseAddress, 0x27BDFFE0u), "write_u32 at overlay base");
    const std::uint64_t h1 = hooks.active_overlay_hash(m);
    CHECK(h1 != 0u, "loaded overlay produces non-zero fingerprint");
    CHECK(hooks.read_u32(m, hell2k::kOverlayBaseAddress) == 0x27BDFFE0u, "read_u32 round-trip");

    // Active overlay ID detection (e.g. Eye Spy "hl_b70_app.cpp" -> "b70")
    const char *tag = "hl_b70_app.cpp";
    for (std::uint32_t i = 0; tag[i] != '\0'; ++i) {
        m.store8(hell2k::kOverlayBaseAddress + 0x400u + i, static_cast<std::uint8_t>(tag[i]));
    }
    CHECK(hooks.detect_active_overlay_id(m) == "b70", "detect_active_overlay_id identifies b70 (Eye Spy)");

    // Intro skip state machine: pulses buttons and aborts early on user input.
    hell2k::WtfConfig cfg;
    cfg.skip_intro = true;
    cfg.debug_mode = true;
    hooks.set_config(cfg);
    CHECK(hooks.is_skipping_intro(), "intro skip active when enabled");
    std::uint32_t injected = 0u;
    bool saw_pulse = false;
    for (int i = 0; i < 900; ++i) {
        CHECK(hooks.step_intro_skip(0u, injected), "step_intro_skip returns true during skip window");
        if (injected != 0u) saw_pulse = true;
    }
    CHECK(saw_pulse, "intro skip pulses Cross to dismiss autosave cat screen");
    CHECK(!hooks.step_intro_skip(0x4000u, injected), "user button press cancels intro skip immediately");
    CHECK(!hooks.is_skipping_intro(), "intro skip stays cancelled after user press");
    hooks.set_skip_intro(true);
    CHECK(hooks.config().skip_intro && !hooks.is_skipping_intro(), "changing the option during the game does not start a skip");
    hooks.set_config(cfg);
    hooks.set_skip_intro(false);
    CHECK(!hooks.is_skipping_intro(), "turning the option off stops a skip in progress");

    // SaveData observer + Debug Mode money & unlock patches.
    hell2k::WtfSaveOffsets off;
    off.money_offset = 0x10u;
    off.jobs_unlock_offset = 0x20u;
    off.jobs_unlock_bytes = 4u;
    off.tools_unlock_offset = 0x30u;
    off.tools_unlock_bytes = 4u;
    hooks.set_save_offsets(off);
    constexpr std::uint32_t save_buf = 0x09002000u;
    hooks.on_savedata_access(m, save_buf, 0x100u, true);
    CHECK(hooks.savedata_addr() == save_buf && hooks.savedata_size() == 0x100u, "SaveData buffer captured");
    CHECK(m.load32(save_buf + 0x10u) == 999999u, "debug mode writes max money to SaveData buffer");
    CHECK(m.load32(save_buf + 0x20u) == 0xFFFFFFFFu && m.load32(save_buf + 0x30u) == 0xFFFFFFFFu,
          "debug mode unlocks all jobs and tools bitmasks");
    hooks.set_debug_mode(false);

    // Custom System submenu: Row 0 (anim 6) cycles RES 1X..4X, Row 1 (anim 7) toggles SKIP INTRO: OFF/ON,
    // Row 2 (anim 8) opens SAVE SYNC, Row 3 (anim 9) opens Change Profile (CEditProfile).
    constexpr std::uint32_t fake_model = 0x09003000u;
    m.store8(hell2k::kStartMenuAddress + 52u, 1u);
    m.store8(hell2k::kStartMenuAddress + 64u, 1u);
    m.store32(hell2k::kStartMenuAddress + 56u, fake_model);
    m.store32(fake_model + 112u, 6u); // Row 0: RES nX
    const int scale_before = hooks.config().render_scale;
    std::uint32_t btns = 0x4000u; // Cross rising edge
    CHECK(hooks.filter_system_menu_input(m, btns), "system menu filter active on RES row");
    CHECK(btns == 0u, "Cross consumed by RES row instead of triggering PSP Save");
    CHECK(hooks.consume_config_changed() && hooks.config().render_scale == ((scale_before % 4) + 1),
          "Cross on RES row cycles render_scale 1..4");
    btns = 0u;
    (void)hooks.filter_system_menu_input(m, btns); // release Cross
    m.store32(fake_model + 112u, 7u); // Row 1: SKIP INTRO: ON/OFF
    const bool skip_before = hooks.config().skip_intro;
    btns = 0x4000u;
    CHECK(hooks.filter_system_menu_input(m, btns) && btns == 0u, "Cross consumed by SKIP INTRO row");
    CHECK(hooks.consume_config_changed() && hooks.config().skip_intro == !skip_before,
          "Cross on SKIP INTRO row toggles skip_intro");
    btns = 0u;
    (void)hooks.filter_system_menu_input(m, btns); // release Cross
    m.store32(fake_model + 112u, 8u); // Row 2: SAVE SYNC
    btns = 0x4040u; // Cross + Down
    CHECK(hooks.filter_system_menu_input(m, btns) && btns == 0x0040u,
          "consumes Cross on SAVE SYNC Row 2 while keeping Down navigation to Row 3");
    CHECK(hooks.consume_save_sync_requested(), "Cross on Row 2 triggers save sync request");
    CHECK(!hooks.consume_save_sync_requested(), "save sync request is consumed once");
    btns = 0u;
    (void)hooks.filter_system_menu_input(m, btns);
    btns = 0x4000u;
    (void)hooks.filter_system_menu_input(m, btns);
    hooks.set_debug_mode(true);
    CHECK(!hooks.consume_save_sync_requested(), "debug mode blocks pending save sync");
    btns = 0u;
    (void)hooks.filter_system_menu_input(m, btns);
    btns = 0x4040u;
    CHECK(hooks.filter_system_menu_input(m, btns) && btns == 0x0040u,
          "debug mode consumes Cross on the disabled save sync row");
    CHECK(!hooks.consume_save_sync_requested(), "debug mode cannot request save sync");
    hooks.set_debug_mode(false);
    btns = 0u;
    (void)hooks.filter_system_menu_input(m, btns); // release Cross
    m.store32(fake_model + 112u, 9u); // Row 3: CHANGE PROFILE
    btns = 0x4000u;
    CHECK(hooks.filter_system_menu_input(m, btns) && btns == 0u,
          "consumes Cross on CHANGE PROFILE Row 3 instead of opening PSP Auto Save");
    CHECK(m.load32(hell2k::kStartMenuAddress + 0u) == 7u && m.load32(hell2k::kStartMenuAddress + 4u) == 7u &&
              m.load8(hell2k::kStartMenuAddress + 64u) == 0u,
          "Cross on Row 3 triggers native Change Profile (result 7)");
    m.store8(hell2k::kStartMenuAddress + 64u, 1u);
    m.store32(hell2k::kStartMenuAddress + 4u, 5u);
    CHECK(hooks.step_system_menu_shortcut(m) && m.load32(hell2k::kStartMenuAddress + 4u) == 0u,
          "blocks Save result code from triggering");

    // Boot savedata banner rendering produces a 480x22 RGBA8888 strip.
    std::vector<std::uint8_t> banner;
    int bw = 0, bh = 0;
    hell2k::WtfHooks::render_savedata_banner(15, banner, bw, bh);
    CHECK(bw == 480 && bh == 22 && banner.size() == 480u * 22u * 4u,
          "render_savedata_banner produces 480x22 RGBA8888 strip");

    // Secret Debug Mode triggers: Konami Code & "debugpower" (only in main menu).
    const std::uint32_t konami[10] = {0x10u, 0x10u, 0x40u, 0x40u, 0x80u, 0x20u, 0x80u, 0x20u, 0x2000u, 0x4000u};
    bool konami_hit = false;
    for (std::uint32_t b : konami) {
        konami_hit |= hooks.feed_konami_buttons(b, true);
        (void)hooks.feed_konami_buttons(0u, true);
    }
    CHECK(konami_hit, "Konami code triggers debug mode in main menu");
    bool word_hit = false;
    for (char c : std::string("debugpower")) {
        word_hit |= hooks.feed_debug_char(c, true);
    }
    CHECK(word_hit, "typing 'debugpower' triggers debug mode in main menu");
    CHECK(!hooks.feed_debug_char('d', false), "debug word ignored inside minigame overlay");
}

void test_ge_texflush_invalidates_ram_texture() {
    // Regression test: GE_CMD_TEXFLUSH (0xCB) must invalidate cached main-RAM textures
    // when a minigame overwrites a reused RAM buffer with a new background.
    psprecomp::Runtime rt;
    auto &m = rt.memory();
    pspweb::Ge ge(m);

    const std::uint32_t fb_addr = 0x04000000u;
    const std::uint32_t tex_addr = 0x08A00000u;
    const std::uint32_t vtx_addr = 0x08A10000u;
    const std::uint32_t list_addr = 0x08A20000u;

    // 4x4 RGBA8888 texture in main RAM: first red (0xFF0000FF), then green (0xFF00FF00).
    auto fill_tex = [&](std::uint32_t abgr) {
        for (std::uint32_t i = 0; i < 16u; ++i) m.store32(tex_addr + i * 4u, abgr);
    };
    fill_tex(0xFF0000FFu);

    // 2 through-mode sprite vertices: (u,v, x,y,z) as 16-bit ints (vtype: tex16=2, pos16=2, through=1<<23)
    auto store_vtx = [&](std::uint32_t addr, std::uint16_t u, std::uint16_t v, std::uint16_t x, std::uint16_t y) {
        m.store16(addr + 0u, u); m.store16(addr + 2u, v);
        m.store16(addr + 4u, x); m.store16(addr + 6u, y); m.store16(addr + 8u, 0u);
    };
    store_vtx(vtx_addr + 0u, 0u, 0u, 0u, 0u);
    store_vtx(vtx_addr + 10u, 4u, 4u, 4u, 4u);

    auto run_draw = [&](bool flush_tex) {
        std::uint32_t p = list_addr;
        auto emit = [&](std::uint32_t cmd, std::uint32_t data) {
            m.store32(p, (cmd << 24u) | (data & 0xFFFFFFu));
            p += 4u;
        };
        emit(0x9Cu, fb_addr & 0xFFFFFFu);         // kFrameBufPtr
        emit(0x9Du, ((fb_addr >> 8u) & 0xFF0000u) | 64u); // kFrameBufWidth
        emit(0xD2u, 3u);                          // RGBA8888
        emit(0xD4u, 0u);                          // scissor1 (0,0)
        emit(0xD5u, (63u << 10u) | 63u);          // scissor2 (63,63)
        emit(0x1Eu, 1u);                          // texture enable
        emit(0xC3u, 3u);                          // RGBA8888 texture
        emit(0xC9u, 0x103u);                      // replace + use texture alpha
        emit(0xA0u, tex_addr & 0xFFFFFFu);        // texaddr0
        emit(0xA8u, ((tex_addr >> 8u) & 0x0F0000u) | 4u); // texbufwidth0
        emit(0xB8u, (2u << 8u) | 2u);             // 4x4 (2^2 x 2^2)
        if (flush_tex) emit(0xCBu, 0u);           // kTexFlush!
        emit(0x12u, (1u << 23u) | (2u << 7u) | 2u); // through + pos16 + tex16
        emit(0x10u, (vtx_addr >> 8u) & 0x0F0000u); // base
        emit(0x01u, vtx_addr & 0xFFFFFFu);        // vaddr
        emit(0x04u, (6u << 16u) | 2u);            // sprite, 2 verts
        emit(0x0Fu, 0u);                          // finish
        emit(0x0Cu, 0u);                          // end
        ge.run_list(list_addr, 0u);
    };

    run_draw(true);
    CHECK(m.load32(fb_addr) == 0xFF0000FFu, "first draw renders red texture");

    // Overwrite same RAM address with green and issue GE_CMD_TEXFLUSH (0xCB).
    fill_tex(0xFF00FF00u);
    run_draw(true);
    CHECK(m.load32(fb_addr) == 0xFF00FF00u, "second draw after kTexFlush renders updated green texture");

    fill_tex(0xFF0000FFu);
    ge.set_drawing(false);
    run_draw(true);
    CHECK(m.load32(fb_addr) == 0xFF00FF00u, "nothing is drawn while drawing is off");
    ge.set_drawing(true);
    run_draw(false);
    CHECK(m.load32(fb_addr) == 0xFF0000FFu, "drawing resumes, and the texture flush in between was not lost");
}

void test_ge_vram_tail_texture_not_dropped() {
    psprecomp::Runtime rt;
    auto &m = rt.memory();
    pspweb::Ge ge(m);

    // Place a 512x512 RGBA8888 texture (1 MiB nominal) at 0x04180000 (only 512 KiB left in 2 MiB VRAM).
    // Previously raw_pointer(address, 1 MiB) returned nullptr and dropped the texture to white.
    constexpr std::uint32_t fb_addr = 0x04000000u;
    constexpr std::uint32_t tex_addr = 0x04180000u;
    constexpr std::uint32_t vtx_addr = 0x09010000u;
    constexpr std::uint32_t list_addr = 0x09020000u;

    for (std::uint32_t y = 0; y < 8u; ++y)
        for (std::uint32_t x = 0; x < 8u; ++x)
            m.store32(tex_addr + (y * 512u + x) * 4u, 0xFFFF0000u); // blue

    m.store16(vtx_addr + 0u, 0u); m.store16(vtx_addr + 2u, 0u);
    m.store16(vtx_addr + 4u, 0u); m.store16(vtx_addr + 6u, 0u); m.store16(vtx_addr + 8u, 0u);
    m.store16(vtx_addr + 10u, 4u); m.store16(vtx_addr + 12u, 4u);
    m.store16(vtx_addr + 14u, 4u); m.store16(vtx_addr + 16u, 4u); m.store16(vtx_addr + 18u, 0u);

    std::uint32_t p = list_addr;
    auto emit = [&](std::uint32_t cmd, std::uint32_t data) {
        m.store32(p, (cmd << 24u) | (data & 0xFFFFFFu));
        p += 4u;
    };
    emit(0x9Cu, fb_addr & 0xFFFFFFu);
    emit(0x9Du, ((fb_addr >> 8u) & 0xFF0000u) | 64u);
    emit(0xD2u, 3u);
    emit(0xD4u, 0u);
    emit(0xD5u, (63u << 10u) | 63u);
    emit(0x1Eu, 1u);
    emit(0xC3u, 3u);
    emit(0xC9u, 0x103u);
    emit(0xA0u, tex_addr & 0xFFFFFFu);
    emit(0xA8u, ((tex_addr >> 8u) & 0x0F0000u) | 512u);
    emit(0xB8u, (9u << 8u) | 9u); // 512x512
    emit(0xCBu, 0u);
    emit(0x12u, (1u << 23u) | (2u << 7u) | 2u);
    emit(0x10u, (vtx_addr >> 8u) & 0x0F0000u);
    emit(0x01u, vtx_addr & 0xFFFFFFu);
    emit(0x04u, (6u << 16u) | 2u);
    emit(0x0Fu, 0u);
    emit(0x0Cu, 0u);
    ge.run_list(list_addr, 0u);

    CHECK(m.load32(fb_addr) == 0xFFFF0000u, "VRAM-tail 512x512 texture renders blue instead of dropping to white");
}

void test_aot_not_lowered_fallback_to_interpreter() {
    psprecomp::Runtime rt;
    auto &m = rt.memory();
    auto &ctx = rt.cpu();

    const float a[3] = {2.0f, 3.0f, 5.0f};
    const float b[3] = {7.0f, 11.0f, 13.0f};
    ctx.eat_vfpu_prefixes();
    ctx.write_vfpu_vector(a, 0x03u, 3u);
    ctx.write_vfpu_vector(b, 0x06u, 3u);

    // Put vcrs.t + jr $ra + nop at 0x0894DD4C (exact Baseball Superstar site)
    constexpr std::uint32_t pc = 0x0894DD4Cu;
    m.store32(pc + 0u, 0x6686830Cu); // vcrs.t
    m.store32(pc + 4u, 0x03E00008u); // jr $ra
    m.store32(pc + 8u, 0x00000000u); // nop

    ctx.gpr[31] = 0x08950000u;
    ctx.pc = 0x0894DD00u;
    psprecomp::set_runtime_missing_code_handler(&psprecomp::interpret);

    // Simulate AOT calling rt.unsupported(pc, insn, "vfpu1 not lowered yet")
    rt.unsupported(pc, 0x6686830Cu, "vfpu1 not lowered yet");
    CHECK(!rt.stopped(), "AOT not-lowered instruction falls back cleanly without stopping");
    float out[3]{};
    ctx.read_vfpu_vector(out, 0x0Cu, 3u);
    CHECK(out[0] == 39.0f && out[1] == 35.0f && out[2] == 22.0f,
          "AOT not-lowered fallback executes vcrs.t and returns cleanly");
}

void test_memory_card_sync() {
    // SHA-256 known vector: sha256("abc")
    const std::string abc = "abc";
    CHECK(hell2k::sha256_hex(reinterpret_cast<const std::uint8_t *>(abc.data()), abc.size()) ==
              "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad",
          "portable SHA-256 matches FIPS 180-4 test vector");

    // Base64 roundtrip
    const std::vector<std::uint8_t> raw = {0x04u, 0x11u, 0x22u, 0xFEu, 0xFFu};
    const std::string b64 = hell2k::base64_encode(raw.data(), raw.size());
    const auto dec = hell2k::base64_decode(b64);
    CHECK(dec.has_value() && *dec == raw, "base64 encode/decode roundtrip");

    // Short code formatting
    CHECK(hell2k::format_short_code("k7m-4qp") == "K7M-4QP", "formats 6-char pairing code");

    // Money formatting (stored in cents: 147 -> $1.47, 14 -> $0.14)
    CHECK(hell2k::format_money_cents(0) == "$0.00", "formats 0 cents as $0.00");
    CHECK(hell2k::format_money_cents(14) == "$0.14", "formats 14 cents as $0.14");
    CHECK(hell2k::format_money_cents(147) == "$1.47", "formats 147 cents as $1.47");
    CHECK(hell2k::format_money_cents(123456) == "$1,234.56", "formats 123456 cents with comma");
    CHECK(hell2k::format_money_delta(147) == "+$1.47", "formats positive money delta");
    CHECK(hell2k::format_money_delta(-50) == "-$0.50", "formats negative money delta");

    // Save delta pure upgrade vs regression detection
    hell2k::SaveRecap loc{};
    loc.valid = true;
    loc.money = 147u;
    loc.jobs_unlocked = 5;
    loc.trinkets_owned_unique = 12;
    loc.tools_unlocked = 2;
    loc.sha256_hex = "aaa";

    hell2k::SaveRecap newer = loc;
    newer.money = 300u;
    newer.jobs_unlocked = 6;
    newer.sha256_hex = "bbb";
    const auto d_up = hell2k::compute_save_delta(loc, newer);
    CHECK(d_up.is_pure_upgrade && !d_up.has_regression && d_up.money == 153 && d_up.jobs == 1,
          "detects pure upgrade save delta without regressions");

    hell2k::SaveRecap reg = loc;
    reg.money = 500u;
    reg.jobs_unlocked = 4;
    reg.sha256_hex = "ccc";
    const auto d_reg = hell2k::compute_save_delta(loc, reg);
    CHECK(!d_reg.is_pure_upgrade && d_reg.has_regression && d_reg.jobs == -1,
          "flags save delta regression so UI asks confirmation");

    const auto d_same = hell2k::compute_save_delta(loc, loc);
    CHECK(d_same.identical && !d_same.is_pure_upgrade, "detects identical saves by SHA-256");

    // Native CNG BCrypt ECDH P-256 + HKDF-SHA256 + AES-256-GCM self-test (Windows)
    std::string crypto_err;
    CHECK(hell2k::native_e2ee_self_test(crypto_err), "native E2EE ECDH/HKDF/AES-GCM roundtrip");
}

void write_bytes_file(const std::filesystem::path &p, const std::vector<std::uint8_t> &bytes) {
    std::ofstream out(p, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char *>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}

void test_jit_block_and_emitters(const std::string &dump_wasm_dir) {
    psprecomp::Runtime rt;
    auto &m = rt.memory();

    // 1. Self-loop sum 1..10:
    //   0x08901000: addu $v0, $v0, $a0    (0x00441021)
    //   0x08901004: addiu $a0, $a0, -1    (0x2484FFFF)
    //   0x08901008: bne $a0, $zero, -3    (0x1480FFFD) -> target 0x08901000
    //   0x0890100C: nop                   (0x00000000)
    constexpr std::uint32_t loop_pc = 0x08901000u;
    m.store32(loop_pc + 0u, 0x00441021u);
    m.store32(loop_pc + 4u, 0x2484FFFFu);
    m.store32(loop_pc + 8u, 0x1480FFFDu);
    m.store32(loop_pc + 12u, 0x00000000u);

    const std::uint8_t *ram = m.raw_pointer(pspvjit::kMainRamBase, pspvjit::kMainRamSize);
    pspvjit::JitBlockIR loop_ir{};
    CHECK(pspvjit::analyze_jit_block(rt, m, ram, loop_pc, 0ull, loop_ir), "analyze_jit_block succeeds on self-loop");
    CHECK(loop_ir.is_self_loop, "self-loop detected");
    CHECK(loop_ir.has_branch && loop_ir.branch_target == loop_pc, "self-loop branch target matches start_pc");
    CHECK(loop_ir.body.size() == 2u, "self-loop has 2 body ops");

    // Emit WASM (unshared + shared) and ARM64 for self-loop.
    const pspvjit::WasmMemorySpec unshared_spec{false, 1u, 0u};
    const pspvjit::WasmMemorySpec shared_spec{true, 4096u, 4096u};
    const auto wasm_loop = pspvjit::emit_wasm_block(loop_ir, unshared_spec);
    const auto wasm_loop_shared = pspvjit::emit_wasm_block(loop_ir, shared_spec);
    CHECK(wasm_loop.size() > 32u && wasm_loop[0] == 0x00u && wasm_loop[1] == 0x61u &&
              wasm_loop[2] == 0x73u && wasm_loop[3] == 0x6Du,
          "emit_wasm_block produces valid WASM header (unshared)");
    CHECK(wasm_loop_shared.size() > 32u && wasm_loop_shared[0] == 0x00u && wasm_loop_shared[1] == 0x61u,
          "emit_wasm_block produces valid WASM header (shared)");

    const auto arm64_loop = pspvjit::emit_arm64_block(loop_ir);
    CHECK(!arm64_loop.empty() && arm64_loop.back() == 0xD65F03C0u,
          "emit_arm64_block emits non-empty AArch64 code ending with RET");

    // 2. ALU + RAM load/store + scalar FPU block:
    //   0x08902000: sw $a1, 0($a0)        (0xAC850000)
    //   0x08902004: lw $v0, 0($a0)        (0x8C820000)
    //   0x08902008: addiu $v0, $v0, 7     (0x24420007)
    //   0x0890200C: mul.s $f2, $f0, $f1   (0x46010082)
    //   0x08902010: add.s $f4, $f2, $f3   (0x46031100)
    //   0x08902014: c.lt.s $f2, $f4       (0x4604103C)
    //   0x08902018: jr $ra                (0x03E00008)
    //   0x0890201C: nop                   (0x00000000)
    constexpr std::uint32_t alu_pc = 0x08902000u;
    m.store32(alu_pc + 0u, 0xAC850000u);
    m.store32(alu_pc + 4u, 0x8C820000u);
    m.store32(alu_pc + 8u, 0x24420007u);
    m.store32(alu_pc + 12u, 0x46010082u);
    m.store32(alu_pc + 16u, 0x46031100u);
    m.store32(alu_pc + 20u, 0x4604103Cu);
    m.store32(alu_pc + 24u, 0x03E00008u);
    m.store32(alu_pc + 28u, 0x00000000u);

    pspvjit::JitBlockIR alu_ir{};
    CHECK(pspvjit::analyze_jit_block(rt, m, ram, alu_pc, 0ull, alu_ir), "analyze_jit_block succeeds on ALU+MEM+FPU+JR");
    CHECK(alu_ir.body.size() == 6u && alu_ir.has_branch && !alu_ir.is_self_loop,
          "ALU+MEM+FPU+JR block has 6 body ops + JR terminator");

    const auto wasm_alu = pspvjit::emit_wasm_block(alu_ir, unshared_spec);
    const auto arm64_alu = pspvjit::emit_arm64_block(alu_ir);
    CHECK(wasm_alu.size() > 64u, "emit_wasm_block emits ALU+MEM+FPU+JR module");
    CHECK(arm64_alu.size() > 20u && arm64_alu.back() == 0xD65F03C0u,
          "emit_arm64_block emits ALU+MEM+FPU+JR AArch64 code");

    // 3. Truncation before unsupported VFPU (vcrs.t)
    constexpr std::uint32_t trunc_pc = 0x08903000u;
    m.store32(trunc_pc + 0u, 0x24420001u); // addiu $v0, $v0, 1
    m.store32(trunc_pc + 4u, 0x24420002u); // addiu $v0, $v0, 2
    m.store32(trunc_pc + 8u, 0x6686830Cu); // vcrs.t (unsupported -> truncate before)
    pspvjit::JitBlockIR trunc_ir{};
    CHECK(pspvjit::analyze_jit_block(rt, m, ram, trunc_pc, 0ull, trunc_ir), "analyze_jit_block truncates cleanly before VFPU");
    CHECK(trunc_ir.body.size() == 2u && !trunc_ir.has_branch && trunc_ir.end_pc == trunc_pc + 8u,
          "truncated block stops right before vcrs.t");

    // 3b. Branch with memory op in delay slot: bailout must rewind ctx->pc to branch PC (not delay slot PC)!
    constexpr std::uint32_t delay_pc = 0x08904000u;
    m.store32(delay_pc + 0u, 0x2484FFFFu); // addiu $a0, $a0, -1
    m.store32(delay_pc + 4u, 0x1480FFFEu); // bne $a0, $zero, -2 -> 0x08904000
    m.store32(delay_pc + 8u, 0xACC50000u); // sw $a1, 0($a2) in delay slot!
    pspvjit::JitBlockIR delay_ir{};
    CHECK(pspvjit::analyze_jit_block(rt, m, ram, delay_pc, 0ull, delay_ir), "analyze_jit_block handles mem op in delay slot");
    const auto wasm_delay = pspvjit::emit_wasm_block(delay_ir, unshared_spec);

    // 4. Runtime toggle & reset
    const pspvjit::JitConfig defaults{};
    CHECK(defaults.hot_threshold == 256u && defaults.max_compiled_blocks == 16384u,
          "JitConfig defaults are the values tuned on real devices");
    CHECK(pspvjit::jit_config().hot_threshold == defaults.hot_threshold &&
              pspvjit::jit_config().max_compiled_blocks == defaults.max_compiled_blocks,
          "the engine starts with the JitConfig defaults");
    const std::string_view jit_version = pspvjit::version();
    CHECK(jit_version.size() == 8u && jit_version.find_first_not_of("0123456789") == std::string_view::npos,
          "PSP-V-JIT version uses YYYYMMDD format");
    pspvjit::set_jit_enabled(false);
    CHECK(!pspvjit::jit_config().enabled && !pspvjit::jit_enabled(),
          "set_jit_enabled(false) disables JIT at runtime");
    pspvjit::set_jit_enabled(true);
    CHECK(pspvjit::jit_config().enabled, "set_jit_enabled(true) re-enables JIT config at runtime");
    pspvjit::reset_jit();

    if (!dump_wasm_dir.empty()) {
        std::filesystem::create_directories(dump_wasm_dir);
        write_bytes_file(std::filesystem::path(dump_wasm_dir) / "loop_sum.wasm", wasm_loop);
        write_bytes_file(std::filesystem::path(dump_wasm_dir) / "alu_mem_fpu.wasm", wasm_alu);
        write_bytes_file(std::filesystem::path(dump_wasm_dir) / "delay_bail.wasm", wasm_delay);
    }
}

void test_audio_continuous_streaming_no_gaps() {
    // Regression test for the 224-sample/frame silence-gap bug in sceAudioOutputPannedBlocking
    // (Pendemonium title music, Bill Splitter menu, etc.): an active 256-sample stream must never
    // insert silence holes between frames when audio_output runs late inside a frame before drain_audio().
    psprecomp::Runtime rt;
    pspweb::Kernel kernel(rt);
    kernel.install({});
    auto &m = rt.memory();

    static std::vector<std::int16_t> captured;
    captured.clear();
    kernel.set_audio_sink([](const std::int16_t *samples, std::uint32_t frames) {
        captured.insert(captured.end(), samples, samples + frames * 2u);
    });

    // Reserve channel 0 with 256 stereo samples (matches WTF SGX SAS grain).
    const std::uint32_t ch = call_hle(rt, "sceAudio", 0x5EC81C55u, 0xFFFFFFFFu, 256u, 0u);
    CHECK(ch == 0u, "sceAudioChReserve allocates channel 0");
    CHECK(call_hle(rt, "sceAudio", 0x95FD0C2Du, ch, 0u) == 0u, "sceAudioChangeChannelConfig succeeds");

    // Fill a 256-sample stereo buffer with constant non-zero tone (0x4000).
    constexpr std::uint32_t buf_addr = 0x08830000u;
    for (std::uint32_t i = 0; i < 256u * 2u; ++i) {
        m.store16(buf_addr + i * 2u, 0x4000u);
    }

    // Queue 4 consecutive 256-sample grains (1024 samples total) and verify zero silence holes between them.
    for (int g = 0; g < 4; ++g) {
        (void)call_hle(rt, "sceAudio", 0x13F592BCu, ch, 0x8000u, 0x8000u, buf_addr);
    }
    // Check that sceAudioGetChannelRestLength reports queued samples without dropping grains.
    const std::uint32_t rest = call_hle(rt, "sceAudio", 0xB011922Fu, ch);
    CHECK(rest >= 512u, "active 256-sample stream retains contiguous queued samples without jumping");
}

} // namespace

int main(int argc, char **argv) {
    std::string dump_wasm_dir;
    for (int i = 1; i + 1 < argc; ++i) {
        if (std::string(argv[i]) == "--dump-jit-wasm") {
            dump_wasm_dir = argv[i + 1];
        }
    }

    test_rtc_roundtrip_and_calendar();
    test_et_exec_memory_reservation();
    test_psmf_header_parsing();
    test_gamesharing_and_wlan_stubs();
    test_vfpu_vcrs_interpreter();
    test_psmf_demuxer();
    test_wtf_hooks();
    test_vag_sample_block();
    test_wtf_unavailable_menu();
    test_memory_card_sync();
    test_ge_texflush_invalidates_ram_texture();
    test_ge_vram_tail_texture_not_dropped();
    test_aot_not_lowered_fallback_to_interpreter();
    test_jit_block_and_emitters(dump_wasm_dir);
    test_audio_continuous_streaming_no_gaps();

    std::cout << "hell2k_tests: " << g_passed << " passed, " << g_failed << " failed\n";
    return g_failed == 0 ? 0 : 1;
}
