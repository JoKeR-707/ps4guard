#include "ini_utils.h"

#include <algorithm>
#include <cctype>
#include <nlohmann/json.hpp>
#include <sstream>

namespace ps4guard::companion {

namespace {

std::string trim(const std::string& s) {
    std::size_t start = 0;
    while (start < s.size() &&
           (s[start] == ' ' || s[start] == '\t' || s[start] == '\r' || s[start] == '\n')) {
        ++start;
    }
    std::size_t end = s.size();
    while (end > start &&
           (s[end - 1] == ' ' || s[end - 1] == '\t' || s[end - 1] == '\r' || s[end - 1] == '\n')) {
        --end;
    }
    return s.substr(start, end - start);
}

std::string to_lower(std::string s) {
    for (char& ch : s) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    return s;
}

std::vector<std::string> split_lines(const std::string& text) {
    std::vector<std::string> lines;
    std::size_t pos = 0;
    while (pos < text.size()) {
        const std::size_t nl = text.find('\n', pos);
        if (nl == std::string::npos) {
            std::string line = text.substr(pos);
            if (!line.empty() && line.back() == '\r') {
                line.pop_back();
            }
            lines.push_back(std::move(line));
            break;
        }
        std::string line = text.substr(pos, nl - pos);
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        lines.push_back(std::move(line));
        pos = nl + 1;
    }
    return lines;
}

bool parse_section_header(const std::string& line, std::string& out_section) {
    const std::string t = trim(line);
    if (t.size() >= 3 && t.front() == '[' && t.back() == ']') {
        out_section = trim(t.substr(1, t.size() - 2));
        return true;
    }
    return false;
}

bool line_matches_plugin(const std::string& line, const std::string& plugin_path) {
    const std::string t = trim(line);
    if (t.empty() || t[0] == ';' || t[0] == '#') {
        return false;
    }
    const std::size_t eq = t.find('=');
    const std::string lhs = (eq == std::string::npos) ? t : trim(t.substr(0, eq));
    return lhs == plugin_path;
}

bool paths_match_payload_alias(const std::string& a, const std::string& b) {
    if (a == b) {
        return true;
    }
    auto strip_user_prefix = [](const std::string& p) -> std::string {
        if (p.rfind("/user/data/", 0) == 0) {
            return p.substr(5);  // "/data/..."
        }
        return p;
    };
    return strip_user_prefix(a) == strip_user_prefix(b);
}

bool line_matches_payload(const std::string& line, const std::string& payload_path) {
    const std::string t = trim(line);
    if (t.empty() || t[0] == ';' || t[0] == '#') {
        return false;
    }
    const std::size_t eq = t.find('=');
    const std::string lhs = (eq == std::string::npos) ? t : trim(t.substr(0, eq));
    return paths_match_payload_alias(lhs, payload_path);
}

}  // namespace

std::string upsert_goldhen_plugin_ini(const std::string& content,
                                      const std::string& section,
                                      const std::string& plugin_path) {
    const std::vector<std::string> in_lines = split_lines(content);
    const std::string entry = plugin_path + "=true";

    std::vector<std::string> out_lines;
    std::string cur_section;
    bool section_found = false;
    bool entry_written = false;

    for (std::size_t i = 0; i < in_lines.size(); ++i) {
        const std::string& line = in_lines[i];
        std::string hdr;
        if (parse_section_header(line, hdr)) {
            if (cur_section == section && !entry_written) {
                out_lines.push_back(entry);
                entry_written = true;
            }
            cur_section = hdr;
            if (cur_section == section) {
                section_found = true;
            }
            out_lines.push_back(line);
            continue;
        }

        // Remove any duplicate or stale entry for this plugin from any section.
        if (line_matches_plugin(line, plugin_path)) {
            if (cur_section == section && !entry_written) {
                out_lines.push_back(entry);
                entry_written = true;
            }
            continue;
        }

        out_lines.push_back(line);
    }

    if (cur_section == section && !entry_written) {
        out_lines.push_back(entry);
        entry_written = true;
    }

    if (!section_found) {
        if (!out_lines.empty() && !trim(out_lines.back()).empty()) {
            out_lines.push_back("");
        }
        out_lines.push_back("[" + section + "]");
        out_lines.push_back(entry);
    }

    std::ostringstream oss;
    for (const auto& l : out_lines) {
        oss << l << '\n';
    }
    return oss.str();
}

std::string remove_goldhen_plugin_ini(const std::string& content,
                                      const std::string& section,
                                      const std::string& plugin_path) {
    const std::vector<std::string> in_lines = split_lines(content);
    std::vector<std::string> filtered;
    for (const auto& line : in_lines) {
        if (line_matches_plugin(line, plugin_path)) {
            continue;
        }
        filtered.push_back(line);
    }

    // Drop the target [section] header only if no entries remain inside it.
    std::vector<std::string> cleaned;
    for (std::size_t i = 0; i < filtered.size(); ++i) {
        std::string hdr;
        if (parse_section_header(filtered[i], hdr) && hdr == section) {
            bool has_body = false;
            std::size_t j = i + 1;
            while (j < filtered.size()) {
                std::string next_hdr;
                if (parse_section_header(filtered[j], next_hdr)) {
                    break;
                }
                if (!trim(filtered[j]).empty()) {
                    has_body = true;
                    break;
                }
                ++j;
            }
            if (!has_body) {
                // Skip empty target section header and trailing blank lines belonging to it.
                if (!cleaned.empty() && trim(cleaned.back()).empty()) {
                    cleaned.pop_back();
                }
                i = j - 1;
                continue;
            }
        }
        cleaned.push_back(filtered[i]);
    }

    while (!cleaned.empty() && trim(cleaned.back()).empty()) {
        cleaned.pop_back();
    }

    std::ostringstream oss;
    for (const auto& l : cleaned) {
        oss << l << '\n';
    }
    return oss.str();
}

bool has_goldhen_plugin_enabled(const std::string& content,
                                const std::string& section,
                                const std::string& plugin_path) {
    std::string cur_section;
    for (const auto& line : split_lines(content)) {
        std::string hdr;
        if (parse_section_header(line, hdr)) {
            cur_section = hdr;
            continue;
        }
        if (cur_section != section) {
            continue;
        }
        const std::string t = trim(line);
        const std::size_t eq = t.find('=');
        if (eq == std::string::npos) {
            if (t == plugin_path) {
                return true;
            }
            continue;
        }
        const std::string lhs = trim(t.substr(0, eq));
        const std::string rhs = to_lower(trim(t.substr(eq + 1)));
        if (lhs == plugin_path) {
            return (rhs == "true" || rhs == "1");
        }
    }
    return false;
}

std::string upsert_goldhen_autorun_ini(const std::string& content,
                                       const std::string& payload_path) {
    const std::vector<std::string> in_lines = split_lines(content);
    const std::string section = "AutoRun";
    const std::string entry = payload_path + " = 1";

    std::vector<std::string> out_lines;
    std::string cur_section;
    bool section_found = false;
    bool entry_written = false;

    for (const auto& line : in_lines) {
        std::string hdr;
        if (parse_section_header(line, hdr)) {
            if (to_lower(cur_section) == "autorun" && !entry_written) {
                out_lines.push_back(entry);
                entry_written = true;
            }
            cur_section = hdr;
            if (to_lower(cur_section) == "autorun") {
                section_found = true;
            }
            out_lines.push_back(line);
            continue;
        }

        if (line_matches_payload(line, payload_path)) {
            if (to_lower(cur_section) == "autorun" && !entry_written) {
                out_lines.push_back(entry);
                entry_written = true;
            }
            continue;
        }

        out_lines.push_back(line);
    }

    if (to_lower(cur_section) == "autorun" && !entry_written) {
        out_lines.push_back(entry);
        entry_written = true;
    }

    if (!section_found) {
        if (!out_lines.empty() && !trim(out_lines.back()).empty()) {
            out_lines.push_back("");
        }
        out_lines.push_back("[" + section + "]");
        out_lines.push_back(entry);
    }

    std::ostringstream oss;
    for (const auto& l : out_lines) {
        oss << l << '\n';
    }
    return oss.str();
}

std::string remove_goldhen_autorun_ini(const std::string& content,
                                       const std::string& payload_path) {
    const std::vector<std::string> in_lines = split_lines(content);
    std::vector<std::string> filtered;
    for (const auto& line : in_lines) {
        if (line_matches_payload(line, payload_path)) {
            continue;
        }
        filtered.push_back(line);
    }

    std::vector<std::string> cleaned;
    for (std::size_t i = 0; i < filtered.size(); ++i) {
        std::string hdr;
        if (parse_section_header(filtered[i], hdr) && to_lower(hdr) == "autorun") {
            bool has_body = false;
            std::size_t j = i + 1;
            while (j < filtered.size()) {
                std::string next_hdr;
                if (parse_section_header(filtered[j], next_hdr)) {
                    break;
                }
                if (!trim(filtered[j]).empty()) {
                    has_body = true;
                    break;
                }
                ++j;
            }
            if (!has_body) {
                if (!cleaned.empty() && trim(cleaned.back()).empty()) {
                    cleaned.pop_back();
                }
                i = j - 1;
                continue;
            }
        }
        cleaned.push_back(filtered[i]);
    }

    while (!cleaned.empty() && trim(cleaned.back()).empty()) {
        cleaned.pop_back();
    }

    std::ostringstream oss;
    for (const auto& l : cleaned) {
        oss << l << '\n';
    }
    return oss.str();
}

bool has_goldhen_autorun_enabled(const std::string& content,
                                 const std::string& payload_path) {
    std::string cur_section;
    for (const auto& line : split_lines(content)) {
        std::string hdr;
        if (parse_section_header(line, hdr)) {
            cur_section = to_lower(hdr);
            continue;
        }
        if (cur_section != "autorun") {
            continue;
        }
        const std::string t = trim(line);
        if (t.empty() || t[0] == ';' || t[0] == '#') {
            continue;
        }
        const std::size_t eq = t.find('=');
        if (eq == std::string::npos) {
            continue;
        }
        const std::string lhs = trim(t.substr(0, eq));
        const std::string rhs = to_lower(trim(t.substr(eq + 1)));
        if (paths_match_payload_alias(lhs, payload_path)) {
            return (rhs == "1" || rhs == "true");
        }
    }
    return false;
}

bool parse_goldhen_config_flag(const std::string& content,
                               const std::string& section,
                               const std::string& key,
                               bool default_val) {
    const std::string target_sec = to_lower(section);
    const std::string target_key = to_lower(key);
    std::string cur_section;

    for (const auto& line : split_lines(content)) {
        std::string hdr;
        if (parse_section_header(line, hdr)) {
            cur_section = to_lower(hdr);
            continue;
        }
        if (cur_section != target_sec) {
            continue;
        }
        const std::string t = trim(line);
        if (t.empty() || t[0] == ';' || t[0] == '#') {
            continue;
        }
        const std::size_t eq = t.find('=');
        if (eq == std::string::npos) {
            continue;
        }
        const std::string lhs = to_lower(trim(t.substr(0, eq)));
        const std::string rhs = to_lower(trim(t.substr(eq + 1)));
        if (lhs == target_key) {
            return (rhs == "1" || rhs == "true" || rhs == "yes");
        }
    }
    return default_val;
}

bool inspect_policy_access(const std::string& policy_json,
                           std::int32_t current_uid,
                           bool& out_has_admins,
                           bool& out_is_admin,
                           std::vector<std::int32_t>& out_managed_uids) {
    out_has_admins = false;
    out_is_admin = false;
    out_managed_uids.clear();

    try {
        const auto root = nlohmann::json::parse(policy_json);
        if (!root.is_object()) {
            return false;
        }
        if (root.contains("admin_user_ids") && root.at("admin_user_ids").is_array()) {
            for (const auto& item : root.at("admin_user_ids")) {
                if (item.is_number_integer()) {
                    const auto uid = item.get<std::int32_t>();
                    out_has_admins = true;
                    if (uid == current_uid) {
                        out_is_admin = true;
                    }
                }
            }
        }
        if (root.contains("user_policies") && root.at("user_policies").is_object()) {
            for (const auto& [k, _] : root.at("user_policies").items()) {
                try {
                    out_managed_uids.push_back(static_cast<std::int32_t>(std::stoll(k)));
                } catch (...) {
                }
            }
        }
        return true;
    } catch (...) {
        return false;
    }
}

std::string extract_json_string(const std::string& json_text, const std::string& key) {
    try {
        const auto root = nlohmann::json::parse(json_text);
        if (root.is_object() && root.contains(key) && root.at(key).is_string()) {
            return root.at(key).get<std::string>();
        }
    } catch (...) {
    }
    return "";
}

}  // namespace ps4guard::companion
