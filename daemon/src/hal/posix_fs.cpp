#include "ps4guard/hal/posix_fs.hpp"

#include <atomic>
#include <cerrno>
#include <cstdint>
#include <fcntl.h>
#include <fstream>
#include <sstream>
#include <sys/stat.h>
#include <unistd.h>

namespace ps4guard::posix_fs {

namespace {

std::atomic<std::uint64_t> g_tmp_sequence{0};

std::string parent_directory(const std::string& path) {
    const std::size_t slash = path.find_last_of('/');
    if (slash == std::string::npos) {
        return ".";
    }
    if (slash == 0) {
        return "/";
    }
    return path.substr(0, slash);
}

void sync_directory_best_effort(const std::string& dir_path) {
    const int dir_fd = ::open(dir_path.c_str(), O_RDONLY | O_DIRECTORY);
    if (dir_fd >= 0) {
        (void)::fsync(dir_fd);
        (void)::close(dir_fd);
    }
}

}  // namespace

bool ensure_directory(const std::string& dir_path) {
    if (dir_path.empty() || dir_path == ".") {
        return true;
    }

    std::string current;
    std::size_t pos = 0;
    if (dir_path[0] == '/') {
        current = "/";
        pos = 1;
    }

    while (pos <= dir_path.size()) {
        const std::size_t next = dir_path.find('/', pos);
        const std::string segment =
            (next == std::string::npos) ? dir_path.substr(pos) : dir_path.substr(pos, next - pos);

        if (!segment.empty()) {
            if (!current.empty() && current.back() != '/') {
                current.push_back('/');
            }
            current += segment;

            if (::mkdir(current.c_str(), 0755) != 0) {
                if (errno != EEXIST) {
                    return false;
                }
                struct stat st {};
                if (::stat(current.c_str(), &st) != 0 || !S_ISDIR(st.st_mode)) {
                    return false;
                }
            }
        }

        if (next == std::string::npos) {
            break;
        }
        pos = next + 1;
    }
    return true;
}

bool read_file(const std::string& path, std::string& out_content) {
    std::ifstream file(path, std::ios::in | std::ios::binary);
    if (!file.is_open()) {
        return false;
    }
    std::ostringstream buffer;
    buffer << file.rdbuf();
    if (file.bad()) {
        return false;
    }
    out_content = buffer.str();
    return true;
}

bool atomic_write_file(const std::string& path, const std::string& content) {
    const std::string dir = parent_directory(path);
    if (!ensure_directory(dir)) {
        return false;
    }

    const std::uint64_t seq = g_tmp_sequence.fetch_add(1, std::memory_order_relaxed);
    const std::string tmp_path =
        path + ".tmp." + std::to_string(::getpid()) + "." + std::to_string(seq);

    const int fd = ::open(tmp_path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (fd < 0) {
        return false;
    }

    std::size_t total_written = 0;
    while (total_written < content.size()) {
        const ssize_t written =
            ::write(fd, content.data() + total_written, content.size() - total_written);
        if (written < 0) {
            if (errno == EINTR) {
                continue;
            }
            (void)::close(fd);
            (void)::unlink(tmp_path.c_str());
            return false;
        }
        total_written += static_cast<std::size_t>(written);
    }

    // Flush file buffers to storage before making the file visible under its target path.
    if (::fsync(fd) != 0) {
        (void)::close(fd);
        (void)::unlink(tmp_path.c_str());
        return false;
    }

    if (::close(fd) != 0) {
        (void)::unlink(tmp_path.c_str());
        return false;
    }

    if (::rename(tmp_path.c_str(), path.c_str()) != 0) {
        (void)::unlink(tmp_path.c_str());
        return false;
    }

    sync_directory_best_effort(dir);
    return true;
}

}  // namespace ps4guard::posix_fs