// Kleiner HTTP-Server, nur für den eigenen Rechner (127.0.0.1).
#pragma once
#include "common.hpp"
#include <condition_variable>
#include <thread>

namespace ps {

struct HttpRequest {
  std::string method, path, body;
  std::map<std::string, std::string> query, header; // Kopfzeilen klein geschrieben
  std::string q(const std::string &k, const std::string &d = "") const { auto i = query.find(k); return i == query.end() ? d : i->second; }
};
struct HttpResponse {
  int status = 200;
  std::string type = "application/json; charset=utf-8", body;
  std::vector<std::pair<std::string, std::string>> header;
};

class HttpServer {
public:
  using Handler = std::function<void(const HttpRequest &, HttpResponse &)>;
  ~HttpServer() { stop(); }
  bool start(int port, Handler h); // false, wenn der Port belegt ist
  int port() const { return port_; }
  void stop();

private:
  void serve(intptr_t s);
  intptr_t listen_ = -1;
  int port_ = 0;
  Handler handler_;
  std::thread accept_;
  std::atomic<bool> stop_{false};
  std::mutex m_;
  std::condition_variable cv_;
  std::vector<intptr_t> open_;
  int live_ = 0;
};

// Einfache Abfrage an 127.0.0.1, "" bei Fehlern
std::string httpGetLocal(int port, const std::string &path);
std::string urlDecode(const std::string &s);

} // namespace ps
