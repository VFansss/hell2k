// SPDX-License-Identifier: MIT
// Clean-room PSMF0014 header parser and MPEG-2 Program Stream demuxer
// for PSP .pmf movie streams (H.264/AVC video + ATRAC3+ private audio).

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace hell2k {

struct PsmfInfo {
    std::uint32_t stream_offset{};
    std::uint32_t stream_size{};
    std::uint64_t start_pts{};
    std::uint64_t end_pts{};
    std::uint32_t ep_map_offset{};
    std::uint32_t ep_map_entries{};
    std::uint16_t width{480u};
    std::uint16_t height{272u};
};

struct PsmfPacket {
    enum class Kind : std::uint8_t { VideoAvc, AudioAtrac3Plus };
    Kind kind{Kind::VideoAvc};
    std::uint8_t stream_id{};
    std::uint64_t pts{};
    bool has_pts{};
    std::vector<std::uint8_t> payload;
};

[[nodiscard]] bool parse_psmf_header(std::span<const std::uint8_t> data, PsmfInfo &out) noexcept;

// Demuxes one or more 2048-byte MPEG-2 PS packs into Video (0xE0..0xEF) and
// Private-Stream-1 ATRAC3+ Audio (0xBD) packets.
void demux_psmf_packs(std::span<const std::uint8_t> packs, std::vector<PsmfPacket> &out);

} // namespace hell2k
