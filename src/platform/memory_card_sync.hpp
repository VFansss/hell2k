// SPDX-License-Identifier: MIT
// Cross-platform Memory Card Sync engine for hell2k (BH2000.BIN parser, HKDF-SHA256,
// Windows CNG BCrypt ECDH P-256 + AES-256-GCM E2EE, and WinHTTP HTTPS/WSS relay client).
// Wire-compatible with web/scripts/memory_card.js and Android MemoryCardEngine.java.

#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace hell2k {

inline constexpr const char *kDefaultRelayUrl = "https://relay-save-now.sss-net.workers.dev/v1/games/hell2k";

struct SaveRecap {
    bool valid = false;
    std::string player_name;
    std::uint32_t money = 0u;
    std::uint32_t play_time = 0u;
    int jobs_unlocked = 0;
    int jobs_total = 0;
    int tools_unlocked = 0;
    int tools_total = 0;
    int trinkets_owned_unique = 0;
    int trinkets_owned_total = 0;
    int trinkets_total = 0;
    int titles_unlocked = 0;
    int titles_total = 0;
    std::string updated_at;       // "YYYY-MM-DD HH:MM" or ""
    std::string latest_game_date; // "YYYY-MM-DD" or ""
    std::size_t size = 0u;
    std::string sha256_hex;
};

struct PairedPeer {
    std::string pair_id;  // 32 lowercase hex chars
    std::string name;
    std::string key_b64;  // 32-byte base64 shared key
    std::string paired_at;
};

enum class HealthState {
    kUnknown,
    kChecking,
    kOnline,
    kOffline,
};

enum class SyncPhase {
    kIdle,
    kConnecting,
    kWaitingCode,
    kWaitingPaired,
    kVerifySas,
    kWaitingPeerApprove,
    kConnected,
};

struct SaveDelta {
    int money = 0;
    int jobs = 0;
    int tools = 0;
    int trinkets = 0;
    bool identical = false;
    bool is_pure_upgrade = false;
    bool has_regression = false;
};

struct MemoryCardSnapshot {
    HealthState health = HealthState::kUnknown;
    int health_latency_ms = 0;
    std::string health_error;

    SyncPhase phase = SyncPhase::kIdle;
    std::string status = "Ready";
    bool status_is_error = false;
    bool status_is_ok = false;
    std::string error_message;

    std::string relay_url = kDefaultRelayUrl;
    std::string device_name = "Windows PC";
    std::string short_code;  // formatted e.g. "K7M-4QP"
    std::string peer_device;
    std::string sas_code;    // 4 digits e.g. "3841"

    SaveRecap local_save;
    SaveRecap remote_save;
    bool remote_meta_received = false;
    bool remote_supports_gzip = true;
    bool has_backup = false;
    SaveRecap backup_save;
    std::vector<PairedPeer> paired_peers;
    bool transfer_busy = false;
    int saves_received_count = 0;
};

// ---- Clean-room portable helpers (tested directly in tests/test_host.cpp) ----

std::vector<std::uint8_t> sha256_bytes(const std::uint8_t *data, std::size_t len);
std::string sha256_hex(const std::uint8_t *data, std::size_t len);
std::vector<std::uint8_t> hmac_sha256(const std::uint8_t *key, std::size_t key_len,
                                      const std::uint8_t *msg, std::size_t msg_len);
std::vector<std::uint8_t> hkdf_sha256(const std::vector<std::uint8_t> &ikm,
                                      const std::vector<std::uint8_t> &salt,
                                      const std::string &info,
                                      std::size_t out_len);
std::string base64_encode(const std::uint8_t *data, std::size_t len);
std::optional<std::vector<std::uint8_t>> base64_decode(const std::string &in);
std::string format_short_code(const std::string &raw);
std::string normalize_short_code(const std::string &raw);
std::string format_money_cents(std::int64_t cents);
std::string format_money_delta(std::int64_t diff_cents);
SaveDelta compute_save_delta(const SaveRecap &local, const SaveRecap &remote);

std::optional<SaveRecap> parse_bh2000_summary(const std::uint8_t *data, std::size_t len, std::int64_t mtime_ms = 0);

// Native platform crypto self-test helper (used by unit tests on Windows).
bool native_e2ee_self_test(std::string &err_out);

class MemoryCardController {
public:
    MemoryCardController();
    ~MemoryCardController();

    MemoryCardController(const MemoryCardController &) = delete;
    MemoryCardController &operator=(const MemoryCardController &) = delete;

    void configure(const std::filesystem::path &ms0_root,
                   const std::filesystem::path &config_dir,
                   const std::string &relay_url = kDefaultRelayUrl);

    void refresh_local();
    void check_health_async();
    void start_create_code();
    void start_join_code(const std::string &short_code);
    void start_paired_connect(const std::string &pair_id);
    void approve_pairing(bool remember = true);
    void reject_pairing();
    void send_save();
    void request_save();
    bool restore_backup(std::string &err_out);
    void forget_peer(const std::string &pair_id);
    void clear_error();
    void disconnect();

    [[nodiscard]] MemoryCardSnapshot snapshot() const;

private:
    struct Impl;
    std::shared_ptr<Impl> impl_;
};

} // namespace hell2k
