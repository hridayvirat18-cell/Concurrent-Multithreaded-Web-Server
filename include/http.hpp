#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <unordered_map>

namespace http {

struct Request {
  std::string method;
  std::string target;
  std::string version;
  std::unordered_map<std::string, std::string> headers;
};

struct Response {
  int status{200};
  std::string status_text{"OK"};
  std::string content_type{"text/plain; charset=utf-8"};
  std::string body;
  bool close{true};
};

// Parses a single HTTP request from a byte buffer.
// We only care about the request line + headers for this server.
std::optional<Request> parse_request(const std::string& bytes);

// Builds the status line + response headers (no body).
std::string build_response_headers(const Response& resp, std::size_t content_length);

}  // namespace http

