#include "ps4guard/hal/sfo_parser.hpp"

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace ps4guard::sfo {

namespace {

constexpr std::size_t kHeaderBytes = 20;
constexpr std::size_t kIndexEntryBytes = 16;
constexpr std::uint32_t kMaxEntries = 512;

std::uint16_t read_u16_le(const std::uint8_t* p) {
    return static_cast<std::uint16_t>(static_cast<std::uint16_t>(p[0]) |
                                      (static_cast<std::uint16_t>(p[1]) << 8U));
}

std::uint32_t read_u32_le(const std::uint8_t* p) {
    return static_cast<std::uint32_t>(p[0]) |
           (static_cast<std::uint32_t>(p[1]) << 8U) |
           (static_cast<std::uint32_t>(p[2]) << 16U) |
           (static_cast<std::uint32_t>(p[3]) << 24U);
}

std::string trim_trailing_nuls(const char* data, std::size_t len) {
    while (len > 0 && data[len - 1] == '\0') {
        --len;
    }
    return std::string(data, len);
}

}  // namespace

bool parse_param_sfo(const std::string& raw_bytes, SfoMetadata& out_meta) {
    out_meta = SfoMetadata{};
    if (raw_bytes.size() < kHeaderBytes) {
        return false;
    }

    const auto* bytes = reinterpret_cast<const std::uint8_t*>(raw_bytes.data());
    if (bytes[0] != 0x00 || bytes[1] != 'P' || bytes[2] != 'S' || bytes[3] != 'F') {
        return false;
    }

    const std::uint32_t key_table_off = read_u32_le(bytes + 8);
    const std::uint32_t data_table_off = read_u32_le(bytes + 12);
    const std::uint32_t entry_count = read_u32_le(bytes + 16);

    if (entry_count == 0 || entry_count > kMaxEntries) {
        return false;
    }

    const std::size_t index_end = kHeaderBytes + static_cast<std::size_t>(entry_count) * kIndexEntryBytes;
    if (index_end > raw_bytes.size() ||
        key_table_off >= raw_bytes.size() ||
        data_table_off >= raw_bytes.size()) {
        return false;
    }

    for (std::uint32_t i = 0; i < entry_count; ++i) {
        const std::uint8_t* ent = bytes + kHeaderBytes + static_cast<std::size_t>(i) * kIndexEntryBytes;
        const std::uint16_t key_off = read_u16_le(ent + 0);
        const std::uint16_t data_fmt = read_u16_le(ent + 2);
        const std::uint32_t data_len = read_u32_le(ent + 4);
        const std::uint32_t data_off = read_u32_le(ent + 12);

        const std::size_t abs_key = static_cast<std::size_t>(key_table_off) + key_off;
        if (abs_key >= raw_bytes.size()) {
            continue;
        }
        const std::size_t max_key_scan = raw_bytes.size() - abs_key;
        const char* key_ptr = raw_bytes.data() + abs_key;
        const std::size_t key_len = ::strnlen(key_ptr, max_key_scan);
        const std::string key(key_ptr, key_len);

        // UTF-8 string entries use format 0x0204 (null-terminated) or 0x0004 (special UTF-8).
        if (data_fmt != 0x0204U && data_fmt != 0x0004U) {
            continue;
        }

        const std::size_t abs_data = static_cast<std::size_t>(data_table_off) + data_off;
        if (abs_data > raw_bytes.size() || data_len > (raw_bytes.size() - abs_data)) {
            continue;
        }

        const std::string val = trim_trailing_nuls(raw_bytes.data() + abs_data, data_len);
        if (key == "TITLE") {
            out_meta.title = val;
        } else if (key == "TITLE_ID") {
            out_meta.title_id = val;
        } else if (key == "CATEGORY") {
            out_meta.category = val;
        }
    }

    return !out_meta.title.empty() || !out_meta.title_id.empty();
}

}  // namespace ps4guard::sfo
