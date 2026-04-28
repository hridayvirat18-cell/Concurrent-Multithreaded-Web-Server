#include "http.hpp"
#include "thread_pool.hpp"
#include "util.hpp"

#include <atomic>
#include <cerrno>
#include <csignal>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>

#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>

namespace fs = std::filesystem;

static std::atomic<bool> g_stop{false};

static void on_signal(int) { g_stop.store(true); }

// High-level flow:
// - Main thread: accept() client sockets and hand each socket to the thread pool.
// - Worker thread: read HTTP request headers, parse a GET path, map it into ./www, send file bytes.
struct Config {
  uint16_t port = 8080;
  std::size_t threads = 8;
  int backlog = 1024;
  fs::path root = "www";
};

static void usage(const char* argv0) {
  std::cerr << "Usage: " << argv0
            << " [--port N] [--threads N] [--backlog N] [--root PATH]\n";
}

static std::optional<uint64_t> parse_u64(const std::string& s) {
  char* end = nullptr;
  errno = 0;
  unsigned long long v = std::strtoull(s.c_str(), &end, 10);
  if (errno != 0 || end == s.c_str() || *end != '\0') return std::nullopt;
  return static_cast<uint64_t>(v);
}

static bool read_file(const fs::path& p, std::string& out) {
  std::ifstream f(p, std::ios::binary);
  if (!f) return false;
  f.seekg(0, std::ios::end);
  std::streamoff n = f.tellg();
  if (n < 0) return false;
  f.seekg(0, std::ios::beg);
  out.resize(static_cast<std::size_t>(n));
  if (n > 0) f.read(out.data(), n);
  return static_cast<bool>(f);
}

static fs::path map_url_to_path_under_root(const fs::path& root, std::string_view decoded_target) {
  // Strip query string.
  std::string_view path = decoded_target;
  if (auto q = path.find('?'); q != std::string_view::npos) path = path.substr(0, q);

  // Must start with /
  if (path.empty() || path[0] != '/') return {};

  // Prevent path traversal simply (reject ".." segment).
  if (path.find("..") != std::string_view::npos) return {};

  fs::path rel = fs::path(std::string(path.substr(1)));
  if (rel.empty()) rel = "index.html";
  if (!rel.has_filename() || rel.filename().string().empty()) rel /= "index.html";
  return root / rel;
}

static void send_plaintext(int client_fd, int status, std::string_view status_text, std::string_view text) {
  http::Response resp;
  resp.status = status;
  resp.status_text = std::string(status_text);
  resp.content_type = "text/plain; charset=utf-8";
  resp.close = true;
  resp.body = std::string(text);

  std::string hdr = http::build_response_headers(resp, resp.body.size());
  util::send_all(client_fd, hdr.data(), hdr.size());
  util::send_all(client_fd, resp.body.data(), resp.body.size());
}

static std::optional<http::Request> read_and_parse_request_headers(int client_fd) {
  // We only need headers for GET; cap them to avoid pathological memory growth under load.
  constexpr std::size_t kMaxHeaderBytes = 32 * 1024;
  std::string bytes;
  bytes.reserve(4096);

  for (;;) {
    char tmp[4096];
    ssize_t n = ::recv(client_fd, tmp, sizeof(tmp), 0);
    if (n > 0) {
      bytes.append(tmp, tmp + n);
      if (bytes.find("\r\n\r\n") != std::string::npos) break;
      if (bytes.size() > kMaxHeaderBytes) return std::nullopt;
      continue;
    }
    if (n == 0) return std::nullopt;  // peer closed
    if (errno == EINTR) continue;
    return std::nullopt;
  }

  return http::parse_request(bytes);
}

static bool send_file_or_404(int client_fd, const fs::path& root, const fs::path& file_path) {
  std::string body;
  if (read_file(file_path, body)) {
    http::Response resp;
    resp.status = 200;
    resp.status_text = "OK";
    resp.content_type = util::guess_mime_type(file_path.string());
    resp.close = true;

    std::string hdr = http::build_response_headers(resp, body.size());
    return util::send_all(client_fd, hdr.data(), hdr.size()) &&
           util::send_all(client_fd, body.data(), body.size());
  }

  // Optional custom 404 page.
  fs::path not_found = root / "404.html";
  if (read_file(not_found, body)) {
    http::Response resp;
    resp.status = 404;
    resp.status_text = "Not Found";
    resp.content_type = util::guess_mime_type(not_found.string());
    resp.close = true;
    std::string hdr = http::build_response_headers(resp, body.size());
    return util::send_all(client_fd, hdr.data(), hdr.size()) &&
           util::send_all(client_fd, body.data(), body.size());
  }

  send_plaintext(client_fd, 404, "Not Found", "Not found.\n");
  return true;
}

static void handle_client(int client_fd, fs::path root) {
  util::Fd client(client_fd);  // RAII: ensures close() even on early returns.

  auto req_opt = read_and_parse_request_headers(client.fd);
  if (!req_opt) {
    send_plaintext(client.fd, 400, "Bad Request", "Could not read/parse request headers.\n");
    return;
  }
  const http::Request& req = *req_opt;

  if (req.method != "GET") {
    send_plaintext(client.fd, 405, "Method Not Allowed", "Only GET is supported.\n");
    return;
  }
  if (req.version != "HTTP/1.1" && req.version != "HTTP/1.0") {
    send_plaintext(client.fd, 505, "HTTP Version Not Supported", "Unsupported HTTP version.\n");
    return;
  }

  auto decoded = util::url_decode(req.target);
  if (!decoded) {
    send_plaintext(client.fd, 400, "Bad Request", "Bad URL encoding.\n");
    return;
  }

  fs::path file_path = map_url_to_path_under_root(root, *decoded);
  if (file_path.empty()) {
    send_plaintext(client.fd, 403, "Forbidden", "Forbidden.\n");
    return;
  }

  if (fs::is_directory(file_path)) file_path /= "index.html";
  (void)send_file_or_404(client.fd, root, file_path);
}

int main(int argc, char** argv) {
  Config cfg;

  for (int i = 1; i < argc; ++i) {
    std::string a = argv[i];
    auto need_value = [&](const char* flag) -> std::optional<std::string> {
      if (i + 1 >= argc) {
        std::cerr << "Missing value for " << flag << "\n";
        return std::nullopt;
      }
      return std::string(argv[++i]);
    };

    if (a == "--port") {
      auto v = need_value("--port");
      if (!v) return 2;
      auto n = parse_u64(*v);
      if (!n || *n > 65535) {
        std::cerr << "Invalid port\n";
        return 2;
      }
      cfg.port = static_cast<uint16_t>(*n);
    } else if (a == "--threads") {
      auto v = need_value("--threads");
      if (!v) return 2;
      auto n = parse_u64(*v);
      if (!n || *n == 0 || *n > 4096) {
        std::cerr << "Invalid threads\n";
        return 2;
      }
      cfg.threads = static_cast<std::size_t>(*n);
    } else if (a == "--backlog") {
      auto v = need_value("--backlog");
      if (!v) return 2;
      auto n = parse_u64(*v);
      if (!n || *n == 0 || *n > 65535) {
        std::cerr << "Invalid backlog\n";
        return 2;
      }
      cfg.backlog = static_cast<int>(*n);
    } else if (a == "--root") {
      auto v = need_value("--root");
      if (!v) return 2;
      cfg.root = fs::path(*v);
    } else if (a == "-h" || a == "--help") {
      usage(argv[0]);
      return 0;
    } else {
      std::cerr << "Unknown arg: " << a << "\n";
      usage(argv[0]);
      return 2;
    }
  }

  std::signal(SIGINT, on_signal);
  std::signal(SIGTERM, on_signal);

  util::Fd listen_fd(::socket(AF_INET, SOCK_STREAM, 0));
  if (!listen_fd) {
    std::perror("socket");
    return 1;
  }

  int yes = 1;
  if (::setsockopt(listen_fd.fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes)) != 0) {
    std::perror("setsockopt");
    return 1;
  }

  sockaddr_in addr{};
  addr.sin_family = AF_INET;
  addr.sin_addr.s_addr = htonl(INADDR_ANY);
  addr.sin_port = htons(cfg.port);

  if (::bind(listen_fd.fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
    std::perror("bind");
    return 1;
  }

  if (::listen(listen_fd.fd, cfg.backlog) != 0) {
    std::perror("listen");
    return 1;
  }

  ThreadPool pool(cfg.threads);
  std::cout << "Listening on port " << cfg.port << ", root=" << cfg.root.string()
            << ", threads=" << cfg.threads << "\n";

  while (!g_stop.load()) {
    sockaddr_in client{};
    socklen_t len = sizeof(client);
    int cfd = ::accept(listen_fd.fd, reinterpret_cast<sockaddr*>(&client), &len);
    if (cfd < 0) {
      if (errno == EINTR) continue;
      std::perror("accept");
      continue;
    }

    bool ok = pool.submit([cfd, root = cfg.root] { handle_client(cfd, root); });
    if (!ok) {
      send_plaintext(cfd, 503, "Service Unavailable", "Server overloaded.\n");
      ::close(cfd);
    }
  }

  std::cout << "Shutting down...\n";
  pool.shutdown();
  return 0;
}

