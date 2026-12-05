#pragma once

#include <cstdint>
#include <string>
#include <sys/types.h>
#include <unordered_map>
#include <vector>

#include "ps4guard/hal/system_hal.hpp"

namespace ps4guard {

// Production PS4 hardware abstraction layer targeting Orbis OS (FreeBSD 9 / GoldHEN ELF).
// Supports a safe Dry-Run mode for initial bring-up on new firmwares: telemetry, user/app
// discovery, and notifications run live while process termination is simulated.
class OrbisSystemHal final : public ISystemHal {
public:
    explicit OrbisSystemHal(bool dry_run_mode);
    ~OrbisSystemHal() override;

    OrbisSystemHal(const OrbisSystemHal&) = delete;
    OrbisSystemHal& operator=(const OrbisSystemHal&) = delete;

    // Initializes Orbis UserService with normal thread priority and drains initial events.
    // LncUtil is NOT initialized on boot to avoid SceShellCore IPC contention during user switches.
    bool initialize();

    bool is_dry_run() const { return dry_run_mode_; }
    static int last_hal_stage();

    UserId get_foreground_user() const override;
    ForegroundApp get_foreground_app() const override;
    bool terminate_app(AppId app_id) override;
    void show_notification(const std::string& message) override;
    ClockSample read_clocks() const override;
    bool is_kill_switch_present() const override;
    std::vector<SystemUserInfo> list_logged_in_users() const override;
    std::vector<SystemUserInfo> list_all_users() const override;
    std::string get_user_name(UserId user_id) const override;
    std::string get_system_language() const override;
    void set_fast_app_scan(bool enabled) const override;
    std::vector<InstalledAppInfo> list_installed_apps(bool force_refresh = false) const override;
    void set_user_browser_blocked(UserId user_id, bool blocked) override;

    bool read_file(const std::string& path, std::string& out_content) const override;
    bool atomic_write_file(const std::string& path, const std::string& content) override;

private:
    static Seconds read_monotonic_sec();
    void drain_user_events(Seconds mono_now, bool arm_grace_window) const;
    void arm_transition_grace(Seconds mono_now) const;
    bool ensure_lnc_initialized();

    bool dry_run_mode_ = true;
    bool owns_user_service_ = false;
    bool user_service_ready_ = false;
    bool owns_lnc_ = false;
    bool lnc_ready_ = false;

    mutable std::vector<std::uint8_t> proc_buf_;
    mutable std::unordered_map<std::string, bool> vsh_daemon_cache_;
    mutable bool has_seen_user_ = false;
    mutable UserId last_seen_user_id_ = kInvalidUserId;
    mutable Seconds transition_grace_until_mono_sec_ = -1;

    mutable Seconds last_app_scan_mono_sec_ = -1;
    mutable bool fast_app_scan_enabled_ = false;
    mutable pid_t cached_app_pid_ = -1;
    mutable ForegroundApp cached_app_{kNoActiveAppId, "NPXS20001", true};
    mutable AppId last_logged_app_id_ = -2;
    mutable std::string last_logged_title_;

    mutable AppId last_dry_run_notify_app_id_ = kNoActiveAppId;
    AppId last_kill_attempt_app_id_ = kNoActiveAppId;
    Seconds last_kill_attempt_mono_sec_ = -1;
    mutable Seconds last_installed_apps_scan_mono_sec_ = -1;
    mutable std::vector<InstalledAppInfo> cached_installed_apps_;
    mutable Seconds last_sys_lang_scan_mono_sec_ = -1;
    mutable std::string cached_sys_lang_ = "en";
    mutable std::unordered_map<UserId, std::string> cached_user_names_;
    std::unordered_map<UserId, bool> applied_browser_block_;
};

}  // namespace ps4guard