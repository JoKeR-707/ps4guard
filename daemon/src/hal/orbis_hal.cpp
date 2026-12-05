#include "ps4guard/hal/orbis_hal.hpp"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <dirent.h>
#include <sys/proc.h>
#include <sys/stat.h>
#include <sys/sysctl.h>
#include <sys/types.h>
#include <sys/user.h>
#include <unordered_map>
#include <vector>

#include "ps4guard/hal/posix_fs.hpp"
#include "ps4guard/hal/sfo_parser.hpp"

namespace {

// Verified Orbis kernel struct layout from ps4-payload-sdk samples/ps,
// with extra trailing padding in case newer firmwares write additional fields.
struct OrbisAppInfo {
    std::uint32_t app_id;
    std::uint64_t unknown1;
    char title_id[14];
    char unknown2[0x3c];
    char extra_pad[160];
};

// Verified Orbis notification payload (0xC30 == 3120 bytes across PS4 firmwares).
struct OrbisNotificationRequest {
    std::int32_t type;
    std::int32_t req_id;
    std::int32_t priority;
    std::int32_t msg_id;
    std::int32_t target_id;
    std::int32_t user_id;
    std::int32_t unk1;
    std::int32_t unk2;
    std::int32_t app_id;
    std::int32_t error_num;
    std::int32_t unk3;
    std::uint8_t use_icon_image_uri;
    char message[1024];
    char icon_uri[1024];
    char reserved[1024];
};
static_assert(sizeof(OrbisNotificationRequest) == 3120,
              "OrbisNotificationRequest must match 0xC30 kernel ABI");

struct OrbisUserServiceInitializeParams {
    std::int32_t priority;
};

struct OrbisUserServiceEvent {
    std::int32_t event_type;  // 0 = LOGIN, 1 = LOGOUT
    std::int32_t user_id;
    std::uint64_t reserved[7];
};

std::atomic<int> g_hal_stage{0};

struct HalStageGuard {
    explicit HalStageGuard(int stage) {
        g_hal_stage.store(stage, std::memory_order_relaxed);
    }
    ~HalStageGuard() {
        g_hal_stage.store(0, std::memory_order_relaxed);
    }
};

struct OrbisLoginUserIdList {
    std::int32_t user_id[4];
};

constexpr std::int32_t kUserServiceNormalPriority = 700;  // ORBIS_KERNEL_PRIO_FIFO_NORMAL (0x2BC)
constexpr std::int32_t kSceUserServiceAlreadyInitialized = static_cast<std::int32_t>(0x80960003);
constexpr std::int32_t kSceLncUtilAlreadyInitialized = static_cast<std::int32_t>(0x80940002);

// Grace window after any LOGIN/LOGOUT/user-switch event so SceShellUI and SceShellCore
// complete session teardown/switch with zero competing IPC or sysctl lock contention.
constexpr ps4guard::Seconds kUserTransitionGraceSec = 5;
// Throttle full KERN_PROC_PROC scans to reduce kernel allproc_lock pressure during gameplay.
constexpr ps4guard::Seconds kAppScanIntervalSec = 3;
// Faster scan interval ONLY when a managed user is on the Home Screen launching an app.
constexpr ps4guard::Seconds kFastHomeScanIntervalSec = 1;
// Cache installed app metadata from param.sfo to avoid repeated HDD directory walks.
constexpr ps4guard::Seconds kInstalledAppsCacheSec = 60;
// Cache PS4 system UI language lookup (sceSystemServiceParamGetInt).
constexpr ps4guard::Seconds kSystemLangCacheSec = 60;
constexpr std::int32_t kOrbisSystemServiceParamIdLang = 1;
constexpr std::int32_t kOrbisSystemServiceLangArabic = 21;
// Avoid hammering SceLncService IPC after a successful kill while Orbis tears down the app.
constexpr ps4guard::Seconds kKillRetryCooldownSec = 5;

constexpr const char* kShellUiTitleId = "NPXS20001";
constexpr const char* kWebBrowserTitleId = "NPXS20102";

extern "C" {
int sceKernelGetAppInfo(pid_t pid, OrbisAppInfo* info);
int sceKernelSendNotificationRequest(int device,
                                     OrbisNotificationRequest* req,
                                     std::size_t size,
                                     int blocking);

std::int32_t sceUserServiceInitialize(const OrbisUserServiceInitializeParams* params);
std::int32_t sceUserServiceTerminate(void);
std::int32_t sceUserServiceGetEvent(OrbisUserServiceEvent* event);
std::int32_t sceUserServiceGetForegroundUser(std::int32_t* user_id);
std::int32_t sceUserServiceGetLoginUserIdList(OrbisLoginUserIdList* list);
std::int32_t sceUserServiceGetUserName(std::int32_t user_id, char* name, std::size_t size);
std::int32_t sceUserServiceSetParentalBrowser(std::int32_t user_id, std::uint32_t restricted);

// LncUtil is only invoked lazily during real app termination (never in the polling loop).
std::int32_t sceLncUtilInitialize(void);
std::int32_t sceLncUtilTerminate(void);
std::int32_t sceLncUtilKillApp(std::int32_t app_id);
std::int32_t sceSystemServiceParamGetInt(std::int32_t param_id, std::int32_t* value);
}

std::string safe_cstr(const char* buf, std::size_t max_len) {
    const std::size_t len = ::strnlen(buf, max_len);
    return std::string(buf, len);
}

bool file_exists(const char* path) {
    struct stat st {};
    return ::stat(path, &st) == 0;
}

bool is_vsh_background_daemon(const std::string& title,
                              std::unordered_map<std::string, bool>& cache) {
    const auto it = cache.find(title);
    if (it != cache.end()) {
        return it->second;
    }
    const std::string vsh_path = "/system/vsh/app/" + title;
    const bool is_daemon = file_exists(vsh_path.c_str());
    cache.emplace(title, is_daemon);
    return is_daemon;
}

bool is_managed_user_title(const std::string& title,
                           uid_t uid,
                           std::unordered_map<std::string, bool>& vsh_cache) {
    if (title.empty() || title == kShellUiTitleId) {
        return false;
    }
    // Skip Sony OS NPXS2xxxx processes (SceShellCore, SceShellUI, VSH daemons, CdlgApp),
    // while still allowing NPXS20102 (if ever launched standalone) and all CUSA/PPSA/Homebrew apps.
    if (title == kWebBrowserTitleId) {
        return true;
    }
    if (title.rfind("NPXS2", 0) == 0) {
        return false;
    }
    // Never touch third-party VSH background daemons installed in /system/vsh/app/ (e.g. JOBE00002, ITEM00002).
    if (uid == 0 && is_vsh_background_daemon(title, vsh_cache)) {
        return false;
    }
    return true;
}

struct ScannedAppMatch {
    pid_t pid = -1;
    ps4guard::AppId app_id = ps4guard::kNoActiveAppId;
    ps4guard::TitleId title_id;
    int score = 0;
};

// Pure-kernel process scan via KERN_PROC_PROC + sceKernelGetAppInfo (zero SceShellCore IPC).
// Detects retail/FPKG games and user-installed homebrew apps while skipping VSH daemons.
ScannedAppMatch scan_active_app_kernel(std::vector<std::uint8_t>& buf,
                                       std::unordered_map<std::string, bool>& vsh_cache) {
    ScannedAppMatch best;

    int mib[4] = {CTL_KERN, KERN_PROC, KERN_PROC_PROC, 0};
    std::size_t buf_size = 0;
    g_hal_stage.store(4, std::memory_order_relaxed);
    if (::sysctl(mib, 4, nullptr, &buf_size, nullptr, 0) != 0 || buf_size == 0) {
        return best;
    }

    const std::size_t needed = buf_size + (buf_size / 4U) + 4096U;
    if (buf.size() < needed) {
        buf.resize(needed);
    }
    buf_size = buf.size();
    g_hal_stage.store(5, std::memory_order_relaxed);
    if (::sysctl(mib, 4, buf.data(), &buf_size, nullptr, 0) != 0) {
        return best;
    }

    g_hal_stage.store(6, std::memory_order_relaxed);
    std::size_t offset = 0;
    while (offset + sizeof(struct kinfo_proc) <= buf_size) {
        const auto* ki = reinterpret_cast<const struct kinfo_proc*>(buf.data() + offset);
        if (ki->ki_structsize <= 0) {
            break;
        }
        offset += static_cast<std::size_t>(ki->ki_structsize);

        if (ki->ki_stat == SZOMB) {
            continue;
        }

        OrbisAppInfo info{};
        if (sceKernelGetAppInfo(ki->ki_pid, &info) != 0) {
            continue;
        }

        const auto app_id = static_cast<ps4guard::AppId>(info.app_id);
        if (app_id <= 0) {
            continue;
        }

        const std::string title = safe_cstr(info.title_id, sizeof(info.title_id));
        if (!is_managed_user_title(title, ki->ki_uid, vsh_cache)) {
            continue;
        }

        int score = (ki->ki_stat == SSTOP) ? 1 : 2;
        if (title == kWebBrowserTitleId && ki->ki_stat != SSTOP) {
            score = 3;
        }

        if (score > best.score) {
            best.pid = ki->ki_pid;
            best.app_id = app_id;
            best.title_id = title;
            best.score = score;
        }
    }

    return best;
}

}  // namespace

namespace ps4guard {

OrbisSystemHal::OrbisSystemHal(bool dry_run_mode) : dry_run_mode_(dry_run_mode) {}

int OrbisSystemHal::last_hal_stage() {
    return g_hal_stage.load(std::memory_order_relaxed);
}

OrbisSystemHal::~OrbisSystemHal() {
    // Only terminate LncUtil / UserService if this process initialized them.
    if (owns_lnc_) {
        (void)sceLncUtilTerminate();
    }
    if (owns_user_service_) {
        (void)sceUserServiceTerminate();
    }
}

Seconds OrbisSystemHal::read_monotonic_sec() {
    timespec mono{};
    ::clock_gettime(CLOCK_MONOTONIC, &mono);
    return static_cast<Seconds>(mono.tv_sec);
}

bool OrbisSystemHal::initialize() {
    // Use explicit normal thread priority so libSceUserService internal threads never inherit RT prio.
    OrbisUserServiceInitializeParams params{};
    params.priority = kUserServiceNormalPriority;

    const std::int32_t user_rc = sceUserServiceInitialize(&params);
    if (user_rc == 0) {
        owns_user_service_ = true;
        user_service_ready_ = true;
    } else if (user_rc == kSceUserServiceAlreadyInitialized) {
        user_service_ready_ = true;
    }

    std::fprintf(stderr,
                 "[PS4Guard] hal_init: user_rc=0x%08x ready=%d owns=%d dry_run=%d\n",
                 static_cast<unsigned int>(user_rc),
                 user_service_ready_ ? 1 : 0,
                 owns_user_service_ ? 1 : 0,
                 dry_run_mode_ ? 1 : 0);

    // Drain any initial startup LOGIN events already queued for active users without arming grace.
    if (user_service_ready_) {
        drain_user_events(read_monotonic_sec(), false);
    }

    // Intentionally do NOT call sceLncUtilInitialize() on boot; keeping a persistent LncUtil IPC
    // channel open from a background ELF can conflict with SceShellCore during user logouts.
    lnc_ready_ = false;
    return user_service_ready_;
}

void OrbisSystemHal::arm_transition_grace(Seconds mono_now) const {
    const Seconds target = mono_now + kUserTransitionGraceSec;
    if (target > transition_grace_until_mono_sec_) {
        transition_grace_until_mono_sec_ = target;
    }
    cached_app_pid_ = -1;
    cached_app_ = ForegroundApp{kNoActiveAppId, kShellUiTitleId, true};
    last_app_scan_mono_sec_ = -1;
}

void OrbisSystemHal::drain_user_events(Seconds mono_now, bool arm_grace_window) const {
    if (!user_service_ready_) {
        return;
    }

    HalStageGuard stage_guard(1);
    for (int i = 0; i < 16; ++i) {
        OrbisUserServiceEvent ev{};
        if (sceUserServiceGetEvent(&ev) != 0) {
            break;
        }
        std::fprintf(stderr,
                     "[PS4Guard] %s: type=%d uid=%d\n",
                     arm_grace_window ? "user_event" : "user_init_event",
                     static_cast<int>(ev.event_type),
                     static_cast<int>(ev.user_id));
        if (arm_grace_window) {
            arm_transition_grace(mono_now);
        }
    }
}

bool OrbisSystemHal::ensure_lnc_initialized() {
    if (lnc_ready_) {
        return true;
    }
    std::int32_t lnc_rc = -1;
    {
        HalStageGuard stage_guard(9);
        lnc_rc = sceLncUtilInitialize();
    }
    if (lnc_rc == 0) {
        owns_lnc_ = true;
        lnc_ready_ = true;
    } else if (lnc_rc == kSceLncUtilAlreadyInitialized) {
        lnc_ready_ = true;
    }
    std::fprintf(stderr,
                 "[PS4Guard] lnc_lazy_init: rc=0x%08x ready=%d owns=%d\n",
                 static_cast<unsigned int>(lnc_rc),
                 lnc_ready_ ? 1 : 0,
                 owns_lnc_ ? 1 : 0);
    return lnc_ready_;
}

UserId OrbisSystemHal::get_foreground_user() const {
    if (!user_service_ready_) {
        return kInvalidUserId;
    }

    const Seconds mono_now = read_monotonic_sec();
    // Always drain SceUserService events so the server queue never backs up on logout/login.
    drain_user_events(mono_now, true);

    if (transition_grace_until_mono_sec_ >= 0 && mono_now < transition_grace_until_mono_sec_) {
        return kInvalidUserId;
    }

    std::int32_t uid = kInvalidUserId;
    int fg_rc = -1;
    {
        HalStageGuard stage_guard(2);
        fg_rc = sceUserServiceGetForegroundUser(&uid);
    }
    if (fg_rc != 0) {
        if (has_seen_user_ && last_seen_user_id_ != kInvalidUserId) {
            std::fprintf(stderr,
                         "[PS4Guard] user_change: %d -> invalid (grace %lds)\n",
                         static_cast<int>(last_seen_user_id_),
                         static_cast<long>(kUserTransitionGraceSec));
            last_seen_user_id_ = kInvalidUserId;
            arm_transition_grace(mono_now);
        }
        return kInvalidUserId;
    }

    if (!has_seen_user_) {
        has_seen_user_ = true;
        last_seen_user_id_ = uid;
        std::fprintf(stderr, "[PS4Guard] user_initial: uid=%d\n", static_cast<int>(uid));
        return uid;
    }

    if (uid != last_seen_user_id_) {
        std::fprintf(stderr,
                     "[PS4Guard] user_change: %d -> %d (grace %lds)\n",
                     static_cast<int>(last_seen_user_id_),
                     static_cast<int>(uid),
                     static_cast<long>(kUserTransitionGraceSec));
        last_seen_user_id_ = uid;
        arm_transition_grace(mono_now);
        return kInvalidUserId;
    }

    return uid;
}

ForegroundApp OrbisSystemHal::get_foreground_app() const {
    const Seconds mono_now = read_monotonic_sec();
    if (transition_grace_until_mono_sec_ >= 0 && mono_now < transition_grace_until_mono_sec_) {
        return ForegroundApp{kNoActiveAppId, kShellUiTitleId, true};
    }

    // Between throttled full scans, revalidate a known game PID with a single cheap syscall
    // (no KERN_PROC_PROC sysctl, no allproc_lock, no heap allocations, zero SceShellCore IPC).
    // When a managed user is on the Home Screen (no cached game PID), scan at 1s so blocked
    // apps close immediately on the splash screen without adding any load during gameplay.
    const Seconds scan_interval =
        (fast_app_scan_enabled_ && cached_app_pid_ <= 0) ? kFastHomeScanIntervalSec
                                                         : kAppScanIntervalSec;
    if (last_app_scan_mono_sec_ >= 0 && (mono_now - last_app_scan_mono_sec_) < scan_interval) {
        if (cached_app_pid_ > 0 && cached_app_.app_id > 0) {
            OrbisAppInfo info{};
            int app_rc = -1;
            {
                HalStageGuard stage_guard(3);
                app_rc = sceKernelGetAppInfo(cached_app_pid_, &info);
            }
            if (app_rc == 0 && static_cast<AppId>(info.app_id) == cached_app_.app_id) {
                return cached_app_;
            }
            // Cached process exited; fall through immediately for a fresh scan.
        } else {
            return cached_app_;
        }
    }

    ScannedAppMatch match;
    {
        HalStageGuard stage_guard(4);
        match = scan_active_app_kernel(proc_buf_, vsh_daemon_cache_);
    }
    last_app_scan_mono_sec_ = mono_now;

    if (match.app_id > 0 && !match.title_id.empty()) {
        cached_app_pid_ = match.pid;
        cached_app_ = ForegroundApp{match.app_id, match.title_id, false};
    } else {
        cached_app_pid_ = -1;
        cached_app_ = ForegroundApp{kNoActiveAppId, kShellUiTitleId, true};
        last_dry_run_notify_app_id_ = kNoActiveAppId;
    }

    if (cached_app_.app_id != last_logged_app_id_ || cached_app_.title_id != last_logged_title_) {
        last_logged_app_id_ = cached_app_.app_id;
        last_logged_title_ = cached_app_.title_id;
        std::fprintf(stderr,
                     "[PS4Guard] app_change: pid=%d resolved_app=%d title=%s shell=%d\n",
                     static_cast<int>(cached_app_pid_),
                     static_cast<int>(cached_app_.app_id),
                     cached_app_.title_id.c_str(),
                     cached_app_.is_system_shell ? 1 : 0);
    }

    return cached_app_;
}

bool OrbisSystemHal::terminate_app(AppId app_id) {
    if (app_id <= 0) {
        return false;
    }

    const Seconds mono_now = read_monotonic_sec();
    if (transition_grace_until_mono_sec_ >= 0 && mono_now < transition_grace_until_mono_sec_) {
        return false;
    }

    if (dry_run_mode_) {
        if (app_id != last_dry_run_notify_app_id_) {
            show_notification("PS4Guard [DRY-RUN]: Would close AppId " + std::to_string(app_id));
            last_dry_run_notify_app_id_ = app_id;
        }
        return true;
    }

    if (!ensure_lnc_initialized()) {
        return false;
    }

    // Throttle repeated kill calls ONLY after a successful kill (rc == 0) while Orbis tears down
    // the app. If sceLncUtilKillApp returned an error (e.g., 0x80940004 while launching), retry
    // immediately on the next 1-second tick for snappier enforcement.
    if (app_id == last_kill_attempt_app_id_ &&
        last_kill_attempt_mono_sec_ >= 0 &&
        (mono_now - last_kill_attempt_mono_sec_) < kKillRetryCooldownSec) {
        return true;
    }

    std::int32_t kill_rc = -1;
    {
        HalStageGuard stage_guard(10);
        kill_rc = sceLncUtilKillApp(app_id);
    }
    std::fprintf(stderr,
                 "[PS4Guard] kill_app: app_id=%d rc=0x%08x\n",
                 static_cast<int>(app_id),
                 static_cast<unsigned int>(kill_rc));

    if (kill_rc == 0) {
        last_kill_attempt_app_id_ = app_id;
        last_kill_attempt_mono_sec_ = mono_now;
    }

    // Invalidate app cache so the next tick immediately observes the closed application.
    cached_app_pid_ = -1;
    last_app_scan_mono_sec_ = -1;

    return kill_rc == 0;
}

void OrbisSystemHal::show_notification(const std::string& message) {
    HalStageGuard stage_guard(8);
    OrbisNotificationRequest req;
    std::memset(&req, 0, sizeof(req));
    req.type = 0;
    req.target_id = -1;
    req.use_icon_image_uri = 1;
    static constexpr const char* kSystemIconUri = "cxml://psnotification/tex_icon_system";
    std::strncpy(req.icon_uri, kSystemIconUri, sizeof(req.icon_uri) - 1U);
    req.icon_uri[sizeof(req.icon_uri) - 1U] = '\0';
    std::strncpy(req.message, message.c_str(), sizeof(req.message) - 1U);
    req.message[sizeof(req.message) - 1U] = '\0';

    (void)sceKernelSendNotificationRequest(0, &req, sizeof(req), 0);
}

ClockSample OrbisSystemHal::read_clocks() const {
    timespec mono{};
    timespec wall{};
    ::clock_gettime(CLOCK_MONOTONIC, &mono);
    ::clock_gettime(CLOCK_REALTIME, &wall);
    return ClockSample{static_cast<Seconds>(mono.tv_sec), static_cast<Seconds>(wall.tv_sec)};
}

bool OrbisSystemHal::is_kill_switch_present() const {
    return file_exists("/mnt/usb0/disable_guard.flag") ||
           file_exists("/mnt/usb1/disable_guard.flag");
}

std::vector<SystemUserInfo> OrbisSystemHal::list_logged_in_users() const {
    std::vector<SystemUserInfo> result;
    if (!user_service_ready_) {
        return result;
    }

    const Seconds mono_now = read_monotonic_sec();
    drain_user_events(mono_now, true);
    if (transition_grace_until_mono_sec_ >= 0 && mono_now < transition_grace_until_mono_sec_) {
        return result;
    }

    HalStageGuard stage_guard(7);
    OrbisLoginUserIdList list{};
    for (int i = 0; i < 4; ++i) {
        list.user_id[i] = kInvalidUserId;
    }

    if (sceUserServiceGetLoginUserIdList(&list) != 0) {
        return result;
    }

    for (int i = 0; i < 4; ++i) {
        const UserId uid = list.user_id[i];
        if (uid == kInvalidUserId) {
            continue;
        }
        char name_buf[64] = {};
        std::string username;
        if (sceUserServiceGetUserName(uid, name_buf, sizeof(name_buf)) == 0) {
            username = safe_cstr(name_buf, sizeof(name_buf));
            if (!username.empty()) {
                cached_user_names_[uid] = username;
            }
        }
        result.push_back(SystemUserInfo{uid, username, true});
    }

    return result;
}

std::vector<SystemUserInfo> OrbisSystemHal::list_all_users() const {
    std::vector<SystemUserInfo> result = list_logged_in_users();
    if (!user_service_ready_) {
        return result;
    }

    std::unordered_map<UserId, std::size_t> seen_idx;
    for (std::size_t i = 0; i < result.size(); ++i) {
        seen_idx[result[i].user_id] = i;
    }

    const Seconds mono_now = read_monotonic_sec();
    if (transition_grace_until_mono_sec_ >= 0 && mono_now < transition_grace_until_mono_sec_) {
        return result;
    }

    // Discover all local console profiles from /user/home/<8-hex-uid> (including offline users)
    // and validate each against SceUserServiceGetUserName so deleted/orphan dirs are skipped.
    DIR* dir = ::opendir("/user/home");
    if (dir != nullptr) {
        while (const struct dirent* ent = ::readdir(dir)) {
            const std::string name(ent->d_name);
            if (name.size() != 8) {
                continue;
            }
            bool all_hex = true;
            for (char ch : name) {
                if (!std::isxdigit(static_cast<unsigned char>(ch))) {
                    all_hex = false;
                    break;
                }
            }
            if (!all_hex) {
                continue;
            }

            std::uint32_t raw_uid = 0;
            try {
                raw_uid = static_cast<std::uint32_t>(std::stoul(name, nullptr, 16));
            } catch (...) {
                continue;
            }
            const auto uid = static_cast<UserId>(raw_uid);
            if (uid == kInvalidUserId || seen_idx.count(uid) > 0) {
                continue;
            }

            const std::string username = get_user_name(uid);
            if (username.empty()) {
                continue;
            }
            seen_idx[uid] = result.size();
            result.push_back(SystemUserInfo{uid, username, false});
        }
        (void)::closedir(dir);
    }

    std::sort(result.begin(), result.end(), [](const SystemUserInfo& a, const SystemUserInfo& b) {
        if (a.logged_in != b.logged_in) {
            return a.logged_in > b.logged_in;
        }
        if (a.username != b.username) {
            return a.username < b.username;
        }
        return a.user_id < b.user_id;
    });
    return result;
}

void OrbisSystemHal::set_fast_app_scan(bool enabled) const {
    fast_app_scan_enabled_ = enabled;
}

std::string OrbisSystemHal::get_system_language() const {
    const Seconds mono_now = read_monotonic_sec();
    if (last_sys_lang_scan_mono_sec_ >= 0 &&
        (mono_now - last_sys_lang_scan_mono_sec_) < kSystemLangCacheSec) {
        return cached_sys_lang_;
    }

    std::int32_t raw_lang = -1;
    std::int32_t rc = -1;
    {
        HalStageGuard stage_guard(12);
        rc = sceSystemServiceParamGetInt(kOrbisSystemServiceParamIdLang, &raw_lang);
    }
    const std::string resolved =
        (rc == 0 && raw_lang == kOrbisSystemServiceLangArabic) ? "ar" : "en";
    if (last_sys_lang_scan_mono_sec_ < 0 || resolved != cached_sys_lang_) {
        std::fprintf(stderr,
                     "[PS4Guard] system_lang: rc=0x%08x raw=%d resolved=%s\n",
                     static_cast<unsigned int>(rc),
                     static_cast<int>(raw_lang),
                     resolved.c_str());
    }
    cached_sys_lang_ = resolved;
    last_sys_lang_scan_mono_sec_ = mono_now;
    return cached_sys_lang_;
}

std::string OrbisSystemHal::get_user_name(UserId user_id) const {
    if (user_id == kInvalidUserId) {
        return "";
    }
    const auto it = cached_user_names_.find(user_id);
    if (it != cached_user_names_.end() && !it->second.empty()) {
        return it->second;
    }
    if (!user_service_ready_) {
        return "";
    }
    const Seconds mono_now = read_monotonic_sec();
    if (transition_grace_until_mono_sec_ >= 0 && mono_now < transition_grace_until_mono_sec_) {
        return "";
    }

    HalStageGuard stage_guard(7);
    char name_buf[64] = {};
    if (sceUserServiceGetUserName(user_id, name_buf, sizeof(name_buf)) == 0) {
        std::string username = safe_cstr(name_buf, sizeof(name_buf));
        if (!username.empty()) {
            cached_user_names_[user_id] = username;
            return username;
        }
    }
    return "";
}

std::vector<InstalledAppInfo> OrbisSystemHal::list_installed_apps(bool force_refresh) const {
    const Seconds mono_now = read_monotonic_sec();
    if (!force_refresh && last_installed_apps_scan_mono_sec_ >= 0 &&
        (mono_now - last_installed_apps_scan_mono_sec_) < kInstalledAppsCacheSec) {
        return cached_installed_apps_;
    }

    std::vector<InstalledAppInfo> apps;
    DIR* dir = ::opendir("/user/app");
    if (dir == nullptr) {
        return cached_installed_apps_;
    }

    while (const struct dirent* ent = ::readdir(dir)) {
        const std::string dir_name(ent->d_name);
        if (dir_name.empty() || dir_name[0] == '.' || dir_name.size() != 9) {
            continue;
        }

        // Valid PS4 Title IDs are 9 ASCII alphanumerics (e.g., CUSA00265, ITEM00001).
        bool valid_tid = true;
        for (char ch : dir_name) {
            if (!std::isalnum(static_cast<unsigned char>(ch))) {
                valid_tid = false;
                break;
            }
        }
        if (!valid_tid) {
            continue;
        }

        std::string raw_sfo;
        sfo::SfoMetadata meta;
        const std::string priv_sfo = "/system_data/priv/appmeta/" + dir_name + "/param.sfo";
        const std::string fallback_sfo = "/user/app/" + dir_name + "/sce_sys/param.sfo";
        bool parsed = false;
        if (posix_fs::read_file(priv_sfo, raw_sfo)) {
            parsed = sfo::parse_param_sfo(raw_sfo, meta);
        }
        if (!parsed && posix_fs::read_file(fallback_sfo, raw_sfo)) {
            parsed = sfo::parse_param_sfo(raw_sfo, meta);
        }

        InstalledAppInfo info;
        info.title_id = (!meta.title_id.empty()) ? meta.title_id : dir_name;
        info.title = (!meta.title.empty()) ? meta.title : info.title_id;
        info.category = meta.category;
        info.is_homebrew =
            (info.title_id.rfind("CUSA", 0) != 0 && info.title_id.rfind("PPSA", 0) != 0);
        apps.push_back(std::move(info));
    }
    (void)::closedir(dir);

    std::sort(apps.begin(), apps.end(), [](const InstalledAppInfo& a, const InstalledAppInfo& b) {
        if (a.title != b.title) {
            return a.title < b.title;
        }
        return a.title_id < b.title_id;
    });

    cached_installed_apps_ = std::move(apps);
    last_installed_apps_scan_mono_sec_ = mono_now;
    return cached_installed_apps_;
}

void OrbisSystemHal::set_user_browser_blocked(UserId user_id, bool blocked) {
    if (!user_service_ready_ || user_id == kInvalidUserId) {
        return;
    }

    const auto it = applied_browser_block_.find(user_id);
    if (it != applied_browser_block_.end() && it->second == blocked) {
        return;
    }

    if (dry_run_mode_) {
        std::fprintf(stderr,
                     "[PS4Guard] browser_policy [DRY-RUN]: uid=%d blocked=%d\n",
                     static_cast<int>(user_id),
                     blocked ? 1 : 0);
        applied_browser_block_[user_id] = blocked;
        return;
    }

    std::int32_t rc = -1;
    {
        HalStageGuard stage_guard(11);
        // Verified on PS4 13.52: 1 = restrict/block Internet Browser, 0 = allow.
        rc = sceUserServiceSetParentalBrowser(user_id, blocked ? 1U : 0U);
    }
    std::fprintf(stderr,
                 "[PS4Guard] browser_policy: uid=%d blocked=%d rc=0x%08x\n",
                 static_cast<int>(user_id),
                 blocked ? 1 : 0,
                 static_cast<unsigned int>(rc));
    if (rc == 0) {
        applied_browser_block_[user_id] = blocked;
    }
}

bool OrbisSystemHal::read_file(const std::string& path, std::string& out_content) const {
    return posix_fs::read_file(path, out_content);
}

bool OrbisSystemHal::atomic_write_file(const std::string& path, const std::string& content) {
    return posix_fs::atomic_write_file(path, content);
}

}  // namespace ps4guard
