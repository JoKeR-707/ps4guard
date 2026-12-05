#include "ps4guard/engine/guard_engine.hpp"

#include <algorithm>
#include <limits>
#include <set>
#include <sstream>
#include <utility>
#include <vector>

namespace ps4guard {

namespace {

constexpr Seconds kSecondsPerDay = 86400;

std::int64_t day_index_from_wall(Seconds wall_sec) {
    return wall_sec / kSecondsPerDay;
}

}  // namespace

GuardEngine::GuardEngine(ISystemHal& hal, PolicyConfig policy)
    : hal_(hal), policy_(std::move(policy)) {
    for (const auto& [user_id, _] : policy_.user_policies) {
        user_states_.emplace(user_id, UserRuntimeState{});
    }
    sync_browser_restrictions(false);
}

TickOutcome GuardEngine::tick() {
    if (hal_.is_kill_switch_present()) {
        if (!kill_switch_latched_) {
            kill_switch_latched_ = true;
            sync_browser_restrictions(true);
            const ClockSample sample = hal_.read_clocks();
            hal_.show_notification("PS4Guard: USB kill-switch active. Enforcement paused.");
            record_audit(sample.wall_sec, kInvalidUserId, "",
                         AuditEventType::KillSwitchEngaged,
                         "Kill-switch flag detected on external storage");
        }
        return TickOutcome::KillSwitchActive;
    }
    if (kill_switch_latched_) {
        kill_switch_latched_ = false;
        sync_browser_restrictions(false);
    }

    const TickTiming timing = clock_guard_.advance(hal_.read_clocks());
    const UserId user_id = hal_.get_foreground_user();
    if (timing.tamper_detected) {
        // Logged silently to avoid tipping off the user while keeping trusted_wall_sec intact.
        record_audit(timing.trusted_wall_sec, user_id, "",
                     AuditEventType::ClockTamperDetected,
                     "System wall clock diverged from monotonic reference");
    }

    const bool active_user_just_auto_locked = advance_background_timers(timing, user_id);

    if (user_id == kInvalidUserId) {
        hal_.set_fast_app_scan(false);
        return TickOutcome::NoActiveUser;
    }

    if (policy_.admin_user_ids.count(user_id) > 0) {
        hal_.set_fast_app_scan(false);
        return TickOutcome::AdminExempt;
    }

    const auto policy_it = policy_.user_policies.find(user_id);
    if (policy_it == policy_.user_policies.end()) {
        hal_.set_fast_app_scan(false);
        return TickOutcome::UnmanagedUser;
    }

    hal_.set_fast_app_scan(true);
    const UserPolicy& user_policy = policy_it->second;
    UserRuntimeState& state = user_states_[user_id];
    const ForegroundApp app = hal_.get_foreground_app();

    if (app.app_id == kNoActiveAppId || app.is_system_shell || app.title_id.empty()) {
        // Preserve current_session_used_sec across brief Home Screen visits so users
        // cannot reset session limits by bouncing out to SceShellUI.
        if (state.phase == SessionPhase::Playing) {
            state.phase = SessionPhase::Idle;
        }
        state.last_blocked_app_id = kNoActiveAppId;
        state.last_blocked_title_id.clear();
        if (active_user_just_auto_locked && can_notify_critical()) {
            const bool is_ar = resolve_notify_arabic(policy_.notifications);
            hal_.show_notification(
                is_ar ? "PS4Guard: تم تفعيل قفل الحساب المجدول."
                      : "PS4Guard: Scheduled lock activated. Account is locked.");
        }
        return TickOutcome::OnHomeScreen;
    }

    const bool is_ar = resolve_notify_arabic(policy_.notifications);
    const std::string app_label = resolve_app_display_name(app.title_id, is_ar);

    // 1. Account-wide locks (manual lock, cooldown, daily exhaustion).
    if (state.manual_lock_active) {
        block_app_with_notice(user_id, app, state,
                              is_ar ? "PS4Guard: الحساب مقفل من قِبل الأدمن."
                                    : "PS4Guard: Account is locked by parent.",
                              "manual_lock",
                              clock_guard_.last_monotonic_sec(),
                              timing.trusted_wall_sec);
        return TickOutcome::AppBlocked;
    }

    if (state.phase == SessionPhase::Cooldown) {
        block_app_with_notice(
            user_id, app, state,
            is_ar ? ("PS4Guard: الاستراحة نشطة. متبقي " +
                     format_duration_ar(state.cooldown_remaining_sec) + ".")
                  : ("PS4Guard: Break active. " + format_duration(state.cooldown_remaining_sec) +
                     " remaining."),
            "cooldown_active",
            clock_guard_.last_monotonic_sec(),
            timing.trusted_wall_sec);
        return TickOutcome::AppBlocked;
    }

    const Seconds effective_daily_limit =
        (user_policy.daily_total_limit_sec > 0)
            ? (user_policy.daily_total_limit_sec + state.daily_bonus_sec)
            : 0;

    if (effective_daily_limit > 0 && state.daily_total_used_sec >= effective_daily_limit) {
        state.phase = SessionPhase::DailyLocked;
        block_app_with_notice(user_id, app, state,
                              is_ar ? "PS4Guard: انتهى الحد اليومي لوقت اللعب."
                                    : "PS4Guard: Daily playtime limit reached.",
                              "daily_limit_exhausted",
                              clock_guard_.last_monotonic_sec(),
                              timing.trusted_wall_sec);
        return TickOutcome::AppBlocked;
    }

    if (!is_within_allowed_schedule(user_policy, timing.trusted_wall_sec)) {
        block_app_with_notice(user_id, app, state,
                              is_ar ? "PS4Guard: اللعب خارج أوقات السماح اليومية."
                                    : "PS4Guard: Playtime is outside allowed hours.",
                              "outside_schedule",
                              clock_guard_.last_monotonic_sec(),
                              timing.trusted_wall_sec);
        return TickOutcome::AppBlocked;
    }

    // 2. Per-app policy check (covers both FPKG titles and system apps like Web Browser).
    const AppRule rule = resolve_app_rule(user_policy, app.title_id);
    if (rule.action == AppPolicyAction::Block) {
        block_app_with_notice(user_id, app, state,
                              is_ar ? ("PS4Guard: تم حظر " + app_label + ".")
                                    : ("PS4Guard: Access to " + app_label + " is blocked."),
                              "app_policy_block",
                              clock_guard_.last_monotonic_sec(),
                              timing.trusted_wall_sec);
        return TickOutcome::AppBlocked;
    }

    if (rule.action == AppPolicyAction::Limited && rule.daily_limit_sec > 0) {
        const Seconds app_used = state.app_daily_used_sec[app.title_id];
        if (app_used >= rule.daily_limit_sec) {
            block_app_with_notice(
                user_id, app, state,
                is_ar ? ("PS4Guard: انتهى الوقت المسموح للعبة " + app_label + ".")
                      : ("PS4Guard: Daily limit reached for " + app_label + "."),
                "app_daily_limit_exhausted",
                clock_guard_.last_monotonic_sec(),
                timing.trusted_wall_sec);
            return TickOutcome::AppBlocked;
        }
    }

    // 3. Account for active play delta.
    if (state.phase == SessionPhase::Idle) {
        state.phase = SessionPhase::Playing;
        record_audit(timing.trusted_wall_sec, user_id, app.title_id,
                     AuditEventType::SessionStarted, "Active gameplay resumed/started");
    }

    if (state.last_active_title_id != app.title_id) {
        state.last_active_title_id = app.title_id;
        // Clear warning latch on app switch so tighter per-app caps still warn cleanly.
        state.fired_warnings_for_session.clear();
    }

    state.daily_total_used_sec += timing.active_play_delta_sec;
    state.current_session_used_sec += timing.active_play_delta_sec;
    state.app_daily_used_sec[app.title_id] += timing.active_play_delta_sec;

    bool app_timer_active_for_current = false;
    if (!state.app_timer_title_id.empty() &&
        state.app_timer_remaining_sec > 0 &&
        app.title_id == state.app_timer_title_id) {
        app_timer_active_for_current = true;
        state.app_timer_remaining_sec -= timing.active_play_delta_sec;
    }

    // 4. Evaluate remaining budgets after billing this tick.
    const Seconds kUnlimited = std::numeric_limits<Seconds>::max();

    const Seconds rem_daily =
        (effective_daily_limit > 0)
            ? (effective_daily_limit - state.daily_total_used_sec)
            : kUnlimited;

    const Seconds effective_session_limit =
        (user_policy.session_limit_sec > 0)
            ? (user_policy.session_limit_sec + state.session_bonus_sec)
            : 0;

    const Seconds rem_session =
        (effective_session_limit > 0)
            ? (effective_session_limit - state.current_session_used_sec)
            : kUnlimited;

    const Seconds rem_app =
        (rule.action == AppPolicyAction::Limited && rule.daily_limit_sec > 0)
            ? (rule.daily_limit_sec - state.app_daily_used_sec[app.title_id])
            : kUnlimited;

    if (rem_daily <= 0) {
        state.phase = SessionPhase::DailyLocked;
        state.last_blocked_app_id = app.app_id;
        state.last_blocked_title_id = app.title_id;
        state.last_block_notify_mono_sec = clock_guard_.last_monotonic_sec();
        hal_.terminate_app(app.app_id);
        if (can_notify_critical()) {
            hal_.show_notification(is_ar ? "PS4Guard: انتهى الحد اليومي لوقت اللعب."
                                         : "PS4Guard: Daily playtime limit reached.");
        }
        record_audit(timing.trusted_wall_sec, user_id, app.title_id,
                     AuditEventType::DailyLimitReached, "Daily cap exhausted");
        record_audit(timing.trusted_wall_sec, user_id, app.title_id,
                     AuditEventType::AppTerminated, "daily_limit_reached");
        return TickOutcome::AppTerminatedOnLimit;
    }

    if (rem_app <= 0) {
        // Leave user in Idle so they can still launch other allowed titles.
        state.phase = SessionPhase::Idle;
        state.last_blocked_app_id = app.app_id;
        state.last_blocked_title_id = app.title_id;
        state.last_block_notify_mono_sec = clock_guard_.last_monotonic_sec();
        hal_.terminate_app(app.app_id);
        if (can_notify_critical()) {
            hal_.show_notification(
                is_ar ? ("PS4Guard: انتهى الوقت المسموح للعبة " + app_label + ".")
                      : ("PS4Guard: Time limit reached for " + app_label + "."));
        }
        record_audit(timing.trusted_wall_sec, user_id, app.title_id,
                     AuditEventType::AppTerminated, "app_daily_limit_reached");
        return TickOutcome::AppTerminatedOnLimit;
    }

    if (app_timer_active_for_current && state.app_timer_remaining_sec <= 0) {
        state.app_timer_title_id.clear();
        state.app_timer_remaining_sec = 0;
        state.app_timer_duration_sec = 0;
        state.app_timer_warned_60s = false;
        state.phase = SessionPhase::Idle;
        state.last_blocked_app_id = app.app_id;
        state.last_blocked_title_id = app.title_id;
        state.last_block_notify_mono_sec = clock_guard_.last_monotonic_sec();
        hal_.terminate_app(app.app_id);
        if (can_notify_critical()) {
            hal_.show_notification(
                is_ar ? ("PS4Guard: انتهى مؤقت " + app_label + ".")
                      : ("PS4Guard: Timer finished for " + app_label + "."));
        }
        record_audit(timing.trusted_wall_sec, user_id, app.title_id,
                     AuditEventType::AppTerminated, "app_timer_expired");
        return TickOutcome::AppTerminatedOnLimit;
    }

    if (app_timer_active_for_current &&
        state.app_timer_remaining_sec <= 60 &&
        !state.app_timer_warned_60s) {
        state.app_timer_warned_60s = true;
        if (can_notify_critical()) {
            hal_.show_notification(
                is_ar ? ("PS4Guard: متبقي " + format_duration_ar(state.app_timer_remaining_sec) +
                         " للعبة " + app_label + ".")
                      : ("PS4Guard: " + format_duration(state.app_timer_remaining_sec) +
                         " remaining for " + app_label + "."));
        }
        record_audit(timing.trusted_wall_sec, user_id, app.title_id,
                     AuditEventType::WarningIssued, "App timer 1m warning");
    }

    if (rem_session <= 0) {
        state.phase = SessionPhase::Cooldown;
        state.cooldown_remaining_sec = user_policy.cooldown_duration_sec;
        state.session_bonus_sec = 0;
        state.fired_warnings_for_session.clear();
        state.last_blocked_app_id = app.app_id;
        state.last_blocked_title_id = app.title_id;
        state.last_block_notify_mono_sec = clock_guard_.last_monotonic_sec();
        hal_.terminate_app(app.app_id);
        if (can_notify_critical()) {
            hal_.show_notification(
                is_ar ? ("PS4Guard: انتهت الجلسة. وقت استراحة لمدة " +
                         format_duration_ar(user_policy.cooldown_duration_sec) + ".")
                      : ("PS4Guard: Session ended. Take a " +
                         format_duration(user_policy.cooldown_duration_sec) + " break."));
        }
        record_audit(timing.trusted_wall_sec, user_id, app.title_id,
                     AuditEventType::CooldownEntered,
                     "Mandatory break for " + format_duration(user_policy.cooldown_duration_sec));
        record_audit(timing.trusted_wall_sec, user_id, app.title_id,
                     AuditEventType::AppTerminated, "session_limit_reached");
        return TickOutcome::AppTerminatedOnLimit;
    }

    const Seconds min_remaining = std::min({rem_daily, rem_session, rem_app});
    if (min_remaining < kUnlimited) {
        evaluate_warnings(user_policy, state, app.title_id, min_remaining, timing.trusted_wall_sec);
    }

    return TickOutcome::AllowedPlaying;
}

void GuardEngine::update_policy(PolicyConfig new_policy, bool notify_changes) {
    const PolicyConfig old_policy = policy_;

    // Release native browser restriction for any previously managed user removed or promoted to Admin.
    for (const auto& [old_uid, _] : policy_.user_policies) {
        if (new_policy.user_policies.count(old_uid) == 0) {
            hal_.set_user_browser_blocked(old_uid, false);
        }
    }

    policy_ = std::move(new_policy);
    for (const auto& [user_id, _] : policy_.user_policies) {
        user_states_.emplace(user_id, UserRuntimeState{});
    }
    sync_browser_restrictions(kill_switch_latched_);

    if (notify_changes && policy_.notifications.enabled) {
        emit_policy_diff_notifications(old_policy, policy_);
    }
}

bool GuardEngine::grant_bonus_time(UserId user_id, Seconds extra_sec, bool notify_user) {
    if (extra_sec <= 0) {
        return false;
    }
    UserRuntimeState& state = user_states_[user_id];
    state.daily_bonus_sec += extra_sec;
    state.session_bonus_sec += extra_sec;
    state.fired_warnings_for_session.clear();

    if (state.app_timer_remaining_sec > 0) {
        state.app_timer_remaining_sec += extra_sec;
        state.app_timer_duration_sec += extra_sec;
        state.app_timer_warned_60s = false;
    }

    if (state.phase == SessionPhase::Cooldown || state.phase == SessionPhase::DailyLocked) {
        state.cooldown_remaining_sec = 0;
        state.phase = SessionPhase::Idle;
        state.last_blocked_app_id = kNoActiveAppId;
        state.last_blocked_title_id.clear();
    }

    record_audit(clock_guard_.trusted_wall_sec(), user_id, "",
                 AuditEventType::AdminOverrideApplied,
                 "Granted bonus time: +" + format_duration(extra_sec));

    if (notify_user && policy_.notifications.enabled && policy_.notifications.time_updates &&
        hal_.get_foreground_user() == user_id) {
        const bool is_ar = resolve_notify_arabic(policy_.notifications);
        hal_.show_notification(is_ar ? ("PS4Guard: تم إضافة " + format_duration_ar(extra_sec) +
                                        " وقت لعب")
                                     : ("PS4Guard: +" + format_duration_en(extra_sec) +
                                        " playtime added"));
    }
    return true;
}

void GuardEngine::set_manual_lock(UserId user_id, bool locked, bool notify_user) {
    UserRuntimeState& state = user_states_[user_id];
    const bool was_locked = state.manual_lock_active;
    state.manual_lock_active = locked;
    state.scheduled_lock_remaining_sec = 0;
    state.scheduled_lock_duration_sec = 0;
    state.scheduled_lock_warned_60s = false;
    record_audit(clock_guard_.trusted_wall_sec(), user_id, "",
                 AuditEventType::AdminOverrideApplied,
                 locked ? "Manual account lock enabled" : "Manual account lock cleared");

    if (notify_user && was_locked != locked && policy_.notifications.enabled &&
        policy_.notifications.time_updates && hal_.get_foreground_user() == user_id) {
        const bool is_ar = resolve_notify_arabic(policy_.notifications);
        if (!locked) {
            hal_.show_notification(is_ar ? "PS4Guard: تم فك قفل الحساب"
                                         : "PS4Guard: Account unlocked");
        } else if (hal_.get_foreground_app().is_system_shell) {
            hal_.show_notification(is_ar ? "PS4Guard: تم قفل الحساب"
                                         : "PS4Guard: Account locked");
        }
    }
}

bool GuardEngine::set_app_timer(UserId user_id,
                                const TitleId& title_id,
                                Seconds duration_sec,
                                bool notify_user) {
    if (duration_sec < 0) {
        return false;
    }
    UserRuntimeState& state = user_states_[user_id];
    if (duration_sec == 0) {
        const TitleId prev_tid = state.app_timer_title_id;
        const bool was_active = (state.app_timer_remaining_sec > 0 && !prev_tid.empty());
        state.app_timer_title_id.clear();
        state.app_timer_remaining_sec = 0;
        state.app_timer_duration_sec = 0;
        state.app_timer_warned_60s = false;
        record_audit(clock_guard_.trusted_wall_sec(), user_id, prev_tid,
                     AuditEventType::AdminOverrideApplied, "App timer cancelled");
        if (notify_user && was_active && policy_.notifications.enabled &&
            policy_.notifications.time_updates && hal_.get_foreground_user() == user_id) {
            const bool is_ar = resolve_notify_arabic(policy_.notifications);
            const std::string app_label = resolve_app_display_name(prev_tid, is_ar);
            hal_.show_notification(is_ar ? ("PS4Guard: تم إلغاء مؤقت " + app_label)
                                         : ("PS4Guard: Timer cancelled for " + app_label));
        }
        return true;
    }
    if (title_id.empty()) {
        return false;
    }
    state.app_timer_title_id = title_id;
    state.app_timer_remaining_sec = duration_sec;
    state.app_timer_duration_sec = duration_sec;
    state.app_timer_warned_60s = false;
    record_audit(clock_guard_.trusted_wall_sec(), user_id, title_id,
                 AuditEventType::AdminOverrideApplied,
                 "App timer set: " + format_duration(duration_sec));
    if (notify_user && policy_.notifications.enabled && policy_.notifications.time_updates &&
        hal_.get_foreground_user() == user_id) {
        const bool is_ar = resolve_notify_arabic(policy_.notifications);
        const std::string app_label = resolve_app_display_name(title_id, is_ar);
        hal_.show_notification(is_ar ? ("PS4Guard: تم تعيين " + format_duration_ar(duration_sec) +
                                        " للعبة " + app_label)
                                     : ("PS4Guard: " + app_label + " timer set to " +
                                        format_duration_en(duration_sec)));
    }
    return true;
}

bool GuardEngine::set_scheduled_lock(UserId user_id, Seconds delay_sec, bool notify_user) {
    if (delay_sec < 0) {
        return false;
    }
    UserRuntimeState& state = user_states_[user_id];
    if (delay_sec == 0) {
        const bool was_active = (state.scheduled_lock_remaining_sec > 0);
        state.scheduled_lock_remaining_sec = 0;
        state.scheduled_lock_duration_sec = 0;
        state.scheduled_lock_warned_60s = false;
        record_audit(clock_guard_.trusted_wall_sec(), user_id, "",
                     AuditEventType::AdminOverrideApplied, "Scheduled account lock cancelled");
        if (notify_user && was_active && policy_.notifications.enabled &&
            policy_.notifications.time_updates && hal_.get_foreground_user() == user_id) {
            const bool is_ar = resolve_notify_arabic(policy_.notifications);
            hal_.show_notification(is_ar ? "PS4Guard: تم إلغاء مؤقت قفل الحساب"
                                         : "PS4Guard: Scheduled account lock cancelled");
        }
        return true;
    }
    state.scheduled_lock_remaining_sec = delay_sec;
    state.scheduled_lock_duration_sec = delay_sec;
    state.scheduled_lock_warned_60s = false;
    record_audit(clock_guard_.trusted_wall_sec(), user_id, "",
                 AuditEventType::AdminOverrideApplied,
                 "Scheduled account lock set: " + format_duration(delay_sec));
    if (notify_user && policy_.notifications.enabled && policy_.notifications.time_updates &&
        hal_.get_foreground_user() == user_id) {
        const bool is_ar = resolve_notify_arabic(policy_.notifications);
        hal_.show_notification(is_ar ? ("PS4Guard: سيتم قفل الحساب بعد " +
                                        format_duration_ar(delay_sec))
                                     : ("PS4Guard: Account will lock in " +
                                        format_duration_en(delay_sec)));
    }
    return true;
}

void GuardEngine::notify_pin_changed() {
    if (!policy_.notifications.enabled || !policy_.notifications.security_pin) {
        return;
    }
    const bool is_ar = resolve_notify_arabic(policy_.notifications);
    hal_.show_notification(is_ar ? "PS4Guard: تم تغيير رمز PIN الأدمن"
                                 : "PS4Guard: Admin PIN has been changed");
}

std::pair<std::string, std::string> GuardEngine::send_test_notification(
    std::optional<NotificationLang> override_lang) {
    const bool is_ar = resolve_notify_arabic(policy_.notifications, override_lang);
    const std::string lang_str = is_ar ? "ar" : "en";
    const std::string msg = is_ar
                                ? "PS4Guard: إشعار تجريبي - النظام يعمل بنجاح"
                                : "PS4Guard: Test notification - System is working properly";
    hal_.show_notification(msg);
    return {lang_str, msg};
}

void GuardEngine::sync_authoritative_time(Seconds authoritative_wall_sec) {
    clock_guard_.sync_authoritative_wall_clock(authoritative_wall_sec);
}

bool GuardEngine::terminate_foreground_app_by_admin() {
    const ForegroundApp app = hal_.get_foreground_app();
    if (app.app_id == kNoActiveAppId || app.is_system_shell || app.title_id.empty()) {
        return false;
    }

    const UserId active_user = hal_.get_foreground_user();
    if (!hal_.terminate_app(app.app_id)) {
        return false;
    }

    const auto it = user_states_.find(active_user);
    if (it != user_states_.end() && it->second.phase == SessionPhase::Playing) {
        it->second.phase = SessionPhase::Idle;
    }

    if (can_notify_critical()) {
        const bool is_ar = resolve_notify_arabic(policy_.notifications);
        hal_.show_notification(is_ar ? "PS4Guard: تم إغلاق التطبيق من قِبل الأدمن."
                                     : "PS4Guard: Application closed by parent.");
    }
    record_audit(clock_guard_.trusted_wall_sec(), active_user, app.title_id,
                 AuditEventType::AdminOverrideApplied,
                 "Parent terminated active application remotely");
    return true;
}

void GuardEngine::record_external_audit(UserId user_id,
                                        const TitleId& title_id,
                                        AuditEventType type,
                                        const std::string& detail) {
    record_audit(clock_guard_.trusted_wall_sec(), user_id, title_id, type, detail);
}

void GuardEngine::restore_user_states(std::unordered_map<UserId, UserRuntimeState> states) {
    user_states_ = std::move(states);
    for (const auto& [user_id, _] : policy_.user_policies) {
        user_states_.emplace(user_id, UserRuntimeState{});
    }
}

RuntimeSnapshot GuardEngine::capture_runtime_snapshot() const {
    RuntimeSnapshot snapshot;
    snapshot.schema_version = 1;
    snapshot.last_trusted_wall_sec = clock_guard_.trusted_wall_sec();
    snapshot.clock_tamper_latched = clock_guard_.is_tamper_latched();
    snapshot.tamper_wall_offset_sec = clock_guard_.tamper_wall_offset_sec();
    snapshot.user_states = user_states_;
    snapshot.audit_log.assign(audit_log_.begin(), audit_log_.end());
    return snapshot;
}

void GuardEngine::restore_runtime_snapshot(RuntimeSnapshot snapshot) {
    clock_guard_.restore_state(snapshot.last_trusted_wall_sec,
                               snapshot.clock_tamper_latched,
                               snapshot.tamper_wall_offset_sec);

    audit_log_.clear();
    const std::size_t start_idx =
        (snapshot.audit_log.size() > kMaxAuditEvents)
            ? (snapshot.audit_log.size() - kMaxAuditEvents)
            : 0;
    for (std::size_t i = start_idx; i < snapshot.audit_log.size(); ++i) {
        audit_log_.push_back(std::move(snapshot.audit_log[i]));
    }

    restore_user_states(std::move(snapshot.user_states));
}

void GuardEngine::sync_browser_restrictions(bool force_allow_all) {
    static const TitleId kWebBrowserTitle = "NPXS20102";
    for (const auto& [user_id, user_policy] : policy_.user_policies) {
        if (policy_.admin_user_ids.count(user_id) > 0) {
            continue;
        }
        const bool block_browser =
            !force_allow_all &&
            (resolve_app_rule(user_policy, kWebBrowserTitle).action == AppPolicyAction::Block);
        hal_.set_user_browser_blocked(user_id, block_browser);
    }
}

bool GuardEngine::advance_background_timers(const TickTiming& timing, UserId active_user) {
    const std::int64_t current_day = day_index_from_wall(timing.trusted_wall_sec);
    bool active_user_just_auto_locked = false;

    for (auto& [user_id, state] : user_states_) {
        if (state.last_reset_day_index < 0) {
            state.last_reset_day_index = current_day;
        } else if (current_day > state.last_reset_day_index) {
            state.daily_total_used_sec = 0;
            state.current_session_used_sec = 0;
            state.daily_bonus_sec = 0;
            state.session_bonus_sec = 0;
            state.app_daily_used_sec.clear();
            state.fired_warnings_for_session.clear();
            state.app_timer_title_id.clear();
            state.app_timer_remaining_sec = 0;
            state.app_timer_duration_sec = 0;
            state.app_timer_warned_60s = false;
            state.last_reset_day_index = current_day;
            if (state.phase == SessionPhase::DailyLocked) {
                state.phase = SessionPhase::Idle;
                state.last_blocked_app_id = kNoActiveAppId;
                state.last_blocked_title_id.clear();
            }
            record_audit(timing.trusted_wall_sec, user_id, "",
                         AuditEventType::DailyUsageReset, "Trusted day boundary crossed");
        }

        // Cooldowns advance even while another account (e.g., parent) uses the console.
        if (state.phase == SessionPhase::Cooldown) {
            state.cooldown_remaining_sec -= timing.elapsed_mono_delta_sec;
            if (state.cooldown_remaining_sec <= 0) {
                state.cooldown_remaining_sec = 0;
                state.current_session_used_sec = 0;
                state.session_bonus_sec = 0;
                state.fired_warnings_for_session.clear();
                state.last_blocked_app_id = kNoActiveAppId;
                state.last_blocked_title_id.clear();
                state.phase = SessionPhase::Idle;
                if (user_id == active_user && can_notify_critical()) {
                    const bool is_ar = resolve_notify_arabic(policy_.notifications);
                    hal_.show_notification(is_ar ? "PS4Guard: انتهت الاستراحة، يمكنك اللعب الآن."
                                                 : "PS4Guard: Break finished. You can play again.");
                }
                record_audit(timing.trusted_wall_sec, user_id, "",
                             AuditEventType::CooldownCleared, "Break completed");
            }
        }

        // Scheduled account lock counts down continuously in the background.
        if (state.scheduled_lock_remaining_sec > 0) {
            if (state.manual_lock_active) {
                state.scheduled_lock_remaining_sec = 0;
                state.scheduled_lock_duration_sec = 0;
                state.scheduled_lock_warned_60s = false;
            } else {
                state.scheduled_lock_remaining_sec -= timing.elapsed_mono_delta_sec;
                if (state.scheduled_lock_remaining_sec <= 0) {
                    state.scheduled_lock_remaining_sec = 0;
                    state.scheduled_lock_duration_sec = 0;
                    state.scheduled_lock_warned_60s = false;
                    state.manual_lock_active = true;
                    record_audit(timing.trusted_wall_sec, user_id, "",
                                 AuditEventType::AdminOverrideApplied,
                                 "Scheduled account lock activated");
                    if (user_id == active_user) {
                        active_user_just_auto_locked = true;
                    }
                } else if (state.scheduled_lock_remaining_sec <= 60 &&
                           !state.scheduled_lock_warned_60s) {
                    state.scheduled_lock_warned_60s = true;
                    if (user_id == active_user && can_notify_critical()) {
                        const bool is_ar = resolve_notify_arabic(policy_.notifications);
                        hal_.show_notification(
                            is_ar ? ("PS4Guard: سيتم قفل الحساب بعد " +
                                     format_duration_ar(state.scheduled_lock_remaining_sec) + ".")
                                  : ("PS4Guard: Account will lock in " +
                                     format_duration(state.scheduled_lock_remaining_sec) + "."));
                    }
                    record_audit(timing.trusted_wall_sec, user_id, "",
                                 AuditEventType::WarningIssued, "Scheduled lock 1m warning");
                }
            }
        }
    }
    return active_user_just_auto_locked;
}

bool GuardEngine::is_within_allowed_schedule(const UserPolicy& user_policy,
                                             Seconds trusted_wall_sec) {
    if (!user_policy.schedule_enabled) {
        return true;
    }
    const int start = user_policy.allowed_start_min;
    const int end = user_policy.allowed_end_min;
    // Full-Time (24/7): identical start & end (e.g. 00:00->00:00, 12:00->12:00)
    // or full-day windows 00:00->23:59 / 00:00->24:00.
    if (start == end || (start == 0 && (end == 1439 || end == 1440))) {
        return true;
    }

    const Seconds local_sec =
        trusted_wall_sec + static_cast<Seconds>(user_policy.tz_offset_min) * 60;
    const Seconds day_sec = ((local_sec % kSecondsPerDay) + kSecondsPerDay) % kSecondsPerDay;
    const int cur_min = static_cast<int>(day_sec / 60);

    if (start < end) {
        return cur_min >= start && cur_min < end;
    }
    // Overnight window (e.g., 20:00 -> 02:00).
    return cur_min >= start || cur_min < end;
}

AppRule GuardEngine::resolve_app_rule_for(const PolicyConfig& policy,
                                          const UserPolicy& user_policy,
                                          const TitleId& title_id) {
    // Global admin-only / managed-blocked titles (e.g., Companion PKG) are ALWAYS blocked
    // for all managed accounts regardless of Blacklist/Whitelist mode, while Admin is exempt.
    if (policy.global_blocked_apps.count(title_id) > 0) {
        return AppRule{AppPolicyAction::Block, 0};
    }

    const bool whitelist_mode =
        (user_policy.app_filter_mode == AppFilterMode::Whitelist) ||
        (user_policy.default_action == AppPolicyAction::Block);

    const auto rule_it = user_policy.app_rules.find(title_id);
    const bool has_limited_rule =
        (rule_it != user_policy.app_rules.end() && rule_it->second.action == AppPolicyAction::Limited);

    if (whitelist_mode) {
        const bool in_allowed = (user_policy.allowed_apps.count(title_id) > 0);
        const bool legacy_allowed =
            user_policy.allowed_apps.empty() &&
            (rule_it != user_policy.app_rules.end() &&
             (rule_it->second.action == AppPolicyAction::Allow ||
              rule_it->second.action == AppPolicyAction::Limited));
        if (in_allowed || legacy_allowed) {
            return has_limited_rule ? rule_it->second : AppRule{AppPolicyAction::Allow, 0};
        }
        return AppRule{AppPolicyAction::Block, 0};
    }

    // Blacklist mode: everything is allowed unless explicitly listed in blocked_apps
    // (or marked Block in legacy app_rules when blocked_apps is empty).
    if (user_policy.blocked_apps.count(title_id) > 0) {
        return AppRule{AppPolicyAction::Block, 0};
    }
    if (rule_it != user_policy.app_rules.end()) {
        if (rule_it->second.action == AppPolicyAction::Limited) {
            return rule_it->second;
        }
        if (rule_it->second.action == AppPolicyAction::Block && user_policy.blocked_apps.empty()) {
            return rule_it->second;
        }
    }
    return AppRule{AppPolicyAction::Allow, 0};
}

AppRule GuardEngine::resolve_app_rule(const UserPolicy& user_policy,
                                      const TitleId& title_id) const {
    return resolve_app_rule_for(policy_, user_policy, title_id);
}

bool GuardEngine::resolve_notify_arabic(const NotificationSettings& settings,
                                        std::optional<NotificationLang> override_lang) const {
    const NotificationLang eff = override_lang.value_or(settings.language);
    if (eff == NotificationLang::Ar) {
        return true;
    }
    if (eff == NotificationLang::En) {
        return false;
    }
    return hal_.get_system_language() == "ar";
}

bool GuardEngine::can_notify_critical() const {
    return policy_.notifications.enabled && policy_.notifications.critical_warnings;
}

std::string GuardEngine::resolve_app_display_name(const TitleId& title_id, bool is_ar) const {
    if (title_id == "NPXS20102") {
        return is_ar ? "المتصفح" : "Web Browser";
    }
    for (const auto& app : hal_.list_installed_apps(false)) {
        if (app.title_id == title_id && !app.title.empty()) {
            return app.title;
        }
    }
    return title_id;
}

std::string GuardEngine::resolve_user_display_name(UserId uid, const PolicyConfig& pol) const {
    std::string name = hal_.get_user_name(uid);
    if (!name.empty()) {
        return name;
    }
    const auto it = pol.user_policies.find(uid);
    if (it != pol.user_policies.end() && !it->second.display_name.empty()) {
        return it->second.display_name;
    }
    return std::to_string(uid);
}

void GuardEngine::emit_policy_diff_notifications(const PolicyConfig& old_policy,
                                                 const PolicyConfig& new_policy) {
    constexpr Seconds kPolicyNotifyCooldownSec = 4;
    const Seconds mono_now = hal_.read_clocks().monotonic_sec;
    if (last_policy_notify_mono_sec_ >= 0 &&
        (mono_now - last_policy_notify_mono_sec_) < kPolicyNotifyCooldownSec) {
        return;
    }

    auto emit_once = [&](const std::string& msg) {
        hal_.show_notification(msg);
        last_policy_notify_mono_sec_ = mono_now;
    };

    const NotificationSettings& cfg = new_policy.notifications;
    const bool is_ar = resolve_notify_arabic(cfg);

    auto role_of = [](const PolicyConfig& p, UserId uid) -> int {
        if (p.admin_user_ids.count(uid) > 0) return 2;   // Admin
        if (p.user_policies.count(uid) > 0) return 1;    // Managed
        return 0;                                         // Unassigned
    };

    // 1. Account Roles Diff (global: sent directly regardless of active console user).
    if (cfg.account_roles) {
        std::set<UserId> all_uids;
        for (UserId uid : old_policy.admin_user_ids) all_uids.insert(uid);
        for (UserId uid : new_policy.admin_user_ids) all_uids.insert(uid);
        for (const auto& [uid, _] : old_policy.user_policies) all_uids.insert(uid);
        for (const auto& [uid, _] : new_policy.user_policies) all_uids.insert(uid);

        std::vector<std::pair<UserId, int>> role_changes;
        for (UserId uid : all_uids) {
            const int old_r = role_of(old_policy, uid);
            const int new_r = role_of(new_policy, uid);
            if (old_r != new_r) {
                role_changes.emplace_back(uid, new_r);
            }
        }

        if (role_changes.size() == 1) {
            const UserId uid = role_changes[0].first;
            const int new_r = role_changes[0].second;
            const std::string uname = resolve_user_display_name(
                uid, new_r == 1 ? new_policy : old_policy);
            if (new_r == 2) {
                emit_once(is_ar ? ("PS4Guard: تم تعيين " + uname + " كحساب أدمن")
                                : ("PS4Guard: " + uname + " is now an Admin"));
            } else if (new_r == 1) {
                emit_once(is_ar ? ("PS4Guard: تم تعيين " + uname + " كحساب مُدار")
                                : ("PS4Guard: " + uname + " is now Managed"));
            } else {
                emit_once(is_ar ? ("PS4Guard: تم إزالة التقييد عن " + uname)
                                : ("PS4Guard: " + uname + " is no longer managed"));
            }
        } else if (role_changes.size() > 1) {
            const std::size_t cnt = role_changes.size();
            emit_once(
                is_ar ? ("PS4Guard: تم تحديث أدوار " + std::to_string(cnt) + " حسابات")
                      : ("PS4Guard: Updated roles for " + std::to_string(cnt) + " accounts"));
        }
    }

    // 2. Time & App Access Diffs apply ONLY when the affected managed user is active on PS4.
    const UserId active_uid = hal_.get_foreground_user();
    const auto old_it = old_policy.user_policies.find(active_uid);
    const auto new_it = new_policy.user_policies.find(active_uid);
    if (old_it == old_policy.user_policies.end() || new_it == new_policy.user_policies.end()) {
        return;
    }

    const UserPolicy& old_up = old_it->second;
    const UserPolicy& new_up = new_it->second;

    if (cfg.time_updates) {
        auto is_fulltime = [](const UserPolicy& u) {
            return !u.schedule_enabled ||
                   u.allowed_start_min == u.allowed_end_min ||
                   (u.allowed_start_min == 0 &&
                    (u.allowed_end_min == 1439 || u.allowed_end_min == 1440));
        };
        const bool old_ft = is_fulltime(old_up);
        const bool new_ft = is_fulltime(new_up);
        const bool sched_changed =
            (old_ft != new_ft) ||
            (!new_ft && (old_up.allowed_start_min != new_up.allowed_start_min ||
                         old_up.allowed_end_min != new_up.allowed_end_min));

        if (old_up.daily_total_limit_sec != new_up.daily_total_limit_sec) {
            if (new_up.daily_total_limit_sec == 0) {
                emit_once(
                    is_ar ? "PS4Guard: تم تفعيل وضع الوقت المفتوح (غير محدود)"
                          : "PS4Guard: Playtime limit set to Unlimited");
            } else {
                emit_once(
                    is_ar ? ("PS4Guard: تم تعيين وقت اللعب إلى " +
                             format_hm_ar(new_up.daily_total_limit_sec))
                          : ("PS4Guard: Playtime limit set to " +
                             format_hm_en(new_up.daily_total_limit_sec)));
            }
        } else if (old_up.session_limit_sec != new_up.session_limit_sec) {
            if (new_up.session_limit_sec == 0) {
                emit_once(is_ar ? "PS4Guard: تم إلغاء حد الجلسة"
                                : "PS4Guard: Session limit disabled");
            } else {
                emit_once(
                    is_ar ? ("PS4Guard: تم تعيين مدة الجلسة إلى " +
                             format_hm_ar(new_up.session_limit_sec))
                          : ("PS4Guard: Session limit set to " +
                             format_hm_en(new_up.session_limit_sec)));
            }
        } else if (sched_changed) {
            if (new_ft) {
                emit_once(is_ar ? "PS4Guard: تم تفعيل وضع 24/7 المفتوح"
                                : "PS4Guard: 24/7 Full-Time schedule enabled");
            } else {
                emit_once(is_ar ? "PS4Guard: تم تحديث جدول أوقات السماح"
                                : "PS4Guard: Allowed schedule hours updated");
            }
        }
    }

    if (cfg.app_access) {
        const bool old_wl = (old_up.app_filter_mode == AppFilterMode::Whitelist) ||
                            (old_up.default_action == AppPolicyAction::Block);
        const bool new_wl = (new_up.app_filter_mode == AppFilterMode::Whitelist) ||
                            (new_up.default_action == AppPolicyAction::Block);
        if (old_wl != new_wl) {
            emit_once(
                is_ar ? (new_wl ? "PS4Guard: تم التبديل إلى القائمة البيضاء (Whitelist)"
                                : "PS4Guard: تم التبديل إلى القائمة السوداء (Blacklist)")
                      : (new_wl ? "PS4Guard: Switched to Whitelist mode"
                                : "PS4Guard: Switched to Blacklist mode"));
            return;
        }

        std::set<TitleId> candidates;
        candidates.insert("NPXS20102");
        for (const auto& t : old_up.blocked_apps) candidates.insert(t);
        for (const auto& t : new_up.blocked_apps) candidates.insert(t);
        for (const auto& t : old_up.allowed_apps) candidates.insert(t);
        for (const auto& t : new_up.allowed_apps) candidates.insert(t);
        for (const auto& t : old_policy.global_blocked_apps) candidates.insert(t);
        for (const auto& t : new_policy.global_blocked_apps) candidates.insert(t);

        std::vector<TitleId> newly_blocked;
        std::vector<TitleId> newly_allowed;
        for (const auto& tid : candidates) {
            const bool was_blk =
                (resolve_app_rule_for(old_policy, old_up, tid).action == AppPolicyAction::Block);
            const bool now_blk =
                (resolve_app_rule_for(new_policy, new_up, tid).action == AppPolicyAction::Block);
            if (!was_blk && now_blk) {
                newly_blocked.push_back(tid);
            } else if (was_blk && !now_blk) {
                newly_allowed.push_back(tid);
            }
        }

        if (newly_blocked.size() == 1 && newly_allowed.empty()) {
            const std::string name = resolve_app_display_name(newly_blocked[0], is_ar);
            emit_once(is_ar ? ("PS4Guard: تم حظر " + name)
                            : ("PS4Guard: " + name + " is now blocked"));
        } else if (newly_allowed.size() == 1 && newly_blocked.empty()) {
            const std::string name = resolve_app_display_name(newly_allowed[0], is_ar);
            emit_once(is_ar ? ("PS4Guard: " + name + " أصبحت متاحة الآن")
                            : ("PS4Guard: " + name + " is now available"));
        } else if (newly_blocked.size() > 1 && newly_allowed.empty()) {
            const std::string first = resolve_app_display_name(newly_blocked[0], is_ar);
            const std::size_t rest = newly_blocked.size() - 1;
            emit_once(
                is_ar ? ("PS4Guard: تم حظر " + first + " و " + std::to_string(rest) +
                         " ألعاب أخرى")
                      : ("PS4Guard: " + first + " and " + std::to_string(rest) +
                         " more apps blocked"));
        } else if (newly_allowed.size() > 1 && newly_blocked.empty()) {
            const std::string first = resolve_app_display_name(newly_allowed[0], is_ar);
            const std::size_t rest = newly_allowed.size() - 1;
            emit_once(
                is_ar ? ("PS4Guard: تم إتاحة " + first + " و " + std::to_string(rest) +
                         " ألعاب أخرى")
                      : ("PS4Guard: " + first + " and " + std::to_string(rest) +
                         " more apps available"));
        } else if (!newly_blocked.empty() && !newly_allowed.empty()) {
            const std::size_t total = newly_blocked.size() + newly_allowed.size();
            emit_once(
                is_ar ? ("PS4Guard: تم تحديث صلاحيات " + std::to_string(total) + " ألعاب")
                      : ("PS4Guard: Updated access for " + std::to_string(total) + " apps"));
        }
    }
}

std::string GuardEngine::format_hm_ar(Seconds sec) {
    if (sec <= 0) return "0 د";
    if (sec < 60) return "< 1 د";
    const Seconds total_min = sec / 60;
    const Seconds h = total_min / 60;
    const Seconds m = total_min % 60;
    if (h > 0 && m > 0) return std::to_string(h) + " س " + std::to_string(m) + " د";
    if (h > 0) return std::to_string(h) + " س";
    return std::to_string(m) + " د";
}

std::string GuardEngine::format_hm_en(Seconds sec) {
    if (sec <= 0) return "0m";
    if (sec < 60) return "< 1m";
    const Seconds total_min = sec / 60;
    const Seconds h = total_min / 60;
    const Seconds m = total_min % 60;
    if (h > 0 && m > 0) return std::to_string(h) + "h " + std::to_string(m) + "m";
    if (h > 0) return std::to_string(h) + "h";
    return std::to_string(m) + "m";
}

std::string GuardEngine::format_duration_ar(Seconds sec) {
    if (sec < 0) sec = 0;
    if (sec >= 3600) return format_hm_ar(sec);
    if (sec >= 60) {
        const Seconds mins = sec / 60;
        if (mins == 1) return "دقيقة واحدة";
        if (mins == 2) return "دقيقتين";
        if (mins >= 3 && mins <= 10) return std::to_string(mins) + " دقائق";
        return std::to_string(mins) + " دقيقة";
    }
    return std::to_string(sec) + " ث";
}

std::string GuardEngine::format_duration_en(Seconds sec) {
    if (sec < 0) sec = 0;
    if (sec >= 3600) return format_hm_en(sec);
    if (sec >= 60) {
        const Seconds mins = sec / 60;
        const Seconds rem = sec % 60;
        if (rem == 0) return std::to_string(mins) + " min";
        return std::to_string(mins) + "m " + std::to_string(rem) + "s";
    }
    return std::to_string(sec) + "s";
}

void GuardEngine::evaluate_warnings(const UserPolicy& user_policy,
                                    UserRuntimeState& state,
                                    const TitleId& title_id,
                                    Seconds min_remaining_sec,
                                    Seconds trusted_wall_sec) {
    Seconds tightest_crossed = -1;
    for (Seconds threshold : user_policy.warning_thresholds_sec) {
        if (threshold > 0 && min_remaining_sec <= threshold) {
            if (tightest_crossed < 0 || threshold < tightest_crossed) {
                tightest_crossed = threshold;
            }
        }
    }

    if (tightest_crossed < 0) {
        return;
    }

    if (state.fired_warnings_for_session.count(tightest_crossed) > 0) {
        return;
    }

    // Latch this threshold and all larger ones so a late-started app never fires an
    // out-of-order warning after a tighter one.
    for (Seconds threshold : user_policy.warning_thresholds_sec) {
        if (threshold >= tightest_crossed) {
            state.fired_warnings_for_session.insert(threshold);
        }
    }

    if (can_notify_critical()) {
        const bool is_ar = resolve_notify_arabic(policy_.notifications);
        hal_.show_notification(
            is_ar ? ("PS4Guard: متبقي " + format_duration_ar(min_remaining_sec) + " من وقت اللعب.")
                  : ("PS4Guard: " + format_duration(min_remaining_sec) + " remaining."));
    }
    record_audit(trusted_wall_sec, user_policy.user_id, title_id,
                 AuditEventType::WarningIssued,
                 "Threshold " + format_duration(tightest_crossed) + " crossed");
}

void GuardEngine::block_app_with_notice(UserId user_id,
                                        const ForegroundApp& app,
                                        UserRuntimeState& state,
                                        const std::string& notice,
                                        const std::string& reason,
                                        Seconds mono_now_sec,
                                        Seconds trusted_wall_sec) {
    hal_.terminate_app(app.app_id);

    // Notify and audit at most once per blocked app instance (AppId), never spamming
    // repeated countdown notices while the same app is closing or left open in Dry-Run.
    if (state.last_blocked_app_id != app.app_id) {
        if (can_notify_critical()) {
            hal_.show_notification(notice);
        }
        state.last_blocked_app_id = app.app_id;
        state.last_blocked_title_id = app.title_id;
        state.last_block_notify_mono_sec = mono_now_sec;
        record_audit(trusted_wall_sec, user_id, app.title_id,
                     AuditEventType::AppTerminated, reason);
    }
}

void GuardEngine::record_audit(Seconds wall_sec,
                               UserId user_id,
                               const TitleId& title_id,
                               AuditEventType type,
                               const std::string& detail) {
    if (audit_log_.size() >= kMaxAuditEvents) {
        audit_log_.pop_front();
    }
    audit_log_.push_back(AuditEvent{wall_sec, user_id, title_id, type, detail});
}

std::string GuardEngine::format_duration(Seconds sec) {
    if (sec < 0) {
        sec = 0;
    }
    const Seconds minutes = sec / 60;
    const Seconds remainder = sec % 60;

    std::ostringstream oss;
    if (minutes > 0 && remainder > 0) {
        oss << minutes << "m " << remainder << "s";
    } else if (minutes > 0) {
        oss << minutes << "m";
    } else {
        oss << remainder << "s";
    }
    return oss.str();
}

}  // namespace ps4guard