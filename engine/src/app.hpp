// Verbindet alle Teile: nimmt die Anfragen der Oberfläche entgegen.
#pragma once
#include "analyze.hpp"
#include "report.hpp"
#include "train.hpp"

namespace ps {

extern const char *const APP_VERSION;

class App {
public:
  App(const std::string &dataDir, const std::string &webDir); // webDir leer: eingebaute Oberfläche
  ~App();
  void handle(const HttpRequest &q, HttpResponse &r);
  bool quitting() const { return quit_; }
  // true, wenn seit so vielen Sekunden nichts gefragt wurde und nichts rechnet
  bool idleFor(double seconds);
  void quit() { quit_ = true; }

private:
  using Fn = std::function<std::string(const HttpRequest &, const Json &)>;
  void routes();
  void asset(const HttpRequest &q, HttpResponse &r);
  void startAnalysis();
  int threads();
  std::string info();
  std::string importData(const std::string &name, const std::string &data);
  std::string importFolder(const std::string &path);

  // Preflop-Lösungen: fertige sofort, andere als Auftrag im Hintergrund
  PfConfig preflopConfig(const Json &j);
  std::shared_ptr<const Preflop> preflop(const PfConfig &c); // nullptr: wird gerade gerechnet
  std::string preflopStatus();
  static std::string pending();

  std::string practiceNext(const HttpRequest &q);
  std::string practiceAnswer(const Json &j);
  struct HandView { std::map<int, std::string> ranges, spot; }; // je Entscheidung: Ranges, dazu der Spot ab Straßenbeginn
  const HandView &handView(int64_t id);
  std::string handRanges(int64_t id, int index);
  std::string handSpot(int64_t id, int index);
  std::string spotFile(const std::string &name) const;
  std::string spotFiles();
  std::shared_ptr<Spot> spot(); // wirft, wenn keiner offen ist
  std::string equity(const Json &j);

  std::string data_, web_;
  Store store_;
  PreflopBook book_;
  Analyzer analyzer_;
  std::map<std::string, Fn> get_, post_;
  std::atomic<bool> quit_{false};
  std::atomic<double> last_{0};
  std::atomic<int> busy_{0};

  std::mutex pfMx_;
  std::thread pfTh_;
  std::atomic<bool> pfRun_{false}, pfStop_{false};
  std::atomic<int> pfDone_{0}, pfTotal_{0};
  std::string pfError_, pfKey_;
  std::map<std::string, std::pair<std::shared_ptr<const Preflop>, uint64_t>> pfOpen_; // Kennung -> Lösung
  uint64_t pfClock_ = 0;

  std::mutex spotMx_;
  std::shared_ptr<Spot> spot_;
  std::string spotName_;
  FlopReport report_;

  std::mutex playMx_;
  std::map<std::string, std::shared_ptr<Play>> plays_;
  std::vector<std::string> playOrder_;
  Rng rng_;

  std::mutex rangeMx_;
  std::map<int64_t, HandView> ranges_;
  std::vector<int64_t> rangeOrder_;
};

} // namespace ps
