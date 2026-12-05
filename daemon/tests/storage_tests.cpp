#include <filesystem>
#include <functional>
#include <iostream>
#include <stdexcept>
#include <string>
#include <unistd.h>
#include <vector>

#include "mock_hal.hpp"
#include "ps4guard/engine/guard_engine.hpp"
#include "ps4guard/hal/posix_fs.hpp"
#include "ps4guard/hal/sfo_parser.hpp"
#include "ps4guard/storage/state_store.hpp"

namespace {

using namespace ps4guard;
using ps4guard::testing::MockSystemHal;

constexpr UserId kParentUserId = 100;
constexpr UserId kChildUserId = 200;

void expect_true(bool cond, const std::string& msg) {
    if (!cond) {
        throw std::runtime_error("Assertion failed: " + msg);
    }
}

bool has_audit(const GuardEngine& engine, AuditEventType type) {
    for (const auto& ev : engine.audit_log()) {
        if (ev.type == type) {
            return true;
        }
    }
    return false;
}

PolicyConfig sample_policy() {
    PolicyConfig cfg;
    cfg.admin_user_ids.insert(kParentUserId);

    UserPolicy child;
    child.user_id = kChildUserId;
    child.display_name = "PlayerTwo";
    child.default_action = AppPolicyAction::Allow;
    child.daily_total_limit_sec = 7200;
    child.session_limit_sec = 3600;
    child.cooldown_duration_sec = 1800;
    child.warning_thresholds_sec = {300, 60};
    child.app_rules["NPXS20102"] = AppRule{AppPolicyAction::Block, 0};
    child.app_rules["CUSA11993"] = AppRule{AppPolicyAction::Limited, 1800};

    cfg.user_policies[kChildUserId] = child;
    return cfg;
}

void test_policy_round_trip() {
    MockSystemHal hal;
    StateStore store(hal, "/data/ps4guard/policy.json", "/data/ps4guard/state.json");

    const PolicyConfig original = sample_policy();
    expect_true(store.save_policy(original).ok(), "save_policy should succeed");

    PolicyConfig loaded;
    expect_true(store.load_policy(loaded).ok(), "load_policy should succeed");
    expect_true(loaded.admin_user_ids.count(kParentUserId) == 1, "Admin ID preserved");

    const UserPolicy& child = loaded.user_policies.at(kChildUserId);
    expect_true(child.display_name == "PlayerTwo", "Display name preserved");
    expect_true(child.session_limit_sec == 3600, "Session limit preserved");
    expect_true(child.app_rules.at("NPXS20102").action == AppPolicyAction::Block,
                "Browser block rule preserved");
    expect_true(child.app_rules.at("CUSA11993").action == AppPolicyAction::Limited &&
                    child.app_rules.at("CUSA11993").daily_limit_sec == 1800,
                "Per-app limit preserved");
}

void test_reboot_persistence_and_backward_clock_tamper_protection() {
    MockSystemHal hal;
    StateStore store(hal, "/data/ps4guard/policy.json", "/data/ps4guard/state.json");
    expect_true(store.save_policy(sample_policy()).ok(), "Policy saved");

    {
        GuardEngine engine(hal, sample_policy());
        hal.active_user = kChildUserId;
        hal.go_to_home_screen();
        engine.tick();

        hal.launch_app(10, "CUSA05000");
        for (int i = 0; i < 3600; ++i) {
            hal.advance_normal(1);
            engine.tick();
        }
        expect_true(engine.user_states().at(kChildUserId).phase == SessionPhase::Cooldown,
                    "Expected Cooldown before reboot");
        expect_true(store.save_runtime_snapshot(engine.capture_runtime_snapshot()).ok(),
                    "Snapshot saved before reboot");
    }

    // Cold reboot with PS4 calendar clock wound backward -24h.
    hal.clocks.monotonic_sec = 50;
    hal.clocks.wall_sec -= 86400;
    hal.go_to_home_screen();

    PolicyConfig restored_policy;
    RuntimeSnapshot restored_snapshot;
    expect_true(store.load_policy(restored_policy).ok(), "Policy reloaded");
    expect_true(store.load_runtime_snapshot(restored_snapshot).ok(), "Snapshot reloaded");

    GuardEngine rebooted_engine(hal, restored_policy);
    rebooted_engine.restore_runtime_snapshot(restored_snapshot);

    rebooted_engine.tick();
    expect_true(rebooted_engine.user_states().at(kChildUserId).phase == SessionPhase::Cooldown,
                "Cooldown must survive cold reboot + clock rewind");
    expect_true(rebooted_engine.user_states().at(kChildUserId).cooldown_remaining_sec == 1800,
                "Cooldown remaining must be preserved");
    expect_true(rebooted_engine.user_states().at(kChildUserId).daily_total_used_sec == 3600,
                "Daily usage must survive reboot");
    expect_true(has_audit(rebooted_engine, AuditEventType::ClockTamperDetected),
                "Backward clock jump across reboot must be audited");

    hal.advance_normal(1);
    hal.launch_app(11, "CUSA05000");
    expect_true(rebooted_engine.tick() == TickOutcome::AppBlocked,
                "Game launch during restored cooldown must be blocked");
}

void test_forward_clock_tamper_survives_cold_reboot_without_daily_reset() {
    MockSystemHal hal;
    StateStore store(hal, "/data/ps4guard/policy.json", "/data/ps4guard/state.json");
    expect_true(store.save_policy(sample_policy()).ok(), "Policy saved");

    // Boot 1: Play 1h -> enter cooldown -> jump PS4 clock +25h -> persist snapshot.
    {
        GuardEngine engine(hal, sample_policy());
        hal.active_user = kChildUserId;
        hal.go_to_home_screen();
        engine.tick();

        hal.launch_app(10, "CUSA05000");
        for (int i = 0; i < 3600; ++i) {
            hal.advance_normal(1);
            engine.tick();
        }
        expect_true(engine.user_states().at(kChildUserId).phase == SessionPhase::Cooldown,
                    "Expected Cooldown after 1h session");

        // Child shifts clock +25 hours forward.
        hal.clocks.monotonic_sec += 1;
        hal.clocks.wall_sec += 90000;
        engine.tick();

        expect_true(engine.is_clock_tamper_latched(), "Tamper must be latched before reboot");
        expect_true(has_audit(engine, AuditEventType::ClockTamperDetected),
                    "Tamper must be audited before reboot");
        expect_true(store.save_runtime_snapshot(engine.capture_runtime_snapshot()).ok(),
                    "Snapshot persisted");
    }

    // Cold reboot while PS4 Settings clock remains +25h ahead.
    hal.clocks.monotonic_sec = 100;
    hal.go_to_home_screen();

    PolicyConfig restored_policy;
    RuntimeSnapshot restored_snapshot;
    expect_true(store.load_policy(restored_policy).ok(), "Policy reloaded");
    expect_true(store.load_runtime_snapshot(restored_snapshot).ok(), "Snapshot reloaded");

    GuardEngine rebooted_engine(hal, restored_policy);
    rebooted_engine.restore_runtime_snapshot(restored_snapshot);
    rebooted_engine.tick();

    const auto& st = rebooted_engine.user_states().at(kChildUserId);
    expect_true(rebooted_engine.is_clock_tamper_latched(),
                "Tamper latch must survive cold reboot while clock remains shifted");
    expect_true(st.daily_total_used_sec == 3600,
                "Forward clock tamper + reboot must NOT wipe daily usage");
    expect_true(st.current_session_used_sec == 3600,
                "Forward clock tamper + reboot must NOT wipe session usage");
    expect_true(st.phase == SessionPhase::Cooldown && st.cooldown_remaining_sec == 1799,
                "Cooldown phase and remaining seconds must be intact");
    expect_true(!has_audit(rebooted_engine, AuditEventType::DailyUsageReset),
                "DailyUsageReset must NOT fire from a tampered clock across reboot");
    expect_true(has_audit(rebooted_engine, AuditEventType::ClockTamperDetected),
                "Pre-reboot ClockTamperDetected must survive in audit log");
    expect_true(has_audit(rebooted_engine, AuditEventType::CooldownEntered),
                "Pre-reboot CooldownEntered must survive in audit log");

    // Launching a game must remain blocked.
    hal.advance_normal(1);
    hal.launch_app(12, "CUSA05000");
    expect_true(rebooted_engine.tick() == TickOutcome::AppBlocked,
                "Game must remain blocked after tamper + reboot");
}

void test_audit_log_persistence_is_bounded_and_compact() {
    MockSystemHal hal;
    StateStore store(hal, "/data/ps4guard/policy.json", "/data/ps4guard/state.json");

    RuntimeSnapshot snap;
    snap.last_trusted_wall_sec = 1764691200;
    for (std::size_t i = 0; i < kMaxAuditEvents + 50; ++i) {
        snap.audit_log.push_back(AuditEvent{
            1764691200 + static_cast<Seconds>(i),
            kChildUserId,
            "CUSA11993",
            AuditEventType::AppTerminated,
            "event_" + std::to_string(i)
        });
    }

    expect_true(store.save_runtime_snapshot(snap).ok(), "Maxed snapshot should save cleanly");

    const std::string& serialized = hal.virtual_fs.at("/data/ps4guard/state.json");
    expect_true(serialized.size() < 32768,
                "Compact state.json with max audit events must stay under 32 KB for PS4 HDD");

    RuntimeSnapshot loaded;
    expect_true(store.load_runtime_snapshot(loaded).ok(), "Reload should succeed");
    expect_true(loaded.audit_log.size() == kMaxAuditEvents,
                "Persisted audit log must be capped at kMaxAuditEvents");
    expect_true(loaded.audit_log.front().detail == "event_50",
                "Oldest events beyond cap must be trimmed first");
    expect_true(loaded.audit_log.back().detail == "event_249",
                "Newest audit event must be preserved");
}

void test_corrupted_and_unsupported_files_fail_safely() {
    MockSystemHal hal;
    StateStore store(hal, "/data/ps4guard/policy.json", "/data/ps4guard/state.json");

    PolicyConfig policy;
    expect_true(store.load_policy(policy).status == StoreStatus::NotFound,
                "Missing policy should return NotFound");

    hal.virtual_fs["/data/ps4guard/policy.json"] = "{broken json";
    expect_true(store.load_policy(policy).status == StoreStatus::ParseError,
                "Malformed JSON should return ParseError without crashing");

    hal.virtual_fs["/data/ps4guard/policy.json"] = R"({"schema_version": 99})";
    expect_true(store.load_policy(policy).status == StoreStatus::UnsupportedSchema,
                "Future schema version should return UnsupportedSchema");

    RuntimeSnapshot snap;
    hal.virtual_fs["/data/ps4guard/state.json"] =
        R"({"schema_version": 1, "last_trusted_wall_sec": 10, "user_states": {"200": {"phase": "invalid_phase"}}})";
    expect_true(store.load_runtime_snapshot(snap).status == StoreStatus::ParseError,
                "Unknown enum value should return ParseError");
}

void test_posix_atomic_write_leaves_no_temp_files() {
    namespace fs = std::filesystem;
    const fs::path test_dir =
        fs::temp_directory_path() / ("ps4guard_storage_test_" + std::to_string(::getpid()));
    fs::remove_all(test_dir);

    const fs::path target_file = test_dir / "nested" / "state.json";
    expect_true(posix_fs::atomic_write_file(target_file.string(), "{\"v\":1}"),
                "First atomic write should succeed");
    expect_true(posix_fs::atomic_write_file(target_file.string(), "{\"v\":2}"),
                "Overwrite atomic write should succeed");

    std::string content;
    expect_true(posix_fs::read_file(target_file.string(), content), "Read back should succeed");
    expect_true(content == "{\"v\":2}", "Latest content must be persisted");

    int file_count = 0;
    for (const auto& entry : fs::directory_iterator(target_file.parent_path())) {
        (void)entry;
        ++file_count;
    }
    expect_true(file_count == 1, "No stray .tmp files may remain after atomic rename");

    fs::remove_all(test_dir);
}

void test_policy_blacklist_whitelist_round_trip_and_legacy_migration() {
    MockSystemHal hal;
    StateStore store(hal, "/data/ps4guard/policy.json", "/data/ps4guard/state.json");

    // 1. Legacy v1 policy (no app_filter_mode/blocked_apps/allowed_apps) migrates cleanly.
    hal.virtual_fs["/data/ps4guard/policy.json"] = R"({
        "schema_version": 1,
        "admin_user_ids": [100],
        "user_policies": {
            "200": {
                "display_name": "LegacyKid",
                "default_action": "allow",
                "daily_total_limit_sec": 3600,
                "session_limit_sec": 1800,
                "cooldown_duration_sec": 600,
                "app_rules": {
                    "NPXS20102": {"action": "block", "daily_limit_sec": 0},
                    "CUSA11993": {"action": "limited", "daily_limit_sec": 900}
                }
            }
        }
    })";

    PolicyConfig migrated;
    expect_true(store.load_policy(migrated).ok(), "Legacy policy must load cleanly");
    const auto& mp = migrated.user_policies.at(200);
    expect_true(mp.app_filter_mode == AppFilterMode::Blacklist, "Legacy allow maps to Blacklist");
    expect_true(mp.blocked_apps.count("NPXS20102") == 1, "Legacy Block rule migrates to blocked_apps");
    expect_true(mp.app_rules.at("CUSA11993").action == AppPolicyAction::Limited,
                "Limited per-app rule preserved");

    // 2. New policy with independent blocked_apps + allowed_apps + schedule round-trips intact.
    migrated.user_policies[200].app_filter_mode = AppFilterMode::Whitelist;
    migrated.user_policies[200].allowed_apps = {"CUSA00265", "CUSA24853"};
    migrated.user_policies[200].schedule_enabled = true;
    migrated.user_policies[200].allowed_start_min = 480;
    migrated.user_policies[200].allowed_end_min = 1320;
    migrated.user_policies[200].tz_offset_min = 180;

    expect_true(store.save_policy(migrated).ok(), "Save upgraded policy");
    PolicyConfig reloaded;
    expect_true(store.load_policy(reloaded).ok(), "Reload upgraded policy");
    const auto& rp = reloaded.user_policies.at(200);
    expect_true(rp.app_filter_mode == AppFilterMode::Whitelist, "Filter mode persisted");
    expect_true(rp.blocked_apps.count("NPXS20102") == 1, "blocked_apps preserved in whitelist mode");
    expect_true(rp.allowed_apps.count("CUSA00265") == 1 && rp.allowed_apps.count("CUSA24853") == 1,
                "allowed_apps persisted");
    expect_true(rp.schedule_enabled && rp.allowed_start_min == 480 && rp.allowed_end_min == 1320 &&
                    rp.tz_offset_min == 180,
                "Schedule fields persisted");
}

void test_param_sfo_parser_valid_and_corrupt() {
    auto append_u16 = [](std::string& s, std::uint16_t v) {
        s.push_back(static_cast<char>(v & 0xFFU));
        s.push_back(static_cast<char>((v >> 8U) & 0xFFU));
    };
    auto append_u32 = [](std::string& s, std::uint32_t v) {
        s.push_back(static_cast<char>(v & 0xFFU));
        s.push_back(static_cast<char>((v >> 8U) & 0xFFU));
        s.push_back(static_cast<char>((v >> 16U) & 0xFFU));
        s.push_back(static_cast<char>((v >> 24U) & 0xFFU));
    };

    const std::string key_table = std::string("CATEGORY\0TITLE\0TITLE_ID\0", 24);
    const std::string data_table = std::string("gp\0\0Minecraft\0\0\0CUSA00265\0\0\0", 28);
    const std::uint32_t key_off = 20 + 3 * 16;
    const std::uint32_t data_off = key_off + static_cast<std::uint32_t>(key_table.size());

    std::string blob;
    blob.append("\0PSF", 4);
    append_u32(blob, 0x00000101U);
    append_u32(blob, key_off);
    append_u32(blob, data_off);
    append_u32(blob, 3U);

    // Entry 0: CATEGORY = "gp"
    append_u16(blob, 0U);
    append_u16(blob, 0x0204U);
    append_u32(blob, 3U);
    append_u32(blob, 4U);
    append_u32(blob, 0U);

    // Entry 1: TITLE = "Minecraft"
    append_u16(blob, 9U);
    append_u16(blob, 0x0204U);
    append_u32(blob, 10U);
    append_u32(blob, 12U);
    append_u32(blob, 4U);

    // Entry 2: TITLE_ID = "CUSA00265"
    append_u16(blob, 15U);
    append_u16(blob, 0x0204U);
    append_u32(blob, 10U);
    append_u32(blob, 12U);
    append_u32(blob, 16U);

    blob += key_table;
    blob += data_table;

    sfo::SfoMetadata meta;
    expect_true(sfo::parse_param_sfo(blob, meta), "Valid param.sfo must parse");
    expect_true(meta.title == "Minecraft", "Parsed TITLE matches");
    expect_true(meta.title_id == "CUSA00265", "Parsed TITLE_ID matches");
    expect_true(meta.category == "gp", "Parsed CATEGORY matches");

    // Truncated / bad magic blobs must fail safely without crashing.
    expect_true(!sfo::parse_param_sfo("NOT_SFO", meta), "Bad magic rejected");
    expect_true(!sfo::parse_param_sfo(blob.substr(0, 24), meta), "Truncated SFO rejected");
}

}  // namespace

int main() {
    const std::vector<std::pair<std::string, std::function<void()>>> tests = {
        {"policy_round_trip", test_policy_round_trip},
        {"reboot_persistence_and_backward_clock_tamper_protection",
         test_reboot_persistence_and_backward_clock_tamper_protection},
        {"forward_clock_tamper_survives_cold_reboot_without_daily_reset",
         test_forward_clock_tamper_survives_cold_reboot_without_daily_reset},
        {"audit_log_persistence_is_bounded_and_compact",
         test_audit_log_persistence_is_bounded_and_compact},
        {"corrupted_and_unsupported_files_fail_safely",
         test_corrupted_and_unsupported_files_fail_safely},
        {"posix_atomic_write_leaves_no_temp_files", test_posix_atomic_write_leaves_no_temp_files},
        {"policy_blacklist_whitelist_round_trip_and_legacy_migration",
         test_policy_blacklist_whitelist_round_trip_and_legacy_migration},
        {"param_sfo_parser_valid_and_corrupt", test_param_sfo_parser_valid_and_corrupt},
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

    std::cout << "\nSummary: " << passed << "/" << tests.size() << " storage tests passed.\n";
    return (passed == static_cast<int>(tests.size())) ? 0 : 1;
}