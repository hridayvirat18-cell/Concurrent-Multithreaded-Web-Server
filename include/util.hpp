#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

namespace util {

struct Fd {
  int fd{-1};
  Fd() = default;
  explicit Fd(int f) : fd(f) {}
  Fd(const Fd&) = delete;
  Fd& operator=(const Fd&) = delete;
  Fd(Fd&& other) noexcept : fd(other.fd) { other.fd = -1; }
  Fd& operator=(Fd&& other) noexcept {
    if (this != &other) {
      reset();
      fd = other.fd;
      other.fd = -1;
    }
    return *this;
  }
  ~Fd();
  // Close current fd (if any) and optionally adopt a new one.
  void reset(int new_fd = -1);
  // Give up ownership without closing.
  int release();
  explicit operator bool() const { return fd >= 0; }
};

// Lowercase helper used for case-insensitive header names, extensions, etc.
std::string to_lower(std::string s);

// Decodes %XX and '+' (space). Returns nullopt for invalid encoding.
std::optional<std::string> url_decode(std::string_view in);

// Tiny MIME mapper based on file extension. Defaults to octet-stream.
std::string guess_mime_type(std::string_view path);

// Sends the full buffer (handles partial send + EINTR). Returns false on error.
bool send_all(int fd, const void* buf, std::size_t len);

}  // namespace util

