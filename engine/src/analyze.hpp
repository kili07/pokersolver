// Bewertet importierte Hände im Hintergrund. Erst die Preflop-Lösung einer
// Gruppe (Spielerzahl, Stacktiefen), dann alle Hände dieser Gruppe parallel.
#pragma once
#include "store.hpp"

namespace ps {

class Analyzer {
public:
  Analyzer(Store &s, PreflopBook &b) : store_(s), book_(b) {}
  ~Analyzer() { stop(); }
  void start(int threads);
  void stop();
  bool running() const { return running_; }
  std::string status();

private:
  void work();
  Store &store_;
  PreflopBook &book_;
  std::thread th_;
  std::atomic<bool> stop_{false}, running_{false};
  int threads_ = 1;
  std::mutex mx_;
  std::string phase_, detail_, error_;
  std::atomic<int> done_{0}, pfDone_{0}, pfTotal_{0}, refined_{0}, failed_{0};
  double handSec_ = 0, pfSec_ = 0; int pfSolved_ = 0, pfLeft_ = 0;
  double phaseStart_ = 0;
};

} // namespace ps
