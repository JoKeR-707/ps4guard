#pragma once

#include <string>
#include <vector>

#include "ps4guard/domain/types.hpp"

namespace ps4guard {

struct ForegroundApp {
    AppId app_id = kNoActiveAppId;
    TitleId title_id;
    // True for SceShellUI (Home Screen, NPXS20001). System utilities such as the
    // Web Browser (NPXS20102) MUST report is_system_shell = false so policies apply.
    bool is_system_shell = false;
};

struct SystemUserInfo {
    UserId user_id = kInvalidUserId;
    std::string username;
    bool logged_in = false;
};

struct ClockSample {
    // Non-adjustable monotonic counter (CLOCK_MONOTONIC / sceKernelGetProcessTime).
    Seconds monotonic_sec = 0;
    // System calendar clock (subject to manual user modification in PS4 Settings).
    Seconds wall_sec = 0;
};

// Isolates all Orbis OS syscalls and filesystem operations behind a mockable boundary.
// All engine logic compiles and tests natively on Linux/WSL before touching hardware.
class ISystemHal {
public:
    virtual ~ISystemHal() = default;

    virtual UserId get_foreground_user() const = 0;
    virtual ForegroundApp get_foreground_app() const = 0;
    virtual bool terminate_app(AppId app_id) = 0;
    virtual void show_notification(const std::string& message) = 0;
    virtual ClockSample read_clocks() const = 0;
    virtual bool is_kill_switch_present() const = 0;

    // Optional discovery hook returning currently logged-in console profiles.
    virtual std::vector<SystemUserInfo> list_logged_in_users() const { return {}; }

    // Optional discovery hook returning ALL local console profiles (logged-in and offline).
    virtual std::vector<SystemUserInfo> list_all_users() const { return list_logged_in_users(); }

    // Optional lightweight lookup returning the real PS4 profile username for a user_id.
    virtual std::string get_user_name(UserId /*user_id*/) const { return ""; }

    // Optional read-only lookup returning PS4 system UI language ("ar" or "en").
    virtual std::string get_system_language() const { return "en"; }

    // Optional adaptive hint: allows faster Home-Screen app launch detection when a managed
    // user is active without increasing CPU/sysctl load during active gameplay or Admin use.
    virtual void set_fast_app_scan(bool /*enabled*/) const {}

    // Optional read-only discovery hook returning installed user apps/games with titles.
    virtual std::vector<InstalledAppInfo> list_installed_apps(bool /*force_refresh*/ = false) const {
        return {};
    }

    // Optional OS-level per-user Web Browser restriction (Orbis SceUserService ParentalBrowser).
    virtual void set_user_browser_blocked(UserId /*user_id*/, bool /*blocked*/) {}

    virtual bool read_file(const std::string& path, std::string& out_content) const = 0;
    virtual bool atomic_write_file(const std::string& path, const std::string& content) = 0;
};

}  // namespace ps4guard