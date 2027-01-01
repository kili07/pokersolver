// Equity: Startklassen gegeneinander (fertige Tabelle), Ranges gegeneinander,
// mehrere Spieler, mit und ohne Board.
#pragma once
#include "eval.hpp"
#include "pool.hpp"
#include "ranges.hpp"

namespace ps {

// Exakte All-in-Equity zweier Startklassen vor dem Flop (alle 1.712.304 Boards,
// alle möglichen Farbkombinationen). Tabelle ist im Programm enthalten.
float classEquity(int a, int b);
// Zahl der Kartenkombinationen von b, wenn der Gegner eine Hand aus a hält
float classPairs(int a, int b);
// Rechnet die Tabelle neu (für den Generator und den Test)
void computeClassEquity(Pool &pool, std::vector<double> &eq);

struct EquityResult {
  struct Side {
    double equity = 0, win = 0, tie = 0; // Anteile 0..1
    std::vector<float> hand;             // Equity je Kombination, -1 = nicht möglich
  };
  std::vector<Side> side;
  uint64_t boards = 0;  // gerechnete Boards bzw. Versuche
  bool exact = false;
  double error = 0;     // Standardfehler der Equity (0 bei exakt)
};
// board: 0 bis 5 Karten, dead: weitere bekannte Karten
EquityResult rangeEquity(const std::vector<Range> &r, const std::vector<int> &board,
                         const std::vector<int> &dead, Pool &pool, uint64_t seed = 1);

} // namespace ps
