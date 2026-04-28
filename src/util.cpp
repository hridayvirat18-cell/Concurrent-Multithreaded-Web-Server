#include "util.hpp"

#include <algorithm>
#include <cerrno>
#include <cstdint>
#include <cstring>

#include <sys/types.h>

#include <sys/socket.h>
#include <unistd.h>

namespace util {

Fd::~Fd() { reset(); }

void Fd::reset(int new_fd) {
  if (fd >= 0) {
    ::close(fd);
  }
  fd = new_fd;
}

int Fd::release() {
  int out = fd;
  fd = -1;
  return out;
}

std::string to_lower(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return s;
}

static int hex_val(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
  if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
  return -1;
}

std::optional<std::string> url_decode(std::string_view in) {
  // Minimal URL decoding for typical paths:
  // - "%XX" hex decoding
  // - "+" as space (mostly for query strings, but harmless here)
  std::string out;
  out.reserve(in.size());
  for (std::size_t i = 0; i < in.size(); ++i) {
    char c = in[i];
    if (c == '%') {
      if (i + 2 >= in.size()) return std::nullopt;
      int hi = hex_val(in[i + 1]);
      int lo = hex_val(in[i + 2]);
      if (hi < 0 || lo < 0) return std::nullopt;
      out.push_back(static_cast<char>((hi << 4) | lo));
      i += 2;
    } else if (c == '+') {
      out.push_back(' ');
    } else {
      out.push_back(c);
    }
  }
  return out;
}

std::string guess_mime_type(std::string_view path) {
  // We keep this small on purpose: enough for common static assets.
  auto dot = path.find_last_of('.');
  std::string ext = (dot == std::string_view::npos) ? "" : to_lower(std::string(path.substr(dot + 1)));

  if (ext == "html" || ext == "htm") return "text/html; charset=utf-8";
  if (ext == "css") return "text/css; charset=utf-8";
  if (ext == "js") return "application/javascript; charset=utf-8";
  if (ext == "json") return "application/json; charset=utf-8";
  if (ext == "txt") return "text/plain; charset=utf-8";
  if (ext == "png") return "image/png";
  if (ext == "jpg" || ext == "jpeg") return "image/jpeg";
  if (ext == "gif") return "image/gif";
  if (ext == "svg") return "image/svg+xml";
  if (ext == "ico") return "image/x-icon";
  if (ext == "woff") return "font/woff";
  if (ext == "woff2") return "font/woff2";
  return "application/octet-stream";
}

bool send_all(int fd, const void* buf, std::size_t len) {
  const auto* p = static_cast<const std::uint8_t*>(buf);
  std::size_t sent = 0;
  while (sent < len) {
    // send() may write fewer bytes than requested; keep going until done.
    ssize_t n = ::send(fd, p + sent, len - sent, 0);
    if (n > 0) {
      sent += static_cast<std::size_t>(n);
      continue;
    }
    if (n == 0) return false;
    if (errno == EINTR) continue;
    return false;
  }
  return true;
}

}  // namespace util

