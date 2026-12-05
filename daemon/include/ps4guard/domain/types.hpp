#pragma once

#include <cstdint>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace ps4guard {

// Mirrors Orbis SceUserServiceUserId (-1 indicates no active foreground user).
using UserId = std::int32_t;
// Mirrors Orbis application handle (<= 0 indicates shell/no big app running).
using AppId = std::int32_t;
// Canonical PS4 Title ID (e.g. "CUSA03041", "NPXS20102" for Web Browser).
using TitleId = std::string;
using Seconds = std::int64_t;

inline constexpr UserId kInvalidUserId = -1;
inline constexpr AppId kNoActiveAppId = 0;
inline constexpr const char* kCompanionTitleId = "PSGD00001";

// Tick deltas larger than this threshold indicate process suspension (e.g., Rest Mode)
// rather than active gameplay; we never bill suspended time against playtime budgets.
inline constexpr Seconds kMaxTickDeltaSec = 5;

// Allowed divergence between wall clock and monotonic-anchored time before flagging tamper.
inline constexpr Seconds kClockTamperThresholdSec = 120;

// Prevents notification spam if Orbis takes multiple ticks to tear down a blocked process.
inline constexpr Seconds kBlockNotifyCooldownSec = 5;

// Cap audit ring buffer to keep persisted state.json compact (< 25 KB on PS4 HDD).
inline constexpr std::size_t kMaxAuditEvents = 200;

enum class AppPolicyAction {
    Allow,
    Block,
    Limited
};

enum class AppFilterMode {
    Blacklist,
    Whitelist
};

struct InstalledAppInfo {
    TitleId title_id;
    std::string title;
    std::string category;
    bool is_homebrew = false;
};

enum class SessionPhase {
    Idle,
    Playing,
    Cooldown,
    DailyLocked
};

enum class AuditEventType {
    SessionStarted,
    WarningIssued,
    AppTerminated,
    CooldownEntered,
    CooldownCleared,
    DailyLimitReached,
    DailyUsageReset,
    ClockTamperDetected,
    KillSwitchEngaged,
    AdminOverrideApplied,
    AuthLockoutTriggered,
    PolicyUpdated,
    PinChanged
};

struct AppRule {
    AppPolicyAction action = AppPolicyAction::Allow;
    // Only enforced when action == AppPolicyAction::Limited. Zero means no per-app cap.
    Seconds daily_limit_sec = 0;
};

struct UserPolicy {
    UserId user_id = kInvalidUserId;
    std::string display_name;

    // Filter mode controlling whether blocked_apps (Blacklist) or allowed_apps (Whitelist) applies.
    AppFilterMode app_filter_mode = AppFilterMode::Blacklist;
    // Retained independently so switching between Blacklist and Whitelist never loses user lists.
    std::unordered_set<TitleId> blocked_apps;
    std::unordered_set<TitleId> allowed_apps;

    // Legacy fallback mirrored with app_filter_mode for backward compatibility.
    AppPolicyAction default_action = AppPolicyAction::Allow;

    // Zero disables the respective limit.
    Seconds daily_total_limit_sec = 7200;
    Seconds session_limit_sec = 3600;
    Seconds cooldown_duration_sec = 1800;

    // Optional daily allowed hours (curfew) evaluated in local time (trusted_wall_sec + tz_offset_min * 60).
    bool schedule_enabled = false;
    int allowed_start_min = 0;    // 0..1439 (e.g. 480 = 08:00)
    int allowed_end_min = 1440;   // 1..1440 (e.g. 1320 = 22:00)
    int tz_offset_min = 0;        // -720..840 (e.g. +180 = UTC+3)

    // Pre-cutoff notification offsets in seconds (e.g., 5m and 1m warnings).
    std::vector<Seconds> warning_thresholds_sec = {300, 60};

    std::unordered_map<TitleId, AppRule> app_rules;
};

enum class NotificationLang {
    Auto,
    Ar,
    En
};

struct NotificationSettings {
    bool enabled = true;
    NotificationLang language = NotificationLang::Auto;
    bool time_updates = true;
    bool app_access = true;
    bool account_roles = true;
    bool security_pin = true;
    bool critical_warnings = true;
};

struct PolicyConfig {
    std::uint32_t schema_version = 1;
    std::unordered_set<UserId> admin_user_ids;
    // Titles blocked automatically for all managed accounts while remaining open to Admins.
    std::unordered_set<TitleId> global_blocked_apps = {kCompanionTitleId};
    NotificationSettings notifications;
    std::unordered_map<UserId, UserPolicy> user_policies;
};

struct UserRuntimeState {
    SessionPhase phase = SessionPhase::Idle;
    Seconds daily_total_used_sec = 0;
    Seconds current_session_used_sec = 0;
    Seconds cooldown_remaining_sec = 0;

    // Separated so a one-time parent bonus unlocks the current session without
    // permanently inflating every subsequent session for the rest of the day.
    Seconds daily_bonus_sec = 0;
    Seconds session_bonus_sec = 0;

    std::int64_t last_reset_day_index = -1;
    bool manual_lock_active = false;

    // Quick per-app countdown timer (closes only app_timer_title_id when it expires).
    TitleId app_timer_title_id;
    Seconds app_timer_remaining_sec = 0;
    Seconds app_timer_duration_sec = 0;
    bool app_timer_warned_60s = false;

    // Scheduled account lock countdown (activates manual_lock_active when it reaches 0).
    Seconds scheduled_lock_remaining_sec = 0;
    Seconds scheduled_lock_duration_sec = 0;
    bool scheduled_lock_warned_60s = false;

    std::unordered_map<TitleId, Seconds> app_daily_used_sec;
    std::unordered_set<Seconds> fired_warnings_for_session;

    TitleId last_active_title_id;
    TitleId last_blocked_title_id;
    AppId last_blocked_app_id = kNoActiveAppId;
    Seconds last_block_notify_mono_sec = -kBlockNotifyCooldownSec;
};

struct AuditEvent {
    Seconds timestamp_wall_sec = 0;
    UserId user_id = kInvalidUserId;
    TitleId title_id;
    AuditEventType type = AuditEventType::SessionStarted;
    std::string detail;
};

struct RuntimeSnapshot {
    std::uint32_t schema_version = 1;
    // Persisted so a cold reboot after a forward or backward PS4 Settings clock change
    // cannot forge a midnight rollover or rewind cooldown timers.
    Seconds last_trusted_wall_sec = 0;
    bool clock_tamper_latched = false;
    Seconds tamper_wall_offset_sec = 0;
    std::unordered_map<UserId, UserRuntimeState> user_states;
    std::vector<AuditEvent> audit_log;
};
}  // namespace ps4guard