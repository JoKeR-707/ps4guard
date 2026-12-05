#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace ps4guard::companion {

struct CompanionStatus {
    bool goldhen_detected = false;
    bool plugin_loader_enabled = true;
    bool binloader_enabled = true;
    bool usb_kill_switch_active = false;

    bool admin_blocked = false;
    std::int32_t active_user_id = -1;

    std::string bundled_version = "1.0.0";
    std::string installed_version;
    bool daemon_elf_exists = false;
    bool www_installed = false;
    bool daemon_files_installed = false;
    bool autorun_payload_installed = false;
    bool autorun_enabled_in_ini = false;
    bool plugin_installed = false;
    bool plugin_enabled_in_ini = false;

    bool service_running = false;
    std::string live_daemon_version;
    std::string lan_ip;

    bool is_autorun_configured() const {
        return autorun_payload_installed && autorun_enabled_in_ini && plugin_installed &&
               plugin_enabled_in_ini;
    }

    bool has_partial_or_full_install() const {
        return daemon_elf_exists || www_installed || autorun_payload_installed ||
               autorun_enabled_in_ini || plugin_installed || plugin_enabled_in_ini ||
               service_running;
    }

    bool needs_install_or_update() const {
        return !daemon_files_installed || !is_autorun_configured() ||
               installed_version != bundled_version;
    }

    bool is_up_to_date_and_running() const {
        return !needs_install_or_update() && service_running &&
               live_daemon_version == bundled_version;
    }

    std::string panel_url() const {
        if (lan_ip.empty()) {
            return "";
        }
        return "http://" + lan_ip + ":8844";
    }
};

struct ActionResult {
    bool ok = false;
    std::string message;
};

CompanionStatus probe_companion_status(std::int32_t active_uid);
ActionResult install_or_update_and_start(std::int32_t active_uid);
ActionResult start_service_only();
ActionResult uninstall_and_cleanup(std::int32_t active_uid);

}  // namespace ps4guard::companion
