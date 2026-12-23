// SPDX-License-Identifier: MIT
#pragma once

#include <algorithm>
#include <array>
#include <cstdint>

namespace pspweb {

// Decodes the samples in a PSP ADPCM block. The caller handles the flags byte.
inline void decode_vag_block(const std::uint8_t *block, std::int32_t &s1, std::int32_t &s2,
                             std::array<std::int16_t, 28> &samples) noexcept {
    static constexpr int kCoef[5][2] = {{0, 0}, {60, 0}, {115, -52}, {98, -55}, {122, -60}};
    const int shift = block[0] & 0xF;
    const int filter = std::min(block[0] >> 4, 4);
    for (std::size_t i = 0; i < samples.size(); ++i) {
        const int nibble = (block[2 + i / 2] >> ((i & 1) * 4)) & 0xF;
        std::int32_t sample = static_cast<std::int16_t>(static_cast<std::uint16_t>(nibble << 12)) >> shift;
        sample += (s1 * kCoef[filter][0] + s2 * kCoef[filter][1]) >> 6;
        sample = std::clamp(sample, -32768, 32767);
        s2 = s1;
        s1 = sample;
        samples[i] = static_cast<std::int16_t>(sample);
    }
}

} // namespace pspweb
