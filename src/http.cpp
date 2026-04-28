#include "http.hpp"

#include "util.hpp"

#include <algorithm>
#include <cctype>
#include <sstream>

namespace http {

static inline void trim_inplace(std::string& s) {
  auto is_ws = [](unsigned char c) { return std::isspace(c) != 0; };
  while (!s.empty() && is_ws(static_cast<unsigned char>(s.front()))) s.erase(s.begin());
  while (!s.empty() && is_ws(static_cast<unsigned char>(s.back()))) s.pop_back();
}

std::optional<Request> parse_request(const std::string& bytes) {
  // We only parse headers (everything up to the first empty line).
  auto end = bytes.find("\r\n\r\n");
  if (end == std::string::npos) return std::nullopt;

  std::istringstream iss(bytes.substr(0, end));
  Request req;

  std::string line;
  if (!std::getline(iss, line)) return std::nullopt;
  if (!line.empty() && line.back() == '\r') line.pop_back();

  {
    std::istringstream first(line);
    // Example: "GET /index.html HTTP/1.1"
    if (!(first >> req.method >> req.target >> req.version)) return std::nullopt;
  }

  while (std::getline(iss, line)) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line.empty()) break;
    auto pos = line.find(':');
    if (pos == std::string::npos) continue;
    // Header names are case-insensitive; normalize to lowercase for simple lookups.
    std::string name = util::to_lower(line.substr(0, pos));
    std::string value = line.substr(pos + 1);
    trim_inplace(value);
    trim_inplace(name);
    if (!name.empty()) req.headers[name] = value;
  }

  return req;
}

std::string build_response_headers(const Response& resp, std::size_t content_length) {
  std::ostringstream out;
  out << "HTTP/1.1 " << resp.status << " " << resp.status_text << "\r\n";
  out << "Server: cpp-threadpool-server\r\n";
  out << "Content-Length: " << content_length << "\r\n";
  out << "Content-Type: " << resp.content_type << "\r\n";
  out << "Connection: " << (resp.close ? "close" : "keep-alive") << "\r\n";
  out << "\r\n";
  return out.str();
}

}  // namespace http

