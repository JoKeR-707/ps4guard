#include "ps4guard/security/auth_manager.hpp"

#include <algorithm>
#include <nlohmann/json.hpp>
#include <utility>

namespace ps4guard::security {

namespace {

using nlohmann::json;

}  // namespace

AuthManager::AuthManager(ISystemHal& hal,
                         ICryptoProvider& crypto,
                         std::string auth_path,
                         Argon2Params target_kdf)
    : hal_(hal),
      crypto_(crypto),
      auth_path_(std::move(auth_path)),
      target_kdf_(target_kdf),
      stored_kdf_(target_kdf) {}

bool AuthManager::initialize(bool auto_bootstrap_default_pin) {
    std::string raw;
    if (!hal_.read_file(auth_path_, raw)) {
        if (!auto_bootstrap_default_pin) {
            // Production first-run: no hardcoded PIN exists until parent completes setup wizard.
            has_credentials_ = false;
            must_change_pin_ = false;
            initialized_ = true;
            return true;
        }

        // Legacy/test bootstrap: generate a unique salt for the temporary default PIN
        // and force the parent to rotate it before mutating endpoints unlock.
        std::array<std::uint8_t, kSaltBytes> initial_salt{};
        std::array<std::uint8_t, kHashBytes> initial_hash{};
        if (!crypto_.random_bytes(initial_salt.data(), initial_salt.size())) {
            return false;
        }
        if (!crypto_.derive_pin_hash(kDefaultBootstrapPin, initial_salt, target_kdf_, initial_hash)) {
            return false;
        }
        if (!persist_credentials(initial_salt, initial_hash, target_kdf_, true)) {
            return false;
        }

        salt_ = initial_salt;
        pin_hash_ = initial_hash;
        stored_kdf_ = target_kdf_;
        has_credentials_ = true;
        must_change_pin_ = true;
        initialized_ = true;
        return true;
    }

    // Fail closed if an existing auth.json is malformed: never silently reset to "1234".
    try {
        const json root = json::parse(raw);
        if (!root.is_object()) {
            return false;
        }

        const std::uint32_t version = root.at("schema_version").get<std::uint32_t>();
        if (version != kSupportedSchemaVersion) {
            return false;
        }

        const auto& kdf_obj = root.at("kdf");
        if (!kdf_obj.is_object() || kdf_obj.at("algorithm").get<std::string>() != "argon2id") {
            return false;
        }

        Argon2Params loaded_kdf;
        loaded_kdf.memory_kib = kdf_obj.at("memory_kib").get<std::uint32_t>();
        loaded_kdf.passes = kdf_obj.at("passes").get<std::uint32_t>();
        loaded_kdf.lanes = kdf_obj.at("lanes").get<std::uint32_t>();

        if (loaded_kdf.lanes == 0 || loaded_kdf.passes == 0 ||
            loaded_kdf.memory_kib < (8U * loaded_kdf.lanes) ||
            loaded_kdf.memory_kib > 65536U) {
            return false;
        }

        std::array<std::uint8_t, kSaltBytes> loaded_salt{};
        std::array<std::uint8_t, kHashBytes> loaded_hash{};
        if (!hex_to_bytes(root.at("salt_hex").get<std::string>(),
                          loaded_salt.data(), loaded_salt.size()) ||
            !hex_to_bytes(root.at("pin_hash_hex").get<std::string>(),
                          loaded_hash.data(), loaded_hash.size())) {
            return false;
        }

        const bool loaded_must_change = root.at("must_change_pin").get<bool>();

        salt_ = loaded_salt;
        pin_hash_ = loaded_hash;
        stored_kdf_ = loaded_kdf;
        has_credentials_ = true;
        must_change_pin_ = loaded_must_change;
        initialized_ = true;
        return true;
    } catch (...) {
        return false;
    }
}

PinChangeResult AuthManager::setup_initial_pin(const std::string& new_pin) {
    if (!initialized_) {
        return PinChangeResult{PinChangeStatus::StorageError, "AuthManager is not initialized"};
    }
    if (has_credentials_) {
        return PinChangeResult{PinChangeStatus::InvalidCurrentPin,
                               "Admin PIN is already configured"};
    }

    std::string validation_error;
    if (!is_valid_new_pin(new_pin, validation_error)) {
        return PinChangeResult{PinChangeStatus::WeakOrInvalidNewPin, validation_error};
    }

    std::array<std::uint8_t, kSaltBytes> new_salt{};
    std::array<std::uint8_t, kHashBytes> new_hash{};
    if (!crypto_.random_bytes(new_salt.data(), new_salt.size()) ||
        !crypto_.derive_pin_hash(new_pin, new_salt, target_kdf_, new_hash)) {
        return PinChangeResult{PinChangeStatus::StorageError, "Failed to derive initial PIN hash"};
    }

    if (!persist_credentials(new_salt, new_hash, target_kdf_, false)) {
        return PinChangeResult{PinChangeStatus::StorageError,
                               "Failed to persist initial credentials"};
    }

    salt_ = new_salt;
    pin_hash_ = new_hash;
    stored_kdf_ = target_kdf_;
    has_credentials_ = true;
    must_change_pin_ = false;
    failed_attempts_ = 0;
    lockout_until_mono_sec_ = 0;
    sessions_.clear();
    return PinChangeResult{PinChangeStatus::Ok, ""};
}

LoginResult AuthManager::login(const std::string& pin, Seconds mono_now_sec) {
    if (!initialized_) {
        return LoginResult{LoginStatus::InternalError, "", false, 0, false};
    }
    if (!has_credentials_) {
        return LoginResult{LoginStatus::InvalidPin, "", false, 0, false};
    }

    if (lockout_until_mono_sec_ > mono_now_sec) {
        return LoginResult{
            LoginStatus::LockedOut,
            "",
            false,
            lockout_until_mono_sec_ - mono_now_sec,
            false
        };
    }

    if (!verify_pin(pin)) {
        ++failed_attempts_;
        if (failed_attempts_ >= kMaxFailedAttempts) {
            failed_attempts_ = 0;
            lockout_until_mono_sec_ = mono_now_sec + kLockoutDurationSec;
            return LoginResult{
                LoginStatus::LockedOut,
                "",
                false,
                kLockoutDurationSec,
                true
            };
        }
        return LoginResult{LoginStatus::InvalidPin, "", false, 0, false};
    }

    failed_attempts_ = 0;
    lockout_until_mono_sec_ = 0;
    prune_expired_sessions(mono_now_sec);

    std::array<std::uint8_t, kTokenBytes> raw_token_bytes{};
    if (!crypto_.random_bytes(raw_token_bytes.data(), raw_token_bytes.size())) {
        return LoginResult{LoginStatus::InternalError, "", false, 0, false};
    }

    const std::string raw_token = bytes_to_hex(raw_token_bytes.data(), raw_token_bytes.size());
    const std::array<std::uint8_t, kHashBytes> digest = crypto_.hash_token(raw_token);

    if (sessions_.size() >= kMaxActiveSessions) {
        // Evict the least-recently-used session to bound memory on multi-device setups.
        const auto lru_it = std::min_element(
            sessions_.begin(),
            sessions_.end(),
            [](const SessionEntry& lhs, const SessionEntry& rhs) {
                return lhs.last_used_mono_sec < rhs.last_used_mono_sec;
            });
        if (lru_it != sessions_.end()) {
            sessions_.erase(lru_it);
        }
    }

    sessions_.push_back(SessionEntry{
        digest,
        mono_now_sec + kSessionTtlSec,
        mono_now_sec
    });

    return LoginResult{LoginStatus::Ok, raw_token, must_change_pin_, 0, false};
}

bool AuthManager::validate_token(const std::string& token, Seconds mono_now_sec) {
    if (!initialized_ || token.empty()) {
        return false;
    }

    prune_expired_sessions(mono_now_sec);
    const std::array<std::uint8_t, kHashBytes> candidate_hash = crypto_.hash_token(token);

    std::size_t matched_index = sessions_.size();
    for (std::size_t i = 0; i < sessions_.size(); ++i) {
        if (crypto_.constant_time_equal(sessions_[i].token_hash, candidate_hash)) {
            matched_index = i;
        }
    }

    if (matched_index == sessions_.size()) {
        return false;
    }

    sessions_[matched_index].last_used_mono_sec = mono_now_sec;
    sessions_[matched_index].expires_mono_sec = mono_now_sec + kSessionTtlSec;
    return true;
}

bool AuthManager::logout(const std::string& token) {
    if (!initialized_ || token.empty()) {
        return false;
    }

    const std::array<std::uint8_t, kHashBytes> candidate_hash = crypto_.hash_token(token);
    std::size_t matched_index = sessions_.size();
    for (std::size_t i = 0; i < sessions_.size(); ++i) {
        if (crypto_.constant_time_equal(sessions_[i].token_hash, candidate_hash)) {
            matched_index = i;
        }
    }

    if (matched_index == sessions_.size()) {
        return false;
    }

    sessions_.erase(sessions_.begin() + static_cast<std::ptrdiff_t>(matched_index));
    return true;
}

PinChangeResult AuthManager::change_pin(const std::string& current_pin,
                                        const std::string& new_pin) {
    if (!initialized_ || !has_credentials_) {
        return PinChangeResult{PinChangeStatus::StorageError, "AuthManager is not initialized"};
    }

    if (!verify_pin(current_pin)) {
        return PinChangeResult{PinChangeStatus::InvalidCurrentPin, "Current PIN is incorrect"};
    }

    std::string validation_error;
    if (!is_valid_new_pin(new_pin, validation_error)) {
        return PinChangeResult{PinChangeStatus::WeakOrInvalidNewPin, validation_error};
    }

    if (new_pin == current_pin) {
        return PinChangeResult{PinChangeStatus::WeakOrInvalidNewPin,
                               "New PIN must differ from current PIN"};
    }

    std::array<std::uint8_t, kSaltBytes> new_salt{};
    std::array<std::uint8_t, kHashBytes> new_hash{};
    if (!crypto_.random_bytes(new_salt.data(), new_salt.size()) ||
        !crypto_.derive_pin_hash(new_pin, new_salt, target_kdf_, new_hash)) {
        return PinChangeResult{PinChangeStatus::StorageError, "Failed to derive new PIN hash"};
    }

    // Persist before mutating in-memory credentials so disk failure leaves auth consistent.
    if (!persist_credentials(new_salt, new_hash, target_kdf_, false)) {
        return PinChangeResult{PinChangeStatus::StorageError,
                               "Failed to persist updated credentials"};
    }

    salt_ = new_salt;
    pin_hash_ = new_hash;
    stored_kdf_ = target_kdf_;
    must_change_pin_ = false;
    failed_attempts_ = 0;
    lockout_until_mono_sec_ = 0;

    // Revoke all active sessions so every client must re-authenticate with the new PIN.
    sessions_.clear();
    return PinChangeResult{PinChangeStatus::Ok, ""};
}

std::size_t AuthManager::active_session_count(Seconds mono_now_sec) {
    prune_expired_sessions(mono_now_sec);
    return sessions_.size();
}

bool AuthManager::verify_pin(const std::string& pin) const {
    if (pin.empty() || pin.size() > 1024U) {
        return false;
    }
    std::array<std::uint8_t, kHashBytes> computed{};
    if (!crypto_.derive_pin_hash(pin, salt_, stored_kdf_, computed)) {
        return false;
    }
    return crypto_.constant_time_equal(computed, pin_hash_);
}

bool AuthManager::persist_credentials(const std::array<std::uint8_t, kSaltBytes>& salt,
                                      const std::array<std::uint8_t, kHashBytes>& hash,
                                      const Argon2Params& kdf,
                                      bool must_change) const {
    json root;
    root["schema_version"] = kSupportedSchemaVersion;
    root["kdf"] = {
        {"algorithm", "argon2id"},
        {"memory_kib", kdf.memory_kib},
        {"passes", kdf.passes},
        {"lanes", kdf.lanes}
    };
    root["salt_hex"] = bytes_to_hex(salt.data(), salt.size());
    root["pin_hash_hex"] = bytes_to_hex(hash.data(), hash.size());
    root["must_change_pin"] = must_change;

    return hal_.atomic_write_file(auth_path_, root.dump(2));
}

void AuthManager::prune_expired_sessions(Seconds mono_now_sec) {
    sessions_.erase(
        std::remove_if(sessions_.begin(),
                       sessions_.end(),
                       [mono_now_sec](const SessionEntry& entry) {
                           return entry.expires_mono_sec <= mono_now_sec;
                       }),
        sessions_.end());
}

bool AuthManager::is_valid_new_pin(const std::string& new_pin, std::string& out_error) {
    if (new_pin.size() < kMinPinLength || new_pin.size() > kMaxPinLength) {
        out_error = "PIN length must be between 4 and 32 characters";
        return false;
    }
    if (new_pin == kDefaultBootstrapPin) {
        out_error = "Default PIN '1234' is not allowed";
        return false;
    }
    for (char raw_ch : new_pin) {
        const auto ch = static_cast<unsigned char>(raw_ch);
        if (ch < 0x21U || ch > 0x7EU) {
            out_error = "PIN must contain printable non-whitespace ASCII characters only";
            return false;
        }
    }
    return true;
}

}  // namespace ps4guard::security