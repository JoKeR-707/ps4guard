#include "installer.h"

#include <arpa/inet.h>
#include <cctype>
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <dirent.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <set>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>
#include <utility>

#include <GoldHEN/GoldHEN.h>
#include <orbis/NetCtl.h>
#include <orbis/libkernel.h>

#include "ini_utils.h"

extern "C" {
std::int32_t sceUserServiceSetParentalBrowser(std::int32_t user_id, std::uint32_t restricted);
int sysctl(const int* name, unsigned int namelen, void* oldp, std::size_t* oldlenp,
           const void* newp, std::size_t newlen);
}

namespace ps4guard::companion {

namespace {

constexpr const char* kBundledVersionPath = "/app0/assets/version.json";
constexpr const char* kBundledElfPath = "/app0/assets/ps4guard.elf";
constexpr const char* kBundledElfldrPath = "/app0/assets/elfldr.bin";
constexpr const char* kBundledPluginPath = "/app0/assets/ps4guard_boot.prx";
constexpr const char* kBundledWwwDir = "/app0/assets/www";

constexpr const char* kDataDir = "/data/ps4guard";
constexpr const char* kDataWwwDir = "/data/ps4guard/www";
constexpr const char* kCompanionLogPath = "/data/ps4guard/companion.log";
constexpr const char* kInstalledVersionPath = "/data/ps4guard/version.json";
constexpr const char* kInstalledElfPath = "/data/ps4guard/ps4guard.elf";
constexpr const char* kInstalledElfldrPath = "/data/ps4guard/elfldr.bin";
constexpr const char* kPolicyPath = "/data/ps4guard/policy.json";
constexpr const char* kPidPath = "/data/ps4guard/ps4guard.pid";

constexpr const char* kPayloadsDir = "/data/payloads";
constexpr const char* kAutoRunPayloadDiskPath = "/data/payloads/ps4guard.elf";
constexpr const char* kAutoRunPayloadIniPath = "/user/data/payloads/ps4guard.elf";

constexpr const char* kGoldhenDir = "/data/GoldHEN";
constexpr const char* kGoldhenPluginsDir = "/data/GoldHEN/plugins";
constexpr const char* kGoldhenPluginsIni = "/data/GoldHEN/plugins.ini";
constexpr const char* kGoldhenPayloadsIni = "/data/GoldHEN/payloads.ini";
constexpr const char* kGoldhenConfigIni = "/data/GoldHEN/config.ini";
constexpr const char* kInstalledPluginPath = "/data/GoldHEN/plugins/ps4guard_boot.prx";
constexpr const char* kPluginIniSection = "NPXS20001";

constexpr const char* kUsb0KillFlag = "/mnt/usb0/disable_guard.flag";
constexpr const char* kUsb1KillFlag = "/mnt/usb1/disable_guard.flag";
constexpr const char* kSystemNotifyIconUri = "cxml://psnotification/tex_icon_system";

constexpr std::uint16_t kPs4GuardPort = 8844;
constexpr std::uint16_t kElfldrPort = 9021;
constexpr std::uint16_t kBinLoaderPort = 9090;

// FreeBSD / Orbis KERN_PROC_PROC sysctl constants and verified kinfo_proc offsets.
constexpr int kCtlKern = 1;
constexpr int kKernProc = 14;
constexpr int kKernProcProc = 8;
constexpr std::size_t kKinfoMinSize = 468;
constexpr std::size_t kKinfoPidOffset = 72;
constexpr std::size_t kKinfoCommOffset = 447;
constexpr std::size_t kKinfoCommLen = 20;

struct BundledAssets {
    std::string version_json;
    std::string daemon_elf;
    std::string elfldr_bin;
    std::string plugin_prx;
    std::vector<std::pair<std::string, std::string>> www_files;
};

class GoldhenJailbreakGuard {
public:
    GoldhenJailbreakGuard() {
        std::memset(&backup_, 0, sizeof(backup_));
        if (sys_sdk_jailbreak(&backup_) == 0) {
            active_ = true;
        }
    }

    ~GoldhenJailbreakGuard() {
        if (active_) {
            (void)sys_sdk_unjailbreak(&backup_);
        }
    }

    bool active() const { return active_; }

private:
    jailbreak_backup backup_{};
    bool active_ = false;
};

void send_system_notification(const std::string& message) {
    OrbisNotificationRequest req;
    std::memset(&req, 0, sizeof(req));
    req.type = NotificationRequest;
    req.targetId = -1;
    req.useIconImageUri = 1;
    std::strncpy(req.iconUri, kSystemNotifyIconUri, sizeof(req.iconUri) - 1U);
    std::strncpy(req.message, message.c_str(), sizeof(req.message) - 1U);
    (void)sceKernelSendNotificationRequest(0, &req, sizeof(req), 0);
}

std::string format_errno(const std::string& action, const std::string& path, int err_num) {
    const char* msg = std::strerror(err_num);
    return action + " " + path + " (errno=" + std::to_string(err_num) +
           (msg != nullptr ? (std::string(": ") + msg) : "") + ")";
}

void log_line(const std::string& line) {
    const int fd = ::open(kCompanionLogPath, O_WRONLY | O_CREAT | O_APPEND, 0666);
    if (fd < 0) {
        return;
    }
    const std::string entry = "[companion] " + line + "\n";
    (void)::write(fd, entry.data(), entry.size());
    ::close(fd);
}

bool path_exists(const char* path) {
    struct stat st {};
    return ::stat(path, &st) == 0;
}

bool ensure_dir(const char* path, std::string& out_err) {
    struct stat st {};
    if (::stat(path, &st) == 0) {
        if (S_ISDIR(st.st_mode)) {
            return true;
        }
        out_err = std::string("Path exists but is not a directory: ") + path;
        return false;
    }
    if (::mkdir(path, 0777) == 0 || errno == EEXIST) {
        return true;
    }
    out_err = format_errno("mkdir failed for", path, errno);
    return false;
}

bool read_file_bytes(const std::string& path, std::string& out, int* out_errno = nullptr) {
    out.clear();
    const int fd = ::open(path.c_str(), O_RDONLY, 0);
    if (fd < 0) {
        if (out_errno != nullptr) *out_errno = errno;
        return false;
    }
    char buf[16384];
    for (;;) {
        const ssize_t n = ::read(fd, buf, sizeof(buf));
        if (n < 0) {
            if (errno == EINTR) continue;
            if (out_errno != nullptr) *out_errno = errno;
            ::close(fd);
            return false;
        }
        if (n == 0) break;
        out.append(buf, static_cast<std::size_t>(n));
    }
    ::close(fd);
    return true;
}

// Atomically writes a file with explicit ETXTBSY handling for running executables.
bool atomic_write_file(const std::string& path, const std::string& content, std::string& out_err) {
    const std::string tmp = path + ".tmp";
    const int fd = ::open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0755);
    if (fd < 0) {
        out_err = format_errno("open(tmp) failed for", tmp, errno);
        return false;
    }

    std::size_t written = 0;
    while (written < content.size()) {
        const ssize_t n = ::write(fd, content.data() + written, content.size() - written);
        if (n < 0) {
            if (errno == EINTR) continue;
            const int e = errno;
            ::close(fd);
            (void)::unlink(tmp.c_str());
            out_err = format_errno("write failed for", tmp, e);
            return false;
        }
        written += static_cast<std::size_t>(n);
    }

    (void)::fsync(fd);
    ::close(fd);

    if (::rename(tmp.c_str(), path.c_str()) == 0) {
        return true;
    }

    const int first_err = errno;
    if (first_err == ETXTBSY || first_err == EEXIST || first_err == EACCES) {
        (void)::unlink(path.c_str());
        if (::rename(tmp.c_str(), path.c_str()) == 0) {
            return true;
        }
        const int second_err = errno;
        (void)::unlink(tmp.c_str());
        out_err = format_errno("rename(after unlink) failed for", path, second_err);
        return false;
    }

    (void)::unlink(tmp.c_str());
    out_err = format_errno("rename failed for", path, first_err);
    return false;
}

// Reads all bundled PKG assets into RAM BEFORE escaping the sandbox, because /app0
// is only mounted inside the application's original chroot.
bool load_bundled_assets_in_sandbox(BundledAssets& out, std::string& out_err) {
    int err = 0;
    if (!read_file_bytes(kBundledVersionPath, out.version_json, &err) || out.version_json.empty()) {
        out_err = format_errno("read bundled asset failed:", kBundledVersionPath, err);
        return false;
    }
    if (!read_file_bytes(kBundledElfPath, out.daemon_elf, &err) || out.daemon_elf.empty()) {
        out_err = format_errno("read bundled asset failed:", kBundledElfPath, err);
        return false;
    }
    if (!read_file_bytes(kBundledElfldrPath, out.elfldr_bin, &err) || out.elfldr_bin.empty()) {
        out_err = format_errno("read bundled asset failed:", kBundledElfldrPath, err);
        return false;
    }
    if (!read_file_bytes(kBundledPluginPath, out.plugin_prx, &err) || out.plugin_prx.empty()) {
        out_err = format_errno("read bundled asset failed:", kBundledPluginPath, err);
        return false;
    }

    DIR* www_dir = ::opendir(kBundledWwwDir);
    if (www_dir == nullptr) {
        out_err = format_errno("opendir failed:", kBundledWwwDir, errno);
        return false;
    }
    out.www_files.clear();
    while (const struct dirent* ent = ::readdir(www_dir)) {
        const std::string name(ent->d_name);
        if (name == "." || name == "..") {
            continue;
        }
        const std::string src = std::string(kBundledWwwDir) + "/" + name;
        std::string data;
        if (!read_file_bytes(src, data, &err)) {
            ::closedir(www_dir);
            out_err = format_errno("read bundled web asset failed:", src, err);
            return false;
        }
        out.www_files.emplace_back(name, std::move(data));
    }
    ::closedir(www_dir);

    if (out.www_files.empty()) {
        out_err = "No bundled web files found in /app0/assets/www";
        return false;
    }
    return true;
}

bool remove_dir_recursive(const std::string& path) {
    DIR* dir = ::opendir(path.c_str());
    if (dir == nullptr) {
        return ::unlink(path.c_str()) == 0 || errno == ENOENT;
    }
    while (const struct dirent* ent = ::readdir(dir)) {
        const std::string name(ent->d_name);
        if (name == "." || name == "..") {
            continue;
        }
        const std::string child = path + "/" + name;
        struct stat st {};
        if (::stat(child.c_str(), &st) == 0 && S_ISDIR(st.st_mode)) {
            (void)remove_dir_recursive(child);
        } else {
            (void)::unlink(child.c_str());
        }
    }
    ::closedir(dir);
    return ::rmdir(path.c_str()) == 0 || errno == ENOENT;
}

int connect_local_port(std::uint16_t port, int timeout_sec) {
    const int fd = ::socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        return -1;
    }
    timeval tv{};
    tv.tv_sec = timeout_sec;
    tv.tv_usec = 0;
    (void)::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    (void)::setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
#ifdef SO_NOSIGPIPE
    int nosig = 1;
    (void)::setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &nosig, sizeof(nosig));
#endif

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (::connect(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
        ::close(fd);
        return -1;
    }
    return fd;
}

bool is_local_port_open(std::uint16_t port) {
    const int fd = connect_local_port(port, 1);
    if (fd >= 0) {
        ::close(fd);
        return true;
    }
    return false;
}

bool send_all(int fd, const char* data, std::size_t len) {
    std::size_t sent = 0;
    while (sent < len) {
        const ssize_t n = ::send(fd, data + sent, len - sent, 0);
        if (n <= 0) {
            return false;
        }
        sent += static_cast<std::size_t>(n);
    }
    return true;
}

bool stream_file_to_local_port(const std::string& file_path, std::uint16_t port, int* out_errno) {
    std::string data;
    if (!read_file_bytes(file_path, data, out_errno) || data.empty()) {
        return false;
    }
    const int fd = connect_local_port(port, 3);
    if (fd < 0) {
        if (out_errno != nullptr) *out_errno = errno;
        return false;
    }
    const bool ok = send_all(fd, data.data(), data.size());
    if (!ok && out_errno != nullptr) *out_errno = errno;
    ::close(fd);
    return ok;
}

bool probe_health_endpoint(std::string& out_version) {
    out_version.clear();
    const int fd = connect_local_port(kPs4GuardPort, 1);
    if (fd < 0) {
        return false;
    }

    static constexpr const char* kReq =
        "GET /api/v1/health HTTP/1.1\r\nHost: 127.0.0.1\r\nConnection: close\r\n\r\n";
    if (!send_all(fd, kReq, std::strlen(kReq))) {
        ::close(fd);
        return false;
    }

    std::string resp;
    char buf[1024];
    for (;;) {
        const ssize_t n = ::recv(fd, buf, sizeof(buf), 0);
        if (n <= 0) break;
        resp.append(buf, static_cast<std::size_t>(n));
        if (resp.size() > 8192) break;
    }
    ::close(fd);

    if (resp.find("200 OK") == std::string::npos) {
        return false;
    }
    const std::size_t sep = resp.find("\r\n\r\n");
    if (sep == std::string::npos) {
        return false;
    }
    const std::string body = resp.substr(sep + 4);
    if (extract_json_string(body, "service") != "ps4guard") {
        return false;
    }
    out_version = extract_json_string(body, "version");
    return true;
}

std::string to_lower_copy(std::string s) {
    for (char& ch : s) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    return s;
}

// Scans the kernel process table via KERN_PROC_PROC to locate any running PS4Guard daemon
// even when ps4guard.pid is missing or stale.
std::set<pid_t> find_daemon_pids() {
    std::set<pid_t> pids;
    const pid_t self_pid = ::getpid();

    std::string pid_text;
    if (read_file_bytes(kPidPath, pid_text)) {
        const long file_pid = std::strtol(pid_text.c_str(), nullptr, 10);
        if (file_pid > 1 && static_cast<pid_t>(file_pid) != self_pid) {
            pids.insert(static_cast<pid_t>(file_pid));
        }
    }

    const int mib[4] = {kCtlKern, kKernProc, kKernProcProc, 0};
    std::size_t buf_size = 0;
    if (::sysctl(mib, 4, nullptr, &buf_size, nullptr, 0) != 0 || buf_size == 0) {
        return pids;
    }

    std::vector<std::uint8_t> buf(buf_size + buf_size / 4U + 4096U);
    buf_size = buf.size();
    if (::sysctl(mib, 4, buf.data(), &buf_size, nullptr, 0) != 0) {
        return pids;
    }

    std::size_t offset = 0;
    while (offset + kKinfoMinSize <= buf_size) {
        std::int32_t struct_size = 0;
        std::memcpy(&struct_size, buf.data() + offset, sizeof(struct_size));
        if (struct_size < static_cast<std::int32_t>(kKinfoMinSize) ||
            offset + static_cast<std::size_t>(struct_size) > buf_size) {
            break;
        }

        std::int32_t pid = 0;
        std::memcpy(&pid, buf.data() + offset + kKinfoPidOffset, sizeof(pid));

        char comm_buf[kKinfoCommLen + 1];
        std::memcpy(comm_buf, buf.data() + offset + kKinfoCommOffset, kKinfoCommLen);
        comm_buf[kKinfoCommLen] = '\0';
        const std::string comm_lower = to_lower_copy(std::string(comm_buf));

        if (pid > 1 && static_cast<pid_t>(pid) != self_pid &&
            comm_lower.find("ps4guard") != std::string::npos) {
            pids.insert(static_cast<pid_t>(pid));
        }

        offset += static_cast<std::size_t>(struct_size);
    }

    return pids;
}

bool any_pid_alive(const std::set<pid_t>& pids) {
    for (pid_t pid : pids) {
        if (::kill(pid, 0) == 0 || errno != ESRCH) {
            return true;
        }
    }
    return false;
}

bool stop_running_daemon() {
    std::set<pid_t> pids = find_daemon_pids();
    if (pids.empty() && !is_local_port_open(kPs4GuardPort)) {
        return true;
    }

    for (pid_t pid : pids) {
        log_line("Sending SIGTERM to daemon pid=" + std::to_string(pid));
        (void)::kill(pid, SIGTERM);
    }

    // Wait up to 2.5s for clean shutdown and port 8844 release.
    for (int i = 0; i < 10; ++i) {
        sceKernelUsleep(250000);
        if (!is_local_port_open(kPs4GuardPort) && !any_pid_alive(pids)) {
            log_line("Daemon stopped cleanly after SIGTERM");
            return true;
        }
    }

    // Escalate to SIGKILL for any remaining PS4Guard process.
    pids = find_daemon_pids();
    for (pid_t pid : pids) {
        log_line("Escalating to SIGKILL for daemon pid=" + std::to_string(pid));
        (void)::kill(pid, SIGKILL);
    }

    for (int i = 0; i < 10; ++i) {
        sceKernelUsleep(200000);
        if (!is_local_port_open(kPs4GuardPort) && !any_pid_alive(pids)) {
            log_line("Daemon stopped after SIGKILL and port 8844 is free");
            return true;
        }
    }

    const bool closed = !is_local_port_open(kPs4GuardPort);
    log_line(std::string("stop_running_daemon finished; port 8844 closed=") +
             (closed ? "1" : "0"));
    return closed;
}

ActionResult launch_daemon_via_elfldr() {
    if (path_exists(kUsb0KillFlag) || path_exists(kUsb1KillFlag)) {
        log_line("Launch aborted: USB kill-switch present");
        return ActionResult{false, "USB kill-switch detected (remove disable_guard.flag)."};
    }
    if (!path_exists(kInstalledElfPath)) {
        log_line("Launch aborted: ps4guard.elf missing");
        return ActionResult{false, "Missing /data/ps4guard/ps4guard.elf."};
    }

    if (!is_local_port_open(kElfldrPort)) {
        if (!path_exists(kInstalledElfldrPath)) {
            return ActionResult{false, "Missing /data/ps4guard/elfldr.bin."};
        }
        int err = 0;
        log_line("Sending elfldr.bin to GoldHEN BinLoader (127.0.0.1:9090)");
        if (!stream_file_to_local_port(kInstalledElfldrPath, kBinLoaderPort, &err)) {
            const std::string msg =
                "BinLoader (port 9090) unreachable (errno=" + std::to_string(err) +
                "). Enable BinLoader in GoldHEN.";
            log_line(msg);
            return ActionResult{false, msg};
        }
        bool ready = false;
        for (int i = 0; i < 12; ++i) {
            sceKernelUsleep(400000);
            if (is_local_port_open(kElfldrPort)) {
                ready = true;
                break;
            }
        }
        if (!ready) {
            log_line("elfldr did not open port 9021");
            return ActionResult{false, "elfldr did not start on port 9021."};
        }
    }

    const int fd = connect_local_port(kElfldrPort, 3);
    if (fd < 0) {
        const std::string msg =
            "Connect to elfldr:9021 failed (errno=" + std::to_string(errno) + ")";
        log_line(msg);
        return ActionResult{false, msg};
    }
    static constexpr const char* kUri = "file:/data/ps4guard/ps4guard.elf\n";
    const bool sent = send_all(fd, kUri, std::strlen(kUri));
    sceKernelUsleep(250000);
    ::close(fd);
    if (!sent) {
        log_line("Failed sending URI to elfldr");
        return ActionResult{false, "Failed sending launch command to elfldr."};
    }

    for (int i = 0; i < 16; ++i) {
        sceKernelUsleep(400000);
        std::string ver;
        if (probe_health_endpoint(ver)) {
            log_line("Daemon online: version=" + ver);
            return ActionResult{true, "PS4Guard v" + ver + " installed and running."};
        }
    }
    log_line("Daemon did not respond on 127.0.0.1:8844 after launch");
    return ActionResult{false, "Service launched but did not respond on port 8844."};
}

std::string query_lan_ip() {
    OrbisNetCtlInfo info{};
    if (sceNetCtlGetInfo(ORBIS_NET_CTL_INFO_IP_ADDRESS, &info) == 0) {
        info.ip_address[sizeof(info.ip_address) - 1] = '\0';
        std::string ip(info.ip_address);
        if (!ip.empty() && ip != "0.0.0.0") {
            return ip;
        }
    }
    return "";
}

bool is_action_blocked_for_user(std::int32_t active_uid) {
    std::string policy_text;
    if (!read_file_bytes(kPolicyPath, policy_text)) {
        return false;
    }
    bool has_admins = false;
    bool is_admin = false;
    std::vector<std::int32_t> managed_uids;
    if (!inspect_policy_access(policy_text, active_uid, has_admins, is_admin, managed_uids)) {
        return false;
    }
    return has_admins && !is_admin;
}

}  // namespace

CompanionStatus probe_companion_status(std::int32_t active_uid) {
    CompanionStatus st;
    st.active_user_id = active_uid;
    st.lan_ip = query_lan_ip();

    // Read bundled version.json while still inside the application sandbox (/app0).
    std::string bundled_ver_json;
    if (read_file_bytes(kBundledVersionPath, bundled_ver_json)) {
        const std::string v = extract_json_string(bundled_ver_json, "version");
        if (!v.empty()) {
            st.bundled_version = v;
        }
    }

    GoldhenJailbreakGuard jb;
    st.goldhen_detected = jb.active();
    if (!jb.active()) {
        return st;
    }

    st.usb_kill_switch_active = path_exists(kUsb0KillFlag) || path_exists(kUsb1KillFlag);
    st.admin_blocked = is_action_blocked_for_user(active_uid);

    std::string inst_ver_json;
    if (read_file_bytes(kInstalledVersionPath, inst_ver_json)) {
        st.installed_version = extract_json_string(inst_ver_json, "version");
    }

    st.daemon_elf_exists = path_exists(kInstalledElfPath);
    st.www_installed = path_exists("/data/ps4guard/www/index.html");
    st.daemon_files_installed =
        st.daemon_elf_exists && path_exists(kInstalledElfldrPath) && st.www_installed;
    st.autorun_payload_installed = path_exists(kAutoRunPayloadDiskPath);
    st.plugin_installed = path_exists(kInstalledPluginPath);

    std::string payloads_ini;
    if (read_file_bytes(kGoldhenPayloadsIni, payloads_ini)) {
        st.autorun_enabled_in_ini =
            has_goldhen_autorun_enabled(payloads_ini, kAutoRunPayloadIniPath);
    }

    std::string plugins_ini;
    if (read_file_bytes(kGoldhenPluginsIni, plugins_ini)) {
        st.plugin_enabled_in_ini =
            has_goldhen_plugin_enabled(plugins_ini, kPluginIniSection, kInstalledPluginPath);
    }

    std::string config_ini;
    if (read_file_bytes(kGoldhenConfigIni, config_ini)) {
        st.plugin_loader_enabled =
            parse_goldhen_config_flag(config_ini, "PluginLoader", "PluginLoader_Enabled", true);
        st.binloader_enabled =
            parse_goldhen_config_flag(config_ini, "BinLoader", "Enabled", true);
    }

    st.service_running = probe_health_endpoint(st.live_daemon_version);
    return st;
}

ActionResult install_or_update_and_start(std::int32_t active_uid) {
    // Load all bundled files from /app0 into RAM BEFORE escaping the sandbox.
    BundledAssets assets;
    std::string err;
    if (!load_bundled_assets_in_sandbox(assets, err)) {
        return ActionResult{false, err};
    }

    GoldhenJailbreakGuard jb;
    if (!jb.active()) {
        return ActionResult{false, "GoldHEN is not active. Enable GoldHEN first."};
    }

    if (is_action_blocked_for_user(active_uid)) {
        return ActionResult{false, "Admin PS4 account is required."};
    }

    if (!ensure_dir(kDataDir, err) || !ensure_dir(kDataWwwDir, err) ||
        !ensure_dir(kPayloadsDir, err) || !ensure_dir(kGoldhenDir, err) ||
        !ensure_dir(kGoldhenPluginsDir, err)) {
        log_line(err);
        return ActionResult{false, err};
    }

    log_line("Starting install/update (elf=" + std::to_string(assets.daemon_elf.size()) +
             "B, www=" + std::to_string(assets.www_files.size()) + " files)");

    // Stop any running daemon cleanly and wait until port 8844 is completely free.
    if (!stop_running_daemon()) {
        const std::string msg = "Failed to stop existing PS4Guard instance on port 8844.";
        log_line(msg);
        return ActionResult{false, msg};
    }

    if (!atomic_write_file(kInstalledElfPath, assets.daemon_elf, err)) {
        log_line(err);
        return ActionResult{false, err};
    }
    if (!atomic_write_file(kAutoRunPayloadDiskPath, assets.daemon_elf, err)) {
        log_line(err);
        return ActionResult{false, err};
    }
    if (!atomic_write_file(kInstalledElfldrPath, assets.elfldr_bin, err)) {
        log_line(err);
        return ActionResult{false, err};
    }
    if (!atomic_write_file(kInstalledVersionPath, assets.version_json, err)) {
        log_line(err);
        return ActionResult{false, err};
    }
    if (!atomic_write_file(kInstalledPluginPath, assets.plugin_prx, err)) {
        log_line(err);
        return ActionResult{false, err};
    }

    for (const auto& [name, data] : assets.www_files) {
        const std::string dst = std::string(kDataWwwDir) + "/" + name;
        if (!atomic_write_file(dst, data, err)) {
            log_line(err);
            return ActionResult{false, err};
        }
    }

    // Primary boot Auto-Start: register under [AutoRun] in /data/GoldHEN/payloads.ini.
    std::string payloads_ini;
    (void)read_file_bytes(kGoldhenPayloadsIni, payloads_ini);
    const std::string updated_payloads =
        upsert_goldhen_autorun_ini(payloads_ini, kAutoRunPayloadIniPath);
    if (!atomic_write_file(kGoldhenPayloadsIni, updated_payloads, err)) {
        log_line(err);
        return ActionResult{false, err};
    }

    // Secondary fallback: register [NPXS20001] ps4guard_boot.prx=true in plugins.ini.
    std::string plugins_ini;
    (void)read_file_bytes(kGoldhenPluginsIni, plugins_ini);
    const std::string updated_ini =
        upsert_goldhen_plugin_ini(plugins_ini, kPluginIniSection, kInstalledPluginPath);
    if (!atomic_write_file(kGoldhenPluginsIni, updated_ini, err)) {
        log_line(err);
        return ActionResult{false, err};
    }

    log_line("Files, payloads.ini [AutoRun], and plugins.ini updated; launching daemon...");
    return launch_daemon_via_elfldr();
}

ActionResult start_service_only() {
    GoldhenJailbreakGuard jb;
    if (!jb.active()) {
        return ActionResult{false, "GoldHEN is not active."};
    }
    std::string live_ver;
    if (probe_health_endpoint(live_ver)) {
        return ActionResult{
            true,
            live_ver.empty() ? "PS4Guard is already up to date and running."
                             : ("PS4Guard v" + live_ver + " is already up to date and running.")};
    }
    return launch_daemon_via_elfldr();
}

ActionResult uninstall_and_cleanup(std::int32_t active_uid) {
    GoldhenJailbreakGuard jb;
    if (!jb.active()) {
        return ActionResult{false, "GoldHEN is not active."};
    }

    if (is_action_blocked_for_user(active_uid)) {
        return ActionResult{false, "Admin PS4 account is required."};
    }

    // Restore native browser access for any managed accounts before deleting policy.json.
    std::string policy_text;
    if (read_file_bytes(kPolicyPath, policy_text)) {
        bool has_admins = false;
        bool is_admin = false;
        std::vector<std::int32_t> managed_uids;
        if (inspect_policy_access(policy_text, active_uid, has_admins, is_admin, managed_uids)) {
            for (std::int32_t uid : managed_uids) {
                (void)sceUserServiceSetParentalBrowser(uid, 0U);
            }
        }
    }

    // Stop every running PS4Guard process (SIGTERM -> SIGKILL) and wait for port 8844 to close.
    const bool stopped = stop_running_daemon();

    // Remove only PS4Guard from /data/GoldHEN/payloads.ini (preserving all other payloads).
    std::string payloads_ini;
    if (read_file_bytes(kGoldhenPayloadsIni, payloads_ini)) {
        const std::string cleaned =
            remove_goldhen_autorun_ini(payloads_ini, kAutoRunPayloadIniPath);
        std::string write_err;
        (void)atomic_write_file(kGoldhenPayloadsIni, cleaned, write_err);
    }

    // Remove only PS4Guard from /data/GoldHEN/plugins.ini (preserving all other plugins).
    std::string plugins_ini;
    if (read_file_bytes(kGoldhenPluginsIni, plugins_ini)) {
        const std::string cleaned =
            remove_goldhen_plugin_ini(plugins_ini, kPluginIniSection, kInstalledPluginPath);
        std::string write_err;
        (void)atomic_write_file(kGoldhenPluginsIni, cleaned, write_err);
    }

    // Delete AutoRun ELF, boot plugin, and /data/ps4guard/ directory.
    (void)::unlink(kAutoRunPayloadDiskPath);
    (void)::unlink(kInstalledPluginPath);
    (void)remove_dir_recursive(kDataDir);

    if (!stopped) {
        return ActionResult{
            false,
            "Files removed, but a running PS4Guard process still holds port 8844. Reboot PS4."};
    }

    send_system_notification("PS4Guard uninstalled cleanly. You may now delete the app.");
    return ActionResult{
        true,
        "PS4Guard uninstalled cleanly. You can now delete the app from the PS4 Home Screen."};
}

}  // namespace ps4guard::companion
