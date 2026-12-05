#include <iostream>
#include <memory>
#include <sstream>
#include <string>
#include <unordered_map>

#include "ps4guard/engine/guard_engine.hpp"
#include "ps4guard/hal/posix_fs.hpp"
#include "ps4guard/storage/state_store.hpp"

namespace {

using namespace ps4guard;

constexpr UserId kParentUserId = 100;
constexpr UserId kChildUserId = 200;

class SimSystemHal final : public ISystemHal {
public:
    UserId active_user = kChildUserId;
    ForegroundApp active_app{kNoActiveAppId, "NPXS20001", true};
    ClockSample clocks{100, 1764691200};  // Arbitrary wall baseline
    bool kill_switch = false;
    AppId next_app_id = 10;

    void launch_title(const TitleId& title_id) {
        active_app = ForegroundApp{next_app_id++, title_id, false};
    }

    void go_home() {
        active_app = ForegroundApp{kNoActiveAppId, "NPXS20001", true};
    }

    void advance_normal(Seconds delta_sec) {
        clocks.monotonic_sec += delta_sec;
        clocks.wall_sec += delta_sec;
    }

    UserId get_foreground_user() const override { return active_user; }
    ForegroundApp get_foreground_app() const override { return active_app; }

    bool terminate_app(AppId app_id) override {
        std::cout << "  [ORBIS] Terminated AppId=" << app_id
                  << " TitleId=" << active_app.title_id << '\n';
        if (active_app.app_id == app_id) {
            go_home();
        }
        return true;
    }

    void show_notification(const std::string& message) override {
        std::cout << "  [PS4 NOTIFY] " << message << '\n';
    }

    ClockSample read_clocks() const override { return clocks; }
    bool is_kill_switch_present() const override { return kill_switch; }

    bool read_file(const std::string& path, std::string& out_content) const override {
        return posix_fs::read_file(path, out_content);
    }

    bool atomic_write_file(const std::string& path, const std::string& content) override {
        return posix_fs::atomic_write_file(path, content);
    }
};

PolicyConfig create_default_policy() {
    PolicyConfig cfg;
    cfg.admin_user_ids.insert(kParentUserId);

    UserPolicy child;
    child.user_id = kChildUserId;
    child.display_name = "Child";
    child.default_action = AppPolicyAction::Allow;
    child.daily_total_limit_sec = 7200;   // 2 hours daily
    child.session_limit_sec = 3600;       // 1 hour continuous session
    child.cooldown_duration_sec = 1800;   // 30 minute mandatory break
    child.warning_thresholds_sec = {300, 60};
    child.app_rules["NPXS20102"] = AppRule{AppPolicyAction::Block, 0};        // Web Browser
    child.app_rules["CUSA18201"] = AppRule{AppPolicyAction::Block, 0};        // Hitman
    child.app_rules["CUSA11993"] = AppRule{AppPolicyAction::Limited, 1800};   // Spider-Man (30m)
    child.app_rules["CUSA05000"] = AppRule{AppPolicyAction::Allow, 0};        // LEGO

    cfg.user_policies[kChildUserId] = child;
    return cfg;
}

std::string resolve_alias(const std::string& token) {
    static const std::unordered_map<std::string, TitleId> kAliases = {
        {"browser", "NPXS20102"},
        {"hitman", "CUSA18201"},
        {"spiderman", "CUSA11993"},
        {"lego", "CUSA05000"}
    };
    const auto it = kAliases.find(token);
    return (it != kAliases.end()) ? it->second : token;
}

const char* phase_name(SessionPhase phase) {
    switch (phase) {
        case SessionPhase::Idle:
            return "IDLE";
        case SessionPhase::Playing:
            return "PLAYING";
        case SessionPhase::Cooldown:
            return "COOLDOWN";
        case SessionPhase::DailyLocked:
            return "DAILY_LOCKED";
    }
    return "UNKNOWN";
}

const char* audit_name(AuditEventType type) {
    switch (type) {
        case AuditEventType::SessionStarted:
            return "SESSION_STARTED";
        case AuditEventType::WarningIssued:
            return "WARNING_ISSUED";
        case AuditEventType::AppTerminated:
            return "APP_TERMINATED";
        case AuditEventType::CooldownEntered:
            return "COOLDOWN_ENTERED";
        case AuditEventType::CooldownCleared:
            return "COOLDOWN_CLEARED";
        case AuditEventType::DailyLimitReached:
            return "DAILY_LIMIT_REACHED";
        case AuditEventType::DailyUsageReset:
            return "DAILY_USAGE_RESET";
        case AuditEventType::ClockTamperDetected:
            return "CLOCK_TAMPER_DETECTED";
        case AuditEventType::KillSwitchEngaged:
            return "KILL_SWITCH_ENGAGED";
        case AuditEventType::AdminOverrideApplied:
            return "ADMIN_OVERRIDE";
            case AuditEventType::AuthLockoutTriggered:
            return "AUTH_LOCKOUT";
        case AuditEventType::PolicyUpdated:
            return "POLICY_UPDATED";
        case AuditEventType::PinChanged:
            return "PIN_CHANGED";
    }
    return "EVENT";
}

void print_status(const SimSystemHal& hal, const GuardEngine& engine) {
    const auto& st = engine.user_states().at(kChildUserId);
    const auto& pol = engine.policy().user_policies.at(kChildUserId);
    std::cout << "\n--- PS4Guard Live Status ---\n"
              << "Active User   : " << (hal.active_user == kParentUserId ? "Parent (100 - Admin)"
                                                                         : "Child (200 - Managed)")
              << '\n'
              << "Foreground App: " << hal.active_app.title_id
              << (hal.active_app.is_system_shell ? " [Home Screen]" : "") << '\n'
              << "Kill-Switch   : " << (hal.kill_switch ? "ON" : "OFF") << '\n'
              << "Tamper Latch  : "
              << (engine.is_clock_tamper_latched() ? "ACTIVE (clock shifted)" : "CLEAN") << '\n'
              << "Clocks        : mono=" << hal.clocks.monotonic_sec
              << "s | sys_wall=" << hal.clocks.wall_sec
              << "s | trusted_wall=" << engine.trusted_wall_sec() << "s\n"
              << "Child Phase   : " << phase_name(st.phase)
              << (st.manual_lock_active ? " [MANUAL LOCK]" : "") << '\n'
              << "Daily Used    : " << st.daily_total_used_sec << "s / "
              << (pol.daily_total_limit_sec + st.daily_bonus_sec) << "s\n"
              << "Session Used  : " << st.current_session_used_sec << "s / "
              << (pol.session_limit_sec + st.session_bonus_sec) << "s\n"
              << "Cooldown Left : " << st.cooldown_remaining_sec << "s\n";
    if (!st.app_daily_used_sec.empty()) {
        std::cout << "Per-App Usage :\n";
        for (const auto& [title, used] : st.app_daily_used_sec) {
            std::cout << "  - " << title << ": " << used << "s\n";
        }
    }
    std::cout << "----------------------------\n";
}

void print_help() {
    std::cout << "\nCommands:\n"
              << "  user <parent|child>     Switch active PS4 user account\n"
              << "  launch <alias|TitleId>  Launch app (aliases: browser, hitman, spiderman, lego)\n"
              << "  home                    Return to PS4 Home Screen\n"
              << "  step <seconds>          Simulate normal elapsed time (1 Hz ticks)\n"
              << "  rest <seconds>          Simulate Rest Mode suspend jump\n"
              << "  tamper <+/-seconds>     Shift PS4 Settings wall clock without monotonic change\n"
              << "  bonus <seconds>         Parent grants extra time to child\n"
              << "  lock | unlock           Parent manual lock/unlock on child account\n"
              << "  kill <on|off>           Insert/remove USB kill-switch flag\n"
              << "  sync                    Parent syncs authoritative wall clock\n"
              << "  reboot                  Simulate PS4 cold reboot & reload state from disk\n"
              << "  status                  Display live timers & state\n"
              << "  audit                   Print recent audit log entries\n"
              << "  help | quit             Show commands / exit simulator\n\n";
}

std::unique_ptr<GuardEngine> boot_engine(SimSystemHal& hal, StateStore& store) {
    PolicyConfig policy;
    StoreResult pol_res = store.load_policy(policy);
    if (pol_res.status == StoreStatus::NotFound) {
        policy = create_default_policy();
        store.save_policy(policy);
        std::cout << "[BOOT] Created default policy at " << store.policy_path() << '\n';
    } else if (!pol_res.ok()) {
        std::cerr << "[BOOT] Policy load error (" << pol_res.error
                  << "), falling back to default.\n";
        policy = create_default_policy();
    } else {
        std::cout << "[BOOT] Loaded policy from " << store.policy_path() << '\n';
    }

    auto engine = std::make_unique<GuardEngine>(hal, std::move(policy));

    RuntimeSnapshot snapshot;
    StoreResult st_res = store.load_runtime_snapshot(snapshot);
    if (st_res.ok()) {
        engine->restore_runtime_snapshot(std::move(snapshot));
        std::cout << "[BOOT] Restored runtime state from " << store.state_path() << '\n';
    } else if (st_res.status != StoreStatus::NotFound) {
        std::cerr << "[BOOT] State load warning: " << st_res.error << '\n';
    }

    engine->tick();
    return engine;
}

}  // namespace

int main(int argc, char** argv) {
    const std::string data_dir = (argc > 1) ? argv[1] : "/tmp/ps4guard_sim";
    SimSystemHal hal;
    StateStore store(hal, data_dir + "/policy.json", data_dir + "/state.json");

    std::cout << "=== PS4Guard Interactive Console Simulator ===\n"
              << "Data dir: " << data_dir << '\n';
    auto engine = boot_engine(hal, store);
    print_help();
    print_status(hal, *engine);

    std::string line;
    while (true) {
        std::cout << "ps4guard> ";
        if (!std::getline(std::cin, line)) {
            break;
        }
        std::istringstream iss(line);
        std::string cmd;
        if (!(iss >> cmd)) {
            continue;
        }

        try {
            if (cmd == "quit" || cmd == "exit") {
                store.save_runtime_snapshot(engine->capture_runtime_snapshot());
                break;
            } else if (cmd == "help") {
                print_help();
            } else if (cmd == "status") {
                print_status(hal, *engine);
            } else if (cmd == "audit") {
                std::cout << "\n--- Audit Log (" << engine->audit_log().size() << " events) ---\n";
                for (const auto& ev : engine->audit_log()) {
                    std::cout << "[" << ev.timestamp_wall_sec << "] " << audit_name(ev.type)
                              << " uid=" << ev.user_id
                              << (ev.title_id.empty() ? "" : " title=" + ev.title_id)
                              << " | " << ev.detail << '\n';
                }
            } else if (cmd == "user") {
                std::string who;
                iss >> who;
                if (who == "parent") {
                    hal.active_user = kParentUserId;
                } else if (who == "child") {
                    hal.active_user = kChildUserId;
                } else {
                    std::cout << "Usage: user <parent|child>\n";
                    continue;
                }
                hal.advance_normal(1);
                engine->tick();
                store.save_runtime_snapshot(engine->capture_runtime_snapshot());
                print_status(hal, *engine);
            } else if (cmd == "launch") {
                std::string target;
                iss >> target;
                if (target.empty()) {
                    std::cout << "Usage: launch <browser|hitman|spiderman|lego|TitleId>\n";
                    continue;
                }
                hal.advance_normal(1);
                hal.launch_title(resolve_alias(target));
                engine->tick();
                store.save_runtime_snapshot(engine->capture_runtime_snapshot());
                print_status(hal, *engine);
            } else if (cmd == "home") {
                hal.advance_normal(1);
                hal.go_home();
                engine->tick();
                store.save_runtime_snapshot(engine->capture_runtime_snapshot());
                print_status(hal, *engine);
            } else if (cmd == "step") {
                Seconds secs = 0;
                if (!(iss >> secs) || secs <= 0) {
                    std::cout << "Usage: step <positive_seconds>\n";
                    continue;
                }
                for (Seconds i = 0; i < secs; ++i) {
                    hal.advance_normal(1);
                    engine->tick();
                }
                store.save_runtime_snapshot(engine->capture_runtime_snapshot());
                print_status(hal, *engine);
            } else if (cmd == "rest") {
                Seconds secs = 0;
                if (!(iss >> secs) || secs <= 0) {
                    std::cout << "Usage: rest <positive_seconds>\n";
                    continue;
                }
                hal.advance_normal(secs);
                engine->tick();
                store.save_runtime_snapshot(engine->capture_runtime_snapshot());
                print_status(hal, *engine);
            } else if (cmd == "tamper") {
                Seconds shift = 0;
                if (!(iss >> shift)) {
                    std::cout << "Usage: tamper <+/-seconds>\n";
                    continue;
                }
                hal.clocks.monotonic_sec += 1;
                hal.clocks.wall_sec += shift;
                engine->tick();
                store.save_runtime_snapshot(engine->capture_runtime_snapshot());
                print_status(hal, *engine);
            }   else if (cmd == "sync") {
                hal.clocks.wall_sec = engine->trusted_wall_sec();
                engine->sync_authoritative_time(hal.clocks.wall_sec);
                store.save_runtime_snapshot(engine->capture_runtime_snapshot());
                std::cout << "  [ADMIN] Authoritative wall clock synced.\n";
                print_status(hal, *engine); }
            
             else if (cmd == "bonus") {
                Seconds secs = 0;
                if (!(iss >> secs) || secs <= 0) {
                    std::cout << "Usage: bonus <positive_seconds>\n";
                    continue;
                }
                engine->grant_bonus_time(kChildUserId, secs);
                store.save_runtime_snapshot(engine->capture_runtime_snapshot());
                print_status(hal, *engine);
            } else if (cmd == "lock" || cmd == "unlock") {
                engine->set_manual_lock(kChildUserId, cmd == "lock");
                hal.advance_normal(1);
                engine->tick();
                store.save_runtime_snapshot(engine->capture_runtime_snapshot());
                print_status(hal, *engine);
            } else if (cmd == "kill") {
                std::string mode;
                iss >> mode;
                hal.kill_switch = (mode == "on");
                engine->tick();
                print_status(hal, *engine);
            } else if (cmd == "reboot") {
                store.save_runtime_snapshot(engine->capture_runtime_snapshot());
                std::cout << "\n[REBOOT] Cold booting PS4 (monotonic clock reset to 100s)...\n";
                hal.clocks.monotonic_sec = 100;
                hal.go_home();
                engine = boot_engine(hal, store);
                print_status(hal, *engine);
            } else {
                std::cout << "Unknown command '" << cmd << "'. Type 'help' for usage.\n";
            }
        } catch (const std::exception& ex) {
            std::cerr << "Command error: " << ex.what() << '\n';
        }
    }

    return 0;
}