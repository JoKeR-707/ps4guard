#include <functional>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "mock_hal.hpp"
#include "ps4guard/engine/guard_engine.hpp"

namespace {

using namespace ps4guard;
using ps4guard::testing::MockSystemHal;

constexpr UserId kParentUserId = 100;
constexpr UserId kChildUserId = 200;
const TitleId kBrowserTitle = "NPXS20102";
const TitleId kSpiderManTitle = "CUSA11993";
const TitleId kLegoTitle = "CUSA05000";
const TitleId kHitmanTitle = "CUSA18201";

void expect_true(bool cond, const std::string& msg) {
    if (!cond) {
        throw std::runtime_error("Assertion failed: " + msg);
    }
}

bool has_audit_event(const GuardEngine& engine, AuditEventType type) {
    for (const auto& ev : engine.audit_log()) {
        if (ev.type == type) {
            return true;
        }
    }
    return false;
}

PolicyConfig build_standard_policy() {
    PolicyConfig cfg;
    cfg.admin_user_ids.insert(kParentUserId);

    UserPolicy child;
    child.user_id = kChildUserId;
    child.display_name = "Child";
    child.default_action = AppPolicyAction::Allow;
    child.daily_total_limit_sec = 7200;   // 2h total
    child.session_limit_sec = 3600;       // 1h continuous session
    child.cooldown_duration_sec = 1800;   // 30m mandatory break
    child.warning_thresholds_sec = {300, 60};
    child.app_rules[kBrowserTitle] = AppRule{AppPolicyAction::Block, 0};
    child.app_rules[kHitmanTitle] = AppRule{AppPolicyAction::Block, 0};
    child.app_rules[kSpiderManTitle] = AppRule{AppPolicyAction::Limited, 1800};  // 30m cap

    cfg.user_policies[kChildUserId] = child;
    return cfg;
}

void tick_seconds(MockSystemHal& hal, GuardEngine& engine, Seconds count) {
    for (Seconds i = 0; i < count; ++i) {
        hal.advance_normal(1);
        engine.tick();
    }
}

void test_admin_user_is_never_restricted() {
    MockSystemHal hal;
    GuardEngine engine(hal, build_standard_policy());

    hal.active_user = kParentUserId;
    hal.launch_app(42, kBrowserTitle);

    expect_true(engine.tick() == TickOutcome::AdminExempt, "Parent should be exempt on init");
    tick_seconds(hal, engine, 5000);
    expect_true(hal.terminated_apps.empty(), "Parent apps must never be terminated");
    expect_true(hal.notifications.empty(), "Parent must not receive restriction notices");
}

void test_per_app_block_closes_browser_and_allows_games() {
    MockSystemHal hal;
    GuardEngine engine(hal, build_standard_policy());
    hal.active_user = kChildUserId;

    // Establish clock baseline on home screen.
    hal.go_to_home_screen();
    expect_true(engine.tick() == TickOutcome::OnHomeScreen, "Expected Home Screen");

    // Browser must be terminated immediately.
    hal.advance_normal(1);
    hal.launch_app(10, kBrowserTitle);
    expect_true(engine.tick() == TickOutcome::AppBlocked, "Browser must be blocked");
    expect_true(hal.terminated_apps.size() == 1 && hal.terminated_apps[0] == 10,
                "Browser AppId 10 must be terminated");

    // Allowed game must run normally.
    hal.advance_normal(1);
    hal.launch_app(11, kLegoTitle);
    expect_true(engine.tick() == TickOutcome::AllowedPlaying, "Allowed game should run");
    expect_true(hal.terminated_apps.size() == 1, "Allowed game must not be terminated");
}

void test_whitelist_mode_blocks_unlisted_apps() {
    MockSystemHal hal;
    PolicyConfig cfg = build_standard_policy();
    cfg.user_policies[kChildUserId].default_action = AppPolicyAction::Block;
    cfg.user_policies[kChildUserId].app_rules[kLegoTitle] = AppRule{AppPolicyAction::Allow, 0};

    GuardEngine engine(hal, cfg);
    hal.active_user = kChildUserId;
    engine.tick();

    hal.advance_normal(1);
    hal.launch_app(20, "CUSA99999");
    expect_true(engine.tick() == TickOutcome::AppBlocked, "Unlisted title blocked in allowlist mode");

    hal.advance_normal(1);
    hal.launch_app(21, kLegoTitle);
    expect_true(engine.tick() == TickOutcome::AllowedPlaying, "Explicitly allowed title runs");
}

void test_per_app_daily_limit_blocks_only_that_app() {
    MockSystemHal hal;
    GuardEngine engine(hal, build_standard_policy());
    hal.active_user = kChildUserId;
    hal.go_to_home_screen();
    engine.tick();

    hal.launch_app(30, kSpiderManTitle);
    // Spider-Man has a 1800s (30m) per-app limit while session limit is 3600s.
    tick_seconds(hal, engine, 1800);

    expect_true(hal.terminated_apps.size() == 1 && hal.terminated_apps[0] == 30,
                "Spider-Man should terminate at 30m");
    expect_true(engine.user_states().at(kChildUserId).phase == SessionPhase::Idle,
                "Per-app cap must not lock user into global cooldown");

    // Switching to another allowed game must still work.
    hal.advance_normal(1);
    hal.launch_app(31, kLegoTitle);
    expect_true(engine.tick() == TickOutcome::AllowedPlaying,
                "Other allowed games must still be playable");
}

void test_session_warnings_and_mandatory_cooldown_cycle() {
    MockSystemHal hal;
    GuardEngine engine(hal, build_standard_policy());
    hal.active_user = kChildUserId;
    hal.go_to_home_screen();
    engine.tick();

    hal.launch_app(40, kLegoTitle);

    // 55 minutes played -> 5m warning triggers once.
    tick_seconds(hal, engine, 3300);
    expect_true(hal.notifications.size() == 1, "Expected 5-minute warning");

    // +4 minutes -> 1m warning triggers once.
    tick_seconds(hal, engine, 240);
    expect_true(hal.notifications.size() == 2, "Expected 1-minute warning");

    // Final 60 seconds -> app terminated, mandatory 30m cooldown starts.
    tick_seconds(hal, engine, 60);
    expect_true(hal.terminated_apps.size() == 1 && hal.terminated_apps[0] == 40,
                "Game must terminate when session expires");
    expect_true(engine.user_states().at(kChildUserId).phase == SessionPhase::Cooldown,
                "User must enter Cooldown phase");
    expect_true(engine.user_states().at(kChildUserId).cooldown_remaining_sec == 1800,
                "Cooldown must be 1800s");

    // Relaunch attempt during cooldown must fail.
    hal.advance_normal(10);
    hal.launch_app(41, kLegoTitle);
    expect_true(engine.tick() == TickOutcome::AppBlocked, "Relaunch during cooldown must be blocked");

    // Finish remaining 1790s of cooldown.
    const std::size_t notices_before_clear = hal.notifications.size();
    hal.advance_normal(1790);
    expect_true(engine.tick() == TickOutcome::OnHomeScreen, "Cooldown should expire");
    expect_true(engine.user_states().at(kChildUserId).phase == SessionPhase::Idle,
                "Phase must return to Idle after break");
    expect_true(hal.notifications.size() == notices_before_clear + 1 &&
                    hal.notifications.back().find("Break finished") != std::string::npos,
                "Active user must be notified when break finishes");

    // Relaunch now succeeds.
    hal.advance_normal(1);
    hal.launch_app(42, kLegoTitle);
    expect_true(engine.tick() == TickOutcome::AllowedPlaying, "Play resumes after cooldown");
}

void test_daily_total_limit_locks_account_until_day_rollover() {
    MockSystemHal hal;
    PolicyConfig cfg = build_standard_policy();
    cfg.user_policies[kChildUserId].daily_total_limit_sec = 600;
    cfg.user_policies[kChildUserId].session_limit_sec = 0;  // Disable session chunking.

    GuardEngine engine(hal, cfg);
    hal.active_user = kChildUserId;
    hal.go_to_home_screen();
    engine.tick();

    hal.launch_app(50, kLegoTitle);
    tick_seconds(hal, engine, 600);

    expect_true(engine.user_states().at(kChildUserId).phase == SessionPhase::DailyLocked,
                "User should enter DailyLocked");

    // Cross into next day legitimately (86400s monotonic + wall).
    hal.advance_normal(86400);
    engine.tick();
    expect_true(engine.user_states().at(kChildUserId).phase == SessionPhase::Idle,
                "Daily lock must clear on trusted day rollover");
    expect_true(engine.user_states().at(kChildUserId).daily_total_used_sec == 0,
                "Daily usage counter must reset");
}

void test_clock_tampering_cannot_bypass_cooldown_or_reset_daily_usage() {
    MockSystemHal hal;
    GuardEngine engine(hal, build_standard_policy());
    hal.active_user = kChildUserId;
    hal.go_to_home_screen();
    engine.tick();

    hal.launch_app(60, kLegoTitle);
    tick_seconds(hal, engine, 3600);
    expect_true(engine.user_states().at(kChildUserId).phase == SessionPhase::Cooldown,
                "Expected Cooldown after 1h session");

    // Child jumps PS4 Settings clock forward +25 hours to try to skip break and reset day.
    hal.clocks.monotonic_sec += 1;
    hal.clocks.wall_sec += 90000;
    engine.tick();

    expect_true(has_audit_event(engine, AuditEventType::ClockTamperDetected),
                "Clock tamper audit event must be recorded");
    expect_true(engine.user_states().at(kChildUserId).phase == SessionPhase::Cooldown,
                "Forward clock jump must not bypass cooldown");
    expect_true(engine.user_states().at(kChildUserId).cooldown_remaining_sec == 1799,
                "Cooldown must decrease only by monotonic delta");
    expect_true(engine.user_states().at(kChildUserId).daily_total_used_sec == 3600,
                "Forward clock jump must not reset daily usage");

    // Backward jump (-48 hours) must also fail to bypass enforcement.
    hal.clocks.monotonic_sec += 1;
    hal.clocks.wall_sec -= 172800;
    hal.launch_app(61, kLegoTitle);
    expect_true(engine.tick() == TickOutcome::AppBlocked,
                "Backward clock jump must not allow launching game");
}

void test_rest_mode_suspend_does_not_burn_active_playtime() {
    MockSystemHal hal;
    GuardEngine engine(hal, build_standard_policy());
    hal.active_user = kChildUserId;
    hal.go_to_home_screen();
    engine.tick();

    hal.launch_app(70, kLegoTitle);
    tick_seconds(hal, engine, 60);
    expect_true(engine.user_states().at(kChildUserId).daily_total_used_sec == 60,
                "Expected 60s active usage before Rest Mode");

    // Simulate 3-hour Rest Mode suspend where both clocks jump ahead cleanly.
    hal.advance_normal(10800);
    expect_true(engine.tick() == TickOutcome::AllowedPlaying, "Resume should keep app running");
    expect_true(engine.user_states().at(kChildUserId).daily_total_used_sec == 60,
                "Suspended time must not be billed to playtime");
    expect_true(!has_audit_event(engine, AuditEventType::ClockTamperDetected),
                "Aligned suspend jump must not false-positive as clock tamper");
}

void test_parent_bonus_time_unlocks_cooldown_and_extends_session() {
    MockSystemHal hal;
    GuardEngine engine(hal, build_standard_policy());
    hal.active_user = kChildUserId;
    hal.go_to_home_screen();
    engine.tick();

    hal.launch_app(80, kLegoTitle);
    tick_seconds(hal, engine, 3600);
    expect_true(engine.user_states().at(kChildUserId).phase == SessionPhase::Cooldown,
                "Expected Cooldown");

    // Parent grants +15 minutes bonus from control panel.
    expect_true(engine.grant_bonus_time(kChildUserId, 900), "Bonus grant must succeed");
    expect_true(engine.user_states().at(kChildUserId).phase == SessionPhase::Idle,
                "Bonus time must immediately lift cooldown");

    hal.advance_normal(1);
    hal.launch_app(81, kLegoTitle);
    expect_true(engine.tick() == TickOutcome::AllowedPlaying, "Child can play during bonus time");

    // Bonus expires cleanly after 900s total (already played 1s above -> 899s left).
    tick_seconds(hal, engine, 899);
    expect_true(engine.user_states().at(kChildUserId).phase == SessionPhase::Cooldown,
                "Cooldown must resume once bonus time expires");
}

void test_usb_kill_switch_halts_enforcement_immediately() {
    MockSystemHal hal;
    GuardEngine engine(hal, build_standard_policy());
    hal.active_user = kChildUserId;
    hal.kill_switch = true;
    hal.launch_app(90, kBrowserTitle);

    expect_true(engine.tick() == TickOutcome::KillSwitchActive,
                "Kill-switch must short-circuit enforcement");
    expect_true(hal.terminated_apps.empty(), "No app may be terminated while kill-switch is set");
    expect_true(has_audit_event(engine, AuditEventType::KillSwitchEngaged),
                "Kill-switch activation must be audited");
}

void test_cooldown_does_not_spam_notifications_for_same_app_instance() {
    MockSystemHal hal;
    PolicyConfig cfg = build_standard_policy();
    cfg.user_policies[kChildUserId].session_limit_sec = 60;
    cfg.user_policies[kChildUserId].cooldown_duration_sec = 120;
    cfg.user_policies[kChildUserId].warning_thresholds_sec = {};

    GuardEngine engine(hal, cfg);
    hal.active_user = kChildUserId;
    hal.go_to_home_screen();
    engine.tick();

    // Launch app 101 and play until session limit expires (1 notification: Session ended).
    hal.launch_app(101, kLegoTitle);
    tick_seconds(hal, engine, 60);
    expect_true(engine.user_states().at(kChildUserId).phase == SessionPhase::Cooldown,
                "User must enter Cooldown");
    expect_true(hal.notifications.size() == 1, "Expected single Session ended notification");

    // Simulate Dry-Run / slow close where app 101 remains active for 30 more ticks.
    for (int i = 0; i < 30; ++i) {
        hal.active_app = ForegroundApp{101, kLegoTitle, false};
        hal.advance_normal(1);
        expect_true(engine.tick() == TickOutcome::AppBlocked, "Same app must remain blocked");
    }
    expect_true(hal.notifications.size() == 1,
                "Must not emit repeated cooldown countdown notices for same AppId");

    // Returning to Home Screen and launching a NEW app instance (102) notifies exactly once.
    hal.go_to_home_screen();
    hal.advance_normal(1);
    engine.tick();

    hal.launch_app(102, kLegoTitle);
    for (int i = 0; i < 15; ++i) {
        hal.active_app = ForegroundApp{102, kLegoTitle, false};
        hal.advance_normal(1);
        expect_true(engine.tick() == TickOutcome::AppBlocked, "Relaunched app must be blocked");
    }
    expect_true(hal.notifications.size() == 2,
                "Expected exactly one Break active notice for the new launch attempt");
}

void test_blacklist_whitelist_switching_preserves_lists_and_protects_admin_and_browser() {
    MockSystemHal hal;
    PolicyConfig cfg;
    cfg.admin_user_ids.insert(kParentUserId);

    UserPolicy child;
    child.user_id = kChildUserId;
    child.display_name = "PlayerTwo";
    child.app_filter_mode = AppFilterMode::Blacklist;
    child.blocked_apps = {kHitmanTitle, kBrowserTitle};
    child.allowed_apps = {kLegoTitle};
    child.daily_total_limit_sec = 7200;
    child.session_limit_sec = 3600;
    child.cooldown_duration_sec = 1800;
    cfg.user_policies[kChildUserId] = child;

    GuardEngine engine(hal, cfg);

    // 1. Blacklist mode: browser is in blocked_apps -> native browser block active for child only.
    expect_true(hal.browser_blocked_by_user[kChildUserId] == true,
                "Browser must be blocked in blacklist mode when NPXS20102 is in blocked_apps");
    expect_true(hal.browser_blocked_by_user.count(kParentUserId) == 0,
                "Admin account browser must never be restricted");

    hal.active_user = kChildUserId;
    hal.go_to_home_screen();
    engine.tick();

    hal.advance_normal(1);
    hal.launch_app(201, kSpiderManTitle);  // Not in blocked_apps -> allowed in blacklist mode.
    expect_true(engine.tick() == TickOutcome::AllowedPlaying,
                "Unlisted game allowed in blacklist mode");

    hal.advance_normal(1);
    hal.launch_app(202, kHitmanTitle);  // In blocked_apps -> blocked.
    expect_true(engine.tick() == TickOutcome::AppBlocked, "Blacklisted app must be blocked");

    // 2. Switch to Whitelist mode while preserving both blocked_apps and allowed_apps.
    PolicyConfig wl_cfg = engine.policy();
    wl_cfg.user_policies[kChildUserId].app_filter_mode = AppFilterMode::Whitelist;
    engine.update_policy(wl_cfg);

    // Browser is NOT in allowed_apps -> must remain auto-blocked in whitelist mode.
    expect_true(hal.browser_blocked_by_user[kChildUserId] == true,
                "Browser must be auto-blocked in whitelist mode unless explicitly in allowed_apps");

    // Spider-Man is not in allowed_apps -> now blocked!
    hal.advance_normal(1);
    hal.launch_app(203, kSpiderManTitle);
    expect_true(engine.tick() == TickOutcome::AppBlocked,
                "Unlisted game must be blocked in whitelist mode");

    // Lego IS in allowed_apps -> allowed!
    hal.advance_normal(1);
    hal.launch_app(204, kLegoTitle);
    expect_true(engine.tick() == TickOutcome::AllowedPlaying,
                "Whitelisted game must be allowed");

    // Home screen / system shell (NPXS20001) must NEVER be blocked even in whitelist mode.
    hal.advance_normal(1);
    hal.go_to_home_screen();
    expect_true(engine.tick() == TickOutcome::OnHomeScreen,
                "System shell must never be blocked in whitelist mode");

    // Admin must NEVER be blocked even in whitelist mode.
    hal.active_user = kParentUserId;
    hal.advance_normal(1);
    hal.launch_app(205, "ITEM00001");
    expect_true(engine.tick() == TickOutcome::AdminExempt,
                "Admin must remain exempt in whitelist mode");
    hal.active_user = kChildUserId;

    // 3. Explicitly allow browser in whitelist mode -> native browser block lifts!
    PolicyConfig wl_with_browser = engine.policy();
    wl_with_browser.user_policies[kChildUserId].allowed_apps.insert(kBrowserTitle);
    engine.update_policy(wl_with_browser);
    expect_true(hal.browser_blocked_by_user[kChildUserId] == false,
                "Explicitly whitelisting NPXS20102 must unblock browser");

    // 4. Switch back to Blacklist mode -> blocked_apps is still preserved!
    PolicyConfig back_to_bl = engine.policy();
    back_to_bl.user_policies[kChildUserId].app_filter_mode = AppFilterMode::Blacklist;
    engine.update_policy(back_to_bl);
    expect_true(engine.policy().user_policies.at(kChildUserId).blocked_apps.count(kHitmanTitle) == 1,
                "blocked_apps must be preserved across mode switches");
    expect_true(hal.browser_blocked_by_user[kChildUserId] == true,
                "Browser block from preserved blocked_apps must re-apply on switch back");

    // 5. USB kill-switch lifts browser block, and clearing it re-applies block.
    hal.kill_switch = true;
    hal.advance_normal(1);
    expect_true(engine.tick() == TickOutcome::KillSwitchActive, "Kill-switch engages");
    expect_true(hal.browser_blocked_by_user[kChildUserId] == false,
                "USB kill-switch must release browser restriction");

    hal.kill_switch = false;
    hal.advance_normal(1);
    engine.tick();
    expect_true(hal.browser_blocked_by_user[kChildUserId] == true,
                "Clearing kill-switch must restore browser restriction");
}

void test_daily_schedule_curfew_blocks_outside_allowed_hours() {
    MockSystemHal hal;
    PolicyConfig cfg = build_standard_policy();
    UserPolicy& child = cfg.user_policies[kChildUserId];
    child.schedule_enabled = true;
    child.allowed_start_min = 8 * 60;   // 08:00 local
    child.allowed_end_min = 22 * 60;    // 22:00 local
    child.tz_offset_min = 180;          // UTC+3

    // Baseline wall clock is 2025-01-01 00:00:00 UTC -> 03:00 local (outside 08:00..22:00).
    GuardEngine engine(hal, cfg);
    hal.active_user = kChildUserId;
    hal.launch_app(301, kLegoTitle);
    expect_true(engine.tick() == TickOutcome::AppBlocked,
                "03:00 local must be blocked outside 08:00..22:00 schedule");

    // Advance 6 hours -> 09:00 local (inside 08:00..22:00).
    hal.advance_normal(6 * 3600);
    hal.launch_app(302, kLegoTitle);
    expect_true(engine.tick() == TickOutcome::AllowedPlaying,
                "09:00 local must be allowed inside 08:00..22:00 schedule");

    // Test overnight schedule (20:00 -> 02:00 local).
    UserPolicy overnight = child;
    overnight.allowed_start_min = 20 * 60;
    overnight.allowed_end_min = 2 * 60;
    expect_true(GuardEngine::is_within_allowed_schedule(overnight, 1735689600 + 18 * 3600) == true,
                "21:00 local (18:00 UTC + 3h) must be inside 20:00..02:00");
    expect_true(GuardEngine::is_within_allowed_schedule(overnight, 1735689600 + 10 * 3600) == false,
                "13:00 local (10:00 UTC + 3h) must be outside 20:00..02:00");

    // Full-Time 24/7 edge cases: 00:00->00:00, 12:00->12:00, and 00:00->23:59.
    UserPolicy ft_zero = child;
    ft_zero.schedule_enabled = true;
    ft_zero.allowed_start_min = 0;
    ft_zero.allowed_end_min = 0;
    expect_true(GuardEngine::is_within_allowed_schedule(ft_zero, 1735689600) == true,
                "00:00->00:00 must be treated as Full-Time 24/7");

    UserPolicy ft_noon = child;
    ft_noon.schedule_enabled = true;
    ft_noon.allowed_start_min = 12 * 60;
    ft_noon.allowed_end_min = 12 * 60;
    expect_true(GuardEngine::is_within_allowed_schedule(ft_noon, 1735689600 + 2 * 3600) == true,
                "12:00->12:00 must be treated as Full-Time 24/7");

    UserPolicy ft_2359 = child;
    ft_2359.schedule_enabled = true;
    ft_2359.allowed_start_min = 0;
    ft_2359.allowed_end_min = 23 * 60 + 59;
    expect_true(GuardEngine::is_within_allowed_schedule(ft_2359, 1735689600 + 20 * 3600 + 59 * 60) == true,
                "00:00->23:59 must allow even 23:59 local as Full-Time 24/7");
}

void test_current_app_timer_warns_extends_and_closes_only_target_app() {
    MockSystemHal hal;
    PolicyConfig cfg = build_standard_policy();
    // Unlimited daily & session limits so only the quick app timer governs.
    cfg.user_policies[kChildUserId].daily_total_limit_sec = 0;
    cfg.user_policies[kChildUserId].session_limit_sec = 0;

    GuardEngine engine(hal, cfg);
    hal.active_user = kChildUserId;
    hal.launch_app(401, kLegoTitle);
    engine.tick();

    expect_true(engine.set_app_timer(kChildUserId, kLegoTitle, 90),
                "Setting 90s app timer succeeds");

    // Switching to another game must NOT burn Lego's app timer.
    hal.launch_app(402, "CUSA00265");
    for (int i = 0; i < 30; ++i) {
        hal.advance_normal(1);
        expect_true(engine.tick() == TickOutcome::AllowedPlaying, "Other game plays freely");
    }
    expect_true(engine.user_states().at(kChildUserId).app_timer_remaining_sec == 90,
                "Other game does not decrement target app timer");

    // Switch back to Lego and burn 30s -> 60s remaining -> 1m warning fires once.
    hal.launch_app(401, kLegoTitle);
    for (int i = 0; i < 30; ++i) {
        hal.advance_normal(1);
        expect_true(engine.tick() == TickOutcome::AllowedPlaying, "Lego allowed before expiry");
    }
    expect_true(engine.user_states().at(kChildUserId).app_timer_remaining_sec == 60,
                "App timer decremented to 60s");
    expect_true(hal.notifications.size() == 1 &&
                    hal.notifications.back().find("remaining for " + kLegoTitle) != std::string::npos,
                "1-minute app timer warning notification sent");

    // Parent extends with +30s via grant_bonus_time -> 90s remaining.
    expect_true(engine.grant_bonus_time(kChildUserId, 30), "Bonus time extends active app timer");
    expect_true(engine.user_states().at(kChildUserId).app_timer_remaining_sec == 90,
                "App timer extended to 90s");

    // Play 90s until expiry.
    TickOutcome last = TickOutcome::AllowedPlaying;
    for (int i = 0; i < 90; ++i) {
        hal.advance_normal(1);
        last = engine.tick();
    }
    expect_true(last == TickOutcome::AppTerminatedOnLimit,
                "Target app terminated when app timer hits 0");
    expect_true(hal.terminated_apps.size() == 1 && hal.terminated_apps[0] == 401,
                "Only target app instance terminated");
    expect_true(engine.user_states().at(kChildUserId).phase == SessionPhase::Idle,
                "Phase returns to Idle so other games remain playable");
    expect_true(engine.user_states().at(kChildUserId).app_timer_remaining_sec == 0 &&
                    engine.user_states().at(kChildUserId).app_timer_title_id.empty(),
                "Expired app timer cleared");

    // Launching another game immediately after expiry is still allowed.
    hal.launch_app(403, "CUSA00265");
    hal.advance_normal(1);
    expect_true(engine.tick() == TickOutcome::AllowedPlaying,
                "Other games remain playable after app timer expires");
}

void test_scheduled_lock_timer_counts_down_and_locks_account() {
    MockSystemHal hal;
    PolicyConfig cfg = build_standard_policy();
    cfg.user_policies[kChildUserId].daily_total_limit_sec = 0;
    cfg.user_policies[kChildUserId].session_limit_sec = 0;

    GuardEngine engine(hal, cfg);
    hal.active_user = kChildUserId;
    hal.launch_app(501, kLegoTitle);
    engine.tick();

    expect_true(engine.set_scheduled_lock(kChildUserId, 90), "Scheduled lock set for 90s");

    // Burn 30s -> 60s left -> 1m warning fires.
    for (int i = 0; i < 30; ++i) {
        hal.advance_normal(1);
        expect_true(engine.tick() == TickOutcome::AllowedPlaying, "Allowed before scheduled lock");
    }
    expect_true(engine.user_states().at(kChildUserId).scheduled_lock_remaining_sec == 60,
                "Scheduled lock decremented to 60s");
    expect_true(hal.notifications.size() == 1 &&
                    hal.notifications.back().find("will lock in") != std::string::npos,
                "1-minute scheduled lock warning fired");

    // Burn remaining 60s -> lock activates and immediately blocks/closes active game on same tick.
    TickOutcome last = TickOutcome::AllowedPlaying;
    for (int i = 0; i < 60; ++i) {
        hal.advance_normal(1);
        last = engine.tick();
    }
    expect_true(last == TickOutcome::AppBlocked,
                "Running game immediately blocked/terminated when scheduled lock expires");
    expect_true(engine.user_states().at(kChildUserId).manual_lock_active == true,
                "manual_lock_active enabled when scheduled lock expires");
    expect_true(hal.terminated_apps.size() == 1 && hal.terminated_apps[0] == 501,
                "Active game closed upon scheduled lock");

    // Unlocking and setting + cancelling scheduled lock clears cleanly.
    engine.set_manual_lock(kChildUserId, false);
    expect_true(engine.set_scheduled_lock(kChildUserId, 300), "Re-armed scheduled lock");
    expect_true(engine.set_scheduled_lock(kChildUserId, 0), "Cancelled scheduled lock");
    expect_true(engine.user_states().at(kChildUserId).scheduled_lock_remaining_sec == 0,
                "Cancelled scheduled lock remaining is 0");
}

void test_multi_user_isolation_global_blocked_apps_and_adaptive_scan() {
    MockSystemHal hal;
    PolicyConfig cfg = build_standard_policy();
    constexpr UserId kSecondChildId = 201;
    const TitleId kCompanionPkg = "PS4G00001";

    // Block Companion PKG globally for ALL managed accounts (even if listed in Whitelist).
    cfg.global_blocked_apps.insert(kCompanionPkg);

    UserPolicy child2;
    child2.user_id = kSecondChildId;
    child2.display_name = "ChildTwo";
    child2.app_filter_mode = AppFilterMode::Whitelist;
    child2.default_action = AppPolicyAction::Block;
    child2.allowed_apps = {kLegoTitle, kCompanionPkg};
    child2.daily_total_limit_sec = 0;
    child2.session_limit_sec = 0;
    cfg.user_policies[kSecondChildId] = child2;

    GuardEngine engine(hal, cfg);

    // 1. Admin is exempt from global_blocked_apps and keeps fast scan OFF.
    hal.active_user = kParentUserId;
    hal.launch_app(601, kCompanionPkg);
    expect_true(engine.tick() == TickOutcome::AdminExempt, "Admin exempt from global_blocked_apps");
    expect_true(!hal.fast_app_scan_enabled, "Fast scan stays OFF for Admin");

    // 2. Child 1 (Blacklist) blocked from global_blocked_apps and enables fast scan.
    hal.active_user = kChildUserId;
    hal.launch_app(602, kCompanionPkg);
    expect_true(engine.tick() == TickOutcome::AppBlocked,
                "Blacklist managed user blocked from global_blocked_apps");
    expect_true(hal.fast_app_scan_enabled, "Fast scan enabled for managed user");

    // 3. Child 2 (Whitelist) ALSO blocked from global_blocked_apps even though in allowed_apps.
    hal.active_user = kSecondChildId;
    hal.launch_app(603, kCompanionPkg);
    expect_true(engine.tick() == TickOutcome::AppBlocked,
                "Whitelist managed user blocked from global_blocked_apps");

    // 4. Child 1 manual lock does NOT affect Child 2's allowed games.
    engine.set_manual_lock(kChildUserId, true);
    hal.launch_app(604, kLegoTitle);
    hal.advance_normal(1);
    expect_true(engine.tick() == TickOutcome::AllowedPlaying,
                "Locking Child 1 must not lock Child 2");

    // 5. Promoting Child 1 to Admin clears native browser block.
    PolicyConfig promoted = engine.policy();
    promoted.user_policies.erase(kChildUserId);
    promoted.admin_user_ids.insert(kChildUserId);
    engine.update_policy(promoted);
    expect_true(hal.browser_blocked_by_user[kChildUserId] == false,
                "Promoting managed user to Admin must clear browser restriction");
}

void test_smart_notifications_language_real_names_batching_and_toggles() {
    MockSystemHal hal;
    hal.system_language = "ar";
    hal.user_names[kParentUserId] = "ParentOne";
    hal.user_names[kChildUserId] = "PlayerTwo";
    hal.installed_apps = {
        InstalledAppInfo{"CUSA00265", "Minecraft", "gp", false},
        InstalledAppInfo{"CUSA11993", "Spider-Man", "gp", false},
        InstalledAppInfo{"CUSA05000", "LEGO Worlds", "gp", false},
        InstalledAppInfo{"CUSA18201", "Hitman 3", "gp", false},
    };

    PolicyConfig cfg = build_standard_policy();
    cfg.user_policies[kChildUserId].app_rules.clear();
    cfg.user_policies[kChildUserId].blocked_apps = {"NPXS20102"};
    cfg.notifications.enabled = true;
    cfg.notifications.language = NotificationLang::Auto;
    GuardEngine engine(hal, cfg);

    // 1. Admin is active -> modifying child's time/apps must NOT spam Admin!
    hal.active_user = kParentUserId;
    PolicyConfig p1 = engine.policy();
    p1.user_policies[kChildUserId].blocked_apps.insert("CUSA00265");
    p1.user_policies[kChildUserId].daily_total_limit_sec = 5400;
    engine.update_policy(p1, /*notify_changes=*/true);
    expect_true(hal.notifications.empty(),
                "Time/app notifications must not disturb Admin when child is not active");

    // 2. Child is active + Auto language ("ar") -> single app unblock uses real Arabic name.
    hal.active_user = kChildUserId;
    PolicyConfig p2 = engine.policy();
    p2.user_policies[kChildUserId].blocked_apps.erase("CUSA00265");
    engine.update_policy(p2, /*notify_changes=*/true);
    expect_true(hal.notifications.size() == 1 &&
                    hal.notifications.back().find("Minecraft") != std::string::npos &&
                    hal.notifications.back().find("متاحة") != std::string::npos,
                "Auto Arabic single-app unblock uses real game title");

    // 2b. Rapid back-to-back policy save within 4s cooldown must NOT spam another notification.
    hal.notifications.clear();
    hal.advance_normal(1);
    PolicyConfig p2_rapid = engine.policy();
    p2_rapid.user_policies[kChildUserId].blocked_apps.insert("CUSA11993");
    engine.update_policy(p2_rapid, /*notify_changes=*/true);
    expect_true(hal.notifications.empty(),
                "Rapid policy update within 4s cooldown suppresses duplicate notification");

    // 3. Anti-spam batching: after cooldown, blocking 4 games in one save emits ONE batched notice.
    hal.advance_normal(5);
    hal.notifications.clear();
    PolicyConfig p3 = engine.policy();
    p3.user_policies[kChildUserId].blocked_apps.erase("CUSA11993");
    engine.update_policy(p3, /*notify_changes=*/false);
    p3.user_policies[kChildUserId].blocked_apps.insert("CUSA00265");
    p3.user_policies[kChildUserId].blocked_apps.insert("CUSA11993");
    p3.user_policies[kChildUserId].blocked_apps.insert("CUSA05000");
    p3.user_policies[kChildUserId].blocked_apps.insert("CUSA18201");
    engine.update_policy(p3, /*notify_changes=*/true);
    expect_true(hal.notifications.size() == 1 &&
                    hal.notifications.back().find("3") != std::string::npos,
                "Blocking 4 apps in one update sends single batched notice");

    // 4. Manual override to English + Browser real name ("Web Browser") + Role change notice.
    hal.advance_normal(5);
    hal.notifications.clear();
    PolicyConfig p4 = engine.policy();
    p4.notifications.language = NotificationLang::En;
    p4.user_policies[kChildUserId].blocked_apps.erase("NPXS20102");
    engine.update_policy(p4, /*notify_changes=*/true);
    expect_true(hal.notifications.size() == 1 &&
                    hal.notifications.back().find("Web Browser is now available") != std::string::npos,
                "Manual EN override + Web Browser friendly name");

    // 5. Role change fires globally even while Admin is active, using real PS4 username.
    hal.advance_normal(5);
    hal.active_user = kParentUserId;
    hal.notifications.clear();
    PolicyConfig p5 = engine.policy();
    p5.user_policies.erase(kChildUserId);
    p5.admin_user_ids.insert(kChildUserId);
    engine.update_policy(p5, /*notify_changes=*/true);
    expect_true(hal.notifications.size() == 1 &&
                    hal.notifications.back().find("PlayerTwo is now an Admin") != std::string::npos,
                "Role change notice fires globally with real username");

    // 6. Disabling category toggles and master toggle suppresses notifications cleanly.
    hal.active_user = kChildUserId;
    PolicyConfig p6 = build_standard_policy();
    p6.notifications.enabled = true;
    p6.notifications.time_updates = false;
    p6.notifications.security_pin = false;
    p6.notifications.critical_warnings = false;
    engine.update_policy(p6, /*notify_changes=*/false);
    hal.notifications.clear();

    engine.grant_bonus_time(kChildUserId, 900, /*notify_user=*/true);
    engine.set_app_timer(kChildUserId, "CUSA00265", 600, /*notify_user=*/true);
    engine.set_scheduled_lock(kChildUserId, 600, /*notify_user=*/true);
    engine.notify_pin_changed();
    hal.launch_app(701, "NPXS20102");  // blocked app
    engine.tick();
    expect_true(hal.notifications.empty(),
                "Disabled time_updates, security_pin, and critical_warnings emit zero notices");

    // 7. Re-enabling time_updates with master enabled=false still emits zero notices.
    PolicyConfig p7 = engine.policy();
    p7.notifications.enabled = false;
    p7.notifications.time_updates = true;
    p7.notifications.security_pin = true;
    engine.update_policy(p7, /*notify_changes=*/true);
    engine.grant_bonus_time(kChildUserId, 900, /*notify_user=*/true);
    engine.notify_pin_changed();
    expect_true(hal.notifications.empty(), "Master enabled=false suppresses all event notices");
}

}  // namespace

int main() {
    const std::vector<std::pair<std::string, std::function<void()>>> tests = {
        {"admin_user_is_never_restricted", test_admin_user_is_never_restricted},
        {"per_app_block_closes_browser_and_allows_games",
         test_per_app_block_closes_browser_and_allows_games},
        {"whitelist_mode_blocks_unlisted_apps", test_whitelist_mode_blocks_unlisted_apps},
        {"per_app_daily_limit_blocks_only_that_app", test_per_app_daily_limit_blocks_only_that_app},
        {"session_warnings_and_mandatory_cooldown_cycle",
         test_session_warnings_and_mandatory_cooldown_cycle},
        {"daily_total_limit_locks_account_until_day_rollover",
         test_daily_total_limit_locks_account_until_day_rollover},
        {"clock_tampering_cannot_bypass_cooldown_or_reset_daily_usage",
         test_clock_tampering_cannot_bypass_cooldown_or_reset_daily_usage},
        {"rest_mode_suspend_does_not_burn_active_playtime",
         test_rest_mode_suspend_does_not_burn_active_playtime},
        {"parent_bonus_time_unlocks_cooldown_and_extends_session",
         test_parent_bonus_time_unlocks_cooldown_and_extends_session},
        {"usb_kill_switch_halts_enforcement_immediately",
         test_usb_kill_switch_halts_enforcement_immediately},
        {"cooldown_does_not_spam_notifications_for_same_app_instance",
         test_cooldown_does_not_spam_notifications_for_same_app_instance},
        {"blacklist_whitelist_switching_preserves_lists_and_protects_admin_and_browser",
         test_blacklist_whitelist_switching_preserves_lists_and_protects_admin_and_browser},
        {"daily_schedule_curfew_blocks_outside_allowed_hours",
         test_daily_schedule_curfew_blocks_outside_allowed_hours},
        {"current_app_timer_warns_extends_and_closes_only_target_app",
         test_current_app_timer_warns_extends_and_closes_only_target_app},
        {"scheduled_lock_timer_counts_down_and_locks_account",
         test_scheduled_lock_timer_counts_down_and_locks_account},
        {"multi_user_isolation_global_blocked_apps_and_adaptive_scan",
         test_multi_user_isolation_global_blocked_apps_and_adaptive_scan},
        {"smart_notifications_language_real_names_batching_and_toggles",
         test_smart_notifications_language_real_names_batching_and_toggles},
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

    std::cout << "\nSummary: " << passed << "/" << tests.size() << " tests passed.\n";
    return (passed == static_cast<int>(tests.size())) ? 0 : 1;
}