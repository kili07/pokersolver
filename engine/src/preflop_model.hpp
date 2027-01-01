// Modell für den Wert einer Startklasse nach dem Flop. Koeffizienten erzeugt
// tools/gen_model aus Lösungen des Schnell-Solvers.
#pragma once
#include "cards.hpp"

namespace ps {

// Merkmale einer Klasse bei Equity eq, Stack/Pot-Verhältnis spr und k Gegnern.
// g misst den Vorteil der eigenen Range: Zahl der Spieler mal mittlere Equity minus 1.
constexpr int PM_CLASS = 12, PM_RANGE = 6, PM_TERMS = PM_CLASS + PM_RANGE, PM_FEATURES = PM_TERMS * 3;
inline double pmDepth(double spr) { return std::log(1 + std::clamp(spr, 0.0, 40.0)) / 3.0; } // 0 bis 1.24
inline void pmTerms(int cls, double eq, int k, double g, double *b) {
  const int r = cls / 13, c = cls % 13;
  const bool pair = r == c, suited = c > r;
  const int hi = std::min(r, c), lo = std::max(r, c), gap = lo - hi - 1;
  const double conn = pair ? 0 : gap == 0 ? 1 : gap == 1 ? 0.8 : gap == 2 ? 0.55 : gap == 3 ? 0.3 : 0;
  const double low = lo / 12.0, high = 1 - hi / 12.0;
  const double small = pair ? std::max(0.0, (hi - 4) / 8.0) : 0; // kleine Paare leben von Sets
  const double v[PM_TERMS] = {1, eq, eq * eq, eq * eq * eq, suited ? 1. : 0., conn, suited ? conn : 0., pair ? 1. : 0., small, high, low * (pair ? 0 : 1), double(k - 1),
                              g, g * eq, g * eq * eq, suited ? g : 0., g * conn, pair ? g : 0.};
  for (int i = 0; i < PM_TERMS; i++) b[i] = v[i];
}
inline void pmFeatures(int cls, double eq, double spr, int k, double g, double *f) {
  double b[PM_TERMS];
  pmTerms(cls, eq, k, g, b);
  const double z = pmDepth(spr);
  for (int i = 0; i < PM_TERMS; i++) { f[i] = b[i]; f[PM_TERMS + i] = b[i] * z; f[2 * PM_TERMS + i] = b[i] * z * z; }
}

constexpr int M3_FEATURES = 9;
inline void m3Features(int cls, double e1, double e2, double *f) {
  auto lg = [](double x) { x = std::clamp(x, 0.01, 0.99); return std::log(x / (1 - x)); };
  const int r = cls / 13, c = cls % 13;
  const bool pair = r == c, suited = c > r;
  const int gap = std::abs(r - c) - 1;
  const double a = lg(e1), b = lg(e2);
  f[0] = 1; f[1] = a + b; f[2] = a * b; f[3] = std::fabs(a - b); f[4] = suited; f[5] = pair; f[6] = pair ? 0 : gap <= 1 ? 1 : gap == 2 ? 0.5 : 0;
  f[7] = pair ? std::min(r, 12) / 12.0 : 0; f[8] = (a + b) * (a + b);
}

// Fertige Koeffizienten
// Rolle 0 = OOP, 1 = IP, 2 = dazwischen. Gewichte der PM_TERMS bei dieser Tiefe:
void postflopTerms(int role, double spr, double *w);
double equityThree(int cls, double e1, double e2);                 // Equity gegen zwei Gegner
const float *multiwayCoef();                                       // Gewichte zu m3Features
uint32_t modelId();                                                // ändert sich mit den Koeffizienten

} // namespace ps
