#pragma once

#include <functional>
#include <string>

#include "ps4guard/api/http_types.hpp"
#include "ps4guard/engine/guard_engine.hpp"
#include "ps4guard/hal/system_hal.hpp"
#include "ps4guard/security/auth_manager.hpp"
#include "ps4guard/storage/state_store.hpp"

namespace ps4guard::api {

inline constexpr const char* kDaemonVersion = "1.0.0";

// Transport-agnostic REST/JSON router for /api/v1/* endpoints.
// Decoupled from sockets so both the LAN HttpServer and a future encrypted Internet Relay
// can dispatch requests through the exact same authentication and validation boundary.
class ApiRouter {
public:
    ApiRouter(ISystemHal& hal,
              GuardEngine& engine,
              StateStore& store,
              security::AuthManager& auth,
              bool dry_run_mode = false,
              std::function<void()> on_shutdown_requested = {},
              std::string www_root = {});

    HttpResponse handle(const HttpRequest& req);

    // Returns true once if any handled request produced a critical state/audit mutation
    // that should be flushed to disk immediately rather than waiting for the 30s timer.
    bool consume_urgent_flush_flag();

private:
    bool is_setup_required() const;
    HttpResponse handle_auth_status() const;
    HttpResponse handle_setup_users() const;
    HttpResponse handle_setup_complete(const HttpRequest& req, Seconds mono_now_sec);
    HttpResponse handle_login(const HttpRequest& req, Seconds mono_now_sec);
    HttpResponse handle_logout(const std::string& token);
    HttpResponse handle_change_pin(const HttpRequest& req);
    HttpResponse handle_get_status() const;
    HttpResponse handle_get_system_users() const;
    HttpResponse handle_get_system_apps(const HttpRequest& req) const;
    HttpResponse handle_static_asset(const HttpRequest& req) const;
    HttpResponse handle_system_shutdown();
    HttpResponse handle_get_policy() const;
    HttpResponse handle_put_policy(const HttpRequest& req);
    HttpResponse handle_grant_bonus(const HttpRequest& req, UserId target_user);
    HttpResponse handle_set_lock(const HttpRequest& req, UserId target_user);
    HttpResponse handle_set_app_timer(const HttpRequest& req, UserId target_user);
    HttpResponse handle_set_lock_timer(const HttpRequest& req, UserId target_user);
    HttpResponse handle_terminate_app();
    HttpResponse handle_time_sync(const HttpRequest& req);
    HttpResponse handle_test_notification(const HttpRequest& req);
    HttpResponse handle_get_audit(const HttpRequest& req) const;

    static HttpResponse error_json(int code,
                                   const std::string& reason,
                                   const std::string& error_code,
                                   const std::string& message);
    static std::string extract_bearer_token(const HttpRequest& req);
    static bool parse_user_action_route(const std::string& path,
                                        UserId& out_user_id,
                                        std::string& out_action);
    static std::size_t parse_audit_limit(const std::string& query);
    static bool query_has_flag(const std::string& query, const std::string& key);
    static bool sanitize_static_path(const std::string& req_path,
                                     std::string& out_rel_path,
                                     std::string& out_content_type);

    ISystemHal& hal_;
    GuardEngine& engine_;
    StateStore& store_;
    security::AuthManager& auth_;
    bool dry_run_mode_ = false;
    std::function<void()> on_shutdown_requested_;
    std::string www_root_;
    bool urgent_flush_requested_ = false;
};

}  // namespace ps4guard::api