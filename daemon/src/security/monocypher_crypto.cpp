#include "ps4guard/security/crypto_provider.hpp"

#include <cerrno>
#include <fcntl.h>
#include <monocypher/monocypher.h>
#include <unistd.h>
#include <vector>

#ifdef PS4GUARD_TARGET_PS4
#include <sys/mman.h>
#ifndef MAP_ANONYMOUS
#define MAP_ANONYMOUS MAP_ANON
#endif
extern "C" int sceRandomGetRandomNumber(void* buf, std::size_t size);
#endif

namespace ps4guard::security {

namespace {

int hex_nibble(char ch) {
    if (ch >= '0' && ch <= '9') {
        return ch - '0';
    }
    if (ch >= 'a' && ch <= 'f') {
        return 10 + (ch - 'a');
    }
    if (ch >= 'A' && ch <= 'F') {
        return 10 + (ch - 'A');
    }
    return -1;
}

}  // namespace

std::string bytes_to_hex(const std::uint8_t* data, std::size_t len) {
    static constexpr char kHexDigits[] = "0123456789abcdef";
    std::string result;
    result.reserve(len * 2);
    for (std::size_t i = 0; i < len; ++i) {
        const std::uint8_t byte = data[i];
        result.push_back(kHexDigits[(byte >> 4U) & 0x0FU]);
        result.push_back(kHexDigits[byte & 0x0FU]);
    }
    return result;
}

bool hex_to_bytes(const std::string& hex, std::uint8_t* out, std::size_t expected_len) {
    if (hex.size() != expected_len * 2) {
        return false;
    }
    for (std::size_t i = 0; i < expected_len; ++i) {
        const int hi = hex_nibble(hex[i * 2]);
        const int lo = hex_nibble(hex[i * 2 + 1]);
        if (hi < 0 || lo < 0) {
            return false;
        }
        out[i] = static_cast<std::uint8_t>((static_cast<unsigned>(hi) << 4U) |
                                           static_cast<unsigned>(lo));
    }
    return true;
}

bool MonocypherCryptoProvider::random_bytes(std::uint8_t* out, std::size_t len) {
    if (len == 0) {
        return true;
    }
    if (out == nullptr) {
        return false;
    }

#ifdef PS4GUARD_TARGET_PS4
    // Orbis OS does not expose /dev/urandom to sandboxed/daemon processes reliably;
    // libSceRandom caps each request at 64 bytes.
    std::size_t offset = 0;
    while (offset < len) {
        const std::size_t chunk = ((len - offset) > 64U) ? 64U : (len - offset);
        if (sceRandomGetRandomNumber(out + offset, chunk) != 0) {
            return false;
        }
        offset += chunk;
    }
    return true;
#else
    const int fd = ::open("/dev/urandom", O_RDONLY);
    if (fd < 0) {
        return false;
    }

    std::size_t offset = 0;
    while (offset < len) {
        const ssize_t n = ::read(fd, out + offset, len - offset);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            (void)::close(fd);
            return false;
        }
        if (n == 0) {
            (void)::close(fd);
            return false;
        }
        offset += static_cast<std::size_t>(n);
    }

    (void)::close(fd);
    return true;
#endif
}

bool MonocypherCryptoProvider::derive_pin_hash(
    const std::string& pin,
    const std::array<std::uint8_t, kSaltBytes>& salt,
    const KdfParams& params,
    std::array<std::uint8_t, kHashBytes>& out_hash) const {
    if (params.lanes == 0 || params.passes == 0 ||
        params.memory_kib < (8U * params.lanes) || params.memory_kib > 65536U ||
        pin.size() > 1024U) {
        return false;
    }

    const std::size_t work_bytes = static_cast<std::size_t>(params.memory_kib) * 1024U;

    crypto_argon2_config config{};
    config.algorithm = CRYPTO_ARGON2_ID;
    config.nb_blocks = params.memory_kib;
    config.nb_passes = params.passes;
    config.nb_lanes = params.lanes;

    crypto_argon2_inputs inputs{};
    inputs.pass = reinterpret_cast<const std::uint8_t*>(pin.data());
    inputs.salt = salt.data();
    inputs.pass_size = static_cast<std::uint32_t>(pin.size());
    inputs.salt_size = static_cast<std::uint32_t>(salt.size());

#ifdef PS4GUARD_TARGET_PS4
    // Return Argon2 working memory directly to Orbis FMEM immediately after verification.
    void* work_mem = ::mmap(nullptr, work_bytes, PROT_READ | PROT_WRITE,
                            MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (work_mem == MAP_FAILED) {
        return false;
    }

    crypto_argon2(out_hash.data(),
                  static_cast<std::uint32_t>(out_hash.size()),
                  work_mem,
                  config,
                  inputs,
                  crypto_argon2_no_extras);

    crypto_wipe(work_mem, work_bytes);
    (void)::munmap(work_mem, work_bytes);
    return true;
#else
    std::vector<std::uint8_t> work_area(work_bytes);

    crypto_argon2(out_hash.data(),
                  static_cast<std::uint32_t>(out_hash.size()),
                  work_area.data(),
                  config,
                  inputs,
                  crypto_argon2_no_extras);

    crypto_wipe(work_area.data(), work_area.size());
    return true;
#endif
}

std::array<std::uint8_t, kHashBytes> MonocypherCryptoProvider::hash_token(
    const std::string& token) const {
    std::array<std::uint8_t, kHashBytes> digest{};
    crypto_blake2b(digest.data(),
                   digest.size(),
                   reinterpret_cast<const std::uint8_t*>(token.data()),
                   token.size());
    return digest;
}

bool MonocypherCryptoProvider::constant_time_equal(
    const std::array<std::uint8_t, kHashBytes>& a,
    const std::array<std::uint8_t, kHashBytes>& b) const {
    return crypto_verify32(a.data(), b.data()) == 0;
}

}  // namespace ps4guard::security