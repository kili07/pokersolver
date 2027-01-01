// Ranges: Gewicht 0..1 für jede der 1326 Kartenkombinationen.
#pragma once
#include "cards.hpp"

namespace ps {

struct Range {
  std::array<float, NCOMBO> w{};
  float combos() const { float s = 0; for (float x : w) s += x; return s; }
  bool empty() const { for (float x : w) if (x > 0) return false; return true; }
  void removeCards(const std::vector<int> &cards) {
    for (int i = 0; i < NCOMBO; i++)
      for (int c : cards) if (COMBO.c1[i] == c || COMBO.c2[i] == c) w[i] = 0;
  }
  static Range full() { Range r; r.w.fill(1); return r; }
  static Range fromClasses(const float *cls) {
    Range r; for (int i = 0; i < NCOMBO; i++) r.w[i] = cls[COMBO.cls[i]]; return r;
  }
  // Mittleres Gewicht je Startklasse
  std::array<float, NCLASS> classes() const {
    std::array<float, NCLASS> c{};
    for (int i = 0; i < NCOMBO; i++) c[COMBO.cls[i]] += w[i];
    for (int k = 0; k < NCLASS; k++) c[k] /= COMBO.clsCount[k];
    return c;
  }
};

// Versteht: AA, AKs, AKo, AK, QQ+, ATs+, A5s-A2s, 99-66, T9s-65s, AhKd, "50%",
// "random", Gewichte mit ":0.5". Trenner: Komma, Leerzeichen, Semikolon, Zeilenumbruch.
Range parseRange(const std::string &s);
std::string formatRange(const Range &r);

// Startklassen nach Stärke geordnet (beste zuerst), Grundlage für "20%".
const std::array<uint8_t, NCLASS> &strengthOrder();
Range topPercent(double pct);

} // namespace ps
