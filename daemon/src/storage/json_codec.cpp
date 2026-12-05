#include "ps4guard/storage/json_codec.hpp"

#include <algorithm>
#include <limits>
#include <utility>
#include <vector>

namespace ps4guard::codec {

namespace {

using nlohmann::json;

bool parse_user_id_key(const std::string& key, UserId& out_id) {
    if (key.empty()) {
        return false;
    }
    try {
        std::size_t consumed = 0;
        const long long parsed = std::stoll(key, &consumed, 10);
        if (consumed != key.size() ||
            parsed < std::numeric_limits<UserId>::min() ||
            parsed > std::numeric_limits<UserId>::max()) {
            return false;
        }
        out_id = static_cast<UserId>(parsed);
        return true;
    } catch (...) {
        return false;
    }
}

}  // namespace

std::string action_to_string(AppPolicyAction action) {
    switch (action) {
        case AppPolicyAction::Allow:
            return "allow";
        case AppPolicyAction::Block:
            return "block";
        case AppPolicyAction::Limited:
            return "limited";
    }
    return "allow";
}

bool string_to_action(const std::string& value, AppPolicyAction& out_action) {
    if (value == "allow") {
        out_action = AppPolicyAction::Allow;
        return true;
    }
    if (value == "block") {
        out_action = AppPolicyAction::Block;
        return true;
    }
    if (value == "limited") {
        out_action = AppPolicyAction::Limited;
        return true;
    }
    return false;
}

std::string filter_mode_to_string(AppFilterMode mode) {
    return (mode == AppFilterMode::Whitelist) ? "whitelist" : "blacklist";
}

bool string_to_filter_mode(const std::string& value, AppFilterMode& out_mode) {
    if (value == "blacklist") {
        out_mode = AppFilterMode::Blacklist;
        return true;
    }
    if (value == "whitelist") {
        out_mode = AppFilterMode::Whitelist;
        return true;
    }
    return false;
}

std::string phase_to_string(SessionPhase phase) {
    switch (phase) {
        case SessionPhase::Idle:
            return "idle";
        case SessionPhase::Playing:
            return "playing";
        case SessionPhase::Cooldown:
            return "cooldown";
        case SessionPhase::DailyLocked:
            return "daily_locked";
    }
    return "idle";
}

bool string_to_phase(const std::string& value, SessionPhase& out_phase) {
    if (value == "idle") {
        out_phase = SessionPhase::Idle;
        return true;
    }
    if (value == "playing") {
        out_phase = SessionPhase::Playing;
        return true;
    }
    if (value == "cooldown") {
        out_phase = SessionPhase::Cooldown;
        return true;
    }
    if (value == "daily_locked") {
        out_phase = SessionPhase::DailyLocked;
        return true;
    }
    return false;
}

std::string audit_type_to_string(AuditEventType type) {
    switch (type) {
        case AuditEventType::SessionStarted:
            return "session_started";
        case AuditEventType::WarningIssued:
            return "warning_issued";
        case AuditEventType::AppTerminated:
            return "app_terminated";
        case AuditEventType::CooldownEntered:
            return "cooldown_entered";
        case AuditEventType::CooldownCleared:
            return "cooldown_cleared";
        case AuditEventType::DailyLimitReached:
            return "daily_limit_reached";
        case AuditEventType::DailyUsageReset:
            return "daily_usage_reset";
        case AuditEventType::ClockTamperDetected:
            return "clock_tamper_detected";
        case AuditEventType::KillSwitchEngaged:
            return "kill_switch_engaged";
        case AuditEventType::AdminOverrideApplied:
            return "admin_override_applied";
        case AuditEventType::AuthLockoutTriggered:
            return "auth_lockout_triggered";
        case AuditEventType::PolicyUpdated:
            return "policy_updated";
        case AuditEventType::PinChanged:
            return "pin_changed";
    }
    return "session_started";
}

bool string_to_audit_type(const std::string& value, AuditEventType& out_type) {
    if (value == "session_started") {
        out_type = AuditEventType::SessionStarted;
        return true;
    }
    if (value == "warning_issued") {
        out_type = AuditEventType::WarningIssued;
        return true;
    }
    if (value == "app_terminated") {
        out_type = AuditEventType::AppTerminated;
        return true;
    }
    if (value == "cooldown_entered") {
        out_type = AuditEventType::CooldownEntered;
        return true;
    }
    if (value == "cooldown_cleared") {
        out_type = AuditEventType::CooldownCleared;
        return true;
    }
    if (value == "daily_limit_reached") {
        out_type = AuditEventType::DailyLimitReached;
        return true;
    }
    if (value == "daily_usage_reset") {
        out_type = AuditEventType::DailyUsageReset;
        return true;
    }
    if (value == "clock_tamper_detected") {
        out_type = AuditEventType::ClockTamperDetected;
        return true;
    }
    if (value == "kill_switch_engaged") {
        out_type = AuditEventType::KillSwitchEngaged;
        return true;
    }
    if (value == "admin_override_applied") {
        out_type = AuditEventType::AdminOverrideApplied;
        return true;
    }
    if (value == "auth_lockout_triggered") {
        out_type = AuditEventType::AuthLockoutTriggered;
        return true;
    }
    if (value == "policy_updated") {
        out_type = AuditEventType::PolicyUpdated;
        return true;
    }
    if (value == "pin_changed") {
        out_type = AuditEventType::PinChanged;
        return true;
    }
    return false;
}

json audit_event_to_json(const AuditEvent& ev) {
    return json{
        {"ts", ev.timestamp_wall_sec},
        {"uid", ev.user_id},
        {"title", ev.title_id},
        {"type", audit_type_to_string(ev.type)},
        {"detail", ev.detail}
    };
}

json user_state_to_json(const UserRuntimeState& st) {
    json app_usage = json::object();
    for (const auto& [title_id, used] : st.app_daily_used_sec) {
        app_usage[title_id] = used;
    }

    json fired_warnings = json::array();
    for (Seconds threshold : st.fired_warnings_for_session) {
        fired_warnings.push_back(threshold);
    }

    return json{
        {"phase", phase_to_string(st.phase)},
        {"daily_total_used_sec", st.daily_total_used_sec},
        {"current_session_used_sec", st.current_session_used_sec},
        {"cooldown_remaining_sec", st.cooldown_remaining_sec},
        {"daily_bonus_sec", st.daily_bonus_sec},
        {"session_bonus_sec", st.session_bonus_sec},
        {"last_reset_day_index", st.last_reset_day_index},
        {"manual_lock_active", st.manual_lock_active},
        {"app_timer_title_id", st.app_timer_title_id},
        {"app_timer_remaining_sec", st.app_timer_remaining_sec},
        {"app_timer_duration_sec", st.app_timer_duration_sec},
        {"scheduled_lock_remaining_sec", st.scheduled_lock_remaining_sec},
        {"scheduled_lock_duration_sec", st.scheduled_lock_duration_sec},
        {"last_active_title_id", st.last_active_title_id},
        {"app_daily_used_sec", std::move(app_usage)},
        {"fired_warnings_for_session", std::move(fired_warnings)}
    };
}

json policy_to_json(const PolicyConfig& policy) {
    json root;
    root["schema_version"] = StateStore::kSupportedSchemaVersion;
    root["admin_user_ids"] = json::array();
    for (UserId admin_id : policy.admin_user_ids) {
        root["admin_user_ids"].push_back(admin_id);
    }

    std::vector<TitleId> sorted_global_blocked(policy.global_blocked_apps.begin(),
                                               policy.global_blocked_apps.end());
    std::sort(sorted_global_blocked.begin(), sorted_global_blocked.end());
    root["global_blocked_apps"] = std::move(sorted_global_blocked);

    const char* notif_lang_str = "auto";
    if (policy.notifications.language == NotificationLang::Ar) {
        notif_lang_str = "ar";
    } else if (policy.notifications.language == NotificationLang::En) {
        notif_lang_str = "en";
    }
    root["notifications"] = {
        {"enabled", policy.notifications.enabled},
        {"language", notif_lang_str},
        {"time_updates", policy.notifications.time_updates},
        {"app_access", policy.notifications.app_access},
        {"account_roles", policy.notifications.account_roles},
        {"security_pin", policy.notifications.security_pin},
        {"critical_warnings", policy.notifications.critical_warnings}
    };

    json users_obj = json::object();
    for (const auto& [user_id, up] : policy.user_policies) {
        json rules_obj = json::object();
        for (const auto& [title_id, rule] : up.app_rules) {
            rules_obj[title_id] = {
                {"action", action_to_string(rule.action)},
                {"daily_limit_sec", rule.daily_limit_sec}
            };
        }

        std::vector<TitleId> sorted_blocked(up.blocked_apps.begin(), up.blocked_apps.end());
        std::sort(sorted_blocked.begin(), sorted_blocked.end());
        std::vector<TitleId> sorted_allowed(up.allowed_apps.begin(), up.allowed_apps.end());
        std::sort(sorted_allowed.begin(), sorted_allowed.end());

        const AppFilterMode effective_mode =
            (up.app_filter_mode == AppFilterMode::Whitelist ||
             up.default_action == AppPolicyAction::Block)
                ? AppFilterMode::Whitelist
                : AppFilterMode::Blacklist;

        users_obj[std::to_string(user_id)] = {
            {"display_name", up.display_name},
            {"app_filter_mode", filter_mode_to_string(effective_mode)},
            {"blocked_apps", std::move(sorted_blocked)},
            {"allowed_apps", std::move(sorted_allowed)},
            {"default_action", action_to_string(effective_mode == AppFilterMode::Whitelist
                                                    ? AppPolicyAction::Block
                                                    : AppPolicyAction::Allow)},
            {"daily_total_limit_sec", up.daily_total_limit_sec},
            {"session_limit_sec", up.session_limit_sec},
            {"cooldown_duration_sec", up.cooldown_duration_sec},
            {"schedule_enabled", up.schedule_enabled},
            {"allowed_start_min", up.allowed_start_min},
            {"allowed_end_min", up.allowed_end_min},
            {"tz_offset_min", up.tz_offset_min},
            {"warning_thresholds_sec", up.warning_thresholds_sec},
            {"app_rules", std::move(rules_obj)}
        };
    }
    root["user_policies"] = std::move(users_obj);
    return root;
}

StoreResult policy_from_json(const json& root, PolicyConfig& out_policy) {
    try {
        if (!root.is_object()) {
            return StoreResult{StoreStatus::ParseError, "Policy root must be a JSON object"};
        }

        const std::uint32_t version =
            root.value("schema_version", StateStore::kSupportedSchemaVersion);
        if (version != StateStore::kSupportedSchemaVersion) {
            return StoreResult{StoreStatus::UnsupportedSchema,
                               "Unsupported policy schema version: " + std::to_string(version)};
        }

        PolicyConfig loaded;
        loaded.schema_version = version;

        const auto& admins = root.at("admin_user_ids");
        if (!admins.is_array()) {
            return StoreResult{StoreStatus::ParseError, "admin_user_ids must be a JSON array"};
        }
        for (const auto& item : admins) {
            loaded.admin_user_ids.insert(item.get<UserId>());
        }

        if (root.contains("global_blocked_apps")) {
            const auto& gblocked = root.at("global_blocked_apps");
            if (!gblocked.is_array()) {
                return StoreResult{StoreStatus::ParseError,
                                   "global_blocked_apps must be a JSON array"};
            }
            loaded.global_blocked_apps.clear();
            for (const auto& item : gblocked) {
                const std::string tid = item.get<std::string>();
                if (tid.empty()) {
                    return StoreResult{StoreStatus::ParseError,
                                       "TitleId in global_blocked_apps cannot be empty"};
                }
                loaded.global_blocked_apps.insert(tid);
            }
        }

        if (root.contains("notifications")) {
            const auto& n_obj = root.at("notifications");
            if (!n_obj.is_object()) {
                return StoreResult{StoreStatus::ParseError,
                                   "notifications must be a JSON object"};
            }
            loaded.notifications.enabled = n_obj.value("enabled", true);
            loaded.notifications.time_updates = n_obj.value("time_updates", true);
            loaded.notifications.app_access = n_obj.value("app_access", true);
            loaded.notifications.account_roles = n_obj.value("account_roles", true);
            loaded.notifications.security_pin = n_obj.value("security_pin", true);
            loaded.notifications.critical_warnings = n_obj.value("critical_warnings", true);

            const std::string lang = n_obj.value("language", std::string("auto"));
            if (lang == "auto") {
                loaded.notifications.language = NotificationLang::Auto;
            } else if (lang == "ar") {
                loaded.notifications.language = NotificationLang::Ar;
            } else if (lang == "en") {
                loaded.notifications.language = NotificationLang::En;
            } else {
                return StoreResult{StoreStatus::ParseError,
                                   "Invalid notifications.language: " + lang};
            }
        }

        const auto& users_obj = root.at("user_policies");
        if (!users_obj.is_object()) {
            return StoreResult{StoreStatus::ParseError, "user_policies must be a JSON object"};
        }

        for (const auto& [key, user_json] : users_obj.items()) {
            UserId uid = kInvalidUserId;
            if (!parse_user_id_key(key, uid)) {
                return StoreResult{StoreStatus::ParseError, "Invalid user_id key: " + key};
            }

            UserPolicy up;
            up.user_id = uid;
            up.display_name = user_json.value("display_name", "");

            const bool has_filter_mode = user_json.contains("app_filter_mode");
            if (has_filter_mode) {
                const std::string mode_str = user_json.at("app_filter_mode").get<std::string>();
                if (!string_to_filter_mode(mode_str, up.app_filter_mode)) {
                    return StoreResult{StoreStatus::ParseError,
                                       "Invalid app_filter_mode: " + mode_str};
                }
                up.default_action = (up.app_filter_mode == AppFilterMode::Whitelist)
                                        ? AppPolicyAction::Block
                                        : AppPolicyAction::Allow;
            } else if (user_json.contains("default_action")) {
                const std::string default_action_str =
                    user_json.at("default_action").get<std::string>();
                if (!string_to_action(default_action_str, up.default_action)) {
                    return StoreResult{StoreStatus::ParseError,
                                       "Invalid default_action: " + default_action_str};
                }
                up.app_filter_mode = (up.default_action == AppPolicyAction::Block)
                                         ? AppFilterMode::Whitelist
                                         : AppFilterMode::Blacklist;
            } else {
                up.app_filter_mode = AppFilterMode::Blacklist;
                up.default_action = AppPolicyAction::Allow;
            }

            const bool has_blocked_apps = user_json.contains("blocked_apps");
            if (has_blocked_apps) {
                const auto& blocked_arr = user_json.at("blocked_apps");
                if (!blocked_arr.is_array()) {
                    return StoreResult{StoreStatus::ParseError,
                                       "blocked_apps must be a JSON array"};
                }
                for (const auto& item : blocked_arr) {
                    const std::string tid = item.get<std::string>();
                    if (tid.empty()) {
                        return StoreResult{StoreStatus::ParseError,
                                           "TitleId in blocked_apps cannot be empty"};
                    }
                    up.blocked_apps.insert(tid);
                }
            }

            const bool has_allowed_apps = user_json.contains("allowed_apps");
            if (has_allowed_apps) {
                const auto& allowed_arr = user_json.at("allowed_apps");
                if (!allowed_arr.is_array()) {
                    return StoreResult{StoreStatus::ParseError,
                                       "allowed_apps must be a JSON array"};
                }
                for (const auto& item : allowed_arr) {
                    const std::string tid = item.get<std::string>();
                    if (tid.empty()) {
                        return StoreResult{StoreStatus::ParseError,
                                           "TitleId in allowed_apps cannot be empty"};
                    }
                    up.allowed_apps.insert(tid);
                }
            }

            up.daily_total_limit_sec = user_json.at("daily_total_limit_sec").get<Seconds>();
            up.session_limit_sec = user_json.at("session_limit_sec").get<Seconds>();
            up.cooldown_duration_sec = user_json.at("cooldown_duration_sec").get<Seconds>();

            if (up.daily_total_limit_sec < 0 || up.session_limit_sec < 0 ||
                up.cooldown_duration_sec < 0) {
                return StoreResult{StoreStatus::ParseError,
                                   "Time limits and cooldown duration must be non-negative"};
            }

            up.schedule_enabled = user_json.value("schedule_enabled", false);
            up.allowed_start_min = user_json.value("allowed_start_min", 0);
            up.allowed_end_min = user_json.value("allowed_end_min", 1440);
            up.tz_offset_min = user_json.value("tz_offset_min", 0);
            if (up.allowed_start_min < 0 || up.allowed_start_min > 1439 ||
                up.allowed_end_min < 0 || up.allowed_end_min > 1440 ||
                up.tz_offset_min < -720 || up.tz_offset_min > 840) {
                return StoreResult{StoreStatus::ParseError,
                                   "Invalid schedule time window or timezone offset"};
            }

            up.warning_thresholds_sec =
                user_json.value("warning_thresholds_sec", std::vector<Seconds>{300, 60});
            for (Seconds threshold : up.warning_thresholds_sec) {
                if (threshold <= 0) {
                    return StoreResult{StoreStatus::ParseError,
                                       "Warning thresholds must be positive seconds"};
                }
            }

            if (user_json.contains("app_rules")) {
                const auto& rules_obj = user_json.at("app_rules");
                if (!rules_obj.is_object()) {
                    return StoreResult{StoreStatus::ParseError, "app_rules must be a JSON object"};
                }
                for (const auto& [title_id, rule_json] : rules_obj.items()) {
                    if (title_id.empty()) {
                        return StoreResult{StoreStatus::ParseError,
                                           "TitleId in app_rules cannot be empty"};
                    }
                    AppRule rule;
                    const std::string act = rule_json.at("action").get<std::string>();
                    if (!string_to_action(act, rule.action)) {
                        return StoreResult{StoreStatus::ParseError, "Invalid app action: " + act};
                    }
                    rule.daily_limit_sec = rule_json.value("daily_limit_sec", Seconds{0});
                    if (rule.daily_limit_sec < 0) {
                        return StoreResult{StoreStatus::ParseError,
                                           "Per-app daily_limit_sec must be non-negative"};
                    }
                    // Backward-compatibility migration: populate blocked_apps/allowed_apps from
                    // legacy app_rules when the new arrays were not explicitly provided, while
                    // keeping app_rules lossless for round-trip compatibility.
                    if (rule.action == AppPolicyAction::Block && !has_blocked_apps) {
                        up.blocked_apps.insert(title_id);
                    } else if (rule.action == AppPolicyAction::Allow && !has_allowed_apps) {
                        up.allowed_apps.insert(title_id);
                    }
                    up.app_rules[title_id] = rule;
                }
            }

            loaded.user_policies[uid] = std::move(up);
        }

        out_policy = std::move(loaded);
        return StoreResult{StoreStatus::Ok, ""};
    } catch (const json::exception& ex) {
        return StoreResult{StoreStatus::ParseError, ex.what()};
    }
}

json snapshot_to_json(const RuntimeSnapshot& snapshot) {
    json root;
    root["schema_version"] = StateStore::kSupportedSchemaVersion;
    root["last_trusted_wall_sec"] = snapshot.last_trusted_wall_sec;
    root["clock_tamper_latched"] = snapshot.clock_tamper_latched;
    root["tamper_wall_offset_sec"] = snapshot.tamper_wall_offset_sec;

    json states_obj = json::object();
    for (const auto& [user_id, st] : snapshot.user_states) {
        states_obj[std::to_string(user_id)] = user_state_to_json(st);
    }
    root["user_states"] = std::move(states_obj);

    json audit_arr = json::array();
    const std::size_t start_idx =
        (snapshot.audit_log.size() > kMaxAuditEvents)
            ? (snapshot.audit_log.size() - kMaxAuditEvents)
            : 0;
    for (std::size_t i = start_idx; i < snapshot.audit_log.size(); ++i) {
        audit_arr.push_back(audit_event_to_json(snapshot.audit_log[i]));
    }
    root["audit_log"] = std::move(audit_arr);
    return root;
}

StoreResult snapshot_from_json(const json& root, RuntimeSnapshot& out_snapshot) {
    try {
        if (!root.is_object()) {
            return StoreResult{StoreStatus::ParseError, "State root must be a JSON object"};
        }

        const std::uint32_t version = root.at("schema_version").get<std::uint32_t>();
        if (version != StateStore::kSupportedSchemaVersion) {
            return StoreResult{StoreStatus::UnsupportedSchema,
                               "Unsupported state schema version: " + std::to_string(version)};
        }

        RuntimeSnapshot loaded;
        loaded.schema_version = version;
        loaded.last_trusted_wall_sec = root.at("last_trusted_wall_sec").get<Seconds>();
        loaded.clock_tamper_latched = root.value("clock_tamper_latched", false);
        loaded.tamper_wall_offset_sec = root.value("tamper_wall_offset_sec", Seconds{0});

        const auto& states_obj = root.at("user_states");
        if (!states_obj.is_object()) {
            return StoreResult{StoreStatus::ParseError, "user_states must be a JSON object"};
        }

        for (const auto& [key, st_json] : states_obj.items()) {
            UserId uid = kInvalidUserId;
            if (!parse_user_id_key(key, uid)) {
                return StoreResult{StoreStatus::ParseError, "Invalid user_id key: " + key};
            }

            UserRuntimeState st;
            const std::string phase_str = st_json.at("phase").get<std::string>();
            if (!string_to_phase(phase_str, st.phase)) {
                return StoreResult{StoreStatus::ParseError, "Invalid phase: " + phase_str};
            }

            if (st.phase == SessionPhase::Playing) {
                st.phase = SessionPhase::Idle;
            }

            st.daily_total_used_sec = st_json.at("daily_total_used_sec").get<Seconds>();
            st.current_session_used_sec = st_json.at("current_session_used_sec").get<Seconds>();
            st.cooldown_remaining_sec = st_json.at("cooldown_remaining_sec").get<Seconds>();
            st.daily_bonus_sec = st_json.value("daily_bonus_sec", Seconds{0});
            st.session_bonus_sec = st_json.value("session_bonus_sec", Seconds{0});
            st.last_reset_day_index = st_json.at("last_reset_day_index").get<std::int64_t>();
            st.manual_lock_active = st_json.value("manual_lock_active", false);
            st.app_timer_title_id = st_json.value("app_timer_title_id", "");
            st.app_timer_remaining_sec = st_json.value("app_timer_remaining_sec", Seconds{0});
            st.app_timer_duration_sec = st_json.value("app_timer_duration_sec", Seconds{0});
            st.scheduled_lock_remaining_sec =
                st_json.value("scheduled_lock_remaining_sec", Seconds{0});
            st.scheduled_lock_duration_sec =
                st_json.value("scheduled_lock_duration_sec", Seconds{0});
            st.last_active_title_id = st_json.value("last_active_title_id", "");

            if (st_json.contains("app_daily_used_sec")) {
                for (const auto& [title_id, used] : st_json.at("app_daily_used_sec").items()) {
                    st.app_daily_used_sec[title_id] = used.get<Seconds>();
                }
            }

            if (st_json.contains("fired_warnings_for_session")) {
                for (const auto& threshold : st_json.at("fired_warnings_for_session")) {
                    st.fired_warnings_for_session.insert(threshold.get<Seconds>());
                }
            }

            loaded.user_states[uid] = std::move(st);
        }

        if (root.contains("audit_log")) {
            const auto& audit_arr = root.at("audit_log");
            if (!audit_arr.is_array()) {
                return StoreResult{StoreStatus::ParseError, "audit_log must be a JSON array"};
            }
            const std::size_t start_idx =
                (audit_arr.size() > kMaxAuditEvents) ? (audit_arr.size() - kMaxAuditEvents) : 0;
            for (std::size_t i = start_idx; i < audit_arr.size(); ++i) {
                const auto& item = audit_arr[i];
                AuditEvent ev;
                ev.timestamp_wall_sec = item.at("ts").get<Seconds>();
                ev.user_id = item.at("uid").get<UserId>();
                ev.title_id = item.value("title", "");
                const std::string type_str = item.at("type").get<std::string>();
                if (!string_to_audit_type(type_str, ev.type)) {
                    return StoreResult{StoreStatus::ParseError,
                                       "Invalid audit event type: " + type_str};
                }
                ev.detail = item.value("detail", "");
                loaded.audit_log.push_back(std::move(ev));
            }
        }

        out_snapshot = std::move(loaded);
        return StoreResult{StoreStatus::Ok, ""};
    } catch (const json::exception& ex) {
        return StoreResult{StoreStatus::ParseError, ex.what()};
    }
}

}  // namespace ps4guard::codec