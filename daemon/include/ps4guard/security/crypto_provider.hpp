#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

namespace ps4guard::security {

inline constexpr std::size_t kSaltBytes = 16;
inline constexpr std::size_t kHashBytes = 32;
inline constexpr std::size_t kTokenBytes = 32;

struct Argon2Params {
    // Tuned for PS4 Jaguar CPU: 4 MiB RAM and 3 passes verify in ~40-60ms while
    // keeping offline brute-force costly and heap pressure minimal.
    std::uint32_t memory_kib = 4096;
    std::uint32_t passes = 3;
    std::uint32_t lanes = 1;
};

using KdfParams = Argon2Params;

std::string bytes_to_hex(const std::uint8_t* data, std::size_t len);
bool hex_to_bytes(const std::string& hex, std::uint8_t* out, std::size_t expected_len);

// Abstracts cryptographic primitives so AuthManager stays decoupled from any specific
// crypto library or OS CSPRNG backend (Linux /dev/urandom vs. Orbis sceRandom).
class ICryptoProvider {
public:
    virtual ~ICryptoProvider() = default;

    virtual bool random_bytes(std::uint8_t* out, std::size_t len) = 0;

    virtual bool derive_pin_hash(const std::string& pin,
                                 const std::array<std::uint8_t, kSaltBytes>& salt,
                                 const KdfParams& params,
                                 std::array<std::uint8_t, kHashBytes>& out_hash) const = 0;

    virtual std::array<std::uint8_t, kHashBytes> hash_token(const std::string& token) const = 0;

    virtual bool constant_time_equal(const std::array<std::uint8_t, kHashBytes>& a,
                                     const std::array<std::uint8_t, kHashBytes>& b) const = 0;
};

// Production provider backed by isolated Monocypher (Argon2id + BLAKE2b + crypto_verify32).
class MonocypherCryptoProvider final : public ICryptoProvider {
public:
    bool random_bytes(std::uint8_t* out, std::size_t len) override;

    bool derive_pin_hash(const std::string& pin,
                         const std::array<std::uint8_t, kSaltBytes>& salt,
                         const KdfParams& params,
                         std::array<std::uint8_t, kHashBytes>& out_hash) const override;

    std::array<std::uint8_t, kHashBytes> hash_token(const std::string& token) const override;

    bool constant_time_equal(const std::array<std::uint8_t, kHashBytes>& a,
                             const std::array<std::uint8_t, kHashBytes>& b) const override;
};

}  // namespace ps4guard::security