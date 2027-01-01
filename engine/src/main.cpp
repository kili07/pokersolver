// Start: Daten öffnen, Server starten, Browser öffnen, auf das Ende warten.
#include "app.hpp"
#include "kernels.hpp"
#include "platform.hpp"
#include <csignal>
#include <cstring>

static std::atomic<bool> interrupted{false};
static void onSignal(int) { interrupted = true; }

int main(int argc, char **argv) {
  using namespace ps;
  std::string data, web; int port = 0; bool browser = true;
  const auto args = programArgs(argc, argv);
  for (size_t i = 0; i < args.size(); i++) {
    const std::string a = args[i]; const bool more = i + 1 < args.size();
    if (a == "--port" && more) port = std::atoi(args[++i].c_str());
    else if (a == "--data" && more) data = args[++i];
    else if (a == "--web" && more) web = args[++i];
    else if (a == "--no-browser") browser = false;
    else if (a == "--version") { std::printf("Pokersolver %s\n", APP_VERSION); return 0; }
    else { std::printf("Pokersolver %s\n  --port N        fester Port\n  --data ORDNER   Datenordner\n  --no-browser    Browser nicht öffnen\n  --version       Version zeigen\n", APP_VERSION); return a == "--help" ? 0 : 1; }
  }
  try {
    selectKernels();
    if (data.empty()) data = userDataDir("Pokersolver"); else makeDirs(data);
    const std::string mark = data + "/port.txt"; std::string old;
    // Läuft das Programm schon? Dann nur den Browser öffnen.
    if (readFile(mark, old)) {
      const int p = std::atoi(old.c_str());
      if (p > 0 && httpGetLocal(p, "/api/ping").find("\"pokersolver\"") != std::string::npos) {
        const std::string url = "http://127.0.0.1:" + std::to_string(p) + "/";
        std::printf("Der Pokersolver läuft schon: %s\n", url.c_str());
        if (browser) openBrowser(url);
        return 0;
      }
    }
    App app(data, web);
    HttpServer server;
    auto handler = [&](const HttpRequest &q, HttpResponse &r) { app.handle(q, r); };
    bool ok = false;
    if (port > 0) ok = server.start(port, handler);
    else { for (int p = 8830; p < 8850 && !ok; p++) ok = server.start(p, handler); if (!ok) ok = server.start(0, handler); }
    if (!ok) { showError("Der Pokersolver kann nicht starten: " + (port > 0 ? "Port " + std::to_string(port) + " ist schon belegt." : std::string("Es ist kein Port frei."))); return 1; }
    writeFile(mark, std::to_string(server.port()));
    const std::string url = "http://127.0.0.1:" + std::to_string(server.port()) + "/";
    std::printf("Pokersolver läuft: %s\nBeenden: Knopf in der Oberfläche oder Strg+C\n", url.c_str()); std::fflush(stdout);
    std::signal(SIGINT, onSignal); std::signal(SIGTERM, onSignal);
    if (browser) openBrowser(url);
    while (!interrupted && !app.quitting()) {
      std::this_thread::sleep_for(std::chrono::milliseconds(100));
      if (app.idleFor(6 * 3600)) break; // vergessen und nichts zu tun
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(200)); // letzte Antwort noch abschicken
    removeFile(mark);
    server.stop();
  } catch (const std::exception &e) {
    showError(std::string("Der Pokersolver kann nicht starten: ") + e.what());
    return 1;
  }
  return 0;
}
