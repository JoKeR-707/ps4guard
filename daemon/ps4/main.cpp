#include <atomic>
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <exception>
#include <fcntl.h>
#include <string>
#include <sys/types.h>
#include <sys/resource.h>
#include <sys/rtprio.h>
#include <sys/sched.h>
#include <ucontext.h>
#include <utility>
#include <unistd.h>

#include "ps4guard/engine/guard_engine.hpp"
#include "ps4guard/hal/orbis_hal.hpp"
#include "ps4guard/hal/posix_fs.hpp"
#include "ps4guard/runtime/daemon_runtime.hpp"
#include "ps4guard/security/auth_manager.hpp"
#include "ps4guard/storage/state_store.hpp"

extern "C" {
int sceKernelSetProcessName(const char* name);
extern unsigned char __image_start[] __attribute__((weak));
}

namespace {

using namespace ps4guard;

constexpr const char* kDataDir = "/data/ps4guard";
constexpr const char* kDebugLogPath = "/data/ps4guard/debug.log";
constexpr const char* kPidPath = "/data/ps4guard/ps4guard.pid";
constexpr std::uint16_t kDefaultPort = 8844;

#ifdef PS4GUARD_DRY_RUN_ENABLED
constexpr bool kDryRunMode = true;
#else
constexpr bool kDryRunMode = false;
#endif

std::atomic<bool> g_signal_stop{false};
std::atomic<int> g_stop_signal{0};

void write_raw_str(const char* s) {
    if (s == nullptr) {
        return;
    }
    std::size_t len = 0;
    while (s[len] != '\0') {
        ++len;
    }
    if (len > 0) {
        (void)::write(STDERR_FILENO, s, len);
    }
}

void write_raw_dec(long long val) {
    char buf[32];
    std::size_t pos = sizeof(buf);
    unsigned long long mag = 0;
    bool neg = false;
    if (val < 0) {
        neg = true;
        mag = static_cast<unsigned long long>(-(val + 1)) + 1ULL;
    } else {
        mag = static_cast<unsigned long long>(val);
    }
    if (mag == 0) {
        buf[--pos] = '0';
    } else {
        while (mag > 0 && pos > 0) {
            buf[--pos] = static_cast<char>('0' + (mag % 10ULL));
            mag /= 10ULL;
        }
    }
    if (neg && pos > 0) {
        buf[--pos] = '-';
    }
    (void)::write(STDERR_FILENO, buf + pos, sizeof(buf) - pos);
}

void write_raw_hex64(std::uint64_t val) {
    static constexpr char kHex[] = "0123456789abcdef";
    char buf[18];
    buf[0] = '0';
    buf[1] = 'x';
    for (int i = 0; i < 16; ++i) {
        const unsigned shift = static_cast<unsigned>((15 - i) * 4);
        buf[2 + i] = kHex[(val >> shift) & 0xFULL];
    }
    (void)::write(STDERR_FILENO, buf, sizeof(buf));
}

void handle_signal(int sig) {
    g_stop_signal.store(sig, std::memory_order_relaxed);
    g_signal_stop.store(true, std::memory_order_relaxed);
}

void handle_fatal_signal(int sig, siginfo_t* info, void* uctx_ptr) {
    const std::uint64_t img_base = reinterpret_cast<std::uintptr_t>(__image_start);
    std::uint64_t rip = 0;
    std::uint64_t rsp = 0;
    std::uint64_t rbp = 0;
    if (uctx_ptr != nullptr) {
        const auto* uctx = static_cast<const ucontext_t*>(uctx_ptr);
        rip = static_cast<std::uint64_t>(uctx->uc_mcontext.mc_rip);
        rsp = static_cast<std::uint64_t>(uctx->uc_mcontext.mc_rsp);
        rbp = static_cast<std::uint64_t>(uctx->uc_mcontext.mc_rbp);
    }
    const std::uint64_t rel_rip = (img_base != 0 && rip >= img_base) ? (rip - img_base) : 0ULL;
    const std::uint64_t fault_addr =
        (info != nullptr) ? reinterpret_cast<std::uintptr_t>(info->si_addr) : 0ULL;
    const int si_code = (info != nullptr) ? info->si_code : 0;

    write_raw_str("[PS4Guard] FATAL_SIGNAL sig=");
    write_raw_dec(sig);
    write_raw_str(" code=");
    write_raw_dec(si_code);
    write_raw_str(" addr=");
    write_raw_hex64(fault_addr);
    write_raw_str(" rip=");
    write_raw_hex64(rip);
    write_raw_str(" rel_rip=");
    write_raw_hex64(rel_rip);
    write_raw_str(" rsp=");
    write_raw_hex64(rsp);
    write_raw_str(" rbp=");
    write_raw_hex64(rbp);
    write_raw_str(" hal_stage=");
    write_raw_dec(OrbisSystemHal::last_hal_stage());
    write_raw_str("\n");

    (void)::fsync(STDERR_FILENO);
    ::_exit(128 + sig);
}

void handle_std_terminate() {
    write_raw_str("[PS4Guard] STD_TERMINATE hal_stage=");
    write_raw_dec(OrbisSystemHal::last_hal_stage());
    if (const std::exception_ptr eptr = std::current_exception()) {
        try {
            std::rethrow_exception(eptr);
        } catch (const std::exception& ex) {
            write_raw_str(" what=");
            write_raw_str(ex.what());
        } catch (...) {
            write_raw_str(" what=unknown");
        }
    }
    write_raw_str("\n");
    (void)::fsync(STDERR_FILENO);
    ::_exit(134);
}

void install_crash_handlers() {
    std::set_terminate(handle_std_terminate);

    struct sigaction sa {};
    sa.sa_sigaction = handle_fatal_signal;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = SA_SIGINFO | SA_RESETHAND;

    const int fatal_sigs[] = {
        SIGSEGV, SIGBUS, SIGABRT, SIGILL, SIGFPE, SIGSYS, SIGTRAP, SIGHUP, SIGQUIT
    };
    for (int sig : fatal_sigs) {
        (void)::sigaction(sig, &sa, nullptr);
    }
}

// Detach from elfldr's TCP stdio socket so disconnecting nc never stalls or kills the daemon,
// while preserving live diagnostics in /data/ps4guard/debug.log (truncated each boot).
void detach_stdio_to_log(const char* log_path) {
    const int null_fd = ::open("/dev/null", O_RDONLY);
    if (null_fd >= 0) {
        (void)::dup2(null_fd, STDIN_FILENO);
        if (null_fd > STDERR_FILENO) {
            (void)::close(null_fd);
        }
    }

    const int log_fd = ::open(log_path, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (log_fd >= 0) {
        (void)::dup2(log_fd, STDOUT_FILENO);
        (void)::dup2(log_fd, STDERR_FILENO);
        if (log_fd > STDERR_FILENO) {
            (void)::close(log_fd);
        }
    }

    std::setvbuf(stdout, nullptr, _IONBF, 0);
    std::setvbuf(stderr, nullptr, _IONBF, 0);
}

PolicyConfig create_empty_bootstrap_policy() {
    PolicyConfig cfg;
    cfg.schema_version = 1;
    return cfg;
}

// elfldr spawns payloads under SCHED_RR (real-time priority). Drop back to normal
// time-sharing + lower nice priority before initializing Orbis services so this background
// daemon never preempts games or SceShellUI/SceShellCore or elevates APU thermals.
void lower_process_priority() {
    const int prev_sched = ::sched_getscheduler(0);

    struct rtprio rtp {};
    rtp.type = RTP_PRIO_NORMAL;
    rtp.prio = 0;
    const int rtp_rc = ::rtprio_thread(RTP_SET, 0, &rtp);
    const int rtp_err = (rtp_rc != 0) ? errno : 0;

    struct sched_param sp {};
    sp.sched_priority = 0;
    const int sched_rc = ::sched_setscheduler(0, SCHED_OTHER, &sp);
    const int sched_err = (sched_rc != 0) ? errno : 0;

    const int nice_rc = ::setpriority(PRIO_PROCESS, 0, 10);
    const int nice_err = (nice_rc != 0) ? errno : 0;

    const int new_sched = ::sched_getscheduler(0);
    std::fprintf(
        stderr,
        "[PS4Guard] priority: sched %d->%d rtprio=%d(err=%d) setsched=%d(err=%d) nice=%d(err=%d)\n",
        prev_sched, new_sched, rtp_rc, rtp_err, sched_rc, sched_err, nice_rc, nice_err);
}

}  // namespace

int main() {
    (void)sceKernelSetProcessName("PS4Guard");
    std::signal(SIGPIPE, SIG_IGN);
    std::signal(SIGINT, handle_signal);
    std::signal(SIGTERM, handle_signal);

    if (posix_fs::ensure_directory(kDataDir)) {
        detach_stdio_to_log(kDebugLogPath);
    }
    install_crash_handlers();
    std::fprintf(stderr,
                 "[PS4Guard] booting (dry_run=%d pid=%d image_base=0x%016llx)\n",
                 kDryRunMode ? 1 : 0,
                 static_cast<int>(::getpid()),
                 static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(__image_start)));
    lower_process_priority();

    OrbisSystemHal hal(kDryRunMode);
    bool hal_ok = false;
    for (int attempt = 0; attempt < 3; ++attempt) {
        if (hal.initialize()) {
            hal_ok = true;
            break;
        }
        ::usleep(500000);
    }
    if (!hal_ok) {
        std::fprintf(stderr, "[PS4Guard] FATAL: OrbisSystemHal::initialize failed\n");
        hal.show_notification("PS4Guard: Failed to initialize Orbis UserService.");
        return 1;
    }

    if (hal.is_kill_switch_present()) {
        std::fprintf(stderr, "[PS4Guard] USB kill-switch detected on boot. Exiting.\n");
        hal.show_notification("PS4Guard: USB kill-switch detected on boot. Exiting.");
        return 0;
    }

    if (!posix_fs::ensure_directory(kDataDir)) {
        hal.show_notification("PS4Guard: Failed to create /data/ps4guard directory.");
        return 1;
    }

    StateStore store(hal,
                     std::string(kDataDir) + "/policy.json",
                     std::string(kDataDir) + "/state.json");
    security::MonocypherCryptoProvider crypto;
    security::AuthManager auth(hal, crypto, std::string(kDataDir) + "/auth.json");

    if (!auth.initialize(/*auto_bootstrap_default_pin=*/false)) {
        std::fprintf(stderr, "[PS4Guard] FATAL: AuthManager::initialize failed\n");
        hal.show_notification("PS4Guard: Auth initialization failed (check auth.json).");
        return 1;
    }

    PolicyConfig policy;
    const StoreResult pol_res = store.load_policy(policy);
    if (pol_res.status == StoreStatus::NotFound) {
        policy = create_empty_bootstrap_policy();
    } else if (!pol_res.ok()) {
        std::fprintf(stderr, "[PS4Guard] WARN: policy invalid, using unmanaged fallback\n");
        hal.show_notification("PS4Guard: Policy file invalid; running unmanaged fallback.");
        policy = create_empty_bootstrap_policy();
    }

    GuardEngine engine(hal, std::move(policy));
    RuntimeSnapshot snap;
    if (store.load_runtime_snapshot(snap).ok()) {
        engine.restore_runtime_snapshot(std::move(snap));
    }

    runtime::RuntimeConfig cfg;
    cfg.bind_address = "0.0.0.0";
    cfg.port = kDefaultPort;
    cfg.tick_interval_ms = 1000;
    cfg.periodic_flush_sec = 30;
    cfg.dry_run_mode = kDryRunMode;
    cfg.allow_remote_shutdown = true;
    cfg.www_root = std::string(kDataDir) + "/www";

    runtime::DaemonRuntime daemon(hal, engine, store, auth, cfg);
    if (!daemon.start()) {
        std::fprintf(stderr,
                     "[PS4Guard] port %u already in use (another instance is likely running); exiting quietly\n",
                     kDefaultPort);
        return 0;
    }

    (void)posix_fs::atomic_write_file(kPidPath, std::to_string(::getpid()) + "\n");

    std::fprintf(stderr, "[PS4Guard] listening on port %u (setup_required=%d)\n",
                 kDefaultPort,
                 (!auth.has_credentials() ||
                  (engine.policy().admin_user_ids.empty() && engine.policy().user_policies.empty()))
                     ? 1
                     : 0);
    hal.show_notification(kDryRunMode
                              ? "PS4Guard v1.0.0 active [DRY-RUN] on port 8844"
                              : "PS4Guard v1.0.0 active on port 8844");

    while (!g_signal_stop.load(std::memory_order_relaxed) && !daemon.shutdown_requested()) {
        try {
            daemon.run_once(1000);
        } catch (const std::exception& ex) {
            std::fprintf(stderr, "[PS4Guard] LOOP_EXCEPTION: %s (hal_stage=%d)\n",
                         ex.what(), OrbisSystemHal::last_hal_stage());
            (void)::fsync(STDERR_FILENO);
        } catch (...) {
            std::fprintf(stderr, "[PS4Guard] LOOP_EXCEPTION: unknown (hal_stage=%d)\n",
                         OrbisSystemHal::last_hal_stage());
            (void)::fsync(STDERR_FILENO);
        }
    }

    std::fprintf(stderr,
                 "[PS4Guard] shutting down cleanly (signal=%d remote=%d)\n",
                 g_stop_signal.load(std::memory_order_relaxed),
                 daemon.shutdown_requested() ? 1 : 0);
    daemon.stop();
    (void)::unlink(kPidPath);
    hal.show_notification("PS4Guard stopped cleanly.");
    return 0;
}
