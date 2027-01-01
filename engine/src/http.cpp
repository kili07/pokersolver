#include "http.hpp"
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
using socklen = int;
static void closeSock(intptr_t s) { closesocket(SOCKET(s)); }
static void breakSock(intptr_t s) { shutdown(SOCKET(s), SD_BOTH); }
static bool initSock() { static const bool ok = [] { WSADATA d; return WSAStartup(MAKEWORD(2, 2), &d) == 0; }(); return ok; }
#define SEND_FLAGS 0
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
using socklen = socklen_t;
static void closeSock(intptr_t s) { ::close(int(s)); }
static void breakSock(intptr_t s) { ::shutdown(int(s), SHUT_RDWR); }
static bool initSock() { return true; }
#ifdef MSG_NOSIGNAL
#define SEND_FLAGS MSG_NOSIGNAL
#else
#define SEND_FLAGS 0
#endif
#endif

namespace ps {

static constexpr size_t MAX_BODY = size_t(512) << 20;

static void setTimeout(intptr_t s, int sec) {
#ifdef _WIN32
  DWORD t = DWORD(sec) * 1000; setsockopt(SOCKET(s), SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char *>(&t), sizeof t);
#else
  timeval t{}; t.tv_sec = sec; setsockopt(int(s), SOL_SOCKET, SO_RCVTIMEO, &t, sizeof t);
#endif
}
static void tune(intptr_t s) {
  int on = 1;
#ifdef _WIN32
  setsockopt(SOCKET(s), IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char *>(&on), sizeof on);
#else
  setsockopt(int(s), IPPROTO_TCP, TCP_NODELAY, &on, sizeof on);
#ifdef SO_NOSIGPIPE
  setsockopt(int(s), SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof on);
#endif
#endif
}
static bool sendAll(intptr_t s, const std::string &d) {
  size_t at = 0;
  while (at < d.size()) {
#ifdef _WIN32
    int k = ::send(SOCKET(s), d.data() + at, int(std::min<size_t>(d.size() - at, 1 << 20)), 0);
#else
    ssize_t k = ::send(int(s), d.data() + at, std::min<size_t>(d.size() - at, 1 << 20), SEND_FLAGS);
#endif
    if (k <= 0) return false;
    at += size_t(k);
  }
  return true;
}
static long recvSome(intptr_t s, char *b, size_t n) {
#ifdef _WIN32
  return ::recv(SOCKET(s), b, int(n), 0);
#else
  return long(::recv(int(s), b, n, 0));
#endif
}

std::string urlDecode(const std::string &s) {
  std::string o; auto hex = [](char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; };
  for (size_t i = 0; i < s.size(); i++) {
    if (s[i] == '+') o += ' ';
    else if (s[i] == '%' && i + 2 < s.size() && hex(s[i + 1]) >= 0 && hex(s[i + 2]) >= 0) { o += char(hex(s[i + 1]) * 16 + hex(s[i + 2])); i += 2; }
    else o += s[i];
  }
  return o;
}
static std::string lower(std::string s) { for (char &c : s) if (c >= 'A' && c <= 'Z') c = char(c + 32); return s; }

bool HttpServer::start(int port, Handler h) {
  if (!initSock()) return false;
#ifdef _WIN32
  SOCKET ls = ::socket(AF_INET, SOCK_STREAM, 0);
  if (ls == INVALID_SOCKET) return false;
  intptr_t s = intptr_t(ls);
#else
  int ls = ::socket(AF_INET, SOCK_STREAM, 0);
  if (ls < 0) return false;
  int on = 1; setsockopt(ls, SOL_SOCKET, SO_REUSEADDR, &on, sizeof on);
  intptr_t s = ls;
#endif
  sockaddr_in a{}; a.sin_family = AF_INET; a.sin_port = htons(uint16_t(port)); a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  if (::bind(ls, reinterpret_cast<sockaddr *>(&a), sizeof a) != 0 || ::listen(ls, 32) != 0) { closeSock(s); return false; }
  socklen len = sizeof a;
  if (::getsockname(ls, reinterpret_cast<sockaddr *>(&a), &len) == 0) port_ = ntohs(a.sin_port);
  listen_ = s; handler_ = std::move(h); stop_ = false;
  accept_ = std::thread([this, ls] {
    while (!stop_) {
      auto c = ::accept(ls, nullptr, nullptr);
      const intptr_t cs = intptr_t(c);
#ifdef _WIN32
      const bool bad = c == INVALID_SOCKET;
#else
      const bool bad = c < 0;
#endif
      if (stop_) { if (!bad) closeSock(cs); break; }
      if (bad) { std::this_thread::sleep_for(std::chrono::milliseconds(20)); continue; }
      std::lock_guard<std::mutex> g(m_);
      if (live_ >= 64) { closeSock(cs); continue; }
      live_++; open_.push_back(cs);
      std::thread([this, cs] {
        try { serve(cs); } catch (...) {}
        std::lock_guard<std::mutex> g2(m_);
        open_.erase(std::find(open_.begin(), open_.end(), cs));
        closeSock(cs); live_--; cv_.notify_all();
      }).detach();
    }
  });
  return true;
}

void HttpServer::stop() {
  if (listen_ < 0) return;
  stop_ = true;
  breakSock(listen_); closeSock(listen_); listen_ = -1;
  if (accept_.joinable()) accept_.join();
  std::unique_lock<std::mutex> l(m_);
  for (intptr_t s : open_) breakSock(s);
  cv_.wait_for(l, std::chrono::seconds(5), [&] { return live_ == 0; });
}

void HttpServer::serve(intptr_t s) {
  tune(s); setTimeout(s, 60);
  std::string buf; char tmp[65536];
  while (!stop_) {
    size_t end;
    while ((end = buf.find("\r\n\r\n")) == std::string::npos) {
      if (buf.size() > 65536) return;
      long k = recvSome(s, tmp, sizeof tmp);
      if (k <= 0) return;
      buf.append(tmp, size_t(k));
    }
    HttpRequest q; HttpResponse r;
    const std::string head = buf.substr(0, end); buf.erase(0, end + 4);
    size_t e = head.find("\r\n"); const std::string line = head.substr(0, e);
    size_t a = line.find(' '), b = line.find(' ', a + 1);
    if (a == std::string::npos || b == std::string::npos) return;
    q.method = line.substr(0, a);
    std::string url = line.substr(a + 1, b - a - 1);
    for (size_t i = e; i != std::string::npos && i + 2 < head.size();) {
      size_t n = head.find("\r\n", i + 2); const std::string h = head.substr(i + 2, n == std::string::npos ? n : n - i - 2);
      size_t c = h.find(':');
      if (c != std::string::npos) { size_t v = c + 1; while (v < h.size() && h[v] == ' ') v++; q.header[lower(h.substr(0, c))] = h.substr(v); }
      i = n;
    }
    size_t len = 0;
    if (auto it = q.header.find("content-length"); it != q.header.end()) len = size_t(std::strtoull(it->second.c_str(), nullptr, 10));
    bool close = q.header.count("connection") && lower(q.header["connection"]) == "close";
    if (q.header.count("transfer-encoding")) { r.status = 411; r.body = "{\"fehler\":\"Länge fehlt\"}"; close = true; }
    else if (len > MAX_BODY) { r.status = 413; r.body = "{\"fehler\":\"Datei zu groß\"}"; close = true; }
    else {
      if (q.header.count("expect")) sendAll(s, "HTTP/1.1 100 Continue\r\n\r\n");
      buf.reserve(len);
      while (buf.size() < len) { long k = recvSome(s, tmp, std::min(sizeof tmp, len - buf.size())); if (k <= 0) return; buf.append(tmp, size_t(k)); }
      q.body = buf.substr(0, len); buf.erase(0, len);
      size_t qm = url.find('?'); q.path = urlDecode(url.substr(0, qm));
      if (qm != std::string::npos) for (size_t i = qm + 1; i <= url.size();) {
        size_t n = std::min(url.find('&', i), url.size()); std::string p = url.substr(i, n - i); size_t c = p.find('=');
        if (!p.empty()) q.query[urlDecode(p.substr(0, c))] = c == std::string::npos ? "" : urlDecode(p.substr(c + 1));
        i = n + 1;
      }
      // Fremde Webseiten dürfen hier nichts abfragen: Name muss dieser Rechner sein,
      // und Änderungen brauchen eine Kopfzeile, die andere Seiten nicht setzen können.
      const std::string host = q.header["host"], port = ":" + std::to_string(port_);
      if (host != "127.0.0.1" + port && host != "localhost" + port) { r.status = 403; r.body = "{\"fehler\":\"nicht erlaubt\"}"; }
      else if (q.method != "GET" && q.method != "HEAD" && !q.header.count("x-pokersolver")) { r.status = 403; r.body = "{\"fehler\":\"nicht erlaubt\"}"; }
      else handler_(q, r);
    }
    const char *txt = r.status == 200 ? "OK" : r.status == 304 ? "Not Modified" : r.status == 404 ? "Not Found" : r.status == 403 ? "Forbidden" : r.status >= 500 ? "Server Error" : "Error";
    std::string h = "HTTP/1.1 " + std::to_string(r.status) + " " + txt + "\r\nContent-Type: " + r.type + "\r\nContent-Length: " + std::to_string(r.body.size()) + "\r\nX-Content-Type-Options: nosniff\r\nReferrer-Policy: no-referrer\r\n";
    bool cache = false;
    for (auto &x : r.header) { h += x.first + ": " + x.second + "\r\n"; cache |= x.first == "Cache-Control"; }
    if (!cache) h += "Cache-Control: no-store\r\n";
    h += close ? "Connection: close\r\n\r\n" : "Connection: keep-alive\r\n\r\n";
    if (q.method != "HEAD") h += r.body;
    if (!sendAll(s, h) || close) return;
  }
}

std::string httpGetLocal(int port, const std::string &path) {
  if (!initSock()) return "";
  auto c = ::socket(AF_INET, SOCK_STREAM, 0);
  const intptr_t s = intptr_t(c);
  if (s < 0) return "";
  setTimeout(s, 2);
  sockaddr_in a{}; a.sin_family = AF_INET; a.sin_port = htons(uint16_t(port)); a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  std::string out;
  if (::connect(c, reinterpret_cast<sockaddr *>(&a), sizeof a) == 0 && sendAll(s, "GET " + path + " HTTP/1.1\r\nHost: 127.0.0.1:" + std::to_string(port) + "\r\nConnection: close\r\n\r\n")) {
    char b[4096]; long k; while ((k = recvSome(s, b, sizeof b)) > 0 && out.size() < 65536) out.append(b, size_t(k));
  }
  closeSock(s);
  size_t e = out.find("\r\n\r\n");
  return e == std::string::npos || out.compare(0, 12, "HTTP/1.1 200") ? "" : out.substr(e + 4);
}

} // namespace ps
