// Flop-Berichte: ein Spot über viele Flops hinweg, mit gewichteter Auswahl.
#pragma once
#include "spot.hpp"

namespace ps {

struct FlopPick { std::array<int, 3> cards; double weight; }; // Gewicht = Zahl der echten Flops, die er vertritt
// Alle 1755 verschiedenen Flops oder eine repräsentative Auswahl
std::vector<FlopPick> flopSubset(int count);

class FlopReport {
public:
  ~FlopReport() { stop(); }
  void start(const SpotConfig &c, std::vector<FlopPick> flops, bool exact, int threads);
  void stop();
  std::string status(size_t from); // Fortschritt und Ergebnisse ab Nummer from

private:
  void work();
  struct Row { std::string flop; double weight; double ev[2], eq[2]; std::vector<double> f[2]; };
  Row fast(const FlopPick &p, Pool &one) const;
  Row slow(const FlopPick &p, Pool &pool) const;
  SpotConfig cfg_;
  std::vector<FlopPick> flops_;
  bool exact_ = false; int threads_ = 1;
  std::vector<Row> rows_;
  std::vector<std::string> names_[2]; // Aktionen: OOP, IP nach Check
  std::thread th_;
  mutable std::mutex mx_;
  std::atomic<bool> stop_{false}, running_{false};
  std::string error_;
  double t0_ = 0, t1_ = 0;
};

} // namespace ps
