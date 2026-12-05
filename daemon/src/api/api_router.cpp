#include "ps4guard/api/api_router.hpp"

#include <algorithm>
#include <limits>
#include <nlohmann/json.hpp>

#include "ps4guard/storage/json_codec.hpp"

namespace ps4guard::api {

namespace {

using nlohmann::json;

// Rejects obviously bogus timestamps (pre-2020) when syncing authoritative wall time.
constexpr Seconds kMinAuthoritativeWallSec = 1577836800;
constexpr Seconds kMaxSingleBonusSec = 86400;
constexpr std::size_t kDefaultAuditLimit = 50;
constexpr std::size_t kMaxStaticAssetBytes = 512U * 1024U;
constexpr std::size_t kMaxStaticPathLen = 128;

bool starts_with(const std::string& text, const std::string& prefix) {
    return text.size() >= prefix.size() && text.compare(0, prefix.size(), prefix) == 0;
}

}  // namespace

ApiRouter::ApiRouter(ISystemHal& hal,
                     GuardEngine& engine,
                     StateStore& store,
                     security::AuthManager& auth,
                     bool dry_run_mode,
                     std::function<void()> on_shutdown_requested,
                     std::string www_root)
    : hal_(hal),
      engine_(engine),
      store_(store),
      auth_(auth),
      dry_run_mode_(dry_run_mode),
      on_shutdown_requested_(std::move(on_shutdown_requested)),
      www_root_(std::move(www_root)) {}

bool ApiRouter::consume_urgent_flush_flag() {
    const bool flagged = urgent_flush_requested_;
    urgent_flush_requested_ = false;
    return flagged;
}

HttpResponse ApiRouter::handle(const HttpRequest& req) {
    // Allow browser CORS preflight without authentication.
    if (req.method == "OPTIONS") {
        return HttpResponse::no_content();
    }

    // 1. Public endpoints (no bearer token required).
    if (!starts_with(req.path, "/api/")) {
        if (!www_root_.empty()) {
            return handle_static_asset(req);
        }
        return error_json(404, "Not Found", "not_found", "Unknown endpoint: " + req.path);
    }

    if (req.path == "/api/v1/health") {
        if (req.method != "GET") {
            return error_json(405, "Method Not Allowed", "method_not_allowed", "Use GET");
        }
        const json body = {
            {"status", "ok"},
            {"service", "ps4guard"},
            {"version", kDaemonVersion}
        };
        return HttpResponse::json(200, "OK", body.dump());
    }

    if (req.path == "/api/v1/auth/status") {
        if (req.method != "GET") {
            return error_json(405, "Method Not Allowed", "method_not_allowed", "Use GET");
        }
        return handle_auth_status();
    }

    const Seconds mono_now = hal_.read_clocks().monotonic_sec;

    if (req.path == "/api/v1/setup/users") {
        if (req.method != "GET") {
            return error_json(405, "Method Not Allowed", "method_not_allowed", "Use GET");
        }
        if (!is_setup_required()) {
            return error_json(403, "Forbidden", "setup_already_complete",
                              "Initial setup has already been completed");
        }
        if (auth_.has_credentials()) {
            const std::string tok = extract_bearer_token(req);
            if (!auth_.validate_token(tok, mono_now)) {
                return error_json(401, "Unauthorized", "unauthorized",
                                  "PIN already configured; authenticate to finish setup");
            }
        }
        return handle_setup_users();
    }

    if (req.path == "/api/v1/setup/complete") {
        if (req.method != "POST") {
            return error_json(405, "Method Not Allowed", "method_not_allowed", "Use POST");
        }
        if (!is_setup_required()) {
            return error_json(403, "Forbidden", "setup_already_complete",
                              "Initial setup has already been completed");
        }
        return handle_setup_complete(req, mono_now);
    }

    if (req.path == "/api/v1/auth/login") {
        if (req.method != "POST") {
            return error_json(405, "Method Not Allowed", "method_not_allowed", "Use POST");
        }
        return handle_login(req, mono_now);
    }

    // 2. Authenticate all protected routes.
    const std::string token = extract_bearer_token(req);
    if (!auth_.validate_token(token, mono_now)) {
        HttpResponse resp = error_json(401, "Unauthorized", "unauthorized",
                                       "Missing, expired, or invalid bearer token");
        resp.headers["WWW-Authenticate"] = "Bearer realm=\"PS4Guard\"";
        return resp;
    }

    // 3. Routes permitted even while default bootstrap PIN ("1234") is still active.
    if (req.path == "/api/v1/auth/logout") {
        if (req.method != "POST") {
            return error_json(405, "Method Not Allowed", "method_not_allowed", "Use POST");
        }
        return handle_logout(token);
    }

    if (req.path == "/api/v1/auth/pin") {
        if (req.method != "POST") {
            return error_json(405, "Method Not Allowed", "method_not_allowed", "Use POST");
        }
        return handle_change_pin(req);
    }

    if (req.path == "/api/v1/status") {
        if (req.method != "GET") {
            return error_json(405, "Method Not Allowed", "method_not_allowed", "Use GET");
        }
        return handle_get_status();
    }

    if (req.path == "/api/v1/system/users") {
        if (req.method != "GET") {
            return error_json(405, "Method Not Allowed", "method_not_allowed", "Use GET");
        }
        return handle_get_system_users();
    }

    if (req.path == "/api/v1/system/apps") {
        if (req.method != "GET") {
            return error_json(405, "Method Not Allowed", "method_not_allowed", "Use GET");
        }
        return handle_get_system_apps(req);
    }

    if (req.path == "/api/v1/system/shutdown") {
        if (req.method != "POST") {
            return error_json(405, "Method Not Allowed", "method_not_allowed", "Use POST");
        }
        return handle_system_shutdown();
    }

    if (req.path == "/api/v1/audit") {
        if (req.method != "GET") {
            return error_json(405, "Method Not Allowed", "method_not_allowed", "Use GET");
        }
        return handle_get_audit(req);
    }

    if (req.path == "/api/v1/notifications/test") {
        if (req.method != "POST") {
            return error_json(405, "Method Not Allowed", "method_not_allowed", "Use POST");
        }
        return handle_test_notification(req);
    }

    if (req.path == "/api/v1/policy" && req.method == "GET") {
        return handle_get_policy();
    }

    // 4. Enforce mandatory PIN rotation before allowing any state/policy mutations.
    auto check_pin_rotated = [&]() -> bool {
        return !auth_.must_change_pin();
    };

    if (req.path == "/api/v1/policy") {
        if (req.method != "PUT") {
            return error_json(405, "Method Not Allowed", "method_not_allowed", "Use GET or PUT");
        }
        if (!check_pin_rotated()) {
            return error_json(
                403, "Forbidden", "pin_change_required",
                "Default PIN (1234) is active. Rotate PIN via POST /api/v1/auth/pin first.");
        }
        return handle_put_policy(req);
    }

    if (req.path == "/api/v1/apps/terminate") {
        if (req.method != "POST") {
            return error_json(405, "Method Not Allowed", "method_not_allowed", "Use POST");
        }
        if (!check_pin_rotated()) {
            return error_json(
                403, "Forbidden", "pin_change_required",
                "Default PIN (1234) is active. Rotate PIN via POST /api/v1/auth/pin first.");
        }
        return handle_terminate_app();
    }

    if (req.path == "/api/v1/time/sync") {
        if (req.method != "POST") {
            return error_json(405, "Method Not Allowed", "method_not_allowed", "Use POST");
        }
        if (!check_pin_rotated()) {
            return error_json(
                403, "Forbidden", "pin_change_required",
                "Default PIN (1234) is active. Rotate PIN via POST /api/v1/auth/pin first.");
        }
        return handle_time_sync(req);
    }

    UserId target_uid = kInvalidUserId;
    std::string user_action;
    if (parse_user_action_route(req.path, target_uid, user_action)) {
        if (req.method != "POST") {
            return error_json(405, "Method Not Allowed", "method_not_allowed", "Use POST");
        }
        if (!check_pin_rotated()) {
            return error_json(
                403, "Forbidden", "pin_change_required",
                "Default PIN (1234) is active. Rotate PIN via POST /api/v1/auth/pin first.");
        }
        if (user_action == "bonus") {
            return handle_grant_bonus(req, target_uid);
        }
        if (user_action == "lock") {
            return handle_set_lock(req, target_uid);
        }
        if (user_action == "app-timer") {
            return handle_set_app_timer(req, target_uid);
        }
        if (user_action == "lock-timer") {
            return handle_set_lock_timer(req, target_uid);
        }
    }

    return error_json(404, "Not Found", "not_found", "Unknown endpoint: " + req.path);
}

bool ApiRouter::is_setup_required() const {
    const PolicyConfig& policy = engine_.policy();
    const bool policy_configured =
        !policy.admin_user_ids.empty() || !policy.user_policies.empty();
    return !auth_.has_credentials() || !policy_configured;
}

HttpResponse ApiRouter::handle_auth_status() const {
    const PolicyConfig& policy = engine_.policy();
    const bool policy_configured =
        !policy.admin_user_ids.empty() || !policy.user_policies.empty();
    const json payload = {
        {"setup_required", is_setup_required()},
        {"pin_configured", auth_.has_credentials()},
        {"must_change_pin", auth_.must_change_pin()},
        {"policy_configured", policy_configured},
        {"version", kDaemonVersion}
    };
    return HttpResponse::json(200, "OK", payload.dump());
}

HttpResponse ApiRouter::handle_setup_users() const {
    const UserId active_uid = hal_.get_foreground_user();
    json users = json::array();
    for (const auto& info : hal_.list_all_users()) {
        users.push_back({
            {"user_id", info.user_id},
            {"username", info.username.empty() ? std::to_string(info.user_id) : info.username},
            {"logged_in", info.logged_in},
            {"is_active", info.user_id == active_uid}
        });
    }
    const json payload = {
        {"active_user_id", active_uid},
        {"users", std::move(users)}
    };
    return HttpResponse::json(200, "OK", payload.dump());
}

HttpResponse ApiRouter::handle_setup_complete(const HttpRequest& req, Seconds mono_now_sec) {
    std::string pin;
    std::unordered_set<UserId> admin_ids;
    std::unordered_set<UserId> managed_ids;

    try {
        const json body = json::parse(req.body);
        if (!body.is_object()) {
            return error_json(400, "Bad Request", "invalid_request",
                              "JSON body must be an object");
        }
        if (body.contains("pin") && body.at("pin").is_string()) {
            pin = body.at("pin").get<std::string>();
        }
        if (!body.contains("admin_user_ids") || !body.at("admin_user_ids").is_array()) {
            return error_json(400, "Bad Request", "invalid_request",
                              "JSON body must contain array field 'admin_user_ids'");
        }
        for (const auto& item : body.at("admin_user_ids")) {
            admin_ids.insert(item.get<UserId>());
        }
        if (body.contains("managed_user_ids")) {
            if (!body.at("managed_user_ids").is_array()) {
                return error_json(400, "Bad Request", "invalid_request",
                                  "'managed_user_ids' must be an array");
            }
            for (const auto& item : body.at("managed_user_ids")) {
                managed_ids.insert(item.get<UserId>());
            }
        }
    } catch (const json::exception&) {
        return error_json(400, "Bad Request", "invalid_json", "Malformed JSON request body");
    }

    if (admin_ids.empty()) {
        return error_json(400, "Bad Request", "admin_required",
                          "Select at least one Admin account");
    }
    for (UserId uid : managed_ids) {
        if (admin_ids.count(uid) > 0) {
            return error_json(400, "Bad Request", "role_conflict",
                              "An account cannot be both Admin and Managed");
        }
    }

    // If credentials already exist, require valid bearer token before writing policy.
    std::string issued_token;
    if (auth_.has_credentials()) {
        const std::string tok = extract_bearer_token(req);
        if (!auth_.validate_token(tok, mono_now_sec)) {
            return error_json(401, "Unauthorized", "unauthorized",
                              "PIN already configured; authenticate before completing setup");
        }
    } else {
        if (pin.empty()) {
            return error_json(400, "Bad Request", "pin_required",
                              "Admin PIN is required during initial setup");
        }
        const security::PinChangeResult pin_res = auth_.setup_initial_pin(pin);
        if (pin_res.status == security::PinChangeStatus::WeakOrInvalidNewPin) {
            return error_json(400, "Bad Request", "invalid_new_pin", pin_res.error);
        }
        if (pin_res.status != security::PinChangeStatus::Ok) {
            return error_json(500, "Internal Server Error", "storage_error", pin_res.error);
        }
        const security::LoginResult login_res = auth_.login(pin, mono_now_sec);
        if (login_res.status == security::LoginStatus::Ok) {
            issued_token = login_res.token;
        }
    }

    PolicyConfig next_policy;
    next_policy.schema_version = StateStore::kSupportedSchemaVersion;
    next_policy.admin_user_ids = std::move(admin_ids);

    for (UserId uid : managed_ids) {
        UserPolicy up;
        up.user_id = uid;
        up.display_name = hal_.get_user_name(uid);
        up.app_filter_mode = AppFilterMode::Blacklist;
        up.default_action = AppPolicyAction::Allow;
        up.blocked_apps.insert("NPXS20102");
        up.daily_total_limit_sec = 7200;
        up.session_limit_sec = 3600;
        up.cooldown_duration_sec = 1800;
        up.schedule_enabled = false;
        up.allowed_start_min = 0;
        up.allowed_end_min = 1440;
        next_policy.user_policies[uid] = std::move(up);
    }

    const StoreResult save_res = store_.save_policy(next_policy);
    if (!save_res.ok()) {
        return error_json(500, "Internal Server Error", "storage_error", save_res.error);
    }

    engine_.update_policy(std::move(next_policy));
    engine_.record_external_audit(kInvalidUserId, "", AuditEventType::PolicyUpdated,
                                  "Initial setup wizard completed");
    urgent_flush_requested_ = true;

    json payload = {
        {"status", "setup_complete"},
        {"setup_required", false},
        {"expires_in_sec", security::kSessionTtlSec}
    };
    if (!issued_token.empty()) {
        payload["token"] = issued_token;
        payload["token_type"] = "Bearer";
    }
    return HttpResponse::json(200, "OK", payload.dump());
}

HttpResponse ApiRouter::handle_login(const HttpRequest& req, Seconds mono_now_sec) {
    std::string pin;
    try {
        const json body = json::parse(req.body);
        if (!body.is_object() || !body.contains("pin") || !body.at("pin").is_string()) {
            return error_json(400, "Bad Request", "invalid_request",
                              "JSON body must contain string field 'pin'");
        }
        pin = body.at("pin").get<std::string>();
    } catch (const json::exception&) {
        return error_json(400, "Bad Request", "invalid_json", "Malformed JSON request body");
    }

    const security::LoginResult res = auth_.login(pin, mono_now_sec);
    switch (res.status) {
        case security::LoginStatus::Ok: {
            json payload = {
                {"token", res.token},
                {"token_type", "Bearer"},
                {"expires_in_sec", security::kSessionTtlSec},
                {"must_change_pin", res.must_change_pin}
            };
            if (res.must_change_pin) {
                payload["warning"] =
                    "Default PIN (1234) is active. Change it via POST /api/v1/auth/pin to unlock controls.";
            }
            return HttpResponse::json(200, "OK", payload.dump());
        }
        case security::LoginStatus::InvalidPin:
            return error_json(401, "Unauthorized", "invalid_pin", "Invalid PIN");
        case security::LoginStatus::LockedOut: {
            if (res.lockout_just_triggered) {
                engine_.record_external_audit(
                    kInvalidUserId, "", AuditEventType::AuthLockoutTriggered,
                    "Control API login locked after consecutive failed PIN attempts");
                urgent_flush_requested_ = true;
            }
            const json payload = {
                {"error", "locked_out"},
                {"message", "Too many failed login attempts. Retry later."},
                {"retry_after_sec", res.retry_after_sec}
            };
            HttpResponse resp = HttpResponse::json(429, "Too Many Requests", payload.dump());
            resp.headers["Retry-After"] = std::to_string(res.retry_after_sec);
            return resp;
        }
        case security::LoginStatus::InternalError:
            return error_json(500, "Internal Server Error", "auth_unavailable",
                              "Authentication subsystem unavailable");
    }
    return error_json(500, "Internal Server Error", "internal_error", "Unexpected auth state");
}

HttpResponse ApiRouter::handle_logout(const std::string& token) {
    auth_.logout(token);
    return HttpResponse::json(200, "OK", json{{"status", "logged_out"}}.dump());
}

HttpResponse ApiRouter::handle_change_pin(const HttpRequest& req) {
    std::string current_pin;
    std::string new_pin;
    try {
        const json body = json::parse(req.body);
        if (!body.is_object() ||
            !body.contains("current_pin") || !body.at("current_pin").is_string() ||
            !body.contains("new_pin") || !body.at("new_pin").is_string()) {
            return error_json(400, "Bad Request", "invalid_request",
                              "JSON body must contain string fields 'current_pin' and 'new_pin'");
        }
        current_pin = body.at("current_pin").get<std::string>();
        new_pin = body.at("new_pin").get<std::string>();
    } catch (const json::exception&) {
        return error_json(400, "Bad Request", "invalid_json", "Malformed JSON request body");
    }

    const security::PinChangeResult res = auth_.change_pin(current_pin, new_pin);
    switch (res.status) {
        case security::PinChangeStatus::Ok: {
            engine_.record_external_audit(kInvalidUserId, "", AuditEventType::PinChanged,
                                          "Parent PIN rotated via control API");
            engine_.notify_pin_changed();
            urgent_flush_requested_ = true;
            const json payload = {
                {"status", "pin_changed"},
                {"must_change_pin", false},
                {"message", "PIN updated and all previous sessions revoked. Log in again."}
            };
            return HttpResponse::json(200, "OK", payload.dump());
        }
        case security::PinChangeStatus::InvalidCurrentPin:
            return error_json(401, "Unauthorized", "invalid_current_pin", res.error);
        case security::PinChangeStatus::WeakOrInvalidNewPin:
            return error_json(400, "Bad Request", "invalid_new_pin", res.error);
        case security::PinChangeStatus::StorageError:
            return error_json(500, "Internal Server Error", "storage_error", res.error);
    }
    return error_json(500, "Internal Server Error", "internal_error", "Unexpected PIN change state");
}

HttpResponse ApiRouter::handle_get_status() const {
    const UserId active_user = hal_.get_foreground_user();
    const ForegroundApp app = hal_.get_foreground_app();
    const PolicyConfig& policy = engine_.policy();
    const auto installed_apps = hal_.list_installed_apps(false);

    auto resolve_app_title = [&](const TitleId& tid) -> std::string {
        if (tid.empty()) {
            return "";
        }
        for (const auto& installed : installed_apps) {
            if (installed.title_id == tid && !installed.title.empty()) {
                return installed.title;
            }
        }
        return tid;
    };

    bool fetched_logged_in = false;
    std::unordered_map<UserId, std::string> logged_in_names;

    auto resolve_ps4_username = [&](UserId uid) -> std::string {
        if (uid == kInvalidUserId) {
            return "";
        }
        std::string name = hal_.get_user_name(uid);
        if (!name.empty()) {
            return name;
        }
        if (!fetched_logged_in) {
            fetched_logged_in = true;
            for (const auto& info : hal_.list_logged_in_users()) {
                if (!info.username.empty()) {
                    logged_in_names[info.user_id] = info.username;
                }
            }
        }
        const auto it = logged_in_names.find(uid);
        if (it != logged_in_names.end()) {
            return it->second;
        }
        return "";
    };

    const std::string fg_title_name =
        (!app.is_system_shell && !app.title_id.empty()) ? resolve_app_title(app.title_id)
                                                        : app.title_id;

    std::string active_user_name = resolve_ps4_username(active_user);
    if (active_user_name.empty()) {
        const auto pol_it = policy.user_policies.find(active_user);
        if (pol_it != policy.user_policies.end() && !pol_it->second.display_name.empty()) {
            active_user_name = pol_it->second.display_name;
        }
    }

    json users_obj = json::object();
    for (const auto& [uid, st] : engine_.user_states()) {
        json entry = codec::user_state_to_json(st);
        const std::string ps4_name = resolve_ps4_username(uid);
        entry["ps4_username"] = ps4_name;
        entry["app_timer_title"] = resolve_app_title(st.app_timer_title_id);

        const auto pol_it = policy.user_policies.find(uid);
        if (pol_it != policy.user_policies.end()) {
            const UserPolicy& up = pol_it->second;
            entry["display_name"] = !ps4_name.empty() ? ps4_name : up.display_name;
            entry["app_filter_mode"] =
                (up.app_filter_mode == AppFilterMode::Whitelist ||
                 up.default_action == AppPolicyAction::Block)
                    ? "whitelist"
                    : "blacklist";
            entry["outside_schedule"] =
                !GuardEngine::is_within_allowed_schedule(up, engine_.trusted_wall_sec());
            entry["effective_daily_limit_sec"] =
                (up.daily_total_limit_sec > 0) ? (up.daily_total_limit_sec + st.daily_bonus_sec) : 0;
            entry["effective_session_limit_sec"] =
                (up.session_limit_sec > 0) ? (up.session_limit_sec + st.session_bonus_sec) : 0;
        }
        users_obj[std::to_string(uid)] = std::move(entry);
    }

    const json payload = {
        {"version", kDaemonVersion},
        {"dry_run_mode", dry_run_mode_},
        {"system_language", hal_.get_system_language()},
        {"must_change_pin", auth_.must_change_pin()},
        {"kill_switch_active", engine_.is_kill_switch_active()},
        {"clock_tamper_latched", engine_.is_clock_tamper_latched()},
        {"trusted_wall_sec", engine_.trusted_wall_sec()},
        {"active_user_id", active_user},
        {"active_user_name", active_user_name},
        {"is_active_user_admin", policy.admin_user_ids.count(active_user) > 0},
        {"foreground_app", {
            {"app_id", app.app_id},
            {"title_id", app.title_id},
            {"title", fg_title_name},
            {"is_system_shell", app.is_system_shell}
        }},
        {"users", std::move(users_obj)}
    };

    return HttpResponse::json(200, "OK", payload.dump());
}

HttpResponse ApiRouter::handle_get_system_users() const {
    const UserId active_uid = hal_.get_foreground_user();
    const PolicyConfig& policy = engine_.policy();

    std::unordered_map<UserId, SystemUserInfo> by_uid;
    std::vector<UserId> order;

    for (const auto& info : hal_.list_all_users()) {
        if (by_uid.count(info.user_id) == 0) {
            order.push_back(info.user_id);
        }
        by_uid[info.user_id] = info;
    }

    // Ensure any account referenced in policy is also visible even if offline/unscanned.
    auto ensure_uid = [&](UserId uid, const std::string& fallback_name) {
        if (uid == kInvalidUserId || by_uid.count(uid) > 0) {
            return;
        }
        std::string uname = hal_.get_user_name(uid);
        if (uname.empty()) {
            uname = fallback_name;
        }
        by_uid[uid] = SystemUserInfo{uid, uname, false};
        order.push_back(uid);
    };
    for (UserId uid : policy.admin_user_ids) {
        ensure_uid(uid, "");
    }
    for (const auto& [uid, up] : policy.user_policies) {
        ensure_uid(uid, up.display_name);
    }

    json users = json::array();
    for (UserId uid : order) {
        const auto& info = by_uid[uid];
        std::string role = "unassigned";
        if (policy.admin_user_ids.count(uid) > 0) {
            role = "admin";
        } else if (policy.user_policies.count(uid) > 0) {
            role = "managed";
        }
        users.push_back({
            {"user_id", info.user_id},
            {"username", info.username.empty() ? std::to_string(info.user_id) : info.username},
            {"logged_in", info.logged_in},
            {"is_active", info.user_id == active_uid},
            {"role", role}
        });
    }

    const json payload = {
        {"active_user_id", active_uid},
        {"users", std::move(users)}
    };
    return HttpResponse::json(200, "OK", payload.dump());
}

HttpResponse ApiRouter::handle_get_system_apps(const HttpRequest& req) const {
    const bool force_refresh = query_has_flag(req.query, "refresh");
    json apps = json::array();
    for (const auto& app : hal_.list_installed_apps(force_refresh)) {
        apps.push_back({
            {"title_id", app.title_id},
            {"title", app.title},
            {"category", app.category},
            {"is_homebrew", app.is_homebrew}
        });
    }
    const json payload = {
        {"count", apps.size()},
        {"apps", std::move(apps)}
    };
    return HttpResponse::json(200, "OK", payload.dump());
}

HttpResponse ApiRouter::handle_static_asset(const HttpRequest& req) const {
    if (req.method != "GET") {
        return error_json(405, "Method Not Allowed", "method_not_allowed", "Use GET");
    }

    std::string rel_path;
    std::string content_type;
    if (!sanitize_static_path(req.path, rel_path, content_type)) {
        return error_json(403, "Forbidden", "invalid_path", "Path not allowed");
    }

    std::string full_path = www_root_;
    if (!full_path.empty() && full_path.back() == '/') {
        full_path.pop_back();
    }
    full_path += rel_path;

    std::string content;
    if (!hal_.read_file(full_path, content)) {
        return error_json(404, "Not Found", "asset_not_found", "Static asset not found");
    }
    if (content.size() > kMaxStaticAssetBytes) {
        return error_json(500, "Internal Server Error", "asset_too_large", "Asset exceeds size cap");
    }

    HttpResponse resp;
    resp.status_code = 200;
    resp.status_text = "OK";
    resp.headers["Content-Type"] = std::move(content_type);
    resp.body = std::move(content);
    return resp;
}

HttpResponse ApiRouter::handle_system_shutdown() {
    if (!on_shutdown_requested_) {
        return error_json(403, "Forbidden", "shutdown_disabled",
                          "Remote shutdown is disabled in this runtime");
    }
    engine_.record_external_audit(kInvalidUserId, "", AuditEventType::AdminOverrideApplied,
                                  "Clean daemon shutdown requested via control API");
    urgent_flush_requested_ = true;
    on_shutdown_requested_();
    return HttpResponse::json(200, "OK", json{{"status", "shutting_down"}}.dump());
}

HttpResponse ApiRouter::handle_get_policy() const {
    return HttpResponse::json(200, "OK", codec::policy_to_json(engine_.policy()).dump());
}

HttpResponse ApiRouter::handle_put_policy(const HttpRequest& req) {
    json parsed_body;
    try {
        parsed_body = json::parse(req.body);
    } catch (const json::exception&) {
        return error_json(400, "Bad Request", "invalid_json", "Malformed JSON request body");
    }

    PolicyConfig next_policy;
    const StoreResult parse_res = codec::policy_from_json(parsed_body, next_policy);
    if (!parse_res.ok()) {
        return error_json(400, "Bad Request", "invalid_policy", parse_res.error);
    }

    // Persist before swapping live policy so a disk failure never causes silent drift.
    const StoreResult save_res = store_.save_policy(next_policy);
    if (!save_res.ok()) {
        return error_json(500, "Internal Server Error", "storage_error", save_res.error);
    }

    engine_.update_policy(std::move(next_policy), /*notify_changes=*/true);
    engine_.record_external_audit(kInvalidUserId, "", AuditEventType::PolicyUpdated,
                                  "Policy configuration updated via control API");
    urgent_flush_requested_ = true;

    return HttpResponse::json(200, "OK", codec::policy_to_json(engine_.policy()).dump());
}

HttpResponse ApiRouter::handle_grant_bonus(const HttpRequest& req, UserId target_user) {
    if (engine_.policy().user_policies.count(target_user) == 0) {
        return error_json(404, "Not Found", "user_not_found",
                          "No managed user policy exists for user_id " + std::to_string(target_user));
    }

    Seconds extra_sec = 0;
    try {
        const json body = json::parse(req.body);
        if (!body.is_object() || !body.contains("seconds") || !body.at("seconds").is_number_integer()) {
            return error_json(400, "Bad Request", "invalid_request",
                              "JSON body must contain integer field 'seconds'");
        }
        extra_sec = body.at("seconds").get<Seconds>();
    } catch (const json::exception&) {
        return error_json(400, "Bad Request", "invalid_json", "Malformed JSON request body");
    }

    if (extra_sec <= 0 || extra_sec > kMaxSingleBonusSec) {
        return error_json(400, "Bad Request", "invalid_bonus",
                          "Bonus 'seconds' must be between 1 and 86400");
    }

    engine_.grant_bonus_time(target_user, extra_sec, /*notify_user=*/true);
    urgent_flush_requested_ = true;

    const json payload = {
        {"status", "bonus_granted"},
        {"user_id", target_user},
        {"added_sec", extra_sec}
    };
    return HttpResponse::json(200, "OK", payload.dump());
}

HttpResponse ApiRouter::handle_set_lock(const HttpRequest& req, UserId target_user) {
    if (engine_.policy().user_policies.count(target_user) == 0) {
        return error_json(404, "Not Found", "user_not_found",
                          "No managed user policy exists for user_id " + std::to_string(target_user));
    }

    bool locked = false;
    try {
        const json body = json::parse(req.body);
        if (!body.is_object() || !body.contains("locked") || !body.at("locked").is_boolean()) {
            return error_json(400, "Bad Request", "invalid_request",
                              "JSON body must contain boolean field 'locked'");
        }
        locked = body.at("locked").get<bool>();
    } catch (const json::exception&) {
        return error_json(400, "Bad Request", "invalid_json", "Malformed JSON request body");
    }

    engine_.set_manual_lock(target_user, locked, /*notify_user=*/true);
    urgent_flush_requested_ = true;

    const json payload = {
        {"status", locked ? "locked" : "unlocked"},
        {"user_id", target_user},
        {"locked", locked}
    };
    return HttpResponse::json(200, "OK", payload.dump());
}

HttpResponse ApiRouter::handle_set_app_timer(const HttpRequest& req, UserId target_user) {
    if (engine_.policy().user_policies.count(target_user) == 0) {
        return error_json(404, "Not Found", "user_not_found",
                          "No managed user policy exists for user_id " + std::to_string(target_user));
    }

    Seconds duration_sec = 0;
    TitleId title_id;
    bool cancel = false;
    try {
        const json body = json::parse(req.body);
        if (!body.is_object()) {
            return error_json(400, "Bad Request", "invalid_request",
                              "JSON body must be an object");
        }
        cancel = body.value("cancel", false);
        if (!cancel) {
            if (!body.contains("seconds") || !body.at("seconds").is_number_integer()) {
                return error_json(400, "Bad Request", "invalid_request",
                                  "JSON body must contain integer field 'seconds'");
            }
            duration_sec = body.at("seconds").get<Seconds>();
        }
        if (body.contains("title_id") && body.at("title_id").is_string()) {
            title_id = body.at("title_id").get<std::string>();
        }
    } catch (const json::exception&) {
        return error_json(400, "Bad Request", "invalid_json", "Malformed JSON request body");
    }

    if (cancel || duration_sec == 0) {
        engine_.set_app_timer(target_user, "", 0, /*notify_user=*/true);
        urgent_flush_requested_ = true;
        return HttpResponse::json(
            200, "OK",
            json{{"status", "app_timer_cancelled"}, {"user_id", target_user}}.dump());
    }

    if (duration_sec < 0 || duration_sec > kMaxSingleBonusSec) {
        return error_json(400, "Bad Request", "invalid_timer",
                          "Timer 'seconds' must be between 0 and 86400");
    }

    if (title_id.empty()) {
        const ForegroundApp fg = hal_.get_foreground_app();
        if (!fg.is_system_shell && fg.app_id > 0 && !fg.title_id.empty()) {
            title_id = fg.title_id;
        }
    }
    if (title_id.empty()) {
        return error_json(400, "Bad Request", "no_active_app",
                          "No foreground application is running and no title_id was provided");
    }

    engine_.set_app_timer(target_user, title_id, duration_sec, /*notify_user=*/true);
    urgent_flush_requested_ = true;

    const json payload = {
        {"status", "app_timer_set"},
        {"user_id", target_user},
        {"title_id", title_id},
        {"seconds", duration_sec}
    };
    return HttpResponse::json(200, "OK", payload.dump());
}

HttpResponse ApiRouter::handle_set_lock_timer(const HttpRequest& req, UserId target_user) {
    if (engine_.policy().user_policies.count(target_user) == 0) {
        return error_json(404, "Not Found", "user_not_found",
                          "No managed user policy exists for user_id " + std::to_string(target_user));
    }

    Seconds delay_sec = 0;
    bool cancel = false;
    try {
        const json body = json::parse(req.body);
        if (!body.is_object()) {
            return error_json(400, "Bad Request", "invalid_request",
                              "JSON body must be an object");
        }
        cancel = body.value("cancel", false);
        if (!cancel) {
            if (!body.contains("seconds") || !body.at("seconds").is_number_integer()) {
                return error_json(400, "Bad Request", "invalid_request",
                                  "JSON body must contain integer field 'seconds'");
            }
            delay_sec = body.at("seconds").get<Seconds>();
        }
    } catch (const json::exception&) {
        return error_json(400, "Bad Request", "invalid_json", "Malformed JSON request body");
    }

    if (cancel || delay_sec == 0) {
        engine_.set_scheduled_lock(target_user, 0, /*notify_user=*/true);
        urgent_flush_requested_ = true;
        return HttpResponse::json(
            200, "OK",
            json{{"status", "lock_timer_cancelled"}, {"user_id", target_user}}.dump());
    }

    if (delay_sec < 0 || delay_sec > kMaxSingleBonusSec) {
        return error_json(400, "Bad Request", "invalid_timer",
                          "Lock timer 'seconds' must be between 0 and 86400");
    }

    engine_.set_scheduled_lock(target_user, delay_sec, /*notify_user=*/true);
    urgent_flush_requested_ = true;

    const json payload = {
        {"status", "lock_timer_set"},
        {"user_id", target_user},
        {"seconds", delay_sec}
    };
    return HttpResponse::json(200, "OK", payload.dump());
}

HttpResponse ApiRouter::handle_terminate_app() {
    const bool terminated = engine_.terminate_foreground_app_by_admin();
    if (terminated) {
        urgent_flush_requested_ = true;
    }

    const json payload = {
        {"terminated", terminated},
        {"message", terminated ? "Foreground application terminated"
                               : "No foreground application is currently running"}
    };
    return HttpResponse::json(200, "OK", payload.dump());
}

HttpResponse ApiRouter::handle_time_sync(const HttpRequest& req) {
    Seconds unix_sec = 0;
    try {
        const json body = json::parse(req.body);
        if (!body.is_object() || !body.contains("unix_sec") || !body.at("unix_sec").is_number_integer()) {
            return error_json(400, "Bad Request", "invalid_request",
                              "JSON body must contain integer field 'unix_sec'");
        }
        unix_sec = body.at("unix_sec").get<Seconds>();
    } catch (const json::exception&) {
        return error_json(400, "Bad Request", "invalid_json", "Malformed JSON request body");
    }

    if (unix_sec < kMinAuthoritativeWallSec) {
        return error_json(400, "Bad Request", "invalid_timestamp",
                          "unix_sec must be a valid epoch timestamp (>= 1577836800)");
    }

    engine_.sync_authoritative_time(unix_sec);
    engine_.record_external_audit(kInvalidUserId, "", AuditEventType::AdminOverrideApplied,
                                  "Authoritative wall clock synced from control plane");
    urgent_flush_requested_ = true;

    const json payload = {
        {"status", "synced"},
        {"trusted_wall_sec", engine_.trusted_wall_sec()},
        {"clock_tamper_latched", engine_.is_clock_tamper_latched()}
    };
    return HttpResponse::json(200, "OK", payload.dump());
}

HttpResponse ApiRouter::handle_test_notification(const HttpRequest& req) {
    std::optional<NotificationLang> override_lang;
    if (!req.body.empty()) {
        try {
            const json body = json::parse(req.body);
            if (body.is_object() && body.contains("language") && body.at("language").is_string()) {
                const std::string l = body.at("language").get<std::string>();
                if (l == "auto") {
                    override_lang = NotificationLang::Auto;
                } else if (l == "ar") {
                    override_lang = NotificationLang::Ar;
                } else if (l == "en") {
                    override_lang = NotificationLang::En;
                } else {
                    return error_json(400, "Bad Request", "invalid_language",
                                      "language must be 'auto', 'ar', or 'en'");
                }
            }
        } catch (const json::exception&) {
            return error_json(400, "Bad Request", "invalid_json", "Malformed JSON request body");
        }
    }

    const auto [lang_str, msg] = engine_.send_test_notification(override_lang);
    const json payload = {
        {"status", "sent"},
        {"language", lang_str},
        {"system_language", hal_.get_system_language()},
        {"message", msg}
    };
    return HttpResponse::json(200, "OK", payload.dump());
}

HttpResponse ApiRouter::handle_get_audit(const HttpRequest& req) const {
    const auto& log = engine_.audit_log();
    const std::size_t limit = parse_audit_limit(req.query);
    const std::size_t start_idx = (log.size() > limit) ? (log.size() - limit) : 0;

    json events = json::array();
    for (std::size_t i = start_idx; i < log.size(); ++i) {
        events.push_back(codec::audit_event_to_json(log[i]));
    }

    const json payload = {
        {"total", log.size()},
        {"returned", events.size()},
        {"events", std::move(events)}
    };
    return HttpResponse::json(200, "OK", payload.dump());
}

HttpResponse ApiRouter::error_json(int code,
                                   const std::string& reason,
                                   const std::string& error_code,
                                   const std::string& message) {
    const json payload = {
        {"error", error_code},
        {"message", message}
    };
    return HttpResponse::json(code, reason, payload.dump());
}

std::string ApiRouter::extract_bearer_token(const HttpRequest& req) {
    const std::string auth_header = req.get_header("authorization");
    static constexpr const char* kPrefix = "Bearer ";
    if (!starts_with(auth_header, kPrefix)) {
        return "";
    }
    return auth_header.substr(7);
}

bool ApiRouter::parse_user_action_route(const std::string& path,
                                        UserId& out_user_id,
                                        std::string& out_action) {
    static constexpr const char* kPrefix = "/api/v1/users/";
    if (!starts_with(path, kPrefix)) {
        return false;
    }

    const std::string rest = path.substr(14);
    const std::size_t slash = rest.find('/');
    if (slash == std::string::npos || slash == 0 || slash + 1 >= rest.size()) {
        return false;
    }

    const std::string id_str = rest.substr(0, slash);
    const std::string action = rest.substr(slash + 1);
    if (action != "bonus" && action != "lock" &&
        action != "app-timer" && action != "lock-timer") {
        return false;
    }

    try {
        std::size_t consumed = 0;
        const long long parsed = std::stoll(id_str, &consumed, 10);
        if (consumed != id_str.size() ||
            parsed < std::numeric_limits<UserId>::min() ||
            parsed > std::numeric_limits<UserId>::max()) {
            return false;
        }
        out_user_id = static_cast<UserId>(parsed);
        out_action = action;
        return true;
    } catch (...) {
        return false;
    }
}

std::size_t ApiRouter::parse_audit_limit(const std::string& query) {
    if (query.empty()) {
        return kDefaultAuditLimit;
    }

    std::size_t pos = 0;
    while (pos < query.size()) {
        const std::size_t amp = query.find('&', pos);
        const std::string pair =
            (amp == std::string::npos) ? query.substr(pos) : query.substr(pos, amp - pos);

        if (starts_with(pair, "limit=")) {
            const std::string val = pair.substr(6);
            try {
                std::size_t consumed = 0;
                const unsigned long parsed = std::stoul(val, &consumed, 10);
                if (consumed == val.size() && parsed > 0) {
                    return std::min<std::size_t>(static_cast<std::size_t>(parsed), kMaxAuditEvents);
                }
            } catch (...) {
                return kDefaultAuditLimit;
            }
        }

        if (amp == std::string::npos) {
            break;
        }
        pos = amp + 1;
    }
    return kDefaultAuditLimit;
}

bool ApiRouter::query_has_flag(const std::string& query, const std::string& key) {
    if (query.empty()) {
        return false;
    }
    const std::string prefix = key + "=";
    std::size_t pos = 0;
    while (pos < query.size()) {
        const std::size_t amp = query.find('&', pos);
        const std::string pair =
            (amp == std::string::npos) ? query.substr(pos) : query.substr(pos, amp - pos);
        if (pair == key || pair == (prefix + "1") || pair == (prefix + "true")) {
            return true;
        }
        if (amp == std::string::npos) {
            break;
        }
        pos = amp + 1;
    }
    return false;
}

bool ApiRouter::sanitize_static_path(const std::string& req_path,
                                     std::string& out_rel_path,
                                     std::string& out_content_type) {
    std::string path = (req_path.empty() || req_path == "/") ? "/index.html" : req_path;
    if (path.size() > kMaxStaticPathLen || path[0] != '/') {
        return false;
    }
    if (path.find("..") != std::string::npos || path.find("//") != std::string::npos) {
        return false;
    }

    for (char ch : path) {
        const unsigned char u = static_cast<unsigned char>(ch);
        const bool ok = (u >= 'a' && u <= 'z') || (u >= 'A' && u <= 'Z') ||
                        (u >= '0' && u <= '9') || ch == '/' || ch == '.' ||
                        ch == '-' || ch == '_';
        if (!ok) {
            return false;
        }
    }

    const std::size_t dot = path.find_last_of('.');
    if (dot == std::string::npos || dot + 1 >= path.size()) {
        return false;
    }
    const std::string ext = path.substr(dot);
    if (ext == ".html") {
        out_content_type = "text/html; charset=utf-8";
    } else if (ext == ".css") {
        out_content_type = "text/css; charset=utf-8";
    } else if (ext == ".js") {
        out_content_type = "application/javascript; charset=utf-8";
    } else if (ext == ".json" || ext == ".webmanifest") {
        out_content_type = "application/manifest+json; charset=utf-8";
    } else if (ext == ".svg") {
        out_content_type = "image/svg+xml";
    } else if (ext == ".png") {
        out_content_type = "image/png";
    } else if (ext == ".ico") {
        out_content_type = "image/x-icon";
    } else {
        return false;
    }

    out_rel_path = std::move(path);
    return true;
}

}  // namespace ps4guard::api