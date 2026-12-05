#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "ps4guard/api/http_types.hpp"
#include "ps4guard/domain/types.hpp"

namespace ps4guard::api {

inline constexpr std::size_t kMaxConcurrentClients = 8;
inline constexpr std::size_t kMaxHeaderBytes = 8192;
inline constexpr std::size_t kMaxRequestBytes = 65536;
inline constexpr Seconds kClientIdleTimeoutSec = 5;

using RequestHandler = std::function<HttpResponse(const HttpRequest&)>;

// Hardened, single-threaded, non-blocking HTTP/1.1 server built directly on POSIX poll().
// Designed for resource-constrained Orbis OS daemons: zero worker threads, bounded sockets,
// strict 64 KB payload cap, idle timeout eviction, and Connection: close semantics.
class HttpServer {
public:
    HttpServer() = default;
    ~HttpServer();

    HttpServer(const HttpServer&) = delete;
    HttpServer& operator=(const HttpServer&) = delete;

    // Pass port = 0 to bind an OS-assigned ephemeral port (used in integration tests).
    bool start(const std::string& bind_address, std::uint16_t port);
    void stop();

    // Runs one poll() iteration up to timeout_ms, dispatching any completed HTTP requests.
    void step(int timeout_ms, Seconds mono_now_sec, const RequestHandler& handler);

    bool is_running() const { return listen_fd_ >= 0; }
    std::uint16_t bound_port() const { return bound_port_; }

private:
    struct ClientConnection {
        int fd = -1;
        std::string read_buf;
        std::string write_buf;
        std::size_t write_offset = 0;
        bool writing = false;
        Seconds last_activity_mono_sec = 0;
    };

    enum class ParseStatus {
        Incomplete,
        Complete,
        BadRequest,
        PayloadTooLarge,
        NotImplemented
    };

    void accept_pending(Seconds mono_now_sec);
    bool handle_client_read(ClientConnection& client,
                            Seconds mono_now_sec,
                            const RequestHandler& handler);
    bool handle_client_write(ClientConnection& client, Seconds mono_now_sec);
    void close_client_at(std::size_t index);

    static bool set_non_blocking(int fd);
    static ParseStatus try_parse_request(const std::string& raw, HttpRequest& out_req);
    static std::string serialize_response(const HttpResponse& resp);

    int listen_fd_ = -1;
    std::uint16_t bound_port_ = 0;
    std::vector<ClientConnection> clients_;
};

}  // namespace ps4guard::api