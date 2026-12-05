#include <arpa/inet.h>
#include <atomic>
#include <chrono>
#include <functional>
#include <iostream>
#include <netinet/in.h>
#include <nlohmann/json.hpp>
#include <stdexcept>
#include <string>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>
#include <vector>

#include "mock_hal.hpp"
#include "ps4guard/api/api_router.hpp"
#include "ps4guard/api/http_server.hpp"
#include "ps4guard/security/auth_manager.hpp"

namespace {

using namespace ps4guard;
using namespace ps4guard::api;
using namespace ps4guard::security;
using nlohmann::json;
using ps4guard::testing::MockSystemHal;

void expect_true(bool cond, const std::string& msg) {
    if (!cond) {
        throw std::runtime_error("Assertion failed: " + msg);
    }
}

PolicyConfig build_policy() {
    PolicyConfig cfg;
    cfg.admin_user_ids.insert(100);

    UserPolicy child;
    child.user_id = 200;
    child.display_name = "Child";
    child.default_action = AppPolicyAction::Allow;
    child.daily_total_limit_sec = 7200;
    child.session_limit_sec = 3600;
    child.cooldown_duration_sec = 1800;
    child.warning_thresholds_sec = {300, 60};
    child.app_rules["NPXS20102"] = AppRule{AppPolicyAction::Block, 0};
    cfg.user_policies[200] = child;
    return cfg;
}

struct TestHarness {
    MockSystemHal hal;
    StateStore store;
    MonocypherCryptoProvider crypto;
    AuthManager auth;
    GuardEngine engine;
    ApiRouter router;

    TestHarness()
        : store(hal, "/data/ps4guard/policy.json", "/data/ps4guard/state.json"),
          auth(hal, crypto, "/data/ps4guard/auth.json", Argon2Params{64, 1, 1}),
          engine(hal, build_policy()),
          router(hal, engine, store, auth) {
        expect_true(auth.initialize(), "AuthManager init");
        hal.active_user = 200;
        hal.launch_app(15, "CUSA05000");
        engine.tick();
    }

    HttpRequest make_req(const std::string& method,
                         const std::string& path,
                         const std::string& token = "",
                         const std::string& body = "",
                         const std::string& query = "") {
        HttpRequest req;
        req.method = method;
        req.path = path;
        req.query = query;
        req.body = body;
        if (!token.empty()) {
            req.headers["authorization"] = "Bearer " + token;
        }
        return req;
    }

    std::string login_as(const std::string& pin) {
        const HttpResponse r = router.handle(
            make_req("POST", "/api/v1/auth/login", "", json{{"pin", pin}}.dump()));
        expect_true(r.status_code == 200, "Expected login 200");
        return json::parse(r.body).at("token").get<std::string>();
    }
};

void test_health_is_public_and_protected_routes_require_bearer() {
    TestHarness h;

    const HttpResponse health = h.router.handle(h.make_req("GET", "/api/v1/health"));
    expect_true(health.status_code == 200, "Health must be public");
    expect_true(json::parse(health.body).at("service") == "ps4guard", "Service name matches");

    const HttpResponse unauth_status = h.router.handle(h.make_req("GET", "/api/v1/status"));
    expect_true(unauth_status.status_code == 401, "Status requires bearer token");

    const HttpResponse bad_token = h.router.handle(h.make_req("GET", "/api/v1/status", "bogus"));
    expect_true(bad_token.status_code == 401, "Bogus bearer token must fail with 401");
}

void test_default_pin_1234_enforces_403_until_rotated() {
    TestHarness h;

    const HttpResponse login_resp = h.router.handle(
        h.make_req("POST", "/api/v1/auth/login", "", R"({"pin":"1234"})"));
    expect_true(login_resp.status_code == 200, "Bootstrap 1234 login succeeds");
    const json login_json = json::parse(login_resp.body);
    expect_true(login_json.at("must_change_pin").get<bool>(), "must_change_pin must be true");
    const std::string token = login_json.at("token").get<std::string>();

    // Read-only routes succeed before rotation.
    expect_true(h.router.handle(h.make_req("GET", "/api/v1/status", token)).status_code == 200,
                "Status allowed before PIN rotation");
    expect_true(h.router.handle(h.make_req("GET", "/api/v1/policy", token)).status_code == 200,
                "Policy read allowed before PIN rotation");

    // Mutating routes MUST return 403 pin_change_required.
    const HttpResponse locked_bonus = h.router.handle(
        h.make_req("POST", "/api/v1/users/200/bonus", token, R"({"seconds":600})"));
    expect_true(locked_bonus.status_code == 403, "Bonus blocked with 403 before PIN rotation");
    expect_true(json::parse(locked_bonus.body).at("error") == "pin_change_required",
                "Expected pin_change_required error code");

    const HttpResponse locked_term =
        h.router.handle(h.make_req("POST", "/api/v1/apps/terminate", token));
    expect_true(locked_term.status_code == 403, "Terminate blocked with 403 before PIN rotation");

    // Rotate PIN -> old token revoked, new login unlocks controls.
    const HttpResponse rotate = h.router.handle(
        h.make_req("POST", "/api/v1/auth/pin", token,
                   R"({"current_pin":"1234","new_pin":"741852"})"));
    expect_true(rotate.status_code == 200, "PIN rotation must succeed");
    expect_true(h.router.consume_urgent_flush_flag(), "PIN rotation must trigger urgent flush");

    expect_true(h.router.handle(h.make_req("GET", "/api/v1/status", token)).status_code == 401,
                "Old session must be revoked after PIN change");

    const std::string new_token = h.login_as("741852");
    const HttpResponse unlocked_bonus = h.router.handle(
        h.make_req("POST", "/api/v1/users/200/bonus", new_token, R"({"seconds":600})"));
    expect_true(unlocked_bonus.status_code == 200, "Bonus unlocked after PIN rotation");
}

void test_brute_force_returns_429_and_audits_event() {
    TestHarness h;

    for (int i = 0; i < kMaxFailedAttempts - 1; ++i) {
        h.hal.advance_normal(1);
        const HttpResponse r = h.router.handle(
            h.make_req("POST", "/api/v1/auth/login", "", R"({"pin":"0000"})"));
        expect_true(r.status_code == 401, "Failed login returns 401");
    }

    h.hal.advance_normal(1);
    const HttpResponse locked = h.router.handle(
        h.make_req("POST", "/api/v1/auth/login", "", R"({"pin":"0000"})"));
    expect_true(locked.status_code == 429, "5th failure returns 429 Too Many Requests");
    expect_true(locked.headers.count("Retry-After") == 1, "Retry-After header must be present");
    expect_true(h.router.consume_urgent_flush_flag(), "Lockout must request urgent flush");

    bool found_audit = false;
    for (const auto& ev : h.engine.audit_log()) {
        if (ev.type == AuditEventType::AuthLockoutTriggered) {
            found_audit = true;
            break;
        }
    }
    expect_true(found_audit, "AuthLockoutTriggered must be recorded in audit log");
}

void test_policy_update_controls_and_audit_endpoints() {
    TestHarness h;
    const std::string initial_token = h.login_as("1234");
    expect_true(h.router.handle(
                    h.make_req("POST", "/api/v1/auth/pin", initial_token,
                               R"({"current_pin":"1234","new_pin":"998877"})"))
                    .status_code == 200,
                "Rotate PIN");
    (void)h.router.consume_urgent_flush_flag();

    const std::string token = h.login_as("998877");

    // 1. PUT /policy with invalid negative limit -> 400.
    const HttpResponse bad_pol = h.router.handle(
        h.make_req("PUT", "/api/v1/policy", token,
                   R"({"schema_version":1,"admin_user_ids":[100],"user_policies":{"200":{"default_action":"allow","daily_total_limit_sec":-5,"session_limit_sec":3600,"cooldown_duration_sec":1800}}})"));
    expect_true(bad_pol.status_code == 400, "Negative limit must fail validation with 400");

    // 2. Valid PUT /policy -> 200 and persisted.
    json updated = json::parse(h.router.handle(h.make_req("GET", "/api/v1/policy", token)).body);
    updated["user_policies"]["200"]["app_rules"]["CUSA18201"] = {
        {"action", "block"},
        {"daily_limit_sec", 0}
    };
    const HttpResponse put_ok =
        h.router.handle(h.make_req("PUT", "/api/v1/policy", token, updated.dump()));
    expect_true(put_ok.status_code == 200, "Valid policy update must return 200");
    expect_true(h.engine.policy().user_policies.at(200).app_rules.count("CUSA18201") == 1,
                "Live engine policy updated");

    // 3. Manual lock & remote terminate.
    const HttpResponse lock_ok = h.router.handle(
        h.make_req("POST", "/api/v1/users/200/lock", token, R"({"locked":true})"));
    expect_true(lock_ok.status_code == 200, "Manual lock succeeds");
    expect_true(h.engine.user_states().at(200).manual_lock_active, "Manual lock state active");

    const HttpResponse term_ok =
        h.router.handle(h.make_req("POST", "/api/v1/apps/terminate", token));
    expect_true(term_ok.status_code == 200 && json::parse(term_ok.body).at("terminated").get<bool>(),
                "Remote terminate closes active app");
    expect_true(h.hal.active_app.is_system_shell, "HAL returned to Home Screen");

    // 4. Time sync & audit query with limit.
    const HttpResponse sync_ok = h.router.handle(
        h.make_req("POST", "/api/v1/time/sync", token, R"({"unix_sec":1764700000})"));
    expect_true(sync_ok.status_code == 200, "Time sync succeeds");
    expect_true(h.engine.trusted_wall_sec() == 1764700000, "Trusted wall clock updated");

    const HttpResponse audit_ok =
        h.router.handle(h.make_req("GET", "/api/v1/audit", token, "", "limit=2"));
    expect_true(audit_ok.status_code == 200, "Audit endpoint succeeds");
    expect_true(json::parse(audit_ok.body).at("returned").get<std::size_t>() == 2,
                "Audit limit query parameter respected");
}

std::string send_raw_tcp(std::uint16_t port, const std::vector<std::string>& chunks) {
    const int fd = ::socket(AF_INET, SOCK_STREAM, 0);
    expect_true(fd >= 0, "Client socket creation");

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    expect_true(::inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr) == 1, "inet_pton");
    expect_true(::connect(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == 0,
                "TCP connect to loopback server");

    for (std::size_t i = 0; i < chunks.size(); ++i) {
        std::size_t sent = 0;
        while (sent < chunks[i].size()) {
            const ssize_t n =
                ::send(fd, chunks[i].data() + sent, chunks[i].size() - sent, 0);
            expect_true(n > 0, "TCP send chunk");
            sent += static_cast<std::size_t>(n);
        }
        if (i + 1 < chunks.size()) {
            std::this_thread::sleep_for(std::chrono::milliseconds(15));
        }
    }

    std::string response;
    char buf[2048];
    while (true) {
        const ssize_t n = ::recv(fd, buf, sizeof(buf), 0);
        if (n <= 0) {
            break;
        }
        response.append(buf, static_cast<std::size_t>(n));
    }
    (void)::close(fd);
    return response;
}

void test_http_server_fragmented_tcp_cors_and_payload_limit() {
    TestHarness h;
    HttpServer server;
    expect_true(server.start("127.0.0.1", 0), "Start loopback HTTP server on ephemeral port");
    const std::uint16_t port = server.bound_port();
    expect_true(port > 0, "Ephemeral port assigned");

    std::atomic<bool> done{false};
    std::string resp_login;
    std::string resp_options;
    std::string resp_oversize;

    std::thread client_thread([&]() {
        // 1. Fragmented POST login split across two TCP packets.
        const std::string body = R"({"pin":"1234"})";
        const std::string part1 =
            "POST /api/v1/auth/login HTTP/1.1\r\n"
            "Host: 127.0.0.1\r\n"
            "Content-Type: application/json\r\n"
            "Content-Length: " + std::to_string(body.size()) + "\r\n\r\n" + body.substr(0, 6);
        const std::string part2 = body.substr(6);
        resp_login = send_raw_tcp(port, {part1, part2});

        // 2. CORS preflight OPTIONS request.
        resp_options = send_raw_tcp(
            port,
            {"OPTIONS /api/v1/status HTTP/1.1\r\nHost: 127.0.0.1\r\n\r\n"});

        // 3. Oversized request (> 64 KB) must be rejected with 413.
        const std::string huge_body(70000, 'A');
        const std::string huge_req =
            "POST /api/v1/auth/login HTTP/1.1\r\n"
            "Host: 127.0.0.1\r\n"
            "Content-Length: " + std::to_string(huge_body.size()) + "\r\n\r\n" + huge_body;
        resp_oversize = send_raw_tcp(port, {huge_req});

        done.store(true, std::memory_order_release);
    });

    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (!done.load(std::memory_order_acquire) &&
           std::chrono::steady_clock::now() < deadline) {
        server.step(20, h.hal.read_clocks().monotonic_sec,
                    [&](const HttpRequest& req) { return h.router.handle(req); });
    }

    client_thread.join();
    server.stop();

    expect_true(done.load(), "TCP integration client must complete before deadline");
    expect_true(resp_login.find("HTTP/1.1 200 OK") == 0, "Fragmented login returns 200 OK");
    expect_true(resp_login.find("Access-Control-Allow-Origin: *") != std::string::npos,
                "CORS header present on API response");
    expect_true(resp_login.find("\"must_change_pin\":true") != std::string::npos,
                "JSON payload includes must_change_pin=true");

    expect_true(resp_options.find("HTTP/1.1 204 No Content") == 0,
                "OPTIONS preflight returns 204");
    expect_true(resp_oversize.find("HTTP/1.1 413 Payload Too Large") == 0,
                "Request over 64 KB rejected with 413");
}

void test_system_users_and_clean_shutdown_endpoints() {
    TestHarness h;
    bool shutdown_called = false;
    ApiRouter router_with_shutdown(
        h.hal, h.engine, h.store, h.auth, true, [&]() { shutdown_called = true; });

    const std::string token = h.login_as("1234");

    const HttpResponse status_resp =
        router_with_shutdown.handle(h.make_req("GET", "/api/v1/status", token));
    expect_true(status_resp.status_code == 200, "Status returns 200");
    expect_true(json::parse(status_resp.body).at("dry_run_mode").get<bool>(),
                "dry_run_mode flag exposed in status");

    const HttpResponse users_resp =
        router_with_shutdown.handle(h.make_req("GET", "/api/v1/system/users", token));
    expect_true(users_resp.status_code == 200, "System users returns 200");
    expect_true(json::parse(users_resp.body).at("active_user_id").get<UserId>() == 200,
                "Active user reported in system/users");

    const HttpResponse sd_resp =
        router_with_shutdown.handle(h.make_req("POST", "/api/v1/system/shutdown", token));
    expect_true(sd_resp.status_code == 200, "Authenticated shutdown returns 200");
    expect_true(shutdown_called, "Shutdown callback invoked");
    expect_true(router_with_shutdown.consume_urgent_flush_flag(),
                "Shutdown triggers urgent state flush");
}

void test_system_apps_endpoint_and_static_pwa_with_traversal_protection() {
    TestHarness h;
    h.hal.installed_apps = {
        InstalledAppInfo{"CUSA00265", "Minecraft", "gp", false},
        InstalledAppInfo{"ITEM00001", "Itemzflow Game Manager", "gde", true},
    };
    h.hal.launch_app(55, "CUSA00265");
    h.hal.virtual_fs["/data/ps4guard/www/index.html"] = "<!doctype html><title>PS4Guard</title>";
    h.hal.virtual_fs["/data/ps4guard/www/app.js"] = "console.log('ok');";
    h.hal.virtual_fs["/data/ps4guard/auth.json"] = R"({"secret":"do_not_expose"})";

    ApiRouter router(h.hal, h.engine, h.store, h.auth, false, {}, "/data/ps4guard/www");

    // 1. Static PWA assets served publicly without Bearer token.
    const HttpResponse root_resp = router.handle(h.make_req("GET", "/"));
    expect_true(root_resp.status_code == 200, "Root / serves index.html");
    expect_true(root_resp.headers.at("Content-Type").find("text/html") == 0,
                "index.html Content-Type is text/html");
    expect_true(root_resp.body.find("PS4Guard") != std::string::npos, "index.html body matches");

    const HttpResponse js_resp = router.handle(h.make_req("GET", "/app.js"));
    expect_true(js_resp.status_code == 200 &&
                    js_resp.headers.at("Content-Type").find("application/javascript") == 0,
                "app.js served with application/javascript");

    // 2. Path traversal and disallowed extensions MUST be blocked with 403.
    expect_true(router.handle(h.make_req("GET", "/../auth.json")).status_code == 403,
                "Parent traversal blocked with 403");
    expect_true(router.handle(h.make_req("GET", "/%2e%2e/auth.json")).status_code == 403,
                "URL-encoded traversal blocked with 403");
    expect_true(router.handle(h.make_req("GET", "/notes.txt")).status_code == 403,
                "Non-whitelisted extension blocked with 403");
    expect_true(router.handle(h.make_req("GET", "/missing.html")).status_code == 404,
                "Missing valid asset returns 404");

    // 3. /api/v1/system/apps requires auth and returns installed apps.
    expect_true(router.handle(h.make_req("GET", "/api/v1/system/apps")).status_code == 401,
                "/api/v1/system/apps must require Bearer token");

    const std::string token = h.login_as("1234");
    const HttpResponse apps_resp =
        router.handle(h.make_req("GET", "/api/v1/system/apps", token, "", "refresh=1"));
    expect_true(apps_resp.status_code == 200, "/api/v1/system/apps returns 200");
    const json apps_json = json::parse(apps_resp.body);
    expect_true(apps_json.at("count").get<std::size_t>() == 2, "Returns 2 installed apps");
    expect_true(apps_json.at("apps")[0].at("title") == "Minecraft", "Game title included");
    expect_true(apps_json.at("apps")[1].at("is_homebrew").get<bool>() == true,
                "Homebrew flag included");

    // 4. /api/v1/status includes resolved foreground_app.title.
    const HttpResponse status_resp = router.handle(h.make_req("GET", "/api/v1/status", token));
    expect_true(status_resp.status_code == 200, "Status returns 200");
    const json status_json = json::parse(status_resp.body);
    expect_true(status_json.at("foreground_app").at("title") == "Minecraft",
                "Foreground app display title resolved from installed apps cache");
}

void test_quick_timers_real_usernames_and_fulltime_policy_api() {
    TestHarness h;
    h.hal.user_names[100] = "ParentAdmin";
    h.hal.user_names[200] = "PlayerTwo";
    h.hal.installed_apps = {
        InstalledAppInfo{"CUSA00265", "Minecraft", "gp", false},
    };
    h.hal.active_user = 200;
    h.hal.launch_app(77, "CUSA00265");

    const std::string boot_token = h.login_as("1234");
    expect_true(h.router
                    .handle(h.make_req("POST", "/api/v1/auth/pin", boot_token,
                                       R"({"current_pin":"1234","new_pin":"987654"})"))
                    .status_code == 200,
                "Rotate PIN succeeds");
    const std::string token = h.login_as("987654");

    // 1. PUT /api/v1/policy accepts 00:00->00:00 (allowed_start_min=0, allowed_end_min=0).
    json pol = json::parse(h.router.handle(h.make_req("GET", "/api/v1/policy", token)).body);
    pol["user_policies"]["200"]["schedule_enabled"] = true;
    pol["user_policies"]["200"]["allowed_start_min"] = 0;
    pol["user_policies"]["200"]["allowed_end_min"] = 0;
    const HttpResponse put_resp =
        h.router.handle(h.make_req("PUT", "/api/v1/policy", token, pol.dump()));
    expect_true(put_resp.status_code == 200, "PUT policy accepts 00:00->00:00 Full-Time window");

    // 2. Set current app timer (auto-detecting foreground app CUSA00265).
    const HttpResponse at_resp = h.router.handle(
        h.make_req("POST", "/api/v1/users/200/app-timer", token, R"({"seconds":900})"));
    expect_true(at_resp.status_code == 200, "POST app-timer returns 200");
    const json at_json = json::parse(at_resp.body);
    expect_true(at_json.at("title_id") == "CUSA00265", "Auto-detected foreground title_id");

    // 3. Set scheduled lock timer.
    const HttpResponse lt_resp = h.router.handle(
        h.make_req("POST", "/api/v1/users/200/lock-timer", token, R"({"seconds":1800})"));
    expect_true(lt_resp.status_code == 200, "POST lock-timer returns 200");

    // 4. Verify /api/v1/status returns real PS4 usernames and active timers.
    const HttpResponse st_resp = h.router.handle(h.make_req("GET", "/api/v1/status", token));
    expect_true(st_resp.status_code == 200, "Status returns 200");
    const json st = json::parse(st_resp.body);
    expect_true(st.at("active_user_name") == "PlayerTwo", "active_user_name returns real PS4 name");
    const json& u200 = st.at("users").at("200");
    expect_true(u200.at("ps4_username") == "PlayerTwo" && u200.at("display_name") == "PlayerTwo",
                "User ps4_username and display_name prefer real SceUserService name");
    expect_true(u200.at("outside_schedule").get<bool>() == false,
                "00:00->00:00 reports outside_schedule=false");
    expect_true(u200.at("app_timer_title_id") == "CUSA00265" &&
                    u200.at("app_timer_title") == "Minecraft" &&
                    u200.at("app_timer_remaining_sec").get<Seconds>() == 900,
                "Status reports active app timer with resolved title");
    expect_true(u200.at("scheduled_lock_remaining_sec").get<Seconds>() == 1800,
                "Status reports active scheduled lock timer");

    // 5. Cancel both timers.
    expect_true(h.router.handle(h.make_req("POST", "/api/v1/users/200/app-timer", token, R"({"seconds":0})"))
                    .status_code == 200,
                "Cancel app-timer returns 200");
    expect_true(h.router.handle(h.make_req("POST", "/api/v1/users/200/lock-timer", token, R"({"cancel":true})"))
                    .status_code == 200,
                "Cancel lock-timer returns 200");
    const json st2 = json::parse(h.router.handle(h.make_req("GET", "/api/v1/status", token)).body);
    expect_true(st2.at("users").at("200").at("app_timer_remaining_sec").get<Seconds>() == 0 &&
                    st2.at("users").at("200").at("scheduled_lock_remaining_sec").get<Seconds>() == 0,
                "Cancelled timers cleared in status");
}

void test_first_run_setup_wizard_and_multi_user_roles_api() {
    MockSystemHal hal;
    hal.all_users = {
        SystemUserInfo{100, "ParentAccount", true},
        SystemUserInfo{200, "KidOne", false},
        SystemUserInfo{201, "KidTwo", false},
    };
    hal.user_names[100] = "ParentAccount";
    hal.user_names[200] = "KidOne";
    hal.user_names[201] = "KidTwo";
    hal.active_user = 100;

    StateStore store(hal, "/data/ps4guard/policy.json", "/data/ps4guard/state.json");
    MonocypherCryptoProvider crypto;
    AuthManager auth(hal, crypto, "/data/ps4guard/auth.json", Argon2Params{64, 1, 1});
    expect_true(auth.initialize(/*auto_bootstrap_default_pin=*/false),
                "Production init without auth.json succeeds in setup mode");
    expect_true(!auth.has_credentials(), "No hardcoded credentials on fresh boot");

    PolicyConfig empty_policy;
    GuardEngine engine(hal, empty_policy);
    ApiRouter router(hal, engine, store, auth);

    auto req = [](const std::string& m, const std::string& p, const std::string& tok = "",
                  const std::string& body = "") {
        HttpRequest r;
        r.method = m;
        r.path = p;
        r.body = body;
        if (!tok.empty()) r.headers["authorization"] = "Bearer " + tok;
        return r;
    };

    // 1. Public /api/v1/auth/status reports setup_required=true.
    const HttpResponse st0 = router.handle(req("GET", "/api/v1/auth/status"));
    expect_true(st0.status_code == 200, "auth/status returns 200");
    const json st0_json = json::parse(st0.body);
    expect_true(st0_json.at("setup_required").get<bool>() == true &&
                    st0_json.at("pin_configured").get<bool>() == false,
                "Fresh boot requires initial setup");

    // 2. Public /api/v1/setup/users discovers all local accounts.
    const HttpResponse su = router.handle(req("GET", "/api/v1/setup/users"));
    expect_true(su.status_code == 200, "setup/users returns 200 during onboarding");
    expect_true(json::parse(su.body).at("users").size() == 3, "Returns all 3 local PS4 users");

    // 3. Reject weak default PIN and role conflict.
    expect_true(
        router.handle(req("POST", "/api/v1/setup/complete", "",
                          R"({"pin":"1234","admin_user_ids":[100],"managed_user_ids":[200]})"))
            .status_code == 400,
        "Default PIN 1234 rejected in setup");
    expect_true(
        router.handle(req("POST", "/api/v1/setup/complete", "",
                          R"({"pin":"739150","admin_user_ids":[100],"managed_user_ids":[100]})"))
            .status_code == 400,
        "Admin/Managed overlap rejected in setup");

    // 4. Valid first-run setup succeeds and issues live Bearer token.
    const HttpResponse done = router.handle(req(
        "POST", "/api/v1/setup/complete", "",
        R"({"pin":"739150","admin_user_ids":[100],"managed_user_ids":[200,201]})"));
    expect_true(done.status_code == 200, "Valid setup/complete returns 200");
    const json done_json = json::parse(done.body);
    const std::string token = done_json.at("token").get<std::string>();
    expect_true(!token.empty(), "Setup issues bearer token");

    // 5. Setup endpoints immediately lock with 403 once completed.
    expect_true(json::parse(router.handle(req("GET", "/api/v1/auth/status")).body)
                    .at("setup_required")
                    .get<bool>() == false,
                "setup_required is now false");
    expect_true(router.handle(req("GET", "/api/v1/setup/users")).status_code == 403,
                "setup/users locked after completion");
    expect_true(router.handle(req("POST", "/api/v1/setup/complete", "", "{}")).status_code == 403,
                "setup/complete locked after completion");

    // 6. /api/v1/system/users reports all accounts with roles.
    const HttpResponse sysu = router.handle(req("GET", "/api/v1/system/users", token));
    expect_true(sysu.status_code == 200, "system/users returns 200");
    const json sysu_json = json::parse(sysu.body);
    expect_true(sysu_json.at("users").size() == 3, "All 3 users returned with roles");
    expect_true(sysu_json.at("users")[0].at("role") == "admin", "ParentAccount has admin role");
    expect_true(sysu_json.at("users")[1].at("role") == "managed" &&
                    sysu_json.at("users")[2].at("role") == "managed",
                "Both child accounts have managed role");

    // 7. PUT /api/v1/policy persists global_blocked_apps.
    json pol = json::parse(router.handle(req("GET", "/api/v1/policy", token)).body);
    pol["global_blocked_apps"] = json::array({"PS4G00001"});
    const HttpResponse put_r = router.handle(req("PUT", "/api/v1/policy", token, pol.dump()));
    expect_true(put_r.status_code == 200, "PUT policy with global_blocked_apps returns 200");
    expect_true(json::parse(put_r.body).at("global_blocked_apps")[0] == "PS4G00001",
                "global_blocked_apps persisted");
}

void test_notifications_settings_diff_pin_and_test_endpoint() {
    TestHarness h;
    h.hal.system_language = "ar";
    h.hal.installed_apps = {
        InstalledAppInfo{"CUSA00265", "Minecraft", "gp", false},
    };
    h.hal.active_user = 200;
    h.hal.launch_app(88, "CUSA00265");

    const std::string boot_tok = h.login_as("1234");
    h.hal.notifications.clear();
    expect_true(h.router
                    .handle(h.make_req("POST", "/api/v1/auth/pin", boot_tok,
                                       R"({"current_pin":"1234","new_pin":"753951"})"))
                    .status_code == 200,
                "PIN change returns 200");
    expect_true(h.hal.notifications.size() == 1 &&
                    h.hal.notifications.back().find("PIN") != std::string::npos &&
                    h.hal.notifications.back().find("753951") == std::string::npos,
                "PIN change notifies in AR without leaking the PIN itself");

    const std::string tok = h.login_as("753951");

    // 1. /api/v1/status includes system_language.
    const json st = json::parse(h.router.handle(h.make_req("GET", "/api/v1/status", tok)).body);
    expect_true(st.at("system_language") == "ar", "Status reports detected PS4 system_language");

    // 2. POST /api/v1/notifications/test sends live test notification in auto (ar) and override (en).
    h.hal.notifications.clear();
    const HttpResponse test_ar =
        h.router.handle(h.make_req("POST", "/api/v1/notifications/test", tok, "{}"));
    expect_true(test_ar.status_code == 200 && json::parse(test_ar.body).at("language") == "ar",
                "Test notification defaults to system_language=ar");
    const HttpResponse test_en = h.router.handle(
        h.make_req("POST", "/api/v1/notifications/test", tok, R"({"language":"en"})"));
    expect_true(test_en.status_code == 200 && json::parse(test_en.body).at("language") == "en",
                "Test notification respects language=en override");
    expect_true(h.hal.notifications.size() == 2, "Both test notifications dispatched");

    // 3. Bonus & App timer dispatch smart notifications with real game name.
    h.hal.notifications.clear();
    expect_true(h.router
                    .handle(h.make_req("POST", "/api/v1/users/200/bonus", tok, R"({"seconds":900})"))
                    .status_code == 200,
                "Bonus returns 200");
    expect_true(h.router
                    .handle(h.make_req("POST", "/api/v1/users/200/app-timer", tok,
                                       R"({"seconds":1800})"))
                    .status_code == 200,
                "App timer returns 200");
    expect_true(h.hal.notifications.size() == 2 &&
                    h.hal.notifications[0].find("15") != std::string::npos &&
                    h.hal.notifications[1].find("Minecraft") != std::string::npos,
                "Bonus and app-timer notifications include real duration and game title");

    // 4. Persist notification settings via PUT /api/v1/policy.
    json pol = json::parse(h.router.handle(h.make_req("GET", "/api/v1/policy", tok)).body);
    pol["notifications"]["language"] = "en";
    pol["notifications"]["time_updates"] = false;
    const HttpResponse put_r =
        h.router.handle(h.make_req("PUT", "/api/v1/policy", tok, pol.dump()));
    expect_true(put_r.status_code == 200, "PUT policy saves notification settings");
    const json saved_pol = json::parse(put_r.body);
    expect_true(saved_pol.at("notifications").at("language") == "en" &&
                    saved_pol.at("notifications").at("time_updates").get<bool>() == false,
                "Notification settings persisted accurately");
}

}  // namespace

int main() {
    const std::vector<std::pair<std::string, std::function<void()>>> tests = {
        {"health_is_public_and_protected_routes_require_bearer",
         test_health_is_public_and_protected_routes_require_bearer},
        {"default_pin_1234_enforces_403_until_rotated",
         test_default_pin_1234_enforces_403_until_rotated},
        {"brute_force_returns_429_and_audits_event",
         test_brute_force_returns_429_and_audits_event},
        {"policy_update_controls_and_audit_endpoints",
         test_policy_update_controls_and_audit_endpoints},
        {"http_server_fragmented_tcp_cors_and_payload_limit",
         test_http_server_fragmented_tcp_cors_and_payload_limit},
        {"system_users_and_clean_shutdown_endpoints",
         test_system_users_and_clean_shutdown_endpoints},
        {"system_apps_endpoint_and_static_pwa_with_traversal_protection",
         test_system_apps_endpoint_and_static_pwa_with_traversal_protection},
        {"quick_timers_real_usernames_and_fulltime_policy_api",
         test_quick_timers_real_usernames_and_fulltime_policy_api},
        {"first_run_setup_wizard_and_multi_user_roles_api",
         test_first_run_setup_wizard_and_multi_user_roles_api},
        {"notifications_settings_diff_pin_and_test_endpoint",
         test_notifications_settings_diff_pin_and_test_endpoint},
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

    std::cout << "\nSummary: " << passed << "/" << tests.size() << " API tests passed.\n";
    return (passed == static_cast<int>(tests.size())) ? 0 : 1;
}