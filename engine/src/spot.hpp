// Ein Solver-Spot im Speicher: einrichten, rechnen, ansehen, sperren, speichern.
// Alle Ansichten kommen als fertiges JSON für die Oberfläche.
#pragma once
#include "classify.hpp"
#include "hu.hpp"
#include "json.hpp"

namespace ps {

struct SpotConfig {
  std::string name, board = "Ks7h2d", range[2]; // 0 = OOP, 1 = IP
  float pot = 6, stack = 97, rake = 0, rakeCap = 0;
  std::string size[3][2][3]; // [Straße][Spieler][Bet, Raise, Donk]; Donk "=" heißt wie Bet
  float addAllin = 0, forceAllin = 0.15f, merge = 0.1f;
  int maxBets = 0;
  std::map<std::string, TreeConfig::Custom> custom;
  double target = 0.3; // Genauigkeit in Prozent vom Pot
  int maxIter = 1000;
  static SpotConfig fromJson(const Json &j);
  void toJson(JsonOut &o) const;
  HuConfig build() const; // wirft mit verständlicher Meldung
};

class Spot {
public:
  explicit Spot(const SpotConfig &c);
  ~Spot() { stop(); }
  void start(int threads);
  void stop();
  bool running() const { return running_; }
  std::string estimate() const;   // Speicherbedarf und Baumgröße
  std::string status();
  // Weg durch den Baum: "a1.a0.Td.a2" (Aktion Nr. / Karte)
  std::string node(const std::string &path, bool all = false); // all: auch Hände, die nie hierher kommen
  std::string runouts(const std::string &path);
  void lockNode(const Json &req);
  void unlockNode(const std::string &path);
  void save(const std::string &file);
  static std::unique_ptr<Spot> load(const std::string &file);
  static bool readInfo(const std::string &file, Json &info); // nur der Kopf

  SpotConfig cfg;

private:
  struct Cursor {
    int tree = 0, board = 0, node = 0;
    int suit[4] = {0, 1, 2, 3}; // echte Farbe -> Farbe im Solver
    std::vector<float> reach[2];
    std::vector<int> cards;
    std::string prefix;         // Weg bis zur letzten Karte
    std::shared_ptr<HuSolver::StreetView> view;
  };
  Cursor walk(const std::string &path);
  void ensureView(Cursor &c);
  void checkMemory(size_t need) const;
  void work();
  struct Wait { std::atomic<int> &n; explicit Wait(std::atomic<int> &x) : n(x) { n++; } ~Wait() { n--; } };

  std::unique_ptr<HuSolver> s_;
  std::unique_ptr<Pool> pool_;
  std::thread th_;
  std::mutex mx_;
  std::atomic<int> waiting_{0};
  std::atomic<bool> stop_{false}, running_{false};
  std::map<std::string, std::shared_ptr<HuSolver::StreetView>> views_;
  int viewsAt_ = -1, version_ = 0;
  struct LogEntry { int it; double expl, sec; };
  std::vector<LogEntry> log_;
  double seconds_ = 0, expl_ = -1;
  int iter_ = 0;
  std::string error_;
  std::map<std::string, std::string> locks_; // Weg -> Beschreibung
};

} // namespace ps
