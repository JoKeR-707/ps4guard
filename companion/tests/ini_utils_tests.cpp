#include <functional>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

#include "../src/ini_utils.h"

namespace {

using namespace ps4guard::companion;

void expect(bool cond, const std::string& msg) {
    if (!cond) {
        throw std::runtime_error("Assertion failed: " + msg);
    }
}

void test_plugins_ini_upsert_and_remove_preserves_other_plugins() {
    const std::string initial =
        "[default]\n"
        "/data/GoldHEN/plugins/gs_resident_plugin.prx=true\n";
    const std::string plugin = "/data/GoldHEN/plugins/ps4guard_boot.prx";

    expect(!has_goldhen_plugin_enabled(initial, "NPXS20001", plugin),
           "Plugin not initially enabled");

    const std::string added = upsert_goldhen_plugin_ini(initial, "NPXS20001", plugin);
    expect(has_goldhen_plugin_enabled(added, "NPXS20001", plugin),
           "Plugin enabled under [NPXS20001]");
    expect(added.find("/data/GoldHEN/plugins/gs_resident_plugin.prx=true") != std::string::npos,
           "Existing [default] user plugin preserved untouched");

    // Re-running upsert must be idempotent (no duplicate lines).
    const std::string added_again = upsert_goldhen_plugin_ini(added, "NPXS20001", plugin);
    expect(added_again == added, "Upsert is idempotent");

    // Removing plugin deletes only PS4Guard and empty [NPXS20001] header, keeping [default].
    const std::string removed = remove_goldhen_plugin_ini(added_again, "NPXS20001", plugin);
    expect(!has_goldhen_plugin_enabled(removed, "NPXS20001", plugin), "Plugin removed");
    expect(removed.find("[NPXS20001]") == std::string::npos, "Empty [NPXS20001] section cleaned");
    expect(removed.find("gs_resident_plugin.prx=true") != std::string::npos,
           "User plugin still intact after uninstall");

    // If [NPXS20001] has another plugin, keep [NPXS20001] and the other plugin.
    const std::string shared_sec =
        "[default]\n"
        "/data/GoldHEN/plugins/gs_resident_plugin.prx=true\n\n"
        "[NPXS20001]\n"
        "/data/GoldHEN/plugins/other_ui.prx=true\n"
        "/data/GoldHEN/plugins/ps4guard_boot.prx=true\n";
    const std::string removed_shared = remove_goldhen_plugin_ini(shared_sec, "NPXS20001", plugin);
    expect(removed_shared.find("[NPXS20001]") != std::string::npos &&
               removed_shared.find("other_ui.prx=true") != std::string::npos &&
               removed_shared.find("ps4guard_boot.prx") == std::string::npos,
           "Other plugins inside [NPXS20001] preserved");
}

void test_goldhen_config_ini_parsing() {
    const std::string cfg =
        "[BinLoader]\n"
        "Enabled = 1\n\n"
        "[PluginLoader]\n"
        "PluginLoader_Enabled = 0\n";

    expect(parse_goldhen_config_flag(cfg, "BinLoader", "Enabled", false) == true,
           "BinLoader Enabled=1 parsed");
    expect(parse_goldhen_config_flag(cfg, "PluginLoader", "PluginLoader_Enabled", true) == false,
           "PluginLoader_Enabled=0 parsed");
    expect(parse_goldhen_config_flag(cfg, "Missing", "Key", true) == true,
           "Missing key falls back to default");
}

void test_policy_admin_check_and_managed_uids() {
    const std::string pol = R"({
        "schema_version": 1,
        "admin_user_ids": [100],
        "user_policies": {
            "200": {"display_name": "Kid1"},
            "201": {"display_name": "Kid2"}
        }
    })";

    bool has_admins = false;
    bool is_admin = false;
    std::vector<std::int32_t> managed;

    expect(inspect_policy_access(pol, 100, has_admins, is_admin, managed), "Parse valid policy");
    expect(has_admins && is_admin && managed.size() == 2, "Admin 100 recognized with 2 managed");

    expect(inspect_policy_access(pol, 200, has_admins, is_admin, managed), "Parse for child");
    expect(has_admins && !is_admin, "Child 200 blocked from admin actions");
}

void test_payloads_ini_autorun_preserves_other_payloads() {
    const std::string initial =
        "[AutoRun]\n"
        "/user/data/payloads/control4free.elf = 1\n";
    const std::string payload = "/user/data/payloads/ps4guard.elf";

    expect(!has_goldhen_autorun_enabled(initial, payload), "Not initially in AutoRun");

    const std::string added = upsert_goldhen_autorun_ini(initial, payload);
    expect(has_goldhen_autorun_enabled(added, payload), "Enabled under [AutoRun]");
    expect(has_goldhen_autorun_enabled(added, "/data/payloads/ps4guard.elf"),
           "Alias /data/payloads matches /user/data/payloads");
    expect(added.find("/user/data/payloads/control4free.elf = 1") != std::string::npos,
           "Other user AutoRun payload preserved untouched");

    const std::string added_again = upsert_goldhen_autorun_ini(added, payload);
    expect(added_again == added, "AutoRun upsert is idempotent");

    const std::string removed = remove_goldhen_autorun_ini(added_again, payload);
    expect(!has_goldhen_autorun_enabled(removed, payload), "PS4Guard removed from AutoRun");
    expect(removed.find("/user/data/payloads/control4free.elf = 1") != std::string::npos,
           "Other AutoRun payload preserved after uninstall");

    // Empty [AutoRun] section is removed cleanly if PS4Guard was the only entry.
    const std::string solo = upsert_goldhen_autorun_ini("", payload);
    expect(has_goldhen_autorun_enabled(solo, payload), "Solo AutoRun created");
    const std::string solo_removed = remove_goldhen_autorun_ini(solo, payload);
    expect(solo_removed.find("[AutoRun]") == std::string::npos, "Empty [AutoRun] cleaned up");
}

}  // namespace

int main() {
    const std::vector<std::pair<std::string, std::function<void()>>> tests = {
        {"plugins_ini_upsert_and_remove_preserves_other_plugins",
         test_plugins_ini_upsert_and_remove_preserves_other_plugins},
        {"payloads_ini_autorun_preserves_other_payloads",
         test_payloads_ini_autorun_preserves_other_payloads},
        {"goldhen_config_ini_parsing", test_goldhen_config_ini_parsing},
        {"policy_admin_check_and_managed_uids", test_policy_admin_check_and_managed_uids},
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
    std::cout << "\nSummary: " << passed << "/" << tests.size() << " companion tests passed.\n";
    return (passed == static_cast<int>(tests.size())) ? 0 : 1;
}
