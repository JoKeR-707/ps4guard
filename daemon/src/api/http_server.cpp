#include "ps4guard/api/http_server.hpp"

#include <arpa/inet.h>
#include <cctype>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <sstream>
#include <sys/socket.h>
#include <unistd.h>

namespace ps4guard::api {

namespace {

#ifdef MSG_NOSIGNAL
constexpr int kSendFlags = MSG_NOSIGNAL;
#else
constexpr int kSendFlags = 0;
#endif

std::string to_lower_ascii(std::string s) {
    for (char& ch : s) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    return s;
}

std::string trim_ows(const std::string& s) {
    std::size_t start = 0;
    while (start < s.size() && (s[start] == ' ' || s[start] == '\t')) {
        ++start;
    }
    std::size_t end = s.size();
    while (end > start && (s[end - 1] == ' ' || s[end - 1] == '\t')) {
        --end;
    }
    return s.substr(start, end - start);
}

bool parse_strict_size(const std::string& s, std::size_t& out_val) {
    if (s.empty()) {
        return false;
    }
    std::size_t acc = 0;
    for (char ch : s) {
        if (ch < '0' || ch > '9') {
            return false;
        }
        const std::size_t digit = static_cast<std::size_t>(ch - '0');
        if (acc > (kMaxRequestBytes - digit) / 10U) {
            // Saturate cleanly so caller classifies as PayloadTooLarge.
            out_val = kMaxRequestBytes + 1U;
            return true;
        }
        acc = acc * 10U + digit;
    }
    out_val = acc;
    return true;
}

}  // namespace

HttpServer::~HttpServer() {
    stop();
}

bool HttpServer::start(const std::string& bind_address, std::uint16_t port) {
    stop();

    const int fd = ::socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        return false;
    }

    int opt = 1;
    (void)::setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
#ifdef SO_NOSIGPIPE
    (void)::setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &opt, sizeof(opt));
#endif

    if (!set_non_blocking(fd)) {
        (void)::close(fd);
        return false;
    }

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);

    if (bind_address.empty() || bind_address == "0.0.0.0") {
        addr.sin_addr.s_addr = htonl(INADDR_ANY);
    } else if (::inet_pton(AF_INET, bind_address.c_str(), &addr.sin_addr) != 1) {
        (void)::close(fd);
        return false;
    }

    if (::bind(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
        (void)::close(fd);
        return false;
    }

    if (::listen(fd, static_cast<int>(kMaxConcurrentClients)) != 0) {
        (void)::close(fd);
        return false;
    }

    sockaddr_in actual{};
    socklen_t actual_len = sizeof(actual);
    if (::getsockname(fd, reinterpret_cast<sockaddr*>(&actual), &actual_len) == 0) {
        bound_port_ = ntohs(actual.sin_port);
    } else {
        bound_port_ = port;
    }

    listen_fd_ = fd;
    return true;
}

void HttpServer::stop() {
    for (const auto& client : clients_) {
        if (client.fd >= 0) {
            (void)::close(client.fd);
        }
    }
    clients_.clear();

    if (listen_fd_ >= 0) {
        (void)::close(listen_fd_);
        listen_fd_ = -1;
    }
    bound_port_ = 0;
}

void HttpServer::step(int timeout_ms, Seconds mono_now_sec, const RequestHandler& handler) {
    if (listen_fd_ < 0) {
        return;
    }

    pollfd fds[1 + kMaxConcurrentClients];
    nfds_t nfds = 0;
    fds[nfds++] = pollfd{listen_fd_, POLLIN, 0};

    for (const auto& client : clients_) {
        if (nfds >= (1 + kMaxConcurrentClients)) {
            break;
        }
        const short ev = client.writing ? POLLOUT : POLLIN;
        fds[nfds++] = pollfd{client.fd, ev, 0};
    }

    const int ready = ::poll(fds, nfds, timeout_ms);
    if (ready < 0) {
        // EINTR is expected on SIGINT/SIGTERM; let the outer runtime check shutdown flag.
        // Back off briefly on unexpected poll errors to prevent a 100% CPU spin loop.
        if (errno != EINTR) {
            (void)::usleep(50000);
        }
        return;
    }

    if (ready > 0) {
        // Process existing clients first (reverse order keeps erase indices valid).
        for (std::size_t idx = clients_.size(); idx > 0; --idx) {
            const std::size_t ci = idx - 1;
            const short revents = fds[ci + 1].revents;
            if (revents == 0) {
                continue;
            }

            if ((revents & (POLLERR | POLLNVAL)) != 0) {
                close_client_at(ci);
                continue;
            }

            bool keep_open = true;
            if (clients_[ci].writing) {
                if ((revents & (POLLOUT | POLLHUP)) != 0) {
                    keep_open = handle_client_write(clients_[ci], mono_now_sec);
                }
            } else {
                if ((revents & (POLLIN | POLLHUP)) != 0) {
                    keep_open = handle_client_read(clients_[ci], mono_now_sec, handler);
                }
            }

            if (!keep_open) {
                close_client_at(ci);
            }
        }

        if ((fds[0].revents & POLLIN) != 0) {
            accept_pending(mono_now_sec);
        }
    }

    // Evict slow or stalled clients so a hung peer can never starve our 8-slot pool.
    for (std::size_t idx = clients_.size(); idx > 0; --idx) {
        const std::size_t ci = idx - 1;
        if ((mono_now_sec - clients_[ci].last_activity_mono_sec) >= kClientIdleTimeoutSec) {
            close_client_at(ci);
        }
    }
}

void HttpServer::accept_pending(Seconds mono_now_sec) {
    while (true) {
        sockaddr_in peer{};
        socklen_t peer_len = sizeof(peer);
        const int client_fd = ::accept(listen_fd_, reinterpret_cast<sockaddr*>(&peer), &peer_len);
        if (client_fd < 0) {
            if (errno == EINTR) {
                continue;
            }
            break;
        }

        if (clients_.size() >= kMaxConcurrentClients) {
            const std::string busy = serialize_response(HttpResponse::json(
                503, "Service Unavailable",
                R"({"error":"server_busy","message":"Too many concurrent connections"})"));
            (void)::send(client_fd, busy.data(), busy.size(), kSendFlags);
            (void)::close(client_fd);
            continue;
        }

#ifdef SO_NOSIGPIPE
        int opt = 1;
        (void)::setsockopt(client_fd, SOL_SOCKET, SO_NOSIGPIPE, &opt, sizeof(opt));
#endif
        if (!set_non_blocking(client_fd)) {
            (void)::close(client_fd);
            continue;
        }

        ClientConnection conn;
        conn.fd = client_fd;
        conn.last_activity_mono_sec = mono_now_sec;
        clients_.push_back(std::move(conn));
    }
}

bool HttpServer::handle_client_read(ClientConnection& client,
                                    Seconds mono_now_sec,
                                    const RequestHandler& handler) {
    char chunk[4096];
    bool peer_closed = false;
    while (true) {
        const ssize_t n = ::recv(client.fd, chunk, sizeof(chunk), 0);
        if (n > 0) {
            client.last_activity_mono_sec = mono_now_sec;
            const std::size_t bytes = static_cast<std::size_t>(n);
            if (client.read_buf.size() + bytes > kMaxRequestBytes) {
                client.write_buf = serialize_response(HttpResponse::json(
                    413, "Payload Too Large",
                    R"({"error":"payload_too_large","message":"Request exceeds 64 KB limit"})"));
                client.writing = true;
                return handle_client_write(client, mono_now_sec);
            }
            client.read_buf.append(chunk, bytes);
        } else if (n == 0) {
            // Peer closed before sending a complete request.
            if (client.read_buf.empty()) {
                return false;
            }
            peer_closed = true;
            break;
        } else {
            if (errno == EINTR) {
                continue;
            }
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                break;
            }
            return false;
        }
    }

    HttpRequest req;
    const ParseStatus status = try_parse_request(client.read_buf, req);
    if (status == ParseStatus::Incomplete) {
        // If peer already closed the socket (EOF) without finishing the request, drop it
        // immediately so poll() does not busy-spin on POLLIN|POLLHUP until idle eviction.
        return !peer_closed;
    }

    HttpResponse resp;
    switch (status) {
        case ParseStatus::Complete:
            resp = handler ? handler(req)
                           : HttpResponse::json(500, "Internal Server Error",
                                                R"({"error":"no_handler"})");
            break;
        case ParseStatus::BadRequest:
            resp = HttpResponse::json(400, "Bad Request",
                                      R"({"error":"bad_request","message":"Malformed HTTP request"})");
            break;
        case ParseStatus::PayloadTooLarge:
            resp = HttpResponse::json(
                413, "Payload Too Large",
                R"({"error":"payload_too_large","message":"Request exceeds 64 KB limit"})");
            break;
        case ParseStatus::NotImplemented:
            resp = HttpResponse::json(
                501, "Not Implemented",
                R"({"error":"not_implemented","message":"Transfer-Encoding is not supported"})");
            break;
        case ParseStatus::Incomplete:
            return true;
    }

    client.write_buf = serialize_response(resp);
    client.write_offset = 0;
    client.writing = true;
    return handle_client_write(client, mono_now_sec);
}

bool HttpServer::handle_client_write(ClientConnection& client, Seconds mono_now_sec) {
    while (client.write_offset < client.write_buf.size()) {
        const std::size_t remaining = client.write_buf.size() - client.write_offset;
        const ssize_t sent =
            ::send(client.fd, client.write_buf.data() + client.write_offset, remaining, kSendFlags);
        if (sent > 0) {
            client.write_offset += static_cast<std::size_t>(sent);
            client.last_activity_mono_sec = mono_now_sec;
        } else if (sent < 0) {
            if (errno == EINTR) {
                continue;
            }
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                return true;
            }
            return false;
        } else {
            return false;
        }
    }
    // Response completely sent; close cleanly (Connection: close).
    return false;
}

void HttpServer::close_client_at(std::size_t index) {
    if (clients_[index].fd >= 0) {
        (void)::close(clients_[index].fd);
    }
    clients_.erase(clients_.begin() + static_cast<std::ptrdiff_t>(index));
}

bool HttpServer::set_non_blocking(int fd) {
    const int flags = ::fcntl(fd, F_GETFL, 0);
    if (flags < 0) {
        return false;
    }
    return ::fcntl(fd, F_SETFL, flags | O_NONBLOCK) == 0;
}

HttpServer::ParseStatus HttpServer::try_parse_request(const std::string& raw,
                                                      HttpRequest& out_req) {
    const std::size_t header_end = raw.find("\r\n\r\n");
    if (header_end == std::string::npos) {
        if (raw.size() > kMaxHeaderBytes) {
            return ParseStatus::PayloadTooLarge;
        }
        return ParseStatus::Incomplete;
    }

    if (header_end > kMaxHeaderBytes) {
        return ParseStatus::PayloadTooLarge;
    }

    const std::string header_block = raw.substr(0, header_end);
    const std::size_t first_crlf = header_block.find("\r\n");
    const std::string request_line =
        (first_crlf == std::string::npos) ? header_block : header_block.substr(0, first_crlf);

    std::istringstream rl(request_line);
    std::string method;
    std::string target;
    std::string version;
    if (!(rl >> method >> target >> version)) {
        return ParseStatus::BadRequest;
    }
    if (version != "HTTP/1.1" && version != "HTTP/1.0") {
        return ParseStatus::BadRequest;
    }

    HttpRequest parsed;
    parsed.method = method;

    const std::size_t qmark = target.find('?');
    if (qmark == std::string::npos) {
        parsed.path = target;
    } else {
        parsed.path = target.substr(0, qmark);
        parsed.query = target.substr(qmark + 1);
    }

    if (first_crlf != std::string::npos) {
        std::size_t pos = first_crlf + 2;
        while (pos < header_block.size()) {
            const std::size_t next = header_block.find("\r\n", pos);
            const std::string line = (next == std::string::npos)
                                         ? header_block.substr(pos)
                                         : header_block.substr(pos, next - pos);
            const std::size_t colon = line.find(':');
            if (colon == std::string::npos || colon == 0) {
                return ParseStatus::BadRequest;
            }
            const std::string key = to_lower_ascii(trim_ows(line.substr(0, colon)));
            const std::string val = trim_ows(line.substr(colon + 1));
            parsed.headers[key] = val;

            if (next == std::string::npos) {
                break;
            }
            pos = next + 2;
        }
    }

    // Reject chunked encoding explicitly to avoid smuggling edge cases on minimal parser.
    if (parsed.headers.count("transfer-encoding") > 0) {
        return ParseStatus::NotImplemented;
    }

    std::size_t content_length = 0;
    const auto cl_it = parsed.headers.find("content-length");
    if (cl_it != parsed.headers.end()) {
        if (!parse_strict_size(cl_it->second, content_length)) {
            return ParseStatus::BadRequest;
        }
        if (content_length > kMaxRequestBytes || (header_end + 4U + content_length) > kMaxRequestBytes) {
            return ParseStatus::PayloadTooLarge;
        }
    }

    const std::size_t body_offset = header_end + 4U;
    if (raw.size() < body_offset + content_length) {
        return ParseStatus::Incomplete;
    }

    parsed.body = raw.substr(body_offset, content_length);
    out_req = std::move(parsed);
    return ParseStatus::Complete;
}

std::string HttpServer::serialize_response(const HttpResponse& resp) {
    std::ostringstream oss;
    oss << "HTTP/1.1 " << resp.status_code << ' ' << resp.status_text << "\r\n";

    // CORS headers allow the LAN Web/PWA control panel to communicate directly with port 8844.
    oss << "Access-Control-Allow-Origin: *\r\n";
    oss << "Access-Control-Allow-Methods: GET, POST, PUT, OPTIONS\r\n";
    oss << "Access-Control-Allow-Headers: Authorization, Content-Type\r\n";
    oss << "X-Content-Type-Options: nosniff\r\n";
    oss << "Cache-Control: no-store\r\n";
    oss << "Connection: close\r\n";

    for (const auto& [k, v] : resp.headers) {
        oss << k << ": " << v << "\r\n";
    }
    oss << "Content-Length: " << resp.body.size() << "\r\n\r\n";
    oss << resp.body;
    return oss.str();
}

}  // namespace ps4guard::api