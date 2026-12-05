/*
 * PS4Guard Auto-Start Bootstrapper Plugin for GoldHEN
 *
 * Exports GoldHEN's plugin_load / plugin_unload symbols (as well as module_start / module_stop).
 * Spawns a short-lived detached worker thread so host startup is never blocked, logs its steps
 * to /data/ps4guard/boot_plugin.log, checks USB kill-switch flags, skips immediately if PS4Guard
 * is already listening on port 8844 (e.g., launched via /data/GoldHEN/payloads.ini AutoRun),
 * otherwise ensures elfldr is running and launches /data/ps4guard/ps4guard.elf in its own process.
 */

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <stdint.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>

#include <orbis/libkernel.h>

#define PS4GUARD_ELF_PATH "/data/ps4guard/ps4guard.elf"
#define PS4GUARD_ELFLDR_PATH "/data/ps4guard/elfldr.bin"
#define PS4GUARD_BOOT_LOG_PATH "/data/ps4guard/boot_plugin.log"
#define PS4GUARD_LAUNCH_URI "file:/data/ps4guard/ps4guard.elf\n"
#define USB0_KILL_FLAG "/mnt/usb0/disable_guard.flag"
#define USB1_KILL_FLAG "/mnt/usb1/disable_guard.flag"

#define PS4GUARD_HTTP_PORT 8844
#define ELFLDR_PORT 9021
#define GOLDHEN_BINLDR_PORT 9090

#define PLUGIN_EXPORT __attribute__((visibility("default")))

static volatile int g_worker_started = 0;

static void boot_log(const char* msg) {
    int fd = open(PS4GUARD_BOOT_LOG_PATH, O_WRONLY | O_CREAT | O_APPEND, 0666);
    if (fd < 0) {
        return;
    }
    const char* prefix = "[boot_plugin] ";
    (void)write(fd, prefix, strlen(prefix));
    (void)write(fd, msg, strlen(msg));
    (void)write(fd, "\n", 1);
    close(fd);
}

static int path_exists(const char* path) {
    struct stat st;
    return stat(path, &st) == 0;
}

static int connect_local_port(uint16_t port, int timeout_sec) {
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        return -1;
    }

    struct timeval tv;
    tv.tv_sec = timeout_sec;
    tv.tv_usec = 0;
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
#ifdef SO_NOSIGPIPE
    int nosig = 1;
    setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &nosig, sizeof(nosig));
#endif

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);

    if (connect(fd, (struct sockaddr*)&addr, sizeof(addr)) != 0) {
        close(fd);
        return -1;
    }
    return fd;
}

static int is_local_port_open(uint16_t port) {
    int fd = connect_local_port(port, 1);
    if (fd >= 0) {
        close(fd);
        return 1;
    }
    return 0;
}

static int send_all(int fd, const uint8_t* buf, size_t len) {
    size_t sent = 0;
    while (sent < len) {
        ssize_t n = send(fd, buf + sent, len - sent, 0);
        if (n <= 0) {
            return -1;
        }
        sent += (size_t)n;
    }
    return 0;
}

static int stream_file_to_port(const char* file_path, uint16_t port) {
    int in_fd = open(file_path, O_RDONLY, 0);
    if (in_fd < 0) {
        return -1;
    }

    int sock = connect_local_port(port, 3);
    if (sock < 0) {
        close(in_fd);
        return -1;
    }

    uint8_t chunk[4096];
    int ok = 0;
    for (;;) {
        ssize_t n = read(in_fd, chunk, sizeof(chunk));
        if (n < 0) {
            ok = -1;
            break;
        }
        if (n == 0) {
            break;
        }
        if (send_all(sock, chunk, (size_t)n) != 0) {
            ok = -1;
            break;
        }
    }

    close(sock);
    close(in_fd);
    return ok;
}

static void* boot_worker(void* arg) {
    (void)arg;

    boot_log("worker started; waiting for GoldHEN services to settle");
    sceKernelUsleep(3000000);

    if (path_exists(USB0_KILL_FLAG) || path_exists(USB1_KILL_FLAG)) {
        boot_log("USB kill-switch detected; skipping launch");
        scePthreadExit(NULL);
        return NULL;
    }

    if (is_local_port_open(PS4GUARD_HTTP_PORT)) {
        boot_log("PS4Guard already listening on port 8844; nothing to do");
        scePthreadExit(NULL);
        return NULL;
    }

    if (!path_exists(PS4GUARD_ELF_PATH)) {
        boot_log("missing /data/ps4guard/ps4guard.elf; aborting");
        scePthreadExit(NULL);
        return NULL;
    }

    // Start elfldr via GoldHEN BinLoader if it is not already listening on port 9021.
    if (!is_local_port_open(ELFLDR_PORT)) {
        if (!path_exists(PS4GUARD_ELFLDR_PATH)) {
            boot_log("missing /data/ps4guard/elfldr.bin; aborting");
            scePthreadExit(NULL);
            return NULL;
        }
        boot_log("streaming elfldr.bin to BinLoader (127.0.0.1:9090)");
        if (stream_file_to_port(PS4GUARD_ELFLDR_PATH, GOLDHEN_BINLDR_PORT) != 0) {
            boot_log("BinLoader (9090) unreachable; aborting");
            scePthreadExit(NULL);
            return NULL;
        }
        int ready = 0;
        for (int i = 0; i < 12; ++i) {
            sceKernelUsleep(400000);
            if (is_local_port_open(ELFLDR_PORT)) {
                ready = 1;
                break;
            }
        }
        if (!ready) {
            boot_log("elfldr did not open port 9021 in time");
            scePthreadExit(NULL);
            return NULL;
        }
        boot_log("elfldr online on port 9021");
    }

    // Re-check port 8844 right before launching to avoid racing with payloads.ini AutoRun.
    if (is_local_port_open(PS4GUARD_HTTP_PORT)) {
        boot_log("PS4Guard came online before elfldr launch; exiting");
        scePthreadExit(NULL);
        return NULL;
    }

    int sock = connect_local_port(ELFLDR_PORT, 3);
    if (sock >= 0) {
        const char* uri = PS4GUARD_LAUNCH_URI;
        if (send_all(sock, (const uint8_t*)uri, strlen(uri)) == 0) {
            boot_log("sent launch URI to elfldr");
        } else {
            boot_log("failed sending launch URI to elfldr");
        }
        sceKernelUsleep(300000);
        close(sock);
    } else {
        boot_log("failed connecting to elfldr on port 9021");
    }

    scePthreadExit(NULL);
    return NULL;
}

static void spawn_boot_worker_once(const char* origin) {
    if (__sync_lock_test_and_set(&g_worker_started, 1) != 0) {
        return;
    }
    boot_log(origin);

    OrbisPthreadAttr attr;
    OrbisPthread tid;
    if (scePthreadAttrInit(&attr) == 0) {
        (void)scePthreadAttrSetstacksize(&attr, 64 * 1024);
        if (scePthreadCreate(&tid, &attr, boot_worker, NULL, "ps4guard_boot") == 0) {
            (void)scePthreadDetach(tid);
        }
        (void)scePthreadAttrDestroy(&attr);
    } else if (scePthreadCreate(&tid, NULL, boot_worker, NULL, "ps4guard_boot") == 0) {
        (void)scePthreadDetach(tid);
    }
}

PLUGIN_EXPORT int32_t plugin_load(int32_t argc, const char* argv[]) {
    (void)argc;
    (void)argv;
    spawn_boot_worker_once("plugin_load entered");
    return 0;
}

PLUGIN_EXPORT int32_t plugin_unload(int32_t argc, const char* argv[]) {
    (void)argc;
    (void)argv;
    return 0;
}

PLUGIN_EXPORT int module_start(size_t argc, const void* args) {
    (void)argc;
    (void)args;
    spawn_boot_worker_once("module_start entered");
    return 0;
}

PLUGIN_EXPORT int module_stop(size_t argc, const void* args) {
    (void)argc;
    (void)args;
    return 0;
}
