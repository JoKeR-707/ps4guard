#pragma once

#include <array>
#include <cstddef>
#include <string>
#include <vector>

#include "ps4guard/domain/types.hpp"
#include "ps4guard/hal/system_hal.hpp"
#include "ps4guard/security/crypto_provider.hpp"

namespace ps4guard::security {

inline constexpr const char* kDefaultBootstrapPin = "1234";
inline constexpr std::size_t kMinPinLength = 4;
inline constexpr std::size_t kMaxPinLength = 32;
inline constexpr int kMaxFailedAttempts = 5;
inline constexpr Seconds kLockoutDurationSec = 60;
inline constexpr Seconds kSessionTtlSec = 1800;  // 30m sliding inactivity TTL
inline constexpr std::size_t kMaxActiveSessions = 4;

enum class LoginStatus {
    Ok,
    InvalidPin,
    LockedOut,
    InternalError
};

struct LoginResult {
    LoginStatus status = LoginStatus::InvalidPin;
    std::string token;
    bool must_change_pin = false;
    Seconds retry_after_sec = 0;
    bool lockout_just_triggered = false;
};

enum class PinChangeStatus {
    Ok,
    InvalidCurrentPin,
    WeakOrInvalidNewPin,
    StorageError
};

struct PinChangeResult {
    PinChangeStatus status = PinChangeStatus::Ok;
    std::string error;
};

// Manages parent PIN verification, mandatory first-boot PIN rotation, brute-force
// lockout, and hashed in-memory bearer sessions anchored to monotonic time.
class AuthManager {
public:
    static constexpr std::uint32_t kSupportedSchemaVersion = 1;

    AuthManager(ISystemHal& hal,
                ICryptoProvider& crypto,
                std::string auth_path,
                Argon2Params target_kdf = Argon2Params{});

    // Loads existing auth.json. If missing and auto_bootstrap_default_pin is true (tests/legacy),
    // bootstraps temporary PIN ("1234") with must_change_pin=true; if false (production first-run),
    // starts in unconfigured setup-required state with zero hardcoded credentials.
    // Fails closed (returns false) if auth.json exists but is corrupted.
    bool initialize(bool auto_bootstrap_default_pin = true);

    // First-run onboarding: sets initial admin PIN when no credentials exist yet.
    PinChangeResult setup_initial_pin(const std::string& new_pin);

    LoginResult login(const std::string& pin, Seconds mono_now_sec);
    bool validate_token(const std::string& token, Seconds mono_now_sec);
    bool logout(const std::string& token);
    PinChangeResult change_pin(const std::string& current_pin, const std::string& new_pin);

    bool is_initialized() const { return initialized_; }
    bool has_credentials() const { return has_credentials_; }
    bool must_change_pin() const { return must_change_pin_; }
    std::size_t active_session_count(Seconds mono_now_sec);

private:
    struct SessionEntry {
        // Store only the BLAKE2b digest so raw bearer tokens never reside in session tables.
        std::array<std::uint8_t, kHashBytes> token_hash{};
        Seconds expires_mono_sec = 0;
        Seconds last_used_mono_sec = 0;
    };

    bool verify_pin(const std::string& pin) const;
    bool persist_credentials(const std::array<std::uint8_t, kSaltBytes>& salt,
                             const std::array<std::uint8_t, kHashBytes>& hash,
                             const Argon2Params& kdf,
                             bool must_change) const;
    void prune_expired_sessions(Seconds mono_now_sec);
    static bool is_valid_new_pin(const std::string& new_pin, std::string& out_error);

    ISystemHal& hal_;
    ICryptoProvider& crypto_;
    std::string auth_path_;
    Argon2Params target_kdf_;

    bool initialized_ = false;
    bool has_credentials_ = false;
    bool must_change_pin_ = true;
    Argon2Params stored_kdf_;
    std::array<std::uint8_t, kSaltBytes> salt_{};
    std::array<std::uint8_t, kHashBytes> pin_hash_{};

    int failed_attempts_ = 0;
    Seconds lockout_until_mono_sec_ = 0;
    std::vector<SessionEntry> sessions_;
};

}  // namespace ps4guard::security