#pragma once

#include <string>
#include <unordered_map>
#include <vector>

#include "ps4guard/hal/system_hal.hpp"

namespace ps4guard::testing {

class MockSystemHal final : public ISystemHal {
public:
    UserId active_user = kInvalidUserId;
    ForegroundApp active_app{kNoActiveAppId, "", true};
    ClockSample clocks{1000, 1735689600};  // 2025-01-01 00:00:00 UTC baseline
    bool kill_switch = false;

    std::vector<AppId> terminated_apps;
    std::vector<std::string> notifications;
    std::unordered_map<std::string, std::string> virtual_fs;
    std::vector<InstalledAppInfo> installed_apps;
    std::vector<SystemUserInfo> all_users;
    std::unordered_map<UserId, std::string> user_names;
    std::unordered_map<UserId, bool> browser_blocked_by_user;
    std::string system_language = "en";
    mutable bool fast_app_scan_enabled = false;

    void launch_app(AppId id, const TitleId& title_id, bool is_shell = false) {
        active_app = ForegroundApp{id, title_id, is_shell};
    }

    void go_to_home_screen() {
        active_app = ForegroundApp{kNoActiveAppId, "NPXS20001", true};
    }

    void advance_normal(Seconds delta_sec) {
        clocks.monotonic_sec += delta_sec;
        clocks.wall_sec += delta_sec;
    }

    UserId get_foreground_user() const override { return active_user; }
    ForegroundApp get_foreground_app() const override { return active_app; }

    bool terminate_app(AppId app_id) override {
        terminated_apps.push_back(app_id);
        if (active_app.app_id == app_id) {
            go_to_home_screen();
        }
        return true;
    }

    void show_notification(const std::string& message) override {
        notifications.push_back(message);
    }

    ClockSample read_clocks() const override { return clocks; }
    bool is_kill_switch_present() const override { return kill_switch; }

    std::vector<SystemUserInfo> list_all_users() const override {
        if (!all_users.empty()) {
            return all_users;
        }
        return list_logged_in_users();
    }

    std::string get_user_name(UserId user_id) const override {
        const auto it = user_names.find(user_id);
        return (it != user_names.end()) ? it->second : "";
    }

    std::string get_system_language() const override { return system_language; }

    void set_fast_app_scan(bool enabled) const override {
        fast_app_scan_enabled = enabled;
    }

    std::vector<InstalledAppInfo> list_installed_apps(bool /*force_refresh*/ = false) const override {
        return installed_apps;
    }

    void set_user_browser_blocked(UserId user_id, bool blocked) override {
        browser_blocked_by_user[user_id] = blocked;
    }

    bool read_file(const std::string& path, std::string& out_content) const override {
        const auto it = virtual_fs.find(path);
        if (it == virtual_fs.end()) {
            return false;
        }
        out_content = it->second;
        return true;
    }

    bool atomic_write_file(const std::string& path, const std::string& content) override {
        virtual_fs[path] = content;
        return true;
    }
};

}  // namespace ps4guard::testing