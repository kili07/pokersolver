// Üben: ganze Hände gegen den Solver und einzelne Preflop-Fragen.
#pragma once
#include "json.hpp"
#include "review.hpp"

namespace ps {

struct PlayConfig {
  int players = 6; float depth = 100;
  std::string start = "preflop"; // preflop, flop, turn, river
  std::string hero, villain;     // Positionen, leer = zufällig
  std::string pot;               // "", "limp", "srp", "3bet", "4bet"
  std::string place;             // "", "ip", "oop"
  std::string role;              // "", "agg" (hat zuletzt geraist), "def"
  static PlayConfig fromJson(const Json &j);
};

class Play {
public:
  Play(const PlayConfig &c, std::shared_ptr<const Preflop> p, const ReviewSettings &s, uint64_t seed);
  std::string state() const;
  const Decision &act(int option);        // bewertet die Wahl und spielt bis zur nächsten Entscheidung weiter
  std::string ranges(int decision) const; // alle Hände an einer früheren Entscheidung
  bool over() const { return over_; }

private:
  struct Seat { int c[2] = {}; bool folded = false; double put = 0, street = 0; };
  struct Step { int street, seat; Act act; };
  bool deal();                 // neue Karten; false, wenn die Lage nicht zu den Wünschen passt
  void advance(bool heroAuto); // spielt, bis Hero dran ist oder die Hand endet
  void apply(int seat, const Act &a);
  void openStreet(bool quick);
  void closeStreet();
  void finish();
  bool heroTurn() const;
  std::vector<Option> options() const;
  int sample(const std::vector<double> &w);

  PlayConfig cfg_;
  std::shared_ptr<const Preflop> P_;
  ReviewSettings set_;
  Rng rng_;
  int n_ = 6, me_ = 0;
  std::vector<Seat> seat_;
  int deck_[5] = {};
  std::vector<int> board_;
  int street_ = 0, node_ = 0;       // node_: Knoten im Preflop- bzw. Straßenbaum
  std::vector<ClassRange> cls_;
  std::vector<Range> range_;
  std::unique_ptr<Quick> q_;
  std::vector<int> act_, way_;      // Plätze im Straßenbaum, besuchte Knoten
  int raises_ = 0, callers_ = 0, limpers_ = 0, lastRaiser_ = -1, opener_ = -1;
  std::vector<Step> log_;
  std::vector<Decision> dec_;
  std::vector<std::string> detail_;
  bool over_ = false, showdown_ = false;
  std::vector<double> net_;
};

// Preflop-Fragen: Stelle im Baum und Startklasse, bevorzugt knappe Entscheidungen
struct Quiz { int node = 0, combo = 0; std::vector<int> path; };
bool pickQuiz(const Preflop &P, const std::vector<std::string> &positions, int situation, Rng &g, Quiz &q);
Decision quizDecision(const Preflop &P, const std::vector<int> &path, int combo, int choice, int &node);
int preflopNode(const Preflop &P, const std::vector<int> &path); // -1, wenn es den Weg nicht gibt

} // namespace ps
