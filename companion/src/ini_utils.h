#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace ps4guard::companion {

// Inserts or enables `plugin_path=true` under `[section]` while preserving all other
// sections, comments, and plugins in GoldHEN's plugins.ini.
std::string upsert_goldhen_plugin_ini(const std::string& content,
                                      const std::string& section,
                                      const std::string& plugin_path);

// Removes only lines referencing `plugin_path` from GoldHEN's plugins.ini.
// Drops the `[section]` header only if that section becomes completely empty.
std::string remove_goldhen_plugin_ini(const std::string& content,
                                      const std::string& section,
                                      const std::string& plugin_path);

// Returns true if `plugin_path=true` (or `=1`) is configured under `[section]`.
bool has_goldhen_plugin_enabled(const std::string& content,
                                const std::string& section,
                                const std::string& plugin_path);

// Inserts or enables `payload_path = 1` under `[AutoRun]` in GoldHEN's payloads.ini
// while preserving all other AutoRun payloads and sections untouched.
std::string upsert_goldhen_autorun_ini(const std::string& content,
                                       const std::string& payload_path);

// Removes only entries matching `payload_path` (or its `/data/` <-> `/user/data/` alias)
// from GoldHEN's payloads.ini. Drops `[AutoRun]` only if it becomes completely empty.
std::string remove_goldhen_autorun_ini(const std::string& content,
                                       const std::string& payload_path);

// Returns true if `payload_path = 1` (or `= true`) is configured under `[AutoRun]`.
bool has_goldhen_autorun_enabled(const std::string& content,
                                 const std::string& payload_path);

// Reads a boolean flag (1/true vs 0/false) from `[section]` in GoldHEN's config.ini.
bool parse_goldhen_config_flag(const std::string& content,
                               const std::string& section,
                               const std::string& key,
                               bool default_val);

// Extracts admin access state and managed UIDs from policy.json (read-only).
// Returns false if JSON is malformed; otherwise sets out_has_admins, out_is_admin,
// and fills out_managed_uids with all keys under user_policies.
bool inspect_policy_access(const std::string& policy_json,
                           std::int32_t current_uid,
                           bool& out_has_admins,
                           bool& out_is_admin,
                           std::vector<std::int32_t>& out_managed_uids);

// Reads string field `key` from a flat JSON object (e.g., version.json or /api/v1/health).
std::string extract_json_string(const std::string& json_text, const std::string& key);

}  // namespace ps4guard::companion
