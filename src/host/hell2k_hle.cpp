// SPDX-License-Identifier: MIT
// Clean-room HLE additions for WTF: Work Time Fun (ULUS-10172 / hell2k).
// Covers the 65 PSP firmware imports not yet registered by psp-web-recomp:
//   - sceRtc (7 calendar/tick functions)
//   - Core / IO / Audio / Input / UMD (8 functions)
//   - sceUtility (4 GameSharing + 3 module load/unload no-ops)
//   - scePsmf (7 PSMF header/EP metadata functions)
//   - sceNet / sceNetAdhoc / sceNetAdhocctl / sceNetAdhocMatching / sceWlanDrv (36 offline stubs)

#include "kernel.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <map>
#include <string>

namespace pspweb {
namespace {

using Ctx = psprecomp::AllegrexContext;

constexpr std::uint32_t kErrorInvalidArg = 0x800201FEu;
constexpr std::uint32_t kErrorUnknownThread = 0x80020198u;
constexpr std::uint32_t kErrorPsmfInvalid = 0x80615002u;
constexpr std::uint32_t kErrorPsmfNotFound = 0x80615005u;

// PSP RTC epoch is 0001-01-01 00:00:00 UTC in microseconds.
// Days from 0001-01-01 to 1970-01-01 (Gregorian proleptic) = 719162.
constexpr std::int64_t kDays0001To1970 = 719162LL;
constexpr std::int64_t kUsPerSecond = 1000000LL;
constexpr std::int64_t kUsPerMinute = 60LL * kUsPerSecond;
constexpr std::int64_t kUsPerDay = 86400LL * kUsPerSecond;

// Public-domain Howard Hinnant civil calendar conversions (days since 1970-01-01).
std::int64_t days_from_civil(std::int64_t y, unsigned m, unsigned d) noexcept {
    y -= (m <= 2u) ? 1 : 0;
    const std::int64_t era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = static_cast<unsigned>(y - era * 400);
    const unsigned doy = (153u * (m + (m > 2u ? -3u : 9u)) + 2u) / 5u + d - 1u;
    const unsigned doe = yoe * 365u + yoe / 4u - yoe / 100u + doy;
    return era * 146097LL + static_cast<std::int64_t>(doe) - 719468LL;
}

void civil_from_days(std::int64_t z, int &year, int &month, int &day) noexcept {
    z += 719468LL;
    const std::int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    const unsigned doe = static_cast<unsigned>(z - era * 146097);
    const unsigned yoe = (doe - doe / 1460u + doe / 36524u - doe / 146096u) / 365u;
    const std::int64_t y = static_cast<std::int64_t>(yoe) + era * 400;
    const unsigned doy = doe - (365u * yoe + yoe / 4u - yoe / 100u);
    const unsigned mp = (5u * doy + 2u) / 153u;
    const unsigned d = doy - (153u * mp + 2u) / 5u + 1u;
    const unsigned m = mp + (mp < 10u ? 3u : -9u);
    year = static_cast<int>(y + (m <= 2u ? 1 : 0));
    month = static_cast<int>(m);
    day = static_cast<int>(d);
}

int day_of_week(int year, int month, int day) noexcept {
    // 1970-01-01 was Thursday (4). Sunday = 0 .. Saturday = 6.
    const std::int64_t days = days_from_civil(year, static_cast<unsigned>(month), static_cast<unsigned>(day));
    int dow = static_cast<int>((days + 4LL) % 7LL);
    if (dow < 0) dow += 7;
    return dow;
}

std::uint64_t datetime_to_tick(int year, int month, int day, int hour, int minute, int second, std::uint32_t us) noexcept {
    const std::int64_t days = days_from_civil(year, static_cast<unsigned>(month), static_cast<unsigned>(day)) + kDays0001To1970;
    if (days < 0) return 0u;
    const std::int64_t sec_of_day = static_cast<std::int64_t>(hour) * 3600LL +
                                    static_cast<std::int64_t>(minute) * 60LL +
                                    static_cast<std::int64_t>(second);
    return static_cast<std::uint64_t>(days * kUsPerDay + sec_of_day * kUsPerSecond + static_cast<std::int64_t>(us));
}

void write_psp_datetime(psprecomp::GuestMemory &m, std::uint32_t addr, std::uint64_t tick) {
    const std::int64_t total_days = static_cast<std::int64_t>(tick / static_cast<std::uint64_t>(kUsPerDay));
    const std::uint64_t rem_us = tick % static_cast<std::uint64_t>(kUsPerDay);
    const std::uint32_t sec_of_day = static_cast<std::uint32_t>(rem_us / static_cast<std::uint64_t>(kUsPerSecond));
    const std::uint32_t us = static_cast<std::uint32_t>(rem_us % static_cast<std::uint64_t>(kUsPerSecond));

    int year = 1, month = 1, day = 1;
    civil_from_days(total_days - kDays0001To1970, year, month, day);

    m.store16(addr + 0u, static_cast<std::uint16_t>(year));
    m.store16(addr + 2u, static_cast<std::uint16_t>(month));
    m.store16(addr + 4u, static_cast<std::uint16_t>(day));
    m.store16(addr + 6u, static_cast<std::uint16_t>(sec_of_day / 3600u));
    m.store16(addr + 8u, static_cast<std::uint16_t>((sec_of_day / 60u) % 60u));
    m.store16(addr + 10u, static_cast<std::uint16_t>(sec_of_day % 60u));
    m.store32(addr + 12u, us);
}

std::uint64_t read_u64_le(const psprecomp::GuestMemory &m, std::uint32_t addr) {
    return static_cast<std::uint64_t>(m.load32(addr)) |
           (static_cast<std::uint64_t>(m.load32(addr + 4u)) << 32u);
}

void write_u64_le(psprecomp::GuestMemory &m, std::uint32_t addr, std::uint64_t val) {
    m.store32(addr, static_cast<std::uint32_t>(val & 0xFFFFFFFFu));
    m.store32(addr + 4u, static_cast<std::uint32_t>(val >> 32u));
}

std::uint32_t read_be32(const psprecomp::GuestMemory &m, std::uint32_t addr) {
    return (static_cast<std::uint32_t>(m.load8(addr + 0u)) << 24u) |
           (static_cast<std::uint32_t>(m.load8(addr + 1u)) << 16u) |
           (static_cast<std::uint32_t>(m.load8(addr + 2u)) << 8u) |
           static_cast<std::uint32_t>(m.load8(addr + 3u));
}

std::uint64_t read_be48(const psprecomp::GuestMemory &m, std::uint32_t addr) {
    std::uint64_t v = 0u;
    for (std::uint32_t i = 0u; i < 6u; ++i) {
        v = (v << 8u) | static_cast<std::uint64_t>(m.load8(addr + i));
    }
    return v;
}

std::string read_cstr(const psprecomp::GuestMemory &m, std::uint32_t addr, std::size_t max_len = 512u) {
    if (addr == 0u) return {};
    std::string out;
    for (std::size_t i = 0u; i < max_len; ++i) {
        if (!m.contains(addr + static_cast<std::uint32_t>(i), 1u)) break;
        const char ch = static_cast<char>(m.load8(addr + static_cast<std::uint32_t>(i)));
        if (ch == '\0') break;
        out.push_back(ch);
    }
    return out;
}

struct PsmfStream {
    std::uint32_t stream_offset{};
    std::uint32_t stream_size{};
    std::uint64_t start_pts{90000u};
    std::uint64_t end_pts{180000u};
    std::uint32_t ep_map_offset{};
    std::uint32_t ep_map_entries{};
};

struct Hell2kState {
    UtilityDialog game_sharing{};
    std::map<std::uint32_t, PsmfStream> psmf_streams;
    int next_adhoc_handle{1};
};

Hell2kState &get_state(std::shared_ptr<void> &slot) {
    if (!slot) slot = std::make_shared<Hell2kState>();
    return *static_cast<Hell2kState *>(slot.get());
}

void finish_ret(Ctx &ctx, std::uint32_t value) {
    ctx.set_gpr(2u, value);
    ctx.pc = ctx.gpr[31u];
}

} // namespace

void Kernel::install_hell2k() {
    auto &m = rt_.memory();
    Hell2kState &st = get_state(hell2k_);

    auto add = [this](const char *lib, std::uint32_t nid, const char *name, std::function<std::uint32_t(Ctx &)> body) {
        static const bool trace = std::getenv("PSPWEB_TRACE_HLE") != nullptr;
        rt_.register_hle(lib, nid, [body, lib, name](psprecomp::Runtime &, Ctx &ctx) {
            const std::uint32_t a0 = ctx.gpr[4], a1 = ctx.gpr[5], a2 = ctx.gpr[6];
            const std::uint32_t result = body(ctx);
            if (trace) std::fprintf(stderr, "[hell2k:%s] %s(0x%X, 0x%X, 0x%X) -> 0x%X\n", lib, name, a0, a1, a2, result);
            finish_ret(ctx, result);
        });
        rt_.nids().add(lib, nid, name);
        char key[80];
        std::snprintf(key, sizeof key, "%s:0x%08X", lib, nid);
        registered_.insert(key);
    };

    // -----------------------------------------------------------------------
    // sceRtc (7 missing calendar / tick functions)
    // -----------------------------------------------------------------------
    add("sceRtc", 0x4CFA57B0u, "sceRtcGetCurrentClock", [&m](Ctx &ctx) -> std::uint32_t {
        const std::uint32_t out_addr = ctx.gpr[4];
        const auto tz_minutes = static_cast<std::int32_t>(ctx.gpr[5]);
        if (out_addr == 0u || !m.contains(out_addr, 16u)) return kErrorInvalidArg;
        const auto now = std::chrono::system_clock::now();
        const auto us_since_epoch = std::chrono::duration_cast<std::chrono::microseconds>(now.time_since_epoch()).count();
        const std::int64_t psp_tick = us_since_epoch + kDays0001To1970 * kUsPerDay + static_cast<std::int64_t>(tz_minutes) * kUsPerMinute;
        write_psp_datetime(m, out_addr, psp_tick > 0 ? static_cast<std::uint64_t>(psp_tick) : 0u);
        return 0u;
    });

    add("sceRtc", 0x6FF40ACCu, "sceRtcGetTick", [&m](Ctx &ctx) -> std::uint32_t {
        const std::uint32_t dt_addr = ctx.gpr[4];
        const std::uint32_t tick_addr = ctx.gpr[5];
        if (dt_addr == 0u || tick_addr == 0u || !m.contains(dt_addr, 16u) || !m.contains(tick_addr, 8u)) return kErrorInvalidArg;
        const int year = m.load16(dt_addr + 0u);
        const int month = m.load16(dt_addr + 2u);
        const int day = m.load16(dt_addr + 4u);
        const int hour = m.load16(dt_addr + 6u);
        const int minute = m.load16(dt_addr + 8u);
        const int second = m.load16(dt_addr + 10u);
        const std::uint32_t us = m.load32(dt_addr + 12u);
        write_u64_le(m, tick_addr, datetime_to_tick(year, month, day, hour, minute, second, us));
        return 0u;
    });

    add("sceRtc", 0x7ED29E40u, "sceRtcSetTick", [&m](Ctx &ctx) -> std::uint32_t {
        const std::uint32_t dt_addr = ctx.gpr[4];
        const std::uint32_t tick_addr = ctx.gpr[5];
        if (dt_addr == 0u || tick_addr == 0u || !m.contains(dt_addr, 16u) || !m.contains(tick_addr, 8u)) return kErrorInvalidArg;
        write_psp_datetime(m, dt_addr, read_u64_le(m, tick_addr));
        return 0u;
    });

    add("sceRtc", 0x57726BC1u, "sceRtcGetDayOfWeek", [](Ctx &ctx) -> std::uint32_t {
        const int year = static_cast<int>(ctx.gpr[4]);
        const int month = static_cast<int>(ctx.gpr[5]);
        const int day = static_cast<int>(ctx.gpr[6]);
        if (month < 1 || month > 12 || day < 1 || day > 31) return kErrorInvalidArg;
        return static_cast<std::uint32_t>(day_of_week(year, month, day));
    });

    add("sceRtc", 0xE51B4B7Au, "sceRtcTickAddDays", [&m](Ctx &ctx) -> std::uint32_t {
        const std::uint32_t dst = ctx.gpr[4], src = ctx.gpr[5];
        const auto days = static_cast<std::int32_t>(ctx.gpr[6]);
        if (dst == 0u || src == 0u || !m.contains(dst, 8u) || !m.contains(src, 8u)) return kErrorInvalidArg;
        const std::int64_t val = static_cast<std::int64_t>(read_u64_le(m, src)) + static_cast<std::int64_t>(days) * kUsPerDay;
        write_u64_le(m, dst, val > 0 ? static_cast<std::uint64_t>(val) : 0u);
        return 0u;
    });

    add("sceRtc", 0xE6605BCAu, "sceRtcTickAddMinutes", [&m](Ctx &ctx) -> std::uint32_t {
        const std::uint32_t dst = ctx.gpr[4], src = ctx.gpr[5];
        // SceInt64 minutes is passed in 64-bit aligned pair (a2/a3 = gpr[6]/gpr[7]).
        const auto minutes = static_cast<std::int64_t>(
            static_cast<std::uint64_t>(ctx.gpr[6]) | (static_cast<std::uint64_t>(ctx.gpr[7]) << 32u));
        if (dst == 0u || src == 0u || !m.contains(dst, 8u) || !m.contains(src, 8u)) return kErrorInvalidArg;
        const std::int64_t val = static_cast<std::int64_t>(read_u64_le(m, src)) + minutes * kUsPerMinute;
        write_u64_le(m, dst, val > 0 ? static_cast<std::uint64_t>(val) : 0u);
        return 0u;
    });

    add("sceRtc", 0xC663B3B9u, "sceRtcFormatRFC2822", [&m](Ctx &ctx) -> std::uint32_t {
        const std::uint32_t out_buf = ctx.gpr[4];
        const std::uint32_t tick_addr = ctx.gpr[5];
        const auto tz_min = static_cast<std::int32_t>(ctx.gpr[6]);
        if (out_buf == 0u || tick_addr == 0u || !m.contains(tick_addr, 8u)) return kErrorInvalidArg;
        const std::int64_t tick = static_cast<std::int64_t>(read_u64_le(m, tick_addr)) + static_cast<std::int64_t>(tz_min) * kUsPerMinute;
        const std::uint64_t adj = tick > 0 ? static_cast<std::uint64_t>(tick) : 0u;
        const std::int64_t total_days = static_cast<std::int64_t>(adj / static_cast<std::uint64_t>(kUsPerDay));
        const std::uint32_t sec_of_day = static_cast<std::uint32_t>((adj % static_cast<std::uint64_t>(kUsPerDay)) / static_cast<std::uint64_t>(kUsPerSecond));
        int year = 1, month = 1, day = 1;
        civil_from_days(total_days - kDays0001To1970, year, month, day);
        static constexpr const char *kDow[7] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
        static constexpr const char *kMon[12] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
        const char sign = tz_min < 0 ? '-' : '+';
        const int abs_tz = tz_min < 0 ? -tz_min : tz_min;
        char formatted[64];
        std::snprintf(formatted, sizeof formatted, "%s, %02d %s %04d %02u:%02u:%02u %c%02d%02d",
                      kDow[day_of_week(year, month, day)], day, kMon[std::clamp(month - 1, 0, 11)], year,
                      sec_of_day / 3600u, (sec_of_day / 60u) % 60u, sec_of_day % 60u,
                      sign, abs_tz / 60, abs_tz % 60);
        const std::size_t len = std::strlen(formatted) + 1u;
        if (!m.contains(out_buf, static_cast<std::uint32_t>(len))) return kErrorInvalidArg;
        m.copy_in(out_buf, std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t *>(formatted), len));
        return 0u;
    });

    // -----------------------------------------------------------------------
    // Core / IO / Input / Audio / UMD (8 missing functions)
    // -----------------------------------------------------------------------
    add("ThreadManForUser", 0x9944F31Fu, "sceKernelSuspendThread", [this](Ctx &ctx) -> std::uint32_t {
        const auto uid = static_cast<std::int32_t>(ctx.gpr[4]);
        auto it = threads_.find(uid);
        if (it == threads_.end()) return kErrorUnknownThread;
        if (it->second.state == ThreadState::Ready || it->second.state == ThreadState::Running) {
            it->second.state = ThreadState::Dormant;
        }
        return 0u;
    });

    add("ThreadManForUser", 0x75156E8Fu, "sceKernelResumeThread", [this](Ctx &ctx) -> std::uint32_t {
        const auto uid = static_cast<std::int32_t>(ctx.gpr[4]);
        auto it = threads_.find(uid);
        if (it == threads_.end()) return kErrorUnknownThread;
        if (it->second.state == ThreadState::Dormant) {
            it->second.state = ThreadState::Ready;
            it->second.ready_sequence = ++ready_sequence_;
        }
        return 0u;
    });

    add("ThreadManForUser", 0x52089CA1u, "sceKernelGetThreadStackFreeSize", [this](Ctx &ctx) -> std::uint32_t {
        const auto arg = static_cast<std::int32_t>(ctx.gpr[4]);
        const std::int32_t uid = (arg == 0) ? current_uid_ : arg;
        auto it = threads_.find(uid);
        if (it == threads_.end()) return kErrorUnknownThread;
        const Thread &t = it->second;
        const std::uint32_t stack_bottom = t.stack_top - t.stack_size;
        const std::uint32_t sp = (uid == current_uid_) ? ctx.gpr[29] : t.ctx.gpr[29];
        if (sp > stack_bottom && sp <= t.stack_top) return sp - stack_bottom;
        return t.stack_size / 2u;
    });

    add("IoFileMgrForUser", 0x779103A0u, "sceIoRename", [this, &m](Ctx &ctx) -> std::uint32_t {
        const std::string old_p = read_cstr(m, ctx.gpr[4]);
        const std::string new_p = read_cstr(m, ctx.gpr[5]);
        if (old_p.empty() || new_p.empty()) return kErrorInvalidArg;
        auto resolve_ms = [this](const std::string &p) -> std::filesystem::path {
            std::string rel = p;
            if (rel.rfind("ms0:/", 0) == 0) rel = rel.substr(5);
            else if (rel.rfind("ms0:", 0) == 0) rel = rel.substr(4);
            while (!rel.empty() && rel.front() == '/') rel.erase(rel.begin());
            return memstick_root_ / rel;
        };
        std::error_code ec;
        std::filesystem::rename(resolve_ms(old_p), resolve_ms(new_p), ec);
        return ec ? 0x80010002u : 0u;
    });

    add("UtilsForUser", 0x37FB5C42u, "sceKernelGetGPI", [](Ctx &) -> std::uint32_t { return 0u; });

    add("sceCtrl", 0x02BAAD91u, "sceCtrlGetSamplingCycle", [&m](Ctx &ctx) -> std::uint32_t {
        if (ctx.gpr[4] != 0u && m.contains(ctx.gpr[4], 4u)) m.store32(ctx.gpr[4], 0u);
        return 0u;
    });

    add("sceSasCore", 0xB7660A23u, "__sasSetNoise", [](Ctx &) -> std::uint32_t { return 0u; });
    add("sceUmdUser", 0xE83742BAu, "sceUmdDeactivate", [](Ctx &) -> std::uint32_t { return 0u; });

    // -----------------------------------------------------------------------
    // sceUtility (GameSharing dialog + module load/unload no-ops)
    // -----------------------------------------------------------------------
    add("sceUtility", 0x1579A159u, "sceUtilityLoadNetModule", [](Ctx &) -> std::uint32_t { return 0u; });
    add("sceUtility", 0x64D50C56u, "sceUtilityUnloadNetModule", [](Ctx &) -> std::uint32_t { return 0u; });
    add("sceUtility", 0xF7D8D092u, "sceUtilityUnloadAvModule", [](Ctx &) -> std::uint32_t { return 0u; });

    add("sceUtility", 0xC492F751u, "sceUtilityGameSharingInitStart", [&st](Ctx &ctx) -> std::uint32_t {
        st.game_sharing.params = ctx.gpr[4];
        st.game_sharing.status = 1u; // PSP_UTILITY_DIALOG_INIT
        return 0u;
    });
    add("sceUtility", 0x7853182Du, "sceUtilityGameSharingUpdate", [&st](Ctx &) -> std::uint32_t {
        if (st.game_sharing.status == 1u) st.game_sharing.status = 2u;      // VISIBLE
        else if (st.game_sharing.status == 2u) st.game_sharing.status = 3u; // QUIT (auto-cancel offline)
        return 0u;
    });
    add("sceUtility", 0xEFC6F80Fu, "sceUtilityGameSharingShutdownStart", [&st](Ctx &) -> std::uint32_t {
        st.game_sharing.status = 4u; // FINISHED
        return 0u;
    });
    add("sceUtility", 0x946963F3u, "sceUtilityGameSharingGetStatus", [&st](Ctx &) -> std::uint32_t {
        const std::uint32_t s = st.game_sharing.status;
        if (s == 1u) st.game_sharing.status = 2u;
        else if (s == 4u) st.game_sharing.status = 0u; // NONE after guest reads FINISHED
        return s;
    });

    // -----------------------------------------------------------------------
    // scePsmf (7 PSMF header/EP metadata functions — clean-room parser)
    // -----------------------------------------------------------------------
    add("scePsmf", 0x2673646Bu, "scePsmfVerifyPsmf", [&m](Ctx &ctx) -> std::uint32_t {
        const std::uint32_t buf = ctx.gpr[4];
        if (buf == 0u || !m.contains(buf, 8u)) return kErrorPsmfInvalid;
        if (m.load8(buf) == 'P' && m.load8(buf + 1u) == 'S' &&
            m.load8(buf + 2u) == 'M' && m.load8(buf + 3u) == 'F') {
            return 0u;
        }
        return kErrorPsmfInvalid;
    });

    add("scePsmf", 0xC22C8327u, "scePsmfSetPsmf", [&m, &st](Ctx &ctx) -> std::uint32_t {
        const std::uint32_t handle = ctx.gpr[4];
        const std::uint32_t header = ctx.gpr[5];
        if (handle == 0u || header == 0u || !m.contains(header, 0x80u)) return kErrorPsmfInvalid;
        if (m.load8(header) != 'P' || m.load8(header + 1u) != 'S' ||
            m.load8(header + 2u) != 'M' || m.load8(header + 3u) != 'F') {
            return kErrorPsmfInvalid;
        }
        PsmfStream ps{};
        ps.stream_offset = read_be32(m, header + 0x08u);
        ps.stream_size = read_be32(m, header + 0x0Cu);
        // PSMF 0014 stores 48-bit big-endian presentation start/end PTS at 0x56 and 0x5C.
        ps.start_pts = read_be48(m, header + 0x56u);
        ps.end_pts = read_be48(m, header + 0x5Cu);
        if (ps.end_pts <= ps.start_pts) ps.end_pts = ps.start_pts + 90000u;
        ps.ep_map_offset = read_be32(m, header + 0x10u);
        ps.ep_map_entries = read_be32(m, header + 0x14u);
        st.psmf_streams[handle] = ps;
        return 0u;
    });

    add("scePsmf", 0x0C120E1Du, "scePsmfSpecifyStreamWithStreamTypeNumber", [](Ctx &) -> std::uint32_t {
        return 0u;
    });

    add("scePsmf", 0x76D3AEBAu, "scePsmfGetPresentationStartTime", [&m, &st](Ctx &ctx) -> std::uint32_t {
        const std::uint32_t handle = ctx.gpr[4], out = ctx.gpr[5];
        if (out == 0u || !m.contains(out, 4u)) return kErrorInvalidArg;
        auto it = st.psmf_streams.find(handle);
        const std::uint64_t pts = (it != st.psmf_streams.end()) ? it->second.start_pts : 90000u;
        m.store32(out, static_cast<std::uint32_t>(pts & 0xFFFFFFFFu));
        return 0u;
    });

    add("scePsmf", 0xBD8AE0D8u, "scePsmfGetPresentationEndTime", [&m, &st](Ctx &ctx) -> std::uint32_t {
        const std::uint32_t handle = ctx.gpr[4], out = ctx.gpr[5];
        if (out == 0u || !m.contains(out, 4u)) return kErrorInvalidArg;
        auto it = st.psmf_streams.find(handle);
        const std::uint64_t pts = (it != st.psmf_streams.end()) ? it->second.end_pts : 180000u;
        m.store32(out, static_cast<std::uint32_t>(pts & 0xFFFFFFFFu));
        return 0u;
    });

    add("scePsmf", 0x971A3A90u, "scePsmfCheckEPmap", [&st](Ctx &ctx) -> std::uint32_t {
        auto it = st.psmf_streams.find(ctx.gpr[4]);
        if (it == st.psmf_streams.end() || it->second.ep_map_entries == 0u) return kErrorPsmfNotFound;
        return 0u;
    });

    add("scePsmf", 0x7C0E7AC3u, "scePsmfGetEPWithTimestamp", [&m, &st](Ctx &ctx) -> std::uint32_t {
        const std::uint32_t handle = ctx.gpr[4];
        const std::uint32_t ts = ctx.gpr[5];
        const std::uint32_t out = ctx.gpr[6];
        if (out == 0u || !m.contains(out, 16u)) return kErrorInvalidArg;
        auto it = st.psmf_streams.find(handle);
        const std::uint32_t off = (it != st.psmf_streams.end()) ? it->second.stream_offset : 0x800u;
        m.store32(out + 0u, ts);
        m.store32(out + 4u, off);
        m.store32(out + 8u, 0u);
        m.store32(out + 12u, 0u);
        return 0u;
    });

    // -----------------------------------------------------------------------
    // Offline Networking / WLAN Stubs (36 functions — unblocks single-player)
    // -----------------------------------------------------------------------
    auto write_mac = [&m](std::uint32_t addr) -> std::uint32_t {
        if (addr == 0u || !m.contains(addr, 6u)) return kErrorInvalidArg;
        static constexpr std::array<std::uint8_t, 6> kMac = {0x02u, 0x00u, 0x48u, 0x45u, 0x4Cu, 0x32u};
        m.copy_in(addr, kMac);
        return 0u;
    };

    add("sceWlanDrv", 0x0C622081u, "sceWlanGetEtherAddr", [write_mac](Ctx &ctx) { return write_mac(ctx.gpr[4]); });
    add("sceNet", 0x0BF0A3AEu, "sceNetGetLocalEtherAddr", [write_mac](Ctx &ctx) { return write_mac(ctx.gpr[4]); });
    add("sceNet", 0x39AF39A6u, "sceNetInit", [](Ctx &) { return 0u; });
    add("sceNet", 0x281928A9u, "sceNetTerm", [](Ctx &) { return 0u; });

    auto ret0 = [](Ctx &) -> std::uint32_t { return 0u; };
    auto ret_handle = [&st](Ctx &) -> std::uint32_t { return static_cast<std::uint32_t>(st.next_adhoc_handle++); };

    // sceNetAdhoc (13)
    add("sceNetAdhoc", 0xE1D621D7u, "sceNetAdhocInit", ret0);
    add("sceNetAdhoc", 0xA62C6F57u, "sceNetAdhocTerm", ret0);
    add("sceNetAdhoc", 0x877F6D66u, "sceNetAdhocPtpOpen", ret_handle);
    add("sceNetAdhoc", 0xFC6FC07Bu, "sceNetAdhocPtpConnect", ret0);
    add("sceNetAdhoc", 0xE08BDAC1u, "sceNetAdhocPtpListen", ret_handle);
    add("sceNetAdhoc", 0x9DF81198u, "sceNetAdhocPtpAccept", ret_handle);
    add("sceNetAdhoc", 0x157E6225u, "sceNetAdhocPtpClose", ret0);
    add("sceNetAdhoc", 0x7F75C338u, "sceNetAdhocGameModeCreateMaster", ret_handle);
    add("sceNetAdhoc", 0x3278AB0Cu, "sceNetAdhocGameModeCreateReplica", ret_handle);
    add("sceNetAdhoc", 0x98C204C8u, "sceNetAdhocGameModeUpdateMaster", ret0);
    add("sceNetAdhoc", 0xFA324B4Eu, "sceNetAdhocGameModeUpdateReplica", ret0);
    add("sceNetAdhoc", 0xA0229362u, "sceNetAdhocGameModeDeleteMaster", ret0);
    add("sceNetAdhoc", 0x0B2228E9u, "sceNetAdhocGameModeDeleteReplica", ret0);

    // sceNetAdhocctl (11)
    add("sceNetAdhocctl", 0xE26F226Eu, "sceNetAdhocctlInit", ret0);
    add("sceNetAdhocctl", 0x9D689E13u, "sceNetAdhocctlTerm", ret0);
    add("sceNetAdhocctl", 0x0AD043EDu, "sceNetAdhocctlConnect", ret0);
    add("sceNetAdhocctl", 0x34401D65u, "sceNetAdhocctlDisconnect", ret0);
    add("sceNetAdhocctl", 0x20B317A0u, "sceNetAdhocctlAddHandler", ret_handle);
    add("sceNetAdhocctl", 0x6402490Bu, "sceNetAdhocctlDelHandler", ret0);
    add("sceNetAdhocctl", 0xE162CB14u, "sceNetAdhocctlGetPeerList", [&m](Ctx &ctx) -> std::uint32_t {
        if (ctx.gpr[4] != 0u && m.contains(ctx.gpr[4], 4u)) m.store32(ctx.gpr[4], 0u);
        return 0u;
    });
    add("sceNetAdhocctl", 0x81AEE1BEu, "sceNetAdhocctlGetScanInfo", [&m](Ctx &ctx) -> std::uint32_t {
        if (ctx.gpr[4] != 0u && m.contains(ctx.gpr[4], 4u)) m.store32(ctx.gpr[4], 0u);
        return 0u;
    });
    add("sceNetAdhocctl", 0xA5C055CEu, "sceNetAdhocctlCreateEnterGameMode", ret0);
    add("sceNetAdhocctl", 0x1FF89745u, "sceNetAdhocctlJoinEnterGameMode", ret0);
    add("sceNetAdhocctl", 0xCF8E084Du, "sceNetAdhocctlExitGameMode", ret0);

    // sceNetAdhocMatching (8)
    add("sceNetAdhocMatching", 0x2A2A1E07u, "sceNetAdhocMatchingInit", ret0);
    add("sceNetAdhocMatching", 0x7945ECDAu, "sceNetAdhocMatchingTerm", ret0);
    add("sceNetAdhocMatching", 0xCA5EDA6Fu, "sceNetAdhocMatchingCreate", ret_handle);
    add("sceNetAdhocMatching", 0xF16EAF4Fu, "sceNetAdhocMatchingDelete", ret0);
    add("sceNetAdhocMatching", 0x93EF3843u, "sceNetAdhocMatchingStart", ret0);
    add("sceNetAdhocMatching", 0x32B156B3u, "sceNetAdhocMatchingStop", ret0);
    add("sceNetAdhocMatching", 0x5E3D4B79u, "sceNetAdhocMatchingSelectTarget", ret0);
    add("sceNetAdhocMatching", 0xEA3C6108u, "sceNetAdhocMatchingCancelTarget", ret0);
}

} // namespace pspweb
