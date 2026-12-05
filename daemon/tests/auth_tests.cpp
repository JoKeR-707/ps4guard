#include <functional>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

#include "mock_hal.hpp"
#include "ps4guard/security/auth_manager.hpp"

namespace {

using namespace ps4guard;
using namespace ps4guard::security;
using ps4guard::testing::MockSystemHal;

void expect_true(bool cond, const std::string& msg) {
    if (!cond) {
        throw std::runtime_error("Assertion failed: " + msg);
    }
}

// Lower-cost Argon2id params for fast unit tests (still exercises real Monocypher KDF).
Argon2Params fast_test_kdf() {
    return Argon2Params{64, 1, 1};
}

void test_monocypher_argon2id_and_blake2b_primitives() {
    MonocypherCryptoProvider crypto;

    std::array<std::uint8_t, kSaltBytes> salt_a{};
    std::array<std::uint8_t, kSaltBytes> salt_b{};
    expect_true(crypto.random_bytes(salt_a.data(), salt_a.size()), "CSPRNG fill A");
    expect_true(crypto.random_bytes(salt_b.data(), salt_b.size()), "CSPRNG fill B");
    expect_true(salt_a != salt_b, "Two random 128-bit salts must differ");

    // Verify production-cost Argon2id (4 MiB, 3 passes) succeeds cleanly.
    std::array<std::uint8_t, kHashBytes> hash_1{};
    std::array<std::uint8_t, kHashBytes> hash_2{};
    std::array<std::uint8_t, kHashBytes> hash_wrong{};
    std::array<std::uint8_t, kHashBytes> hash_other_salt{};

    const Argon2Params prod_params{};
    expect_true(crypto.derive_pin_hash("7391", salt_a, prod_params, hash_1), "Argon2id hash 1");
    expect_true(crypto.derive_pin_hash("7391", salt_a, prod_params, hash_2), "Argon2id hash 2");
    expect_true(crypto.derive_pin_hash("7392", salt_a, prod_params, hash_wrong), "Argon2id wrong PIN");
    expect_true(crypto.derive_pin_hash("7391", salt_b, prod_params, hash_other_salt), "Argon2id salt B");

    expect_true(crypto.constant_time_equal(hash_1, hash_2), "Same PIN + salt must match");
    expect_true(!crypto.constant_time_equal(hash_1, hash_wrong), "Different PIN must not match");
    expect_true(!crypto.constant_time_equal(hash_1, hash_other_salt),
                "Different salt must produce different digest");

    const auto tok_a = crypto.hash_token("token_abc");
    const auto tok_b = crypto.hash_token("token_abd");
    expect_true(!crypto.constant_time_equal(tok_a, tok_b), "BLAKE2b must separate tokens");
}

void test_first_boot_bootstrap_1234_and_must_change_flag() {
    MockSystemHal hal;
    MonocypherCryptoProvider crypto;
    AuthManager auth(hal, crypto, "/data/ps4guard/auth.json", fast_test_kdf());

    expect_true(auth.initialize(), "Bootstrap initialize should succeed");
    expect_true(auth.must_change_pin(), "First boot must require PIN change");

    const std::string& persisted = hal.virtual_fs.at("/data/ps4guard/auth.json");
    expect_true(persisted.find("1234") == std::string::npos,
                "Plaintext default PIN must never be written to disk");

    const LoginResult bad = auth.login("0000", 100);
    expect_true(bad.status == LoginStatus::InvalidPin, "Wrong PIN must fail");

    const LoginResult ok = auth.login("1234", 101);
    expect_true(ok.status == LoginStatus::Ok, "Bootstrap PIN 1234 must succeed");
    expect_true(ok.must_change_pin, "Login response must flag must_change_pin=true");
    expect_true(ok.token.size() == kTokenBytes * 2, "Bearer token must be 64 hex chars");
    expect_true(auth.validate_token(ok.token, 102), "Issued token must validate");
}

void test_pin_rotation_validation_persistence_and_session_revocation() {
    MockSystemHal hal;
    MonocypherCryptoProvider crypto;
    AuthManager auth(hal, crypto, "/data/ps4guard/auth.json", fast_test_kdf());
    expect_true(auth.initialize(), "Init");

    const LoginResult session_1 = auth.login("1234", 100);
    expect_true(session_1.status == LoginStatus::Ok, "Initial login");

    // Reject weak/disallowed new PINs.
    expect_true(auth.change_pin("1234", "1234").status == PinChangeStatus::WeakOrInvalidNewPin,
                "Cannot reuse default 1234");
    expect_true(auth.change_pin("1234", "999").status == PinChangeStatus::WeakOrInvalidNewPin,
                "PIN shorter than 4 chars must fail");
    expect_true(auth.change_pin("1234", "12 34").status == PinChangeStatus::WeakOrInvalidNewPin,
                "Whitespace in PIN must fail");
    expect_true(auth.change_pin("9999", "852096").status == PinChangeStatus::InvalidCurrentPin,
                "Wrong current PIN must fail");

    // Rotate to a valid strong PIN.
    const PinChangeResult rotated = auth.change_pin("1234", "852096");
    expect_true(rotated.status == PinChangeStatus::Ok, "Valid PIN rotation must succeed");
    expect_true(!auth.must_change_pin(), "must_change_pin must clear after rotation");
    expect_true(!auth.validate_token(session_1.token, 105),
                "All prior sessions must be revoked upon PIN rotation");

    // Simulate cold reboot: new AuthManager loads persisted auth.json.
    AuthManager rebooted_auth(hal, crypto, "/data/ps4guard/auth.json", fast_test_kdf());
    expect_true(rebooted_auth.initialize(), "Reload after reboot");
    expect_true(!rebooted_auth.must_change_pin(), "must_change_pin=false must persist");
    expect_true(rebooted_auth.login("1234", 200).status == LoginStatus::InvalidPin,
                "Old default PIN must fail after reboot");
    const LoginResult fresh = rebooted_auth.login("852096", 201);
    expect_true(fresh.status == LoginStatus::Ok && !fresh.must_change_pin,
                "New PIN must work after reboot");
}

void test_brute_force_lockout_blocks_even_valid_pin_until_cooldown() {
    MockSystemHal hal;
    MonocypherCryptoProvider crypto;
    AuthManager auth(hal, crypto, "/data/ps4guard/auth.json", fast_test_kdf());
    expect_true(auth.initialize(), "Init");

    for (int attempt = 0; attempt < kMaxFailedAttempts - 1; ++attempt) {
        const LoginResult r = auth.login("wrong", 100 + attempt);
        expect_true(r.status == LoginStatus::InvalidPin && !r.lockout_just_triggered,
                    "Attempts 1..4 should fail without lockout");
    }

    // 5th consecutive failure triggers 60s lockout.
    const LoginResult fifth = auth.login("wrong", 104);
    expect_true(fifth.status == LoginStatus::LockedOut, "5th failure must trigger lockout");
    expect_true(fifth.lockout_just_triggered, "Lockout edge trigger must fire once");
    expect_true(fifth.retry_after_sec == kLockoutDurationSec, "Retry-After must be 60s");

    // Even the correct PIN is rejected while locked out.
    const LoginResult during_lock = auth.login("1234", 120);
    expect_true(during_lock.status == LoginStatus::LockedOut, "Valid PIN rejected during lockout");
    expect_true(!during_lock.lockout_just_triggered, "Lockout edge trigger must not repeat");
    expect_true(during_lock.retry_after_sec == 44, "Remaining lockout must track monotonic clock");

    // Once lockout expires (104 + 60 = 164), valid PIN works again.
    const LoginResult after_lock = auth.login("1234", 164);
    expect_true(after_lock.status == LoginStatus::Ok, "Login should succeed after lockout ends");
}

void test_session_sliding_ttl_logout_and_lru_eviction() {
    MockSystemHal hal;
    MonocypherCryptoProvider crypto;
    AuthManager auth(hal, crypto, "/data/ps4guard/auth.json", fast_test_kdf());
    expect_true(auth.initialize(), "Init");

    const LoginResult s1 = auth.login("1234", 100);
    // Activity at 100 + 1000s slides expiration to 1100 + 1800 = 2900s.
    expect_true(auth.validate_token(s1.token, 1100), "Token valid before TTL");
    expect_true(auth.validate_token(s1.token, 2899), "Sliding TTL keeps active token alive");
    // 1800s of inactivity expires it.
    expect_true(!auth.validate_token(s1.token, 2899 + kSessionTtlSec),
                "Token must expire after 30m idle");

    // Fill max sessions (4) and verify 5th evicts least-recently-used.
    std::vector<std::string> tokens;
    for (std::size_t i = 0; i < kMaxActiveSessions; ++i) {
        const LoginResult r = auth.login("1234", 5000 + static_cast<Seconds>(i));
        expect_true(r.status == LoginStatus::Ok, "Session created");
        tokens.push_back(r.token);
    }
    // Touch tokens[0] so tokens[1] becomes the LRU session.
    expect_true(auth.validate_token(tokens[0], 5010), "Refresh oldest token");

    const LoginResult fifth = auth.login("1234", 5011);
    expect_true(fifth.status == LoginStatus::Ok, "5th session created");
    expect_true(auth.active_session_count(5012) == kMaxActiveSessions,
                "Active sessions must remain capped at 4");
    expect_true(auth.validate_token(tokens[0], 5012), "Recently used token 0 must survive");
    expect_true(!auth.validate_token(tokens[1], 5012), "LRU token 1 must be evicted");

    expect_true(auth.logout(fifth.token), "Logout must succeed");
    expect_true(!auth.validate_token(fifth.token, 5013), "Logged-out token must be invalid");
}

void test_corrupted_auth_file_fails_closed() {
    MockSystemHal hal;
    MonocypherCryptoProvider crypto;
    hal.virtual_fs["/data/ps4guard/auth.json"] = "{corrupted";

    AuthManager auth(hal, crypto, "/data/ps4guard/auth.json", fast_test_kdf());
    expect_true(!auth.initialize(), "Corrupted auth.json must fail closed");
    expect_true(auth.login("1234", 100).status == LoginStatus::InternalError,
                "Uninitialized auth must reject logins");
}

void test_production_first_run_no_default_pin_and_initial_setup() {
    MockSystemHal hal;
    MonocypherCryptoProvider crypto;
    AuthManager auth(hal, crypto, "/data/ps4guard/auth.json", fast_test_kdf());

    expect_true(auth.initialize(/*auto_bootstrap_default_pin=*/false),
                "Production init without auth.json succeeds");
    expect_true(!auth.has_credentials(), "No hardcoded credentials created");
    expect_true(hal.virtual_fs.count("/data/ps4guard/auth.json") == 0,
                "auth.json not written until parent sets PIN");
    expect_true(auth.login("1234", 100).status == LoginStatus::InvalidPin,
                "Hardcoded 1234 rejected in production setup mode");

    expect_true(auth.setup_initial_pin("1234").status == PinChangeStatus::WeakOrInvalidNewPin,
                "Weak default 1234 rejected in setup_initial_pin");
    expect_true(auth.setup_initial_pin("842619").status == PinChangeStatus::Ok,
                "Strong PIN accepted in setup_initial_pin");
    expect_true(auth.has_credentials() && !auth.must_change_pin(),
                "Credentials active without must_change_pin");
    expect_true(auth.setup_initial_pin("999999").status == PinChangeStatus::InvalidCurrentPin,
                "Second setup_initial_pin call rejected");

    const LoginResult ok = auth.login("842619", 110);
    expect_true(ok.status == LoginStatus::Ok && !ok.token.empty(),
                "Login with initial setup PIN succeeds");
}

}  // namespace

int main() {
    const std::vector<std::pair<std::string, std::function<void()>>> tests = {
        {"monocypher_argon2id_and_blake2b_primitives",
         test_monocypher_argon2id_and_blake2b_primitives},
        {"first_boot_bootstrap_1234_and_must_change_flag",
         test_first_boot_bootstrap_1234_and_must_change_flag},
        {"pin_rotation_validation_persistence_and_session_revocation",
         test_pin_rotation_validation_persistence_and_session_revocation},
        {"brute_force_lockout_blocks_even_valid_pin_until_cooldown",
         test_brute_force_lockout_blocks_even_valid_pin_until_cooldown},
        {"session_sliding_ttl_logout_and_lru_eviction",
         test_session_sliding_ttl_logout_and_lru_eviction},
        {"corrupted_auth_file_fails_closed", test_corrupted_auth_file_fails_closed},
        {"production_first_run_no_default_pin_and_initial_setup",
         test_production_first_run_no_default_pin_and_initial_setup},
    };

    int passed = 0;
    for (const auto& [name, fn] : tests) {
        try {
            fn();
            std::cout << "[PASS] " << name << '\n';
            ++passed;
        } catch (const std::exception& ex) {
            std::cerr << "[FAIL] " << name << " -> " << ex.what() << '\n';
        }
    }

    std::cout << "\nSummary: " << passed << "/" << tests.size() << " auth tests passed.\n";
    return (passed == static_cast<int>(tests.size())) ? 0 : 1;
}