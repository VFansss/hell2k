// SPDX-License-Identifier: MIT

#include "wtf_hooks.hpp"

#include "kernel.hpp"
#include "psprecomp/deflate.hpp"
#include "vag_adpcm.hpp"

#include <algorithm>
#include <array>
#include <span>
#include <string_view>

namespace hell2k {
namespace {

using Bytes = std::span<const std::uint8_t>;

constexpr auto kArchiveIndex = "PSP_GAME/USRDIR/data_en.pkh";
constexpr auto kArchiveData = "PSP_GAME/USRDIR/data_en.pkb";
constexpr std::uint32_t kMaxFeedbackPack = 1024u * 1024u;

bool tagged(Bytes bytes, std::size_t offset, std::string_view tag) {
    return offset <= bytes.size() && tag.size() <= bytes.size() - offset &&
        std::equal(tag.begin(), tag.end(), bytes.begin() + offset);
}

std::uint32_t le(Bytes bytes, std::size_t offset, unsigned size = 4) {
    std::uint32_t value = 0;
    for (unsigned i = 0; i < size; ++i) value |= std::uint32_t{bytes[offset + i]} << (i * 8);
    return value;
}

std::vector<std::uint8_t> inflate_feedback_pack(Bytes gzip) {
    // Both disc entries have a GZIP filename field and an eight-byte trailer.
    if (gzip.size() < 19 || le(gzip, 0) != 0x08088B1Fu) return {};
    const auto trailer = gzip.end() - 8;
    const auto filename_end = std::find(gzip.begin() + 10, trailer, 0);
    if (filename_end == trailer) return {};
    const auto deflate = gzip.subspan(static_cast<std::size_t>(filename_end - gzip.begin()) + 1,
                                     static_cast<std::size_t>(trailer - filename_end - 1));
    const std::uint32_t size = le(gzip, gzip.size() - 4);
    if (size == 0 || size > kMaxFeedbackPack || deflate.empty()) return {};

    constexpr auto output = psprecomp::GuestMemory::kPhysicalBase;
    psprecomp::GuestMemory scratch;
    const auto input = output + scratch.size() - static_cast<std::uint32_t>(deflate.size());
    std::copy(deflate.begin(), deflate.end(), scratch.raw_pointer(input, deflate.size()));
    const auto result = psprecomp::inflate_raw_deflate(scratch, output, size, input);
    if (result.status != psprecomp::RawDeflateStatus::Ok || result.output_size != size ||
        result.input_consumed != deflate.size()) return {};
    const auto *pixels = scratch.raw_pointer(output, size);
    return {pixels, pixels + size};
}

Bytes pack_entry(Bytes pack, std::uint32_t slot) {
    if (!tagged(pack, 0, "bpk") || pack.size() < 16 || le(pack, 4) <= slot) return {};
    const std::size_t table = le(pack, 12);
    if (table > pack.size() || (slot + 2u) * 4u > pack.size() - table) return {};
    const auto start = le(pack, table + slot * 4u);
    const auto end = le(pack, table + (slot + 1u) * 4u);
    return start <= end && end <= pack.size() ? pack.subspan(start, end - start) : Bytes{};
}

std::vector<std::uint8_t> decode_face(Bytes pack, int &width, int &height) {
    // b11_tx104_001_syouten_ng.gim, an indexed-8 PSP texture with a RGBA4444 palette.
    const auto image = pack_entry(pack, 77);
    if (image.size() < 0x90 || !tagged(image, 0, "MIG.00.1PSP") ||
        le(image, 0x44, 2) != 5 || le(image, 0x46, 2) != 1) return {};
    const auto w = le(image, 0x48, 2);
    const auto h = le(image, 0x4A, 2);
    const std::size_t palette_chunk = le(image, 0x34) + std::size_t{0x30};
    constexpr std::size_t kPaletteDataOffset = 0x50;
    constexpr std::size_t kImageDataOffset = 0x90;
    if (w == 0 || w > 480 || w % 16 != 0 || h == 0 || h > 272 || h % 8 != 0 ||
        palette_chunk < kImageDataOffset + w * h || palette_chunk > image.size() ||
        image.size() - palette_chunk < kPaletteDataOffset + 512 ||
        le(image, palette_chunk, 2) != 5 || le(image, palette_chunk + 0x14, 2) != 2) return {};

    std::vector<std::uint8_t> rgba(w * h * 4u);
    for (std::uint32_t y = 0; y < h; ++y) {
        for (std::uint32_t x = 0; x < w; ++x) {
            const auto tile = (y / 8u) * (w / 16u) + x / 16u;
            const auto index = image[kImageDataOffset + tile * 128u + (y % 8u) * 16u + x % 16u];
            const auto color = le(image, palette_chunk + kPaletteDataOffset + index * 2u, 2);
            for (unsigned channel = 0; channel < 4; ++channel)
                rgba[(y * w + x) * 4u + channel] = ((color >> (channel * 4)) & 15u) * 17u;
        }
    }
    width = static_cast<int>(w);
    height = static_cast<int>(h);
    return rgba;
}

std::vector<std::int16_t> decode_miss_sound(Bytes pack) {
    const auto bank = pack_entry(pack, 1);
    if (bank.size() < 16 || !tagged(bank, 0, "SGXD")) return {};
    const std::size_t data = le(bank, 8);
    if (data > bank.size()) return {};
    const auto header = bank.first(data);
    for (std::size_t chunk = 16; chunk + 8 <= header.size();) {
        const auto size = le(header, chunk + 4);
        const auto payload = chunk + 8;
        if (size > header.size() - payload) break;
        if (tagged(header, chunk, "WAVE")) {
            // Sequence 7 (b11_se006_miss) plays note 0x52. Its region uses
            // wave 19 with root note 0x5A, eight semitones above the note.
            constexpr std::size_t kWave = 8 + 19 * 56;
            if (size < kWave + 56) break;
            const auto wave = header.subspan(payload + kWave, 56);
            const std::size_t offset = le(wave, 48);
            const auto length = le(wave, 44);
            const auto frames = le(wave, 32);
            if (le(wave, 8) != 0x103 || le(wave, 12) != 44100 || length % 16 != 0 ||
                offset > bank.size() - data || length > bank.size() - data - offset ||
                frames > (length / 16) * 28) break;

            const auto adpcm = bank.subspan(data + offset, length);
            std::vector<std::int16_t> mono;
            mono.reserve(frames);
            std::int32_t s1 = 0, s2 = 0;
            std::array<std::int16_t, 28> samples{};
            for (std::size_t block = 0; block < adpcm.size() && mono.size() < frames; block += 16) {
                if (adpcm[block + 1] == 7) break;
                pspweb::decode_vag_block(adpcm.data() + block, s1, s2, samples);
                const auto count = std::min(samples.size(), frames - mono.size());
                mono.insert(mono.end(), samples.begin(), samples.begin() + count);
            }
            // Same linear interpolation and 12-bit pitch scale as the SAS mixer.
            constexpr std::size_t kPitch = 2580; // 4096 * 2^(-8/12)
            std::vector<std::int16_t> stereo;
            if (mono.size() < 2) return stereo;
            stereo.reserve((mono.size() * 4096 / kPitch) * 2);
            for (std::size_t phase = 0; (phase >> 12) + 1 < mono.size(); phase += kPitch) {
                const auto index = phase >> 12;
                const auto fraction = static_cast<std::int32_t>(phase & 4095u);
                const auto sample = static_cast<std::int16_t>(mono[index] +
                    (((mono[index + 1] - mono[index]) * fraction) >> 12));
                stereo.push_back(sample);
                stereo.push_back(sample);
            }
            return stereo;
        }
        chunk = payload + size;
    }
    return {};
}

} // namespace

void WtfHooks::load_unavailable_feedback(pspweb::Kernel &kernel) {
    // Read only the required ranges of the player's disc, including in browser builds.
    constexpr std::uint32_t kIndexBytes = 159744;
    kernel.read_disc_range(kArchiveIndex, 0, kIndexBytes, [this, &kernel](std::vector<std::uint8_t> index) {
        if (!tagged(index, 0, "RPK\x1A") || index.size() < 16) return;
        const auto count = le(index, 8);
        if (count > (index.size() - 16) / 12) return;
        static constexpr std::string_view kFace = "en/game/b11/b11_model/b11_texture.tpk.p";
        static constexpr std::string_view kSound = "en/game/b11/b11_sound.bpk.p";
        bool have_face = false, have_sound = false;
        for (std::uint32_t entry = 0; entry < count && !(have_face && have_sound); ++entry) {
            const auto row = 16 + entry * 12;
            const std::size_t name = le(index, row);
            const bool face = !have_face && tagged(index, name, kFace) &&
                name + kFace.size() < index.size() && index[name + kFace.size()] == 0;
            const bool sound = !have_sound && tagged(index, name, kSound) &&
                name + kSound.size() < index.size() && index[name + kSound.size()] == 0;
            const auto size = le(index, row + 8);
            if ((!face && !sound) || size == 0 || size > kMaxFeedbackPack) continue;
            have_face |= face;
            have_sound |= sound;
            const auto offset = std::uint64_t{le(index, row + 4)} * 2048u;
            kernel.read_disc_range(kArchiveData, offset, size, [this, face](std::vector<std::uint8_t> compressed) {
                const auto pack = inflate_feedback_pack(compressed);
                if (face) unavailable_face_ = decode_face(pack, unavailable_face_width_, unavailable_face_height_);
                else unavailable_sound_ = decode_miss_sound(pack);
            });
        }
    });
}

} // namespace hell2k
