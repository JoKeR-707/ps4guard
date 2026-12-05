#pragma once

#include <cstdint>
#include <string>
#include <unordered_map>

namespace ps4guard::api {

struct HttpRequest {
    std::string method;
    std::string path;
    std::string query;
    // Header keys are normalized to lowercase by HttpServer for case-insensitive lookup.
    std::unordered_map<std::string, std::string> headers;
    std::string body;

    std::string get_header(const std::string& lower_key) const {
        const auto it = headers.find(lower_key);
        return (it != headers.end()) ? it->second : "";
    }
};

struct HttpResponse {
    int status_code = 200;
    std::string status_text = "OK";
    std::unordered_map<std::string, std::string> headers;
    std::string body;

    static HttpResponse json(int code, const std::string& reason, std::string json_body) {
        HttpResponse resp;
        resp.status_code = code;
        resp.status_text = reason;
        resp.headers["Content-Type"] = "application/json; charset=utf-8";
        resp.body = std::move(json_body);
        return resp;
    }

    static HttpResponse no_content() {
        HttpResponse resp;
        resp.status_code = 204;
        resp.status_text = "No Content";
        return resp;
    }
};

}  // namespace ps4guard::api