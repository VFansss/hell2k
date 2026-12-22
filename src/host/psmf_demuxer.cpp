// SPDX-License-Identifier: MIT
// Clean-room PSMF0014 header parser and MPEG-2 PS demuxer.

#include "psmf_demuxer.hpp"

#include <cstring>

namespace hell2k {
namespace {

std::uint16_t be16(const std::uint8_t *p) noexcept {
    return static_cast<std::uint16_t>((static_cast<std::uint16_t>(p[0]) << 8u) | p[1]);
}

std::uint32_t be32(const std::uint8_t *p) noexcept {
    return (static_cast<std::uint32_t>(p[0]) << 24u) |
           (static_cast<std::uint32_t>(p[1]) << 16u) |
           (static_cast<std::uint32_t>(p[2]) << 8u) |
           static_cast<std::uint32_t>(p[3]);
}

std::uint64_t be48(const std::uint8_t *p) noexcept {
    std::uint64_t v = 0u;
    for (int i = 0; i < 6; ++i) v = (v << 8u) | p[i];
    return v;
}

bool decode_pes_pts(const std::uint8_t *p, std::uint64_t &pts) noexcept {
    if ((p[0] & 0xF1u) != 0x21u && (p[0] & 0xF1u) != 0x31u) return false;
    pts = (static_cast<std::uint64_t>(p[0] & 0x0Eu) << 29u) |
          (static_cast<std::uint64_t>(p[1]) << 22u) |
          (static_cast<std::uint64_t>(p[2] & 0xFEu) << 14u) |
          (static_cast<std::uint64_t>(p[3]) << 7u) |
          (static_cast<std::uint64_t>(p[4] >> 1u));
    return true;
}

} // namespace

bool parse_psmf_header(std::span<const std::uint8_t> data, PsmfInfo &out) noexcept {
    if (data.size() < 0x80u) return false;
    if (data[0] != 'P' || data[1] != 'S' || data[2] != 'M' || data[3] != 'F') return false;
    out = PsmfInfo{};
    out.stream_offset = be32(data.data() + 0x08u);
    out.stream_size = be32(data.data() + 0x0Cu);
    out.ep_map_offset = be32(data.data() + 0x10u);
    out.ep_map_entries = be32(data.data() + 0x14u);
    out.start_pts = be48(data.data() + 0x56u);
    out.end_pts = be48(data.data() + 0x5Cu);
    if (out.end_pts <= out.start_pts) out.end_pts = out.start_pts + 90000u;
    // Standard PSP PSMF stores width/height in 16-pixel macroblock units at 0x8E/0x8F if header >= 0x90.
    if (data.size() >= 0x90u && data[0x8Eu] > 0u && data[0x8Fu] > 0u) {
        out.width = static_cast<std::uint16_t>(data[0x8Eu] * 16u);
        out.height = static_cast<std::uint16_t>(data[0x8Fu] * 16u);
    }
    return true;
}

void demux_psmf_packs(std::span<const std::uint8_t> packs, std::vector<PsmfPacket> &out) {
    std::size_t pos = 0u;
    while (pos + 4u <= packs.size()) {
        // Scan for MPEG start code 00 00 01 XX
        if (packs[pos] != 0u || packs[pos + 1u] != 0u || packs[pos + 2u] != 1u) {
            ++pos;
            continue;
        }
        const std::uint8_t code = packs[pos + 3u];
        if (code == 0xBAu) { // Pack header (14 bytes + stuffing_length)
            if (pos + 14u > packs.size()) break;
            const std::size_t stuffing = packs[pos + 13u] & 0x07u;
            pos += 14u + stuffing;
            continue;
        }
        if (code == 0xB9u) { // Program end
            pos += 4u;
            continue;
        }
        if (pos + 6u > packs.size()) break;
        const std::uint16_t pes_len = be16(packs.data() + pos + 4u);
        const std::size_t pes_end = pos + 6u + pes_len;
        if (pes_len == 0u || pes_end > packs.size()) {
            pos += 4u;
            continue;
        }

        const bool is_video = (code >= 0xE0u && code <= 0xEFu);
        const bool is_audio = (code == 0xBDu);
        if ((is_video || is_audio) && pos + 9u <= pes_end) {
            const std::uint8_t flags = packs[pos + 7u];
            const std::uint8_t hdr_len = packs[pos + 8u];
            const std::size_t payload_start = pos + 9u + hdr_len;
            if (payload_start < pes_end) {
                PsmfPacket pkt;
                pkt.kind = is_video ? PsmfPacket::Kind::VideoAvc : PsmfPacket::Kind::AudioAtrac3Plus;
                pkt.stream_id = code;
                if ((flags & 0x80u) != 0u && hdr_len >= 5u && pos + 14u <= pes_end) {
                    pkt.has_pts = decode_pes_pts(packs.data() + pos + 9u, pkt.pts);
                }
                std::size_t data_off = payload_start;
                if (is_audio && data_off + 4u <= pes_end) {
                    // PSP private_stream_1 carries a 4-byte substream header before ATRAC3+ frames.
                    pkt.stream_id = packs[data_off];
                    data_off += 4u;
                }
                if (data_off < pes_end) {
                    pkt.payload.assign(packs.begin() + static_cast<std::ptrdiff_t>(data_off),
                                       packs.begin() + static_cast<std::ptrdiff_t>(pes_end));
                    out.push_back(std::move(pkt));
                }
            }
        }
        pos = pes_end;
    }
}

} // namespace hell2k
