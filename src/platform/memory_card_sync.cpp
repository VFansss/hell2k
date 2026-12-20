// SPDX-License-Identifier: MIT
// Native Memory Card Sync engine (BH2000.BIN parser, portable SHA-256/HKDF/Base64,
// and Windows CNG BCrypt + WinHTTP HTTPS/WSS transport).

#include "memory_card_sync.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <fstream>
#include <iomanip>
#include <sstream>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winhttp.h>
#include <bcrypt.h>
#endif

namespace hell2k {

namespace {

// ---- Portable SHA-256 (FIPS 180-4) ----

constexpr std::uint32_t kSha256K[64] = {
    0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
    0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
    0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
    0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
    0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
    0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
    0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
    0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u,
};

inline std::uint32_t rotr32(std::uint32_t x, unsigned n) noexcept {
    return (x >> n) | (x << (32u - n));
}

std::string bytes_to_hex(const std::uint8_t *p, std::size_t n) {
    static constexpr char kHex[] = "0123456789abcdef";
    std::string out;
    out.reserve(n * 2u);
    for (std::size_t i = 0; i < n; ++i) {
        out.push_back(kHex[p[i] >> 4]);
        out.push_back(kHex[p[i] & 0x0Fu]);
    }
    return out;
}

std::uint32_t read_u32_le(const std::uint8_t *p) noexcept {
    return static_cast<std::uint32_t>(p[0]) |
           (static_cast<std::uint32_t>(p[1]) << 8u) |
           (static_cast<std::uint32_t>(p[2]) << 16u) |
           (static_cast<std::uint32_t>(p[3]) << 24u);
}

std::string read_cstr_bounded(const std::uint8_t *p, std::size_t start, std::size_t limit) {
    std::size_t end = start;
    while (end < limit && p[end] != 0u) ++end;
    return std::string(reinterpret_cast<const char *>(p + start), end - start);
}

bool is_real_name(const std::string &s) {
    if (s.empty()) return false;
    // Unused TBB 151 placeholder is UTF-8 fullwidth 'B' (EF BC A2).
    if (s.size() == 3u &&
        static_cast<std::uint8_t>(s[0]) == 0xEFu &&
        static_cast<std::uint8_t>(s[1]) == 0xBCu &&
        static_cast<std::uint8_t>(s[2]) == 0xA2u) {
        return false;
    }
    for (unsigned char c : s) {
        if (c > ' ') return true;
    }
    return false;
}

std::string format_yyyymmdd(std::uint32_t v) {
    if (v < 19900101u || v > 20991231u) return {};
    const unsigned y = v / 10000u;
    const unsigned m = (v % 10000u) / 100u;
    const unsigned d = v % 100u;
    if (m < 1u || m > 12u || d < 1u || d > 31u) return {};
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%04u-%02u-%02u", y, m, d);
    return std::string(buf);
}

std::string format_epoch_ms(std::int64_t ms) {
    if (ms <= 0) return {};
    const std::time_t secs = static_cast<std::time_t>(ms / 1000LL);
    std::tm tmv{};
#ifdef _WIN32
    localtime_s(&tmv, &secs);
#else
    localtime_r(&secs, &tmv);
#endif
    char buf[32];
    if (std::strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M", &tmv) == 0u) return {};
    return std::string(buf);
}

// ---- Minimal JSON helpers (escape / extract fields safely) ----

std::string json_escape(const std::string &s) {
    std::string out;
    out.reserve(s.size() + 8u);
    for (unsigned char c : s) {
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (c < 0x20u) {
                char buf[8];
                std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned>(c));
                out += buf;
            } else {
                out.push_back(static_cast<char>(c));
            }
            break;
        }
    }
    return out;
}

std::size_t skip_ws(const std::string &s, std::size_t i) {
    while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\r' || s[i] == '\n')) ++i;
    return i;
}

bool find_json_value_start(const std::string &json, const std::string &key, std::size_t &val_pos) {
    const std::string needle = "\"" + key + "\"";
    std::size_t pos = 0;
    while ((pos = json.find(needle, pos)) != std::string::npos) {
        std::size_t after = skip_ws(json, pos + needle.size());
        if (after < json.size() && json[after] == ':') {
            val_pos = skip_ws(json, after + 1u);
            return true;
        }
        pos += needle.size();
    }
    return false;
}

std::optional<std::string> json_get_string(const std::string &json, const std::string &key) {
    std::size_t i = 0;
    if (!find_json_value_start(json, key, i) || i >= json.size() || json[i] != '"') return std::nullopt;
    ++i;
    std::string out;
    while (i < json.size()) {
        char c = json[i++];
        if (c == '"') return out;
        if (c == '\\' && i < json.size()) {
            char e = json[i++];
            switch (e) {
            case '"': out.push_back('"'); break;
            case '\\': out.push_back('\\'); break;
            case '/': out.push_back('/'); break;
            case 'n': out.push_back('\n'); break;
            case 'r': out.push_back('\r'); break;
            case 't': out.push_back('\t'); break;
            case 'u':
                if (i + 4u <= json.size()) {
                    unsigned cp = 0;
                    std::sscanf(json.substr(i, 4u).c_str(), "%x", &cp);
                    i += 4u;
                    if (cp < 0x80u) out.push_back(static_cast<char>(cp));
                    else out.push_back('?');
                }
                break;
            default: out.push_back(e); break;
            }
        } else {
            out.push_back(c);
        }
    }
    return std::nullopt;
}

std::optional<std::int64_t> json_get_int(const std::string &json, const std::string &key) {
    std::size_t i = 0;
    if (!find_json_value_start(json, key, i) || i >= json.size()) return std::nullopt;
    if (json[i] != '-' && (json[i] < '0' || json[i] > '9')) return std::nullopt;
    std::size_t end = i + (json[i] == '-' ? 1u : 0u);
    while (end < json.size() && json[end] >= '0' && json[end] <= '9') ++end;
    try {
        return std::stoll(json.substr(i, end - i));
    } catch (...) {
        return std::nullopt;
    }
}

std::optional<bool> json_get_bool(const std::string &json, const std::string &key) {
    std::size_t i = 0;
    if (!find_json_value_start(json, key, i)) return std::nullopt;
    if (json.compare(i, 4u, "true") == 0) return true;
    if (json.compare(i, 5u, "false") == 0) return false;
    return std::nullopt;
}

std::optional<std::string> json_get_object(const std::string &json, const std::string &key) {
    std::size_t i = 0;
    if (!find_json_value_start(json, key, i) || i >= json.size() || json[i] != '{') return std::nullopt;
    int depth = 0;
    bool in_str = false;
    for (std::size_t j = i; j < json.size(); ++j) {
        char c = json[j];
        if (in_str) {
            if (c == '\\') { ++j; continue; }
            if (c == '"') in_str = false;
        } else {
            if (c == '"') in_str = true;
            else if (c == '{') ++depth;
            else if (c == '}') {
                if (--depth == 0) return json.substr(i, j - i + 1u);
            }
        }
    }
    return std::nullopt;
}

std::string serialize_summary_json(const SaveRecap &s) {
    std::ostringstream os;
    os << "{"
       << "\"playerName\":\"" << json_escape(s.player_name) << "\","
       << "\"money\":" << s.money << ","
       << "\"playTime\":" << s.play_time << ","
       << "\"jobsUnlocked\":" << s.jobs_unlocked << ","
       << "\"jobsTotal\":" << s.jobs_total << ","
       << "\"toolsUnlocked\":" << s.tools_unlocked << ","
       << "\"toolsTotal\":" << s.tools_total << ","
       << "\"trinketsOwnedUnique\":" << s.trinkets_owned_unique << ","
       << "\"trinketsOwnedTotal\":" << s.trinkets_owned_total << ","
       << "\"trinketsTotal\":" << s.trinkets_total << ","
       << "\"titlesUnlocked\":" << s.titles_unlocked << ","
       << "\"titlesTotal\":" << s.titles_total << ","
       << "\"updatedAt\":" << (s.updated_at.empty() ? "null" : ("\"" + json_escape(s.updated_at) + "\"")) << ","
       << "\"latestGameDate\":" << (s.latest_game_date.empty() ? "null" : ("\"" + json_escape(s.latest_game_date) + "\"")) << ","
       << "\"size\":" << s.size << ","
       << "\"sha256\":\"" << json_escape(s.sha256_hex) << "\""
       << "}";
    return os.str();
}

SaveRecap parse_summary_json(const std::string &obj) {
    SaveRecap s;
    s.valid = true;
    s.player_name = json_get_string(obj, "playerName").value_or("Wtf Jr.");
    s.money = static_cast<std::uint32_t>(json_get_int(obj, "money").value_or(0));
    s.play_time = static_cast<std::uint32_t>(json_get_int(obj, "playTime").value_or(0));
    s.jobs_unlocked = static_cast<int>(json_get_int(obj, "jobsUnlocked").value_or(0));
    s.jobs_total = static_cast<int>(json_get_int(obj, "jobsTotal").value_or(40));
    s.tools_unlocked = static_cast<int>(json_get_int(obj, "toolsUnlocked").value_or(0));
    s.tools_total = static_cast<int>(json_get_int(obj, "toolsTotal").value_or(10));
    s.trinkets_owned_unique = static_cast<int>(json_get_int(obj, "trinketsOwnedUnique").value_or(0));
    s.trinkets_owned_total = static_cast<int>(json_get_int(obj, "trinketsOwnedTotal").value_or(0));
    s.trinkets_total = static_cast<int>(json_get_int(obj, "trinketsTotal").value_or(255));
    s.titles_unlocked = static_cast<int>(json_get_int(obj, "titlesUnlocked").value_or(0));
    s.titles_total = static_cast<int>(json_get_int(obj, "titlesTotal").value_or(300));
    s.updated_at = json_get_string(obj, "updatedAt").value_or("");
    if (s.updated_at.size() >= 16u && s.updated_at[10] == 'T') {
        s.updated_at = s.updated_at.substr(0, 10) + " " + s.updated_at.substr(11, 5);
    }
    s.latest_game_date = json_get_string(obj, "latestGameDate").value_or("");
    s.size = static_cast<std::size_t>(json_get_int(obj, "size").value_or(0));
    s.sha256_hex = json_get_string(obj, "sha256").value_or("");
    return s;
}

#ifdef _WIN32
// ---- Windows CNG BCrypt E2EE (ECDH P-256 + AES-256-GCM + CSPRNG) ----

struct BcryptEcdhPair {
    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_KEY_HANDLE key = nullptr;
    std::string pub_b64;

    ~BcryptEcdhPair() {
        if (key) BCryptDestroyKey(key);
        if (alg) BCryptCloseAlgorithmProvider(alg, 0);
    }
};

bool random_bytes_win(std::uint8_t *out, std::size_t n) {
    return BCryptGenRandom(nullptr, out, static_cast<ULONG>(n), BCRYPT_USE_SYSTEM_PREFERRED_RNG) == 0;
}

bool generate_ecdh_p256(BcryptEcdhPair &out) {
    if (BCryptOpenAlgorithmProvider(&out.alg, BCRYPT_ECDH_P256_ALGORITHM, nullptr, 0) != 0) return false;
    if (BCryptGenerateKeyPair(out.alg, &out.key, 256, 0) != 0) return false;
    if (BCryptFinalizeKeyPair(out.key, 0) != 0) return false;

    ULONG blob_sz = 0;
    if (BCryptExportKey(out.key, nullptr, BCRYPT_ECCPUBLIC_BLOB, nullptr, 0, &blob_sz, 0) != 0) return false;
    std::vector<std::uint8_t> blob(blob_sz);
    if (BCryptExportKey(out.key, nullptr, BCRYPT_ECCPUBLIC_BLOB, blob.data(), blob_sz, &blob_sz, 0) != 0) return false;
    if (blob.size() < sizeof(BCRYPT_ECCKEY_BLOB) + 64u) return false;

    std::uint8_t sec1[65];
    sec1[0] = 0x04u;
    std::memcpy(sec1 + 1u, blob.data() + sizeof(BCRYPT_ECCKEY_BLOB), 64u);
    out.pub_b64 = base64_encode(sec1, sizeof(sec1));
    return true;
}

std::optional<std::vector<std::uint8_t>> derive_ecdh_shared_be(const BcryptEcdhPair &mine,
                                                               const std::string &peer_pub_b64) {
    auto sec1 = base64_decode(peer_pub_b64);
    if (!sec1 || sec1->size() != 65u || (*sec1)[0] != 0x04u) return std::nullopt;

    std::vector<std::uint8_t> blob(sizeof(BCRYPT_ECCKEY_BLOB) + 64u);
    auto *hdr = reinterpret_cast<BCRYPT_ECCKEY_BLOB *>(blob.data());
    hdr->dwMagic = BCRYPT_ECDH_PUBLIC_P256_MAGIC;
    hdr->cbKey = 32u;
    std::memcpy(blob.data() + sizeof(BCRYPT_ECCKEY_BLOB), sec1->data() + 1u, 64u);

    BCRYPT_KEY_HANDLE peer_key = nullptr;
    if (BCryptImportKeyPair(mine.alg, nullptr, BCRYPT_ECCPUBLIC_BLOB, &peer_key,
                            blob.data(), static_cast<ULONG>(blob.size()), 0) != 0) {
        return std::nullopt;
    }

    BCRYPT_SECRET_HANDLE secret = nullptr;
    NTSTATUS st = BCryptSecretAgreement(mine.key, peer_key, &secret, 0);
    BCryptDestroyKey(peer_key);
    if (st != 0 || !secret) return std::nullopt;

    ULONG derived_sz = 0;
    st = BCryptDeriveKey(secret, BCRYPT_KDF_RAW_SECRET, nullptr, nullptr, 0, &derived_sz, 0);
    std::vector<std::uint8_t> shared(derived_sz);
    if (st == 0 && derived_sz == 32u) {
        st = BCryptDeriveKey(secret, BCRYPT_KDF_RAW_SECRET, nullptr, shared.data(), derived_sz, &derived_sz, 0);
    }
    BCryptDestroySecret(secret);
    if (st != 0 || shared.size() != 32u) return std::nullopt;

    // Windows CNG BCRYPT_KDF_RAW_SECRET returns X coordinate in little-endian byte order;
    // reverse to big-endian to match WebCrypto deriveBits() and Java KeyAgreement.
    std::reverse(shared.begin(), shared.end());
    return shared;
}

std::optional<std::vector<std::uint8_t>> aes256_gcm_encrypt(const std::vector<std::uint8_t> &key32,
                                                            const std::uint8_t iv12[12],
                                                            const std::uint8_t *pt,
                                                            std::size_t pt_len) {
    if (key32.size() != 32u) return std::nullopt;
    BCRYPT_ALG_HANDLE alg = nullptr;
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_AES_ALGORITHM, nullptr, 0) != 0) return std::nullopt;
    NTSTATUS st = BCryptSetProperty(alg, BCRYPT_CHAINING_MODE,
                                    reinterpret_cast<PUCHAR>(const_cast<wchar_t *>(BCRYPT_CHAIN_MODE_GCM)),
                                    static_cast<ULONG>(sizeof(BCRYPT_CHAIN_MODE_GCM)), 0);
    BCRYPT_KEY_HANDLE hkey = nullptr;
    if (st == 0) {
        st = BCryptGenerateSymmetricKey(alg, &hkey, nullptr, 0,
                                        const_cast<PUCHAR>(key32.data()), static_cast<ULONG>(key32.size()), 0);
    }
    std::vector<std::uint8_t> out(pt_len + 16u);
    if (st == 0) {
        BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO info;
        BCRYPT_INIT_AUTH_MODE_INFO(info);
        info.pbNonce = const_cast<PUCHAR>(iv12);
        info.cbNonce = 12u;
        info.pbTag = out.data() + pt_len;
        info.cbTag = 16u;
        ULONG written = 0;
        st = BCryptEncrypt(hkey, const_cast<PUCHAR>(pt), static_cast<ULONG>(pt_len), &info,
                           nullptr, 0, out.data(), static_cast<ULONG>(pt_len), &written, 0);
    }
    if (hkey) BCryptDestroyKey(hkey);
    BCryptCloseAlgorithmProvider(alg, 0);
    if (st != 0) return std::nullopt;
    return out;
}

std::optional<std::vector<std::uint8_t>> aes256_gcm_decrypt(const std::vector<std::uint8_t> &key32,
                                                            const std::uint8_t iv12[12],
                                                            const std::uint8_t *ct_and_tag,
                                                            std::size_t total_len) {
    if (key32.size() != 32u || total_len < 16u) return std::nullopt;
    const std::size_t ct_len = total_len - 16u;
    BCRYPT_ALG_HANDLE alg = nullptr;
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_AES_ALGORITHM, nullptr, 0) != 0) return std::nullopt;
    NTSTATUS st = BCryptSetProperty(alg, BCRYPT_CHAINING_MODE,
                                    reinterpret_cast<PUCHAR>(const_cast<wchar_t *>(BCRYPT_CHAIN_MODE_GCM)),
                                    static_cast<ULONG>(sizeof(BCRYPT_CHAIN_MODE_GCM)), 0);
    BCRYPT_KEY_HANDLE hkey = nullptr;
    if (st == 0) {
        st = BCryptGenerateSymmetricKey(alg, &hkey, nullptr, 0,
                                        const_cast<PUCHAR>(key32.data()), static_cast<ULONG>(key32.size()), 0);
    }
    std::vector<std::uint8_t> pt(ct_len);
    if (st == 0) {
        BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO info;
        BCRYPT_INIT_AUTH_MODE_INFO(info);
        info.pbNonce = const_cast<PUCHAR>(iv12);
        info.cbNonce = 12u;
        info.pbTag = const_cast<PUCHAR>(ct_and_tag + ct_len);
        info.cbTag = 16u;
        ULONG written = 0;
        st = BCryptDecrypt(hkey, const_cast<PUCHAR>(ct_and_tag), static_cast<ULONG>(ct_len), &info,
                           nullptr, 0, pt.data(), static_cast<ULONG>(ct_len), &written, 0);
    }
    if (hkey) BCryptDestroyKey(hkey);
    BCryptCloseAlgorithmProvider(alg, 0);
    if (st != 0) return std::nullopt;
    return pt;
}

// ---- Windows WinHTTP HTTPS & WebSocket helpers ----

struct ParsedUrl {
    bool secure = true;
    std::wstring host;
    INTERNET_PORT port = 443;
    std::wstring path;
};

std::wstring utf8_to_wide(const std::string &s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring out(static_cast<std::size_t>(std::max(n, 0)), L'\0');
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), n);
    return out;
}

std::optional<ParsedUrl> parse_url(const std::string &url_utf8) {
    ParsedUrl p;
    std::string s = url_utf8;
    if (s.rfind("https://", 0) == 0 || s.rfind("wss://", 0) == 0) {
        p.secure = true;
        p.port = 443;
        s = s.substr(s.find("://") + 3u);
    } else if (s.rfind("http://", 0) == 0 || s.rfind("ws://", 0) == 0) {
        p.secure = false;
        p.port = 80;
        s = s.substr(s.find("://") + 3u);
    } else {
        return std::nullopt;
    }
    const std::size_t slash = s.find('/');
    const std::string authority = (slash == std::string::npos) ? s : s.substr(0, slash);
    const std::string path = (slash == std::string::npos) ? "/" : s.substr(slash);
    const std::size_t colon = authority.rfind(':');
    std::string host = authority;
    if (colon != std::string::npos && authority.find(']') == std::string::npos) {
        host = authority.substr(0, colon);
        try {
            p.port = static_cast<INTERNET_PORT>(std::stoi(authority.substr(colon + 1u)));
        } catch (...) {
            return std::nullopt;
        }
    }
    if (host.empty()) return std::nullopt;
    p.host = utf8_to_wide(host);
    p.path = utf8_to_wide(path);
    return p;
}

struct HttpResult {
    bool ok = false;
    int status = 0;
    std::string body;
    std::string error;
};

HttpResult winhttp_request(const std::wstring &method, const std::string &url,
                           const std::string &body, int timeout_ms) {
    HttpResult res;
    auto parsed = parse_url(url);
    if (!parsed) {
        res.error = "Invalid URL";
        return res;
    }
    HINTERNET hSession = WinHttpOpen(L"hell2k-desktop/1.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                     WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!hSession) {
        res.error = "WinHttpOpen failed";
        return res;
    }
    WinHttpSetTimeouts(hSession, timeout_ms, timeout_ms, timeout_ms, timeout_ms);
    HINTERNET hConn = WinHttpConnect(hSession, parsed->host.c_str(), parsed->port, 0);
    HINTERNET hReq = hConn
        ? WinHttpOpenRequest(hConn, method.c_str(), parsed->path.c_str(), nullptr,
                             WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                             parsed->secure ? WINHTTP_FLAG_SECURE : 0)
        : nullptr;
    if (hReq) {
        LPCWSTR hdrs = body.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : L"Content-Type: application/json\r\n";
        BOOL ok = WinHttpSendRequest(hReq, hdrs, body.empty() ? 0 : static_cast<DWORD>(-1),
                                     body.empty() ? WINHTTP_NO_REQUEST_DATA : const_cast<char *>(body.data()),
                                     static_cast<DWORD>(body.size()), static_cast<DWORD>(body.size()), 0);
        if (ok && WinHttpReceiveResponse(hReq, nullptr)) {
            DWORD status = 0, status_sz = sizeof(status);
            WinHttpQueryHeaders(hReq, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                WINHTTP_HEADER_NAME_BY_INDEX, &status, &status_sz, WINHTTP_NO_HEADER_INDEX);
            res.status = static_cast<int>(status);
            DWORD avail = 0;
            while (WinHttpQueryDataAvailable(hReq, &avail) && avail > 0) {
                const std::size_t prev = res.body.size();
                res.body.resize(prev + avail);
                DWORD got = 0;
                if (!WinHttpReadData(hReq, res.body.data() + prev, avail, &got)) break;
                res.body.resize(prev + got);
                if (res.body.size() > 256u * 1024u) break;
            }
            res.ok = true;
        } else {
            res.error = "Network unreachable (err " + std::to_string(GetLastError()) + ")";
        }
        WinHttpCloseHandle(hReq);
    } else {
        res.error = "Connection failed";
    }
    if (hConn) WinHttpCloseHandle(hConn);
    WinHttpCloseHandle(hSession);
    return res;
}
#endif

} // namespace

// ---- Public portable crypto & save helpers ----

std::vector<std::uint8_t> sha256_bytes(const std::uint8_t *data, std::size_t len) {
    std::uint32_t h[8] = {
        0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
        0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u,
    };
    const std::uint64_t bit_len = static_cast<std::uint64_t>(len) * 8ull;
    const std::size_t padded_len = ((len + 9u + 63u) / 64u) * 64u;
    std::vector<std::uint8_t> buf(padded_len, 0u);
    if (len > 0u) std::memcpy(buf.data(), data, len);
    buf[len] = 0x80u;
    for (int i = 0; i < 8; ++i) {
        buf[padded_len - 1u - static_cast<std::size_t>(i)] = static_cast<std::uint8_t>((bit_len >> (i * 8)) & 0xFFu);
    }

    std::uint32_t w[64];
    for (std::size_t off = 0; off < padded_len; off += 64u) {
        for (int i = 0; i < 16; ++i) {
            const std::uint8_t *p = buf.data() + off + i * 4;
            w[i] = (static_cast<std::uint32_t>(p[0]) << 24u) |
                   (static_cast<std::uint32_t>(p[1]) << 16u) |
                   (static_cast<std::uint32_t>(p[2]) << 8u) |
                   static_cast<std::uint32_t>(p[3]);
        }
        for (int i = 16; i < 64; ++i) {
            const std::uint32_t s0 = rotr32(w[i - 15], 7) ^ rotr32(w[i - 15], 18) ^ (w[i - 15] >> 3);
            const std::uint32_t s1 = rotr32(w[i - 2], 17) ^ rotr32(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        std::uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7];
        for (int i = 0; i < 64; ++i) {
            const std::uint32_t S1 = rotr32(e, 6) ^ rotr32(e, 11) ^ rotr32(e, 25);
            const std::uint32_t ch = (e & f) ^ ((~e) & g);
            const std::uint32_t t1 = hh + S1 + ch + kSha256K[i] + w[i];
            const std::uint32_t S0 = rotr32(a, 2) ^ rotr32(a, 13) ^ rotr32(a, 22);
            const std::uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
            const std::uint32_t t2 = S0 + maj;
            hh = g; g = f; f = e; e = d + t1;
            d = c; c = b; b = a; a = t1 + t2;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d;
        h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
    }

    std::vector<std::uint8_t> digest(32u);
    for (int i = 0; i < 8; ++i) {
        digest[i * 4 + 0] = static_cast<std::uint8_t>((h[i] >> 24u) & 0xFFu);
        digest[i * 4 + 1] = static_cast<std::uint8_t>((h[i] >> 16u) & 0xFFu);
        digest[i * 4 + 2] = static_cast<std::uint8_t>((h[i] >> 8u) & 0xFFu);
        digest[i * 4 + 3] = static_cast<std::uint8_t>(h[i] & 0xFFu);
    }
    return digest;
}

std::string sha256_hex(const std::uint8_t *data, std::size_t len) {
    auto d = sha256_bytes(data, len);
    return bytes_to_hex(d.data(), d.size());
}

std::vector<std::uint8_t> hmac_sha256(const std::uint8_t *key, std::size_t key_len,
                                      const std::uint8_t *msg, std::size_t msg_len) {
    std::array<std::uint8_t, 64> k{};
    if (key_len > 64u) {
        auto hashed = sha256_bytes(key, key_len);
        std::memcpy(k.data(), hashed.data(), 32u);
    } else if (key_len > 0u) {
        std::memcpy(k.data(), key, key_len);
    }
    std::vector<std::uint8_t> inner(64u + msg_len);
    for (std::size_t i = 0; i < 64u; ++i) inner[i] = static_cast<std::uint8_t>(k[i] ^ 0x36u);
    if (msg_len > 0u) std::memcpy(inner.data() + 64u, msg, msg_len);
    auto inner_hash = sha256_bytes(inner.data(), inner.size());

    std::array<std::uint8_t, 64u + 32u> outer{};
    for (std::size_t i = 0; i < 64u; ++i) outer[i] = static_cast<std::uint8_t>(k[i] ^ 0x5Cu);
    std::memcpy(outer.data() + 64u, inner_hash.data(), 32u);
    return sha256_bytes(outer.data(), outer.size());
}

std::vector<std::uint8_t> hkdf_sha256(const std::vector<std::uint8_t> &ikm,
                                      const std::vector<std::uint8_t> &salt,
                                      const std::string &info,
                                      std::size_t out_len) {
    std::vector<std::uint8_t> actual_salt = salt.empty() ? std::vector<std::uint8_t>(32u, 0u) : salt;
    auto prk = hmac_sha256(actual_salt.data(), actual_salt.size(), ikm.data(), ikm.size());
    std::vector<std::uint8_t> okm;
    okm.reserve(out_len);
    std::vector<std::uint8_t> prev;
    std::uint8_t counter = 1u;
    while (okm.size() < out_len) {
        std::vector<std::uint8_t> in;
        in.insert(in.end(), prev.begin(), prev.end());
        in.insert(in.end(), info.begin(), info.end());
        in.push_back(counter++);
        prev = hmac_sha256(prk.data(), prk.size(), in.data(), in.size());
        const std::size_t take = std::min(prev.size(), out_len - okm.size());
        okm.insert(okm.end(), prev.begin(), prev.begin() + static_cast<std::ptrdiff_t>(take));
    }
    return okm;
}

std::string base64_encode(const std::uint8_t *data, std::size_t len) {
    static constexpr char kTab[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve(((len + 2u) / 3u) * 4u);
    for (std::size_t i = 0; i < len; i += 3u) {
        const std::uint32_t v =
            (static_cast<std::uint32_t>(data[i]) << 16u) |
            ((i + 1u < len ? static_cast<std::uint32_t>(data[i + 1u]) : 0u) << 8u) |
            (i + 2u < len ? static_cast<std::uint32_t>(data[i + 2u]) : 0u);
        out.push_back(kTab[(v >> 18u) & 63u]);
        out.push_back(kTab[(v >> 12u) & 63u]);
        out.push_back(i + 1u < len ? kTab[(v >> 6u) & 63u] : '=');
        out.push_back(i + 2u < len ? kTab[v & 63u] : '=');
    }
    return out;
}

std::optional<std::vector<std::uint8_t>> base64_decode(const std::string &in) {
    auto val = [](unsigned char c) -> int {
        if (c >= 'A' && c <= 'Z') return c - 'A';
        if (c >= 'a' && c <= 'z') return c - 'a' + 26;
        if (c >= '0' && c <= '9') return c - '0' + 52;
        if (c == '+') return 62;
        if (c == '/') return 63;
        return -1;
    };
    std::vector<std::uint8_t> out;
    out.reserve((in.size() * 3u) / 4u);
    std::uint32_t buf = 0;
    int bits = 0;
    for (unsigned char c : in) {
        if (c == ' ' || c == '\r' || c == '\n' || c == '\t' || c == '=') continue;
        const int v = val(c);
        if (v < 0) return std::nullopt;
        buf = (buf << 6u) | static_cast<std::uint32_t>(v);
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out.push_back(static_cast<std::uint8_t>((buf >> bits) & 0xFFu));
        }
    }
    return out;
}

std::string normalize_short_code(const std::string &raw) {
    std::string out;
    for (unsigned char c : raw) {
        if (c >= 'a' && c <= 'z') c = static_cast<unsigned char>(c - 'a' + 'A');
        if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) out.push_back(static_cast<char>(c));
    }
    return out;
}

std::string format_short_code(const std::string &raw) {
    const std::string c = normalize_short_code(raw);
    return (c.size() == 6u) ? (c.substr(0, 3) + "-" + c.substr(3)) : c;
}

std::string format_money_cents(std::int64_t cents) {
    const bool neg = cents < 0;
    const std::uint64_t abs_v = neg ? static_cast<std::uint64_t>(-cents) : static_cast<std::uint64_t>(cents);
    const std::uint64_t dollars = abs_v / 100u;
    const unsigned rem = static_cast<unsigned>(abs_v % 100u);
    std::string raw = std::to_string(dollars);
    std::string grouped;
    int cnt = 0;
    for (int i = static_cast<int>(raw.size()) - 1; i >= 0; --i) {
        if (cnt > 0 && cnt % 3 == 0) grouped.push_back(',');
        grouped.push_back(raw[static_cast<std::size_t>(i)]);
        ++cnt;
    }
    std::reverse(grouped.begin(), grouped.end());
    char dec[8];
    std::snprintf(dec, sizeof(dec), ".%02u", rem);
    return std::string(neg ? "-$" : "$") + grouped + dec;
}

std::string format_money_delta(std::int64_t diff_cents) {
    if (diff_cents == 0) return {};
    return (diff_cents > 0 ? "+" : "") + format_money_cents(diff_cents);
}

SaveDelta compute_save_delta(const SaveRecap &local, const SaveRecap &remote) {
    SaveDelta d;
    if (!remote.valid) return d;
    if (!local.valid) {
        d.money = static_cast<int>(remote.money);
        d.jobs = remote.jobs_unlocked;
        d.tools = remote.tools_unlocked;
        d.trinkets = remote.trinkets_owned_unique;
        d.is_pure_upgrade = true;
        return d;
    }
    d.identical = !local.sha256_hex.empty() && local.sha256_hex == remote.sha256_hex;
    d.money = static_cast<int>(remote.money) - static_cast<int>(local.money);
    d.jobs = remote.jobs_unlocked - local.jobs_unlocked;
    d.tools = remote.tools_unlocked - local.tools_unlocked;
    d.trinkets = remote.trinkets_owned_unique - local.trinkets_owned_unique;
    d.has_regression = (d.money < 0) || (d.jobs < 0) || (d.tools < 0) || (d.trinkets < 0);
    const bool has_gain = (d.money > 0) || (d.jobs > 0) || (d.tools > 0) || (d.trinkets > 0);
    d.is_pure_upgrade = !d.has_regression && has_gain;
    return d;
}

std::optional<SaveRecap> parse_bh2000_summary(const std::uint8_t *data, std::size_t len, std::int64_t mtime_ms) {
    if (!data || len < 64u) return std::nullopt;
    const std::uint32_t ver = read_u32_le(data + 0u);
    const std::uint32_t num_sec = read_u32_le(data + 8u);
    if (ver != 100u || num_sec == 0u || num_sec > 32u) return std::nullopt;

    SaveRecap out;
    out.valid = true;
    out.size = len;
    out.sha256_hex = sha256_hex(data, len);
    out.updated_at = format_epoch_ms(mtime_ms);

    std::uint32_t max_ymd = 0u;
    std::size_t pos = 16u;
    for (std::uint32_t s = 0; s < num_sec && pos + 32u <= len; ++s) {
        const std::string sec_name = read_cstr_bounded(data, pos, pos + 16u);
        const std::uint32_t sz1 = read_u32_le(data + pos + 16u);
        const std::size_t body = pos + 32u;
        if (body + sz1 > len) break;

        if (sz1 >= 32u && data[body + 4u] == '1' && data[body + 5u] == '5' &&
            data[body + 6u] == '1' && data[body + 7u] == 0u) {
            const std::uint32_t base_ptr = read_u32_le(data + body);
            const std::uint32_t ncols = read_u32_le(data + body + 16u);
            const std::size_t str_off = 20u + static_cast<std::size_t>(ncols) * 16u;
            if (ncols > 0u && ncols < 128u && str_off + 4u <= sz1) {
                int c_name = -1, c_money = -1, c_play = -1, c_gy = -1, c_gy0 = -1, c_gy1 = -1, c_gy2 = -1, c_num = -1, c_hav = -1;
                for (std::uint32_t c = 0; c < ncols; ++c) {
                    const std::string cn = read_cstr_bounded(data, body + 20u + c * 16u + 4u, body + 20u + c * 16u + 16u);
                    if (cn == "name") c_name = static_cast<int>(c);
                    else if (cn == "money") c_money = static_cast<int>(c);
                    else if (cn == "play_time") c_play = static_cast<int>(c);
                    else if (cn == "getyear") c_gy = static_cast<int>(c);
                    else if (cn == "getyear0") c_gy0 = static_cast<int>(c);
                    else if (cn == "getyear1") c_gy1 = static_cast<int>(c);
                    else if (cn == "getyear2") c_gy2 = static_cast<int>(c);
                    else if (cn == "number") c_num = static_cast<int>(c);
                    else if (cn == "f_having") c_hav = static_cast<int>(c);
                }
                const std::uint32_t str_sz = read_u32_le(data + body + str_off);
                const std::uint32_t str_base = base_ptr + static_cast<std::uint32_t>(str_off) + 4u;
                const std::size_t data_hdr = (str_off + 4u + str_sz + 3u) & ~std::size_t(3u);
                if (data_hdr + 20u <= sz1) {
                    const std::uint32_t nrows = read_u32_le(data + body + data_hdr + 16u);
                    const std::size_t rows_off = data_hdr + 20u;
                    const std::size_t stride = static_cast<std::size_t>(ncols) * 4u;
                    if (rows_off + static_cast<std::size_t>(nrows) * stride <= sz1) {
                        auto read_str_cell = [&](std::size_t row_base, int col) -> std::string {
                            if (col < 0) return {};
                            const std::uint32_t ptr = read_u32_le(data + row_base + static_cast<std::size_t>(col) * 4u);
                            if (ptr < str_base) return {};
                            const std::uint32_t rel = ptr - base_ptr;
                            if (rel >= sz1) return {};
                            return read_cstr_bounded(data, body + rel, body + sz1);
                        };
                        if (sec_name == "main_db" && nrows > 0u) {
                            const std::size_t rb = body + rows_off;
                            out.player_name = read_str_cell(rb, c_name);
                            if (out.player_name.empty()) out.player_name = "Wtf Jr.";
                            if (c_money >= 0) out.money = read_u32_le(data + rb + static_cast<std::size_t>(c_money) * 4u);
                            if (c_play >= 0) out.play_time = read_u32_le(data + rb + static_cast<std::size_t>(c_play) * 4u);
                        } else if (sec_name == "beit_db" || sec_name == "dougu_db" ||
                                   sec_name == "hazure_db" || sec_name == "shougou_db") {
                            for (std::uint32_t r = 0; r < nrows; ++r) {
                                const std::size_t rb = body + rows_off + static_cast<std::size_t>(r) * stride;
                                if (!is_real_name(read_str_cell(rb, c_name))) continue;
                                if (sec_name == "beit_db") {
                                    ++out.jobs_total;
                                    const std::uint32_t gy = c_gy >= 0 ? read_u32_le(data + rb + static_cast<std::size_t>(c_gy) * 4u) : 0u;
                                    if (gy != 0u) {
                                        ++out.jobs_unlocked;
                                        if (gy > max_ymd && gy <= 20991231u) max_ymd = gy;
                                    }
                                } else if (sec_name == "dougu_db") {
                                    ++out.tools_total;
                                    const std::uint32_t gy = c_gy >= 0 ? read_u32_le(data + rb + static_cast<std::size_t>(c_gy) * 4u) : 0u;
                                    if (gy != 0u) {
                                        ++out.tools_unlocked;
                                        if (gy > max_ymd && gy <= 20991231u) max_ymd = gy;
                                    }
                                } else if (sec_name == "hazure_db") {
                                    ++out.trinkets_total;
                                    const std::uint32_t n = c_num >= 0 ? read_u32_le(data + rb + static_cast<std::size_t>(c_num) * 4u) : 0u;
                                    const std::uint32_t gy0 = c_gy0 >= 0 ? read_u32_le(data + rb + static_cast<std::size_t>(c_gy0) * 4u) : 0u;
                                    const std::uint32_t gy1 = c_gy1 >= 0 ? read_u32_le(data + rb + static_cast<std::size_t>(c_gy1) * 4u) : 0u;
                                    const std::uint32_t gy2 = c_gy2 >= 0 ? read_u32_le(data + rb + static_cast<std::size_t>(c_gy2) * 4u) : 0u;
                                    const int slots = (gy0 != 0u ? 1 : 0) + (gy1 != 0u ? 1 : 0) + (gy2 != 0u ? 1 : 0);
                                    const int owned = std::max(slots, static_cast<int>(n));
                                    if (owned > 0) {
                                        ++out.trinkets_owned_unique;
                                        out.trinkets_owned_total += owned;
                                    }
                                    for (std::uint32_t gy : {gy0, gy1, gy2}) {
                                        if (gy > max_ymd && gy <= 20991231u) max_ymd = gy;
                                    }
                                } else if (sec_name == "shougou_db") {
                                    ++out.titles_total;
                                    if (c_hav >= 0 && read_u32_le(data + rb + static_cast<std::size_t>(c_hav) * 4u) != 0u) {
                                        ++out.titles_unlocked;
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
        pos = (body + sz1 + 15u) & ~std::size_t(15u);
    }
    out.latest_game_date = format_yyyymmdd(max_ymd);
    if (out.player_name.empty()) out.player_name = "Wtf Jr.";
    return out;
}

bool native_e2ee_self_test(std::string &err_out) {
#ifdef _WIN32
    BcryptEcdhPair a, b;
    if (!generate_ecdh_p256(a) || !generate_ecdh_p256(b)) {
        err_out = "ECDH keygen failed";
        return false;
    }
    auto sh_a = derive_ecdh_shared_be(a, b.pub_b64);
    auto sh_b = derive_ecdh_shared_be(b, a.pub_b64);
    if (!sh_a || !sh_b || *sh_a != *sh_b) {
        err_out = "ECDH shared secret mismatch";
        return false;
    }
    const std::string salt_in = "nonceA:nonceB";
    auto salt = sha256_bytes(reinterpret_cast<const std::uint8_t *>(salt_in.data()), salt_in.size());
    auto key_a = hkdf_sha256(*sh_a, salt, "hell2k-mc-enc-v1", 32u);
    auto key_b = hkdf_sha256(*sh_b, salt, "hell2k-mc-enc-v1", 32u);
    if (key_a != key_b) {
        err_out = "HKDF key mismatch";
        return false;
    }
    std::uint8_t iv[12] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};
    const std::string msg = "{\"kind\":\"meta\",\"money\":4200}";
    auto ct = aes256_gcm_encrypt(key_a, iv, reinterpret_cast<const std::uint8_t *>(msg.data()), msg.size());
    if (!ct) {
        err_out = "AES-GCM encrypt failed";
        return false;
    }
    auto pt = aes256_gcm_decrypt(key_b, iv, ct->data(), ct->size());
    if (!pt || std::string(pt->begin(), pt->end()) != msg) {
        err_out = "AES-GCM decrypt mismatch";
        return false;
    }
    return true;
#else
    (void)err_out;
    return true;
#endif
}

// ---- MemoryCardController implementation ----

struct MemoryCardController::Impl {
    mutable std::mutex mu;
    MemoryCardSnapshot snap;
    std::filesystem::path save_path;
    std::filesystem::path backup_path;
    std::filesystem::path peers_path;

    std::atomic<std::uint64_t> active_gen{0};
    std::atomic<std::uint64_t> health_gen{0};

#ifdef _WIN32
    struct WsHandleBox {
        std::mutex mu;
        HINTERNET hSession = nullptr;
        HINTERNET hConn = nullptr;
        HINTERNET hReq = nullptr;
        HINTERNET hWs = nullptr;
        std::atomic<bool> cancelled{false};
        bool closed = false;

        void close_all() {
            cancelled.store(true);
            std::lock_guard<std::mutex> lk(mu);
            if (closed) return;
            closed = true;
            if (hWs) { WinHttpCloseHandle(hWs); hWs = nullptr; }
            if (hReq) { WinHttpCloseHandle(hReq); hReq = nullptr; }
            if (hConn) { WinHttpCloseHandle(hConn); hConn = nullptr; }
            if (hSession) { WinHttpCloseHandle(hSession); hSession = nullptr; }
        }
    };

    std::mutex ws_send_mu;
    std::shared_ptr<WsHandleBox> active_box;
    std::string role;
    std::string link;
    std::string mode; // "host-code" | "join-code" | "paired"
    std::unique_ptr<BcryptEcdhPair> ecdh;
    std::string my_nonce;
    std::string peer_nonce;
    std::vector<std::uint8_t> aes_key;
    std::string pending_raw_key_b64;
    std::string pending_pair_id;
    std::string pending_sas;
    PairedPeer active_paired_peer;
    bool local_approved = false;
    bool local_remember = true;
    bool peer_approved = false;
    bool peer_remember = false;
    bool secure_ready = false;
    std::vector<std::string> chunk_buf;
#endif

    void load_peers_locked() {
        snap.paired_peers.clear();
        std::ifstream in(peers_path);
        if (!in.is_open()) return;
        std::string line;
        while (std::getline(in, line)) {
            if (line.empty()) continue;
            // Format: pairId|keyB64|pairedAt|name
            const auto p1 = line.find('|');
            if (p1 == std::string::npos) continue;
            const auto p2 = line.find('|', p1 + 1u);
            if (p2 == std::string::npos) continue;
            const auto p3 = line.find('|', p2 + 1u);
            if (p3 == std::string::npos) continue;
            PairedPeer peer;
            peer.pair_id = line.substr(0, p1);
            peer.key_b64 = line.substr(p1 + 1u, p2 - p1 - 1u);
            peer.paired_at = line.substr(p2 + 1u, p3 - p2 - 1u);
            peer.name = line.substr(p3 + 1u);
            if (peer.pair_id.size() == 32u && !peer.key_b64.empty()) {
                snap.paired_peers.push_back(std::move(peer));
            }
        }
    }

    void save_peers_locked() const {
        std::error_code ec;
        if (peers_path.has_parent_path()) std::filesystem::create_directories(peers_path.parent_path(), ec);
        std::ofstream out(peers_path, std::ios::trunc);
        if (!out.is_open()) return;
        for (const auto &p : snap.paired_peers) {
            std::string safe_name = p.name;
            std::replace(safe_name.begin(), safe_name.end(), '|', ' ');
            std::replace(safe_name.begin(), safe_name.end(), '\n', ' ');
            out << p.pair_id << "|" << p.key_b64 << "|" << p.paired_at << "|" << safe_name << "\n";
        }
    }

    bool read_file_bytes(const std::filesystem::path &p, std::vector<std::uint8_t> &out, std::int64_t &mtime_ms) const {
        std::error_code ec;
        if (!std::filesystem::is_regular_file(p, ec)) return false;
        std::ifstream in(p, std::ios::binary);
        if (!in.is_open()) return false;
        in.seekg(0, std::ios::end);
        const auto sz = in.tellg();
        if (sz <= 0 || sz > 1024 * 1024) return false;
        in.seekg(0, std::ios::beg);
        out.resize(static_cast<std::size_t>(sz));
        in.read(reinterpret_cast<char *>(out.data()), sz);
        const auto ftime = std::filesystem::last_write_time(p, ec);
        if (!ec) {
            const auto sys = std::chrono::time_point_cast<std::chrono::milliseconds>(
                ftime - std::filesystem::file_time_type::clock::now() + std::chrono::system_clock::now());
            mtime_ms = sys.time_since_epoch().count();
        } else {
            mtime_ms = 0;
        }
        return true;
    }

    void refresh_local_locked() {
        std::vector<std::uint8_t> bytes;
        std::int64_t mtime = 0;
        if (read_file_bytes(save_path, bytes, mtime)) {
            auto s = parse_bh2000_summary(bytes.data(), bytes.size(), mtime);
            snap.local_save = s.value_or(SaveRecap{});
        } else {
            snap.local_save = SaveRecap{};
        }

        bytes.clear();
        mtime = 0;
        if (read_file_bytes(backup_path, bytes, mtime)) {
            auto s = parse_bh2000_summary(bytes.data(), bytes.size(), mtime);
            snap.has_backup = s.has_value();
            snap.backup_save = s.value_or(SaveRecap{});
        } else {
            snap.has_backup = false;
            snap.backup_save = SaveRecap{};
        }
    }

    void set_status_locked(const std::string &msg, bool ok = false, bool err = false) {
        snap.status = msg;
        snap.status_is_ok = ok;
        snap.status_is_error = err;
        if (err) {
            snap.error_message = msg;
        } else if (ok) {
            snap.error_message.clear();
        }
    }

#ifdef _WIN32
    void ws_send_text(const std::string &text) {
        std::shared_ptr<WsHandleBox> box;
        {
            std::lock_guard<std::mutex> lock(ws_send_mu);
            box = active_box;
        }
        if (!box || box->cancelled.load()) return;
        std::lock_guard<std::mutex> lk(box->mu);
        if (box->closed || !box->hWs) return;
        WinHttpWebSocketSend(box->hWs, WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE,
                             const_cast<char *>(text.data()), static_cast<DWORD>(text.size()));
    }

    void send_peer_json(const std::string &payload_json) {
        std::string frame;
        {
            std::lock_guard<std::mutex> lock(mu);
            if (role == "host") {
                if (link.empty()) return;
                frame = "{\"r\":\"m\",\"link\":\"" + link + "\",\"m\":" + payload_json + "}";
            } else {
                frame = "{\"r\":\"m\",\"m\":" + payload_json + "}";
            }
        }
        ws_send_text(frame);
    }

    bool send_encrypted_json(const std::string &plain_json) {
        std::vector<std::uint8_t> key_copy;
        {
            std::lock_guard<std::mutex> lock(mu);
            key_copy = aes_key;
        }
        if (key_copy.size() != 32u) return false;
        std::uint8_t iv[12];
        if (!random_bytes_win(iv, sizeof(iv))) return false;
        auto ct = aes256_gcm_encrypt(key_copy, iv,
                                     reinterpret_cast<const std::uint8_t *>(plain_json.data()),
                                     plain_json.size());
        if (!ct) return false;
        const std::string env = "{\"t\":\"enc\",\"iv\":\"" + base64_encode(iv, sizeof(iv)) +
                                "\",\"ct\":\"" + base64_encode(ct->data(), ct->size()) + "\"}";
        send_peer_json(env);
        return true;
    }

    void send_local_meta() {
        SaveRecap local;
        std::string dev;
        {
            std::lock_guard<std::mutex> lock(mu);
            refresh_local_locked();
            local = snap.local_save;
            dev = snap.device_name;
        }
        std::ostringstream os;
        os << "{\"kind\":\"meta\",\"device\":\"" << json_escape(dev) << "\","
           << "\"hasSave\":" << (local.valid ? "true" : "false") << ","
           << "\"supportsGzip\":false,"
           << "\"summary\":" << (local.valid ? serialize_summary_json(local) : "null") << "}";
        (void)send_encrypted_json(os.str());
    }

    void send_save_now() {
        std::vector<std::uint8_t> bytes;
        std::int64_t mtime = 0;
        if (!read_file_bytes(save_path, bytes, mtime)) {
            std::lock_guard<std::mutex> lock(mu);
            set_status_locked("No local BH2000.BIN save to send", false, true);
            return;
        }
        const std::string sha = sha256_hex(bytes.data(), bytes.size());
        const std::string b64 = base64_encode(bytes.data(), bytes.size());
        {
            std::lock_guard<std::mutex> lock(mu);
            snap.transfer_busy = true;
            set_status_locked("Encrypting and sending save...");
        }
        constexpr std::size_t kChunkChars = 44000u;
        if (b64.size() <= kChunkChars) {
            const std::string msg = "{\"kind\":\"save_data\",\"encoding\":\"raw\",\"sha256\":\"" + sha +
                                    "\",\"size\":" + std::to_string(bytes.size()) +
                                    ",\"dataB64\":\"" + b64 + "\"}";
            (void)send_encrypted_json(msg);
        } else {
            const std::size_t total = (b64.size() + kChunkChars - 1u) / kChunkChars;
            for (std::size_t i = 0; i < total; ++i) {
                const std::string slice = b64.substr(i * kChunkChars, kChunkChars);
                const std::string msg = "{\"kind\":\"save_chunk\",\"index\":" + std::to_string(i) +
                                        ",\"total\":" + std::to_string(total) +
                                        ",\"encoding\":\"raw\",\"sha256\":\"" + sha +
                                        "\",\"dataB64\":\"" + slice + "\"}";
                (void)send_encrypted_json(msg);
            }
        }
        {
            std::lock_guard<std::mutex> lock(mu);
            set_status_locked("Sent encrypted save — waiting for confirmation...");
        }
    }

    void handle_incoming_raw_save(const std::string &b64, const std::string &encoding, const std::string &expected_sha) {
        if (encoding != "raw") {
            std::lock_guard<std::mutex> lock(mu);
            set_status_locked("Unsupported encoding from peer: " + encoding, false, true);
            return;
        }
        auto raw = base64_decode(b64);
        if (!raw || raw->size() < 64u) {
            std::lock_guard<std::mutex> lock(mu);
            set_status_locked("Received corrupted save payload", false, true);
            return;
        }
        const std::string actual_sha = sha256_hex(raw->data(), raw->size());
        if (!expected_sha.empty() && actual_sha != expected_sha) {
            std::lock_guard<std::mutex> lock(mu);
            set_status_locked("Save SHA-256 verification failed!", false, true);
            return;
        }
        if (!parse_bh2000_summary(raw->data(), raw->size(), 0)) {
            std::lock_guard<std::mutex> lock(mu);
            set_status_locked("Incoming file is not a valid BH2000.BIN", false, true);
            return;
        }
        std::error_code ec;
        std::filesystem::create_directories(save_path.parent_path(), ec);
        if (std::filesystem::is_regular_file(save_path, ec)) {
            std::filesystem::copy_file(save_path, backup_path,
                                       std::filesystem::copy_options::overwrite_existing, ec);
        }
        {
            std::ofstream out(save_path, std::ios::binary | std::ios::trunc);
            out.write(reinterpret_cast<const char *>(raw->data()), static_cast<std::streamsize>(raw->size()));
            out.flush();
            if (!out.good()) {
                std::lock_guard<std::mutex> lock(mu);
                snap.transfer_busy = false;
                set_status_locked("Failed to write BH2000.BIN to disk", false, true);
                return;
            }
        }
        (void)send_encrypted_json("{\"kind\":\"save_ack\",\"ok\":true,\"sha256\":\"" + actual_sha + "\"}");
        bool is_host = false;
        {
            std::lock_guard<std::mutex> lock(mu);
            is_host = (role == "host");
            refresh_local_locked();
            snap.transfer_busy = false;
            snap.saves_received_count++;
            set_status_locked("Save received! Close Memory Card to reload game with new save.", true, false);
        }
        if (is_host) ws_send_text("{\"r\":\"note\",\"kind\":\"mc_transfer\"}");
        send_local_meta();
    }

    void maybe_finalize_pairing() {
        bool finalize = false;
        bool remember_both = false;
        PairedPeer peer_to_save;
        {
            std::lock_guard<std::mutex> lock(mu);
            if (!local_approved || !peer_approved || secure_ready) return;
            secure_ready = true;
            finalize = true;
            remember_both = local_remember && peer_remember;
            if (remember_both) {
                peer_to_save.pair_id = pending_pair_id;
                peer_to_save.name = snap.peer_device.empty() ? "Paired device" : snap.peer_device;
                peer_to_save.key_b64 = pending_raw_key_b64;
                peer_to_save.paired_at = format_epoch_ms(
                    std::chrono::duration_cast<std::chrono::milliseconds>(
                        std::chrono::system_clock::now().time_since_epoch()).count());
                snap.paired_peers.erase(
                    std::remove_if(snap.paired_peers.begin(), snap.paired_peers.end(),
                                   [&](const PairedPeer &p) { return p.pair_id == peer_to_save.pair_id; }),
                    snap.paired_peers.end());
                snap.paired_peers.insert(snap.paired_peers.begin(), peer_to_save);
                if (snap.paired_peers.size() > 12u) snap.paired_peers.resize(12u);
                save_peers_locked();
            }
            snap.phase = SyncPhase::kConnected;
            set_status_locked("E2EE link open with " + snap.peer_device + (remember_both ? " (paired!)" : ""), true, false);
        }
        if (finalize) send_local_meta();
    }

    void handle_ws_frame(const std::string &raw, std::uint64_t my_gen, WsHandleBox &box) {
        if (active_gen.load() != my_gen || box.cancelled.load()) return;
        const auto r = json_get_string(raw, "r");
        if (!r) return;

        if (*r == "closed") {
            const std::string reason = json_get_string(raw, "reason").value_or("closed");
            std::lock_guard<std::mutex> lock(mu);
            if (active_gen.load() != my_gen) return;
            snap.phase = SyncPhase::kIdle;
            snap.remote_meta_received = false;
            snap.remote_save = SaveRecap{};
            snap.transfer_busy = false;
            set_status_locked("Session closed: " + reason, false, reason != "host_left");
            box.cancelled.store(true);
            return;
        }

        if (*r == "hello") {
            const std::string my_role = json_get_string(raw, "role").value_or("guest");
            const std::string my_link = json_get_string(raw, "link").value_or("");
            bool start_hs = false;
            {
                std::lock_guard<std::mutex> lock(mu);
                role = my_role;
                if (my_role == "guest") {
                    link = my_link;
                    start_hs = true;
                }
            }
            if (start_hs) begin_handshake();
            return;
        }

        if (*r == "join") {
            const std::string gl = json_get_string(raw, "link").value_or("");
            {
                std::lock_guard<std::mutex> lock(mu);
                link = gl;
            }
            begin_handshake();
            return;
        }

        if (*r == "gone") {
            std::lock_guard<std::mutex> lock(mu);
            link.clear();
            secure_ready = false;
            snap.remote_meta_received = false;
            snap.remote_save = SaveRecap{};
            snap.phase = (mode == "paired") ? SyncPhase::kWaitingPaired : SyncPhase::kWaitingCode;
            set_status_locked("Peer disconnected — waiting...");
            return;
        }

        if (*r == "m") {
            auto m_obj = json_get_object(raw, "m");
            if (!m_obj) return;
            const auto t = json_get_string(*m_obj, "t").value_or("");

            if (t == "pair_hello") {
                const std::string pub = json_get_string(*m_obj, "pub").value_or("");
                const std::string pnonce = json_get_string(*m_obj, "nonce").value_or("");
                const std::string pdev = json_get_string(*m_obj, "device").value_or("Remote Device");
                std::optional<std::vector<std::uint8_t>> shared;
                std::string mn;
                {
                    std::lock_guard<std::mutex> lock(mu);
                    if (!ecdh) return;
                    mn = my_nonce;
                    peer_nonce = pnonce;
                    snap.peer_device = pdev.substr(0, 32u);
                    shared = derive_ecdh_shared_be(*ecdh, pub);
                }
                if (!shared) {
                    std::lock_guard<std::mutex> lock(mu);
                    set_status_locked("ECDH key exchange failed", false, true);
                    box.cancelled.store(true);
                    return;
                }
                std::array<std::string, 2> nonces = {mn, pnonce};
                std::sort(nonces.begin(), nonces.end());
                const std::string salt_in = nonces[0] + ":" + nonces[1];
                auto salt = sha256_bytes(reinterpret_cast<const std::uint8_t *>(salt_in.data()), salt_in.size());
                auto raw_aes = hkdf_sha256(*shared, salt, "hell2k-mc-enc-v1", 32u);
                auto pair_id_b = hkdf_sha256(*shared, salt, "hell2k-mc-room-v1", 16u);
                auto sas_b = hkdf_sha256(*shared, salt, "hell2k-mc-sas-v1", 4u);
                const std::uint32_t sas_v =
                    ((static_cast<std::uint32_t>(sas_b[0]) << 24u) |
                     (static_cast<std::uint32_t>(sas_b[1]) << 16u) |
                     (static_cast<std::uint32_t>(sas_b[2]) << 8u) |
                     static_cast<std::uint32_t>(sas_b[3])) % 10000u;
                char sas_buf[8];
                std::snprintf(sas_buf, sizeof(sas_buf), "%04u", sas_v);

                std::lock_guard<std::mutex> lock(mu);
                aes_key = std::move(raw_aes);
                pending_raw_key_b64 = base64_encode(aes_key.data(), aes_key.size());
                pending_pair_id = bytes_to_hex(pair_id_b.data(), pair_id_b.size());
                pending_sas = sas_buf;
                snap.sas_code = pending_sas;
                snap.phase = SyncPhase::kVerifySas;
                set_status_locked("Confirm 4-digit code matches on " + snap.peer_device);
                return;
            }

            if (t == "pair_resume") {
                const std::string pnonce = json_get_string(*m_obj, "nonce").value_or("");
                const std::string pdev = json_get_string(*m_obj, "device").value_or("Paired Device");
                std::string mn, key_b64, dev_name;
                {
                    std::lock_guard<std::mutex> lock(mu);
                    if (mode != "paired") return;
                    mn = my_nonce;
                    peer_nonce = pnonce;
                    snap.peer_device = pdev.substr(0, 32u);
                    key_b64 = active_paired_peer.key_b64;
                    dev_name = snap.device_name;
                }
                auto base_key = base64_decode(key_b64);
                if (!base_key || base_key->size() != 32u) return;
                std::array<std::string, 2> nonces = {mn, pnonce};
                std::sort(nonces.begin(), nonces.end());
                const std::string salt_in = nonces[0] + ":" + nonces[1];
                auto salt = sha256_bytes(reinterpret_cast<const std::uint8_t *>(salt_in.data()), salt_in.size());
                auto sess_key = hkdf_sha256(*base_key, salt, "hell2k-mc-session-v1", 32u);
                {
                    std::lock_guard<std::mutex> lock(mu);
                    aes_key = std::move(sess_key);
                }
                (void)send_encrypted_json("{\"kind\":\"auth_ok\",\"device\":\"" + json_escape(dev_name) + "\"}");
                return;
            }

            if (t == "enc") {
                auto iv_b = base64_decode(json_get_string(*m_obj, "iv").value_or(""));
                auto ct_b = base64_decode(json_get_string(*m_obj, "ct").value_or(""));
                std::vector<std::uint8_t> key_copy;
                {
                    std::lock_guard<std::mutex> lock(mu);
                    key_copy = aes_key;
                }
                if (!iv_b || iv_b->size() != 12u || !ct_b || key_copy.size() != 32u) return;
                auto pt_b = aes256_gcm_decrypt(key_copy, iv_b->data(), ct_b->data(), ct_b->size());
                if (!pt_b) {
                    std::lock_guard<std::mutex> lock(mu);
                    set_status_locked("Decryption failed (wrong key / tampered frame)", false, true);
                    box.cancelled.store(true);
                    return;
                }
                const std::string plain(pt_b->begin(), pt_b->end());
                const std::string kind = json_get_string(plain, "kind").value_or("");

                if (kind == "pair_ack") {
                    const std::string sas = json_get_string(plain, "sas").value_or("");
                    const bool rem = json_get_bool(plain, "remember").value_or(false);
                    {
                        std::lock_guard<std::mutex> lock(mu);
                        if (sas != pending_sas) {
                            set_status_locked("SAS code mismatch!", false, true);
                            box.cancelled.store(true);
                            return;
                        }
                        peer_approved = true;
                        peer_remember = rem;
                    }
                    maybe_finalize_pairing();
                    return;
                }

                if (kind == "pair_reject") {
                    std::lock_guard<std::mutex> lock(mu);
                    snap.phase = SyncPhase::kIdle;
                    set_status_locked("Connection rejected by peer", false, true);
                    box.cancelled.store(true);
                    return;
                }

                if (kind == "auth_ok") {
                    bool became_ready = false;
                    {
                        std::lock_guard<std::mutex> lock(mu);
                        if (mode == "paired" && !secure_ready) {
                            secure_ready = true;
                            became_ready = true;
                            snap.phase = SyncPhase::kConnected;
                            set_status_locked("E2EE link open with " + snap.peer_device + " (paired)", true, false);
                        }
                    }
                    if (became_ready) send_local_meta();
                    return;
                }

                if (kind == "meta") {
                    const bool has_save = json_get_bool(plain, "hasSave").value_or(false);
                    const bool peer_gzip = json_get_bool(plain, "supportsGzip").value_or(true);
                    const std::string pdev = json_get_string(plain, "device").value_or("");
                    SaveRecap rem{};
                    if (has_save) {
                        if (auto so = json_get_object(plain, "summary")) {
                            rem = parse_summary_json(*so);
                        }
                    }
                    std::lock_guard<std::mutex> lock(mu);
                    if (!pdev.empty()) snap.peer_device = pdev.substr(0, 32u);
                    snap.remote_meta_received = true;
                    snap.remote_supports_gzip = peer_gzip;
                    snap.remote_save = rem;
                    if (snap.local_save.valid && snap.remote_save.valid &&
                        snap.local_save.sha256_hex == snap.remote_save.sha256_hex) {
                        set_status_locked("Both Memory Cards are already identical (in sync).", true, false);
                    }
                    return;
                }

                if (kind == "request_save") {
                    send_save_now();
                    return;
                }

                if (kind == "save_data") {
                    handle_incoming_raw_save(
                        json_get_string(plain, "dataB64").value_or(""),
                        json_get_string(plain, "encoding").value_or("raw"),
                        json_get_string(plain, "sha256").value_or(""));
                    return;
                }

                if (kind == "save_chunk") {
                    const int idx = static_cast<int>(json_get_int(plain, "index").value_or(-1));
                    const int total = static_cast<int>(json_get_int(plain, "total").value_or(0));
                    if (idx < 0 || total <= 0 || total > 32 || idx >= total) return;
                    if (idx == 0 || static_cast<int>(chunk_buf.size()) != total) {
                        chunk_buf.assign(static_cast<std::size_t>(total), "");
                    }
                    chunk_buf[static_cast<std::size_t>(idx)] = json_get_string(plain, "dataB64").value_or("");
                    bool done = true;
                    for (const auto &c : chunk_buf) {
                        if (c.empty()) { done = false; break; }
                    }
                    if (done) {
                        std::string joined;
                        for (const auto &c : chunk_buf) joined += c;
                        chunk_buf.clear();
                        handle_incoming_raw_save(
                            joined,
                            json_get_string(plain, "encoding").value_or("raw"),
                            json_get_string(plain, "sha256").value_or(""));
                    }
                    return;
                }

                if (kind == "save_ack") {
                    bool is_host = false;
                    {
                        std::lock_guard<std::mutex> lock(mu);
                        is_host = (role == "host");
                        snap.transfer_busy = false;
                        set_status_locked("Save sent and verified by remote device!", true, false);
                    }
                    if (is_host) ws_send_text("{\"r\":\"note\",\"kind\":\"mc_transfer\"}");
                    send_local_meta();
                }
            }
        }
    }

    void begin_handshake() {
        std::string m, payload;
        {
            std::lock_guard<std::mutex> lock(mu);
            m = mode;
            if (m == "paired") {
                set_status_locked("Authenticating paired device...");
                payload = "{\"t\":\"pair_resume\",\"nonce\":\"" + my_nonce +
                          "\",\"device\":\"" + json_escape(snap.device_name) + "\"}";
            } else if (ecdh) {
                set_status_locked("Performing E2EE key exchange...");
                payload = "{\"t\":\"pair_hello\",\"pub\":\"" + ecdh->pub_b64 +
                          "\",\"nonce\":\"" + my_nonce +
                          "\",\"device\":\"" + json_escape(snap.device_name) + "\"}";
            }
        }
        if (!payload.empty()) send_peer_json(payload);
    }

    void run_ws_session(std::uint64_t my_gen, const std::string &relay_url, const std::string &code, const std::string &host_key) {
        if (active_gen.load() != my_gen) return;
        std::string ws_url = relay_url;
        if (ws_url.rfind("https://", 0) == 0) ws_url.replace(0, 8, "wss://");
        else if (ws_url.rfind("http://", 0) == 0) ws_url.replace(0, 7, "ws://");
        ws_url += "/rooms/" + code + "?v=1";
        if (!host_key.empty()) ws_url += "&key=" + host_key;

        auto parsed = parse_url(ws_url);
        if (!parsed) {
            std::lock_guard<std::mutex> lock(mu);
            if (active_gen.load() == my_gen) {
                snap.phase = SyncPhase::kIdle;
                set_status_locked("Invalid relay URL", false, true);
            }
            return;
        }

        auto box = std::make_shared<WsHandleBox>();
        {
            std::lock_guard<std::mutex> lock(ws_send_mu);
            if (active_gen.load() != my_gen) return;
            active_box = box;
        }

        HINTERNET hSession = WinHttpOpen(L"hell2k-desktop/1.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                         WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
        if (hSession) WinHttpSetTimeouts(hSession, 8000, 8000, 8000, 0);
        HINTERNET hConn = hSession ? WinHttpConnect(hSession, parsed->host.c_str(), parsed->port, 0) : nullptr;
        HINTERNET hReq = hConn
            ? WinHttpOpenRequest(hConn, L"GET", parsed->path.c_str(), nullptr,
                                 WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                 parsed->secure ? WINHTTP_FLAG_SECURE : 0)
            : nullptr;
        {
            std::lock_guard<std::mutex> lk(box->mu);
            if (box->cancelled.load() || active_gen.load() != my_gen) {
                if (hReq) WinHttpCloseHandle(hReq);
                if (hConn) WinHttpCloseHandle(hConn);
                if (hSession) WinHttpCloseHandle(hSession);
                return;
            }
            box->hSession = hSession;
            box->hConn = hConn;
            box->hReq = hReq;
        }

        HINTERNET hWs = nullptr;
        if (hReq) {
            WinHttpSetOption(hReq, WINHTTP_OPTION_UPGRADE_TO_WEB_SOCKET, nullptr, 0);
            if (WinHttpSendRequest(hReq, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
                WinHttpReceiveResponse(hReq, nullptr)) {
                hWs = WinHttpWebSocketCompleteUpgrade(hReq, 0);
            }
            std::lock_guard<std::mutex> lk(box->mu);
            if (!box->closed && box->hReq) {
                WinHttpCloseHandle(box->hReq);
                box->hReq = nullptr;
            }
            if (!box->closed) {
                box->hWs = hWs;
            } else if (hWs) {
                WinHttpCloseHandle(hWs);
                hWs = nullptr;
            }
        }

        if (!hWs || box->cancelled.load() || active_gen.load() != my_gen) {
            box->close_all();
            if (active_gen.load() == my_gen) {
                std::lock_guard<std::mutex> lock(mu);
                snap.phase = SyncPhase::kIdle;
                set_status_locked("WebSocket connection failed", false, true);
            }
            return;
        }

        std::string msg_acc;
        std::vector<char> rbuf(16384u);
        while (!box->cancelled.load() && active_gen.load() == my_gen) {
            DWORD got = 0;
            WINHTTP_WEB_SOCKET_BUFFER_TYPE btype = WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE;
            const DWORD err = WinHttpWebSocketReceive(hWs, rbuf.data(), static_cast<DWORD>(rbuf.size()), &got, &btype);
            if (err != ERROR_SUCCESS || btype == WINHTTP_WEB_SOCKET_CLOSE_BUFFER_TYPE) break;
            if (box->cancelled.load() || active_gen.load() != my_gen) break;
            if (btype == WINHTTP_WEB_SOCKET_UTF8_FRAGMENT_BUFFER_TYPE ||
                btype == WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE) {
                msg_acc.append(rbuf.data(), got);
                if (msg_acc.size() > 256u * 1024u) break;
                if (btype == WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE) {
                    handle_ws_frame(msg_acc, my_gen, *box);
                    msg_acc.clear();
                }
            }
        }

        {
            std::lock_guard<std::mutex> lock(ws_send_mu);
            if (active_box == box) active_box.reset();
        }
        box->close_all();

        if (active_gen.load() == my_gen) {
            std::lock_guard<std::mutex> lock(mu);
            if (snap.phase != SyncPhase::kIdle) {
                snap.phase = SyncPhase::kIdle;
                snap.transfer_busy = false;
                if (!snap.status_is_error && !snap.status_is_ok) {
                    set_status_locked("Disconnected");
                }
            }
        }
    }
#endif

    // Always non-blocking: cancels generation and closes WinHTTP handles on a detached thread
    // so the SDL UI loop never hangs or shows "(Non risponde)".
    void stop_ws() {
        active_gen.fetch_add(1u);
#ifdef _WIN32
        std::shared_ptr<WsHandleBox> old_box;
        {
            std::lock_guard<std::mutex> lock(ws_send_mu);
            old_box = std::move(active_box);
        }
        if (old_box) {
            old_box->cancelled.store(true);
            std::thread([old_box]() { old_box->close_all(); }).detach();
        }
#endif
    }

    ~Impl() {
        health_gen.fetch_add(1u);
        stop_ws();
    }
};

MemoryCardController::MemoryCardController() : impl_(std::make_shared<Impl>()) {}
MemoryCardController::~MemoryCardController() {
    if (impl_) {
        impl_->health_gen.fetch_add(1u);
        impl_->stop_ws();
    }
}

void MemoryCardController::configure(const std::filesystem::path &ms0_root,
                                     const std::filesystem::path &config_dir,
                                     const std::string &relay_url) {
    std::lock_guard<std::mutex> lock(impl_->mu);
    impl_->save_path = ms0_root / "PSP" / "SAVEDATA" / "ULUS10172DATA00" / "BH2000.BIN";
    impl_->backup_path = ms0_root / "PSP" / "SAVEDATA" / "ULUS10172DATA00" / "BH2000.BIN.bak";
    impl_->peers_path = config_dir / "hell2k_mc_peers.cfg";
    impl_->snap.relay_url = relay_url.empty() ? std::string(kDefaultRelayUrl) : relay_url;
    while (!impl_->snap.relay_url.empty() && impl_->snap.relay_url.back() == '/') {
        impl_->snap.relay_url.pop_back();
    }
#ifdef _WIN32
    char comp[64]{};
    DWORD sz = sizeof(comp);
    if (GetComputerNameA(comp, &sz) && comp[0] != '\0') {
        impl_->snap.device_name = std::string(comp).substr(0, 24u);
    }
#endif
    impl_->load_peers_locked();
    impl_->refresh_local_locked();
}

void MemoryCardController::refresh_local() {
    std::lock_guard<std::mutex> lock(impl_->mu);
    impl_->refresh_local_locked();
}

void MemoryCardController::check_health_async() {
    const std::uint64_t my_hgen = impl_->health_gen.fetch_add(1u) + 1u;
    std::string url;
    {
        std::lock_guard<std::mutex> lock(impl_->mu);
        impl_->snap.health = HealthState::kChecking;
        impl_->snap.health_error.clear();
        url = impl_->snap.relay_url;
    }
    std::shared_ptr<Impl> self = impl_;
    std::thread([self, url, my_hgen]() {
#ifdef _WIN32
        const auto t0 = std::chrono::steady_clock::now();
        const HttpResult r = winhttp_request(L"GET", url + "/health", "", 4000);
        if (self->health_gen.load() != my_hgen) return;
        const int ms = static_cast<int>(
            std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count());
        std::lock_guard<std::mutex> lock(self->mu);
        if (r.ok && r.status == 200 && json_get_bool(r.body, "ok").value_or(false)) {
            self->snap.health = HealthState::kOnline;
            self->snap.health_latency_ms = std::max(1, ms);
            self->snap.health_error.clear();
            if (self->snap.phase == SyncPhase::kIdle) {
                self->set_status_locked("Sync server online — ready (E2EE, zero server storage).", true, false);
            }
        } else {
            self->snap.health = HealthState::kOffline;
            self->snap.health_latency_ms = 0;
            self->snap.health_error = !r.error.empty() ? r.error : ("HTTP " + std::to_string(r.status));
            if (self->snap.phase == SyncPhase::kIdle) {
                self->set_status_locked("Sync server offline (" + self->snap.health_error + ")", false, true);
            }
        }
#else
        (void)url; (void)my_hgen;
        std::lock_guard<std::mutex> lock(self->mu);
        self->snap.health = HealthState::kOffline;
        self->snap.health_error = "Native WinHTTP sync is Windows-only";
#endif
    }).detach();
}

void MemoryCardController::start_create_code() {
    disconnect();
#ifdef _WIN32
    const std::uint64_t my_gen = impl_->active_gen.fetch_add(1u) + 1u;
    std::string url;
    {
        std::lock_guard<std::mutex> lock(impl_->mu);
        if (impl_->snap.health != HealthState::kOnline) {
            impl_->set_status_locked("Sync server is offline — check health first.", false, true);
            return;
        }
        url = impl_->snap.relay_url;
        impl_->mode = "host-code";
        impl_->local_approved = false;
        impl_->peer_approved = false;
        impl_->secure_ready = false;
        impl_->snap.phase = SyncPhase::kConnecting;
        impl_->snap.error_message.clear();
        impl_->snap.remote_meta_received = false;
        impl_->snap.remote_save = SaveRecap{};
        impl_->set_status_locked("Creating 6-character room code...");
    }
    std::shared_ptr<Impl> self = impl_;
    std::thread([self, url, my_gen]() {
        const HttpResult r = winhttp_request(L"POST", url + "/rooms", "{\"kind\":\"memory-card\"}", 5000);
        if (self->active_gen.load() != my_gen) return;
        if (!r.ok || r.status != 200) {
            std::lock_guard<std::mutex> lock(self->mu);
            if (self->active_gen.load() != my_gen) return;
            self->snap.phase = SyncPhase::kIdle;
            self->set_status_locked("Could not create room (" + (!r.error.empty() ? r.error : std::to_string(r.status)) + ")", false, true);
            return;
        }
        const std::string code = json_get_string(r.body, "code").value_or("");
        const std::string hkey = json_get_string(r.body, "hostKey").value_or("");
        auto pair = std::make_unique<BcryptEcdhPair>();
        std::uint8_t nonce[16];
        if (code.empty() || hkey.empty() || !generate_ecdh_p256(*pair) || !random_bytes_win(nonce, sizeof(nonce))) {
            std::lock_guard<std::mutex> lock(self->mu);
            if (self->active_gen.load() != my_gen) return;
            self->snap.phase = SyncPhase::kIdle;
            self->set_status_locked("Crypto or room initialization failed", false, true);
            return;
        }
        {
            std::lock_guard<std::mutex> lock(self->mu);
            if (self->active_gen.load() != my_gen) return;
            self->ecdh = std::move(pair);
            self->my_nonce = base64_encode(nonce, sizeof(nonce));
            self->snap.short_code = format_short_code(code);
            self->snap.phase = SyncPhase::kWaitingCode;
            self->set_status_locked("Waiting for other device to join " + self->snap.short_code + "...");
        }
        self->run_ws_session(my_gen, url, code, hkey);
    }).detach();
#endif
}

void MemoryCardController::start_join_code(const std::string &short_code) {
    disconnect();
#ifdef _WIN32
    const std::string clean = normalize_short_code(short_code);
    if (clean.size() != 6u) {
        std::lock_guard<std::mutex> lock(impl_->mu);
        impl_->set_status_locked("Enter a 6-character code (e.g. K7M4QP)", false, true);
        return;
    }
    const std::uint64_t my_gen = impl_->active_gen.fetch_add(1u) + 1u;
    std::string url;
    {
        std::lock_guard<std::mutex> lock(impl_->mu);
        if (impl_->snap.health != HealthState::kOnline) {
            impl_->set_status_locked("Sync server is offline — check health first.", false, true);
            return;
        }
        url = impl_->snap.relay_url;
        impl_->mode = "join-code";
        impl_->local_approved = false;
        impl_->peer_approved = false;
        impl_->secure_ready = false;
        impl_->snap.short_code = format_short_code(clean);
        impl_->snap.phase = SyncPhase::kConnecting;
        impl_->snap.error_message.clear();
        impl_->snap.remote_meta_received = false;
        impl_->snap.remote_save = SaveRecap{};
        impl_->set_status_locked("Joining room " + impl_->snap.short_code + "...");
    }
    std::shared_ptr<Impl> self = impl_;
    std::thread([self, url, clean, my_gen]() {
        auto pair = std::make_unique<BcryptEcdhPair>();
        std::uint8_t nonce[16];
        if (!generate_ecdh_p256(*pair) || !random_bytes_win(nonce, sizeof(nonce))) {
            std::lock_guard<std::mutex> lock(self->mu);
            if (self->active_gen.load() != my_gen) return;
            self->snap.phase = SyncPhase::kIdle;
            self->set_status_locked("Crypto initialization failed", false, true);
            return;
        }
        {
            std::lock_guard<std::mutex> lock(self->mu);
            if (self->active_gen.load() != my_gen) return;
            self->ecdh = std::move(pair);
            self->my_nonce = base64_encode(nonce, sizeof(nonce));
        }
        self->run_ws_session(my_gen, url, clean, "");
    }).detach();
#else
    (void)short_code;
#endif
}

void MemoryCardController::start_paired_connect(const std::string &pair_id) {
    disconnect();
#ifdef _WIN32
    const std::uint64_t my_gen = impl_->active_gen.fetch_add(1u) + 1u;
    std::string url;
    PairedPeer found;
    {
        std::lock_guard<std::mutex> lock(impl_->mu);
        if (impl_->snap.health != HealthState::kOnline) {
            impl_->set_status_locked("Sync server is offline — check health first.", false, true);
            return;
        }
        bool ok = false;
        for (const auto &p : impl_->snap.paired_peers) {
            if (p.pair_id == pair_id) { found = p; ok = true; break; }
        }
        if (!ok) return;
        url = impl_->snap.relay_url;
        impl_->mode = "paired";
        impl_->active_paired_peer = found;
        impl_->secure_ready = false;
        impl_->snap.phase = SyncPhase::kWaitingPaired;
        impl_->snap.error_message.clear();
        impl_->snap.peer_device = found.name;
        impl_->snap.remote_meta_received = false;
        impl_->snap.remote_save = SaveRecap{};
        impl_->set_status_locked("Waiting for " + found.name + "...");
    }
    std::shared_ptr<Impl> self = impl_;
    std::thread([self, url, found, my_gen]() {
        const HttpResult r = winhttp_request(
            L"POST", url + "/rooms",
            "{\"kind\":\"memory-card\",\"pairId\":\"" + found.pair_id + "\"}", 5000);
        if (self->active_gen.load() != my_gen) return;
        if (!r.ok || r.status != 200) {
            std::lock_guard<std::mutex> lock(self->mu);
            if (self->active_gen.load() != my_gen) return;
            self->snap.phase = SyncPhase::kIdle;
            self->set_status_locked("Rendezvous failed", false, true);
            return;
        }
        const std::string code = json_get_string(r.body, "code").value_or("");
        const std::string hkey = json_get_string(r.body, "hostKey").value_or("");
        std::uint8_t nonce[16];
        if (code.empty() || !random_bytes_win(nonce, sizeof(nonce))) return;
        {
            std::lock_guard<std::mutex> lock(self->mu);
            if (self->active_gen.load() != my_gen) return;
            self->my_nonce = base64_encode(nonce, sizeof(nonce));
        }
        self->run_ws_session(my_gen, url, code, hkey);
    }).detach();
#else
    (void)pair_id;
#endif
}

void MemoryCardController::approve_pairing(bool remember) {
#ifdef _WIN32
    std::string sas;
    {
        std::lock_guard<std::mutex> lock(impl_->mu);
        if (impl_->snap.phase != SyncPhase::kVerifySas) return;
        impl_->local_approved = true;
        impl_->local_remember = remember;
        sas = impl_->pending_sas;
        impl_->snap.phase = SyncPhase::kWaitingPeerApprove;
        impl_->set_status_locked("Waiting for peer to confirm " + sas + "...");
    }
    std::shared_ptr<Impl> self = impl_;
    std::thread([self, sas, remember]() {
        (void)self->send_encrypted_json("{\"kind\":\"pair_ack\",\"sas\":\"" + sas + "\",\"remember\":" +
                                        (remember ? "true" : "false") + "}");
        self->maybe_finalize_pairing();
    }).detach();
#else
    (void)remember;
#endif
}

void MemoryCardController::reject_pairing() {
#ifdef _WIN32
    std::shared_ptr<Impl> self = impl_;
    std::thread([self]() {
        (void)self->send_encrypted_json("{\"kind\":\"pair_reject\"}");
    }).detach();
    disconnect();
    std::lock_guard<std::mutex> lock(impl_->mu);
    impl_->set_status_locked("Pairing rejected");
#endif
}

void MemoryCardController::send_save() {
#ifdef _WIN32
    std::shared_ptr<Impl> self = impl_;
    std::thread([self]() { self->send_save_now(); }).detach();
#endif
}

void MemoryCardController::request_save() {
#ifdef _WIN32
    {
        std::lock_guard<std::mutex> lock(impl_->mu);
        impl_->snap.transfer_busy = true;
        impl_->set_status_locked("Requesting save from " + impl_->snap.peer_device + "...");
    }
    std::shared_ptr<Impl> self = impl_;
    std::thread([self]() {
        (void)self->send_encrypted_json("{\"kind\":\"request_save\"}");
    }).detach();
#endif
}

bool MemoryCardController::restore_backup(std::string &err_out) {
    std::lock_guard<std::mutex> lock(impl_->mu);
    std::error_code ec;
    if (!std::filesystem::is_regular_file(impl_->backup_path, ec)) {
        err_out = "No backup file found";
        impl_->set_status_locked(err_out, false, true);
        return false;
    }
    std::filesystem::copy_file(impl_->backup_path, impl_->save_path,
                               std::filesystem::copy_options::overwrite_existing, ec);
    if (ec) {
        err_out = ec.message();
        impl_->set_status_locked("Restore backup failed: " + err_out, false, true);
        return false;
    }
    impl_->refresh_local_locked();
    impl_->snap.saves_received_count++;
    impl_->set_status_locked("Previous safety backup restored!", true, false);
    return true;
}

void MemoryCardController::forget_peer(const std::string &pair_id) {
    std::lock_guard<std::mutex> lock(impl_->mu);
    auto &v = impl_->snap.paired_peers;
    v.erase(std::remove_if(v.begin(), v.end(), [&](const PairedPeer &p) { return p.pair_id == pair_id; }), v.end());
    impl_->save_peers_locked();
}

void MemoryCardController::clear_error() {
    std::lock_guard<std::mutex> lock(impl_->mu);
    impl_->snap.error_message.clear();
    impl_->snap.status_is_error = false;
}

void MemoryCardController::disconnect() {
    impl_->stop_ws();
    std::lock_guard<std::mutex> lock(impl_->mu);
    impl_->snap.phase = SyncPhase::kIdle;
    impl_->snap.short_code.clear();
    impl_->snap.sas_code.clear();
    impl_->snap.remote_meta_received = false;
    impl_->snap.remote_save = SaveRecap{};
    impl_->snap.transfer_busy = false;
}

MemoryCardSnapshot MemoryCardController::snapshot() const {
    std::lock_guard<std::mutex> lock(impl_->mu);
    return impl_->snap;
}

} // namespace hell2k
