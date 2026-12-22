// SPDX-License-Identifier: MIT
// Clean-room minimal ISO 9660 extractor for Desktop BYO-ISO auto-discovery.
#pragma once

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace hell2k {

inline std::uint32_t iso_le32(const std::uint8_t *p) noexcept {
    return static_cast<std::uint32_t>(p[0]) | (static_cast<std::uint32_t>(p[1]) << 8u) |
           (static_cast<std::uint32_t>(p[2]) << 16u) | (static_cast<std::uint32_t>(p[3]) << 24u);
}

inline bool iso_extract_dir(std::ifstream &in, std::uint32_t extent, std::uint32_t size,
                            const std::filesystem::path &out_dir, std::string &err) {
    namespace fs = std::filesystem;
    std::vector<std::uint8_t> buf(size);
    in.seekg(static_cast<std::streamoff>(extent) * 2048LL, std::ios::beg);
    if (!in.read(reinterpret_cast<char *>(buf.data()), static_cast<std::streamsize>(size))) {
        err = "Failed reading ISO directory record";
        return false;
    }

    std::size_t off = 0u;
    while (off < size) {
        const std::uint8_t rec_len = buf[off];
        if (rec_len == 0u) {
            off = ((off / 2048u) + 1u) * 2048u;
            continue;
        }
        if (off + rec_len > size || rec_len < 34u) break;
        const std::uint32_t child_ext = iso_le32(buf.data() + off + 2u);
        const std::uint32_t child_sz = iso_le32(buf.data() + off + 10u);
        const std::uint8_t flags = buf[off + 25u];
        const std::uint8_t id_len = buf[off + 32u];
        if (off + 33u + id_len <= size && id_len > 0u) {
            const std::uint8_t first = buf[off + 33u];
            if (!(id_len == 1u && (first == 0u || first == 1u))) {
                std::string name(reinterpret_cast<const char *>(buf.data() + off + 33u), id_len);
                const std::size_t semi = name.find(';');
                if (semi != std::string::npos) name.resize(semi);
                while (!name.empty() && name.back() == '.') name.pop_back();
                if (!name.empty()) {
                    const fs::path target = out_dir / name;
                    if ((flags & 0x02u) != 0u) {
                        std::error_code ec;
                        fs::create_directories(target, ec);
                        if (!iso_extract_dir(in, child_ext, child_sz, target, err)) return false;
                    } else {
                        std::error_code ec;
                        fs::create_directories(target.parent_path(), ec);
                        std::ofstream out(target, std::ios::binary | std::ios::trunc);
                        if (!out) {
                            err = "Cannot write extracted file: " + target.string();
                            return false;
                        }
                        in.seekg(static_cast<std::streamoff>(child_ext) * 2048LL, std::ios::beg);
                        std::vector<char> chunk(65536u);
                        std::uint32_t rem = child_sz;
                        while (rem > 0u) {
                            const std::uint32_t want = std::min<std::uint32_t>(rem, static_cast<std::uint32_t>(chunk.size()));
                            if (!in.read(chunk.data(), static_cast<std::streamsize>(want))) {
                                err = "Truncated ISO while reading " + name;
                                return false;
                            }
                            out.write(chunk.data(), static_cast<std::streamsize>(want));
                            rem -= want;
                        }
                    }
                }
            }
        }
        off += rec_len;
    }
    return true;
}

inline bool extract_psp_iso(const std::filesystem::path &iso_path, const std::filesystem::path &dest_dir,
                            std::string &err) {
    namespace fs = std::filesystem;
    std::ifstream in(iso_path, std::ios::binary);
    if (!in) {
        err = "Cannot open ISO file: " + iso_path.string();
        return false;
    }

    std::uint8_t pvd[2048]{};
    in.seekg(16LL * 2048LL, std::ios::beg);
    if (!in.read(reinterpret_cast<char *>(pvd), sizeof(pvd)) || pvd[0] != 1u ||
        std::memcmp(pvd + 1, "CD001", 5u) != 0) {
        err = "Not a valid ISO 9660 image: " + iso_path.filename().string();
        return false;
    }
    const std::uint32_t root_ext = iso_le32(pvd + 156u + 2u);
    const std::uint32_t root_sz = iso_le32(pvd + 156u + 10u);

    const fs::path staging = dest_dir.parent_path() / (dest_dir.filename().string() + "_staging");
    std::error_code ec;
    fs::remove_all(staging, ec);
    fs::create_directories(staging, ec);
    if (!iso_extract_dir(in, root_ext, root_sz, staging, err)) {
        fs::remove_all(staging, ec);
        return false;
    }

    const fs::path boot = staging / "PSP_GAME" / "SYSDIR" / "BOOT.BIN";
    std::ifstream bf(boot, std::ios::binary);
    char magic[4]{};
    if (!bf || !bf.read(magic, 4) || std::memcmp(magic, "\x7F" "ELF", 4u) != 0) {
        fs::remove_all(staging, ec);
        err = "BOOT.BIN in ISO is missing or encrypted (USA UMD ISO ULUS-10172 required).";
        return false;
    }
    bf.close();

    fs::remove_all(dest_dir, ec);
    fs::rename(staging, dest_dir, ec);
    if (ec) {
        err = "Failed finalizing extracted disc folder: " + ec.message();
        fs::remove_all(staging, ec);
        return false;
    }
    return true;
}

} // namespace hell2k
