// Schnell-Solver für 2 bis 6 Spieler. Die aktuelle Straße wird mit allen Händen
// und echten Einsätzen gerechnet. Spätere Straßen laufen über Stichproben von
// Turn und River mit einem festen kleinen Setzbaum und Handklassen.
#pragma once
#include "eval.hpp"
#include "kernels.hpp"
#include "ranges.hpp"
#include "tree.hpp"
#include <deque>

namespace ps {

struct QuickConfig {
  std::vector<int> board;
  std::vector<Range> range;   // in Handlungsreihenfolge
  float pot = 1;              // Pot zu Beginn der Straße
  std::vector<float> rem;     // Reststacks zu Beginn der Straße
  float rake = 0, rakeCap = 0;

  std::vector<Act> path;      // tatsächliche Aktionen auf dieser Straße
  std::vector<int> pathPlayer;
  int hero = -1;              // bekommt mehr Einsatzgrößen zur Auswahl
  std::vector<float> heroBets{0.33f, 0.75f, 1.25f};
  std::vector<float> villainBets{0.66f};
  float raiseMult = 3.0f, reraise = 2.3f;
  int maxBets = 3;            // Bet, Raise, Re-Raise
  bool sideRaises = true;     // Raises der Gegner auch neben der gespielten Linie

  float futureBet[2] = {0.7f, 0.7f};
  float forceAllin = 0.35f;   // All-in, wenn danach weniger als x * Pot übrig bleibt
  int hsLevels = 30;          // Stärkestufen auf dem Turn (mal 4 Draw-Klassen)
  int riverK = 50;            // Strategieklassen auf dem River
  int valueK = 100;           // feinere Stufen für den Vergleich beim Showdown
  int evalRuns = 0;           // Runouts für die Endauswertung, 0 = alle
  int riversPerTurn = 8;
  int iterations = 1200;
  int batch = 4;              // Runouts je Iteration
  float exact = 0;            // letzter Anteil der Iterationen mit einzelnen Händen statt Klassen
  float tremble = 0.04f;      // Anteil, mit dem Spieler auf der gespielten Linie auch schlechtere Züge machen
  uint64_t seed = 1;
};

enum class QKind : uint8_t { Action, Continue, FoldOut };
struct QNode {
  QKind kind = QKind::Action;
  int8_t player = 0; // handelt bzw. gewinnt (FoldOut)
  uint8_t nAct = 0, active = 0;
  int first = -1, parent = -1;
  Act act;
  float put[QMAXP] = {};
  int16_t lane[QMAXP] = {};
  int leaf = -1;     // Nummer unter den Continue-Blättern
  size_t off = 0;    // Lage der Regrets
  bool onPath = false;
};

class Quick {
public:
  explicit Quick(const QuickConfig &c);
  void solve();
  // Nach solve(): Werte je Knoten für den Spieler, der dort handelt
  struct Values {
    std::vector<float> ev;    // [Aktion][Hand], in Chips ab Beginn der Straße
    std::vector<float> sigma; // [Aktion][Hand]
    std::vector<float> mass;  // Gegnermasse je Hand (0 = unmöglich)
  };
  void evaluate(int player);  // füllt values für alle Knoten dieses Spielers
  void evaluateHand(int player, int hand); // nur diese Hand, nur ab seiner ersten Entscheidung auf der gespielten Linie
  std::vector<Values> values; // je Knoten
  std::vector<float> rootEv[QMAXP]; // nach evaluate(): Wert jeder Hand zu Beginn der Straße
  double averageValue(int player) const; // Mittel über die ganze Range
  size_t storeBytes() const { size_t s = 0; for (auto &m : storeMem_) s += m.size() * 4; return s; }
  // Eigene Reichweite eines Spielers an einem Knoten (Startgewicht * Strategie)
  std::vector<float> reachAt(int player, int node) const;
  const std::vector<float> &strategyAt(int node) const { return sig_[node]; } // [Aktion][Hand], nach evaluate()
  double handEquity(int player, int hand, int node) const;
  int pathNode(size_t steps) const; // Knoten nach den ersten Aktionen der Linie

  QuickConfig cfg;
  std::vector<QNode> tree;
  int n = 0, street = 0;
  int H[QMAXP] = {}, M[QMAXP] = {};
  std::vector<uint16_t> combo[QMAXP];
  std::vector<int16_t> at[QMAXP];
  double setupSec = 0, solveSec = 0, evalSec = 0;

private:
  struct Runout {
    int turn = -1, river = -1;
    std::vector<uint16_t> idx[QMAXP], rank[QMAXP];
    std::vector<uint8_t> bucket[QMAXP];
    std::vector<uint16_t> with[QMAXP]; // Hände mit Turn oder River, wenn beide zugleich kommen
    std::vector<uint16_t> cls[QMAXP];  // je Eintrag in idx: Turn-Klasse * 256 + River-Klasse
    std::vector<uint8_t> strat[QMAXP]; // River-Klasse -> Strategieklasse
    std::vector<float> weight[QMAXP];  // Gewicht je River-Klasse (256), dann je Turn-Klasse (256)
  };
  struct TurnInfo { std::vector<uint8_t> bucket[QMAXP]; std::vector<uint16_t> with[QMAXP]; };
  struct Batch { uint8_t mask; int m; int8_t players[QMAXP]; int lanes; int leaf[8]; QLanes L; int store; };

  void buildHands();
  void buildTree();
  void buildLeaves();
  void buildRunouts();
  void buildShare();
  void buildTemplates();
  int makeStore(int m, int level);
  void sorted(uint64_t mask, std::vector<uint16_t> *idx, std::vector<uint16_t> *rank) const;
  void riverClasses(Runout &r) const;
  void strengthOf(const std::vector<uint16_t> *idx, const std::vector<uint16_t> *rank, int p, std::vector<float> &hs) const;
  void rootStrategies(bool avg);
  void pass(int p, const std::vector<int> &runs, bool train);
  int nextOnPath(int node) const; // -1 = Ende der gespielten Linie
  void storeRoot(int p, const float *v, const float *cnt, const float *mass);
  std::vector<float> rootMass_[QMAXP];

  std::vector<uint8_t> c1_[QMAXP], c2_[QMAXP];
  std::vector<float> w_[QMAXP];
  std::vector<int16_t> same_[QMAXP][QMAXP]; // [p][i]
  std::vector<float> inv_[QMAXP], wt_[QMAXP];
  int nLanes_[QMAXP] = {};
  std::vector<int> leaves_;
  bool exact_ = false;
  std::vector<Batch> batches_;
  std::vector<Runout> runs_;
  std::map<int, TurnInfo> turns_;
  std::vector<uint16_t> with_[QMAXP][52];
  struct TemplateData { std::vector<QTNode> nodes; QTemplate t; std::vector<int> contMask; };
  std::vector<TemplateData> tmplData_;
  std::vector<QTemplate> tmpl_;
  std::vector<Buffer<float>> storeMem_;
  std::deque<std::vector<QStore>> storeNext_;
  std::deque<QStore> stores_;
  Buffer<float> reg_, avg_;
  size_t values_ = 0;
  std::vector<std::vector<float>> reach_[QMAXP]; // [Spieler][Lane]
  std::vector<std::vector<float>> sig_;          // [Knoten]
  // Auf der gespielten Linie: Züge, die eine Hand wenig kosten, kommen immer ein bisschen vor.
  // So hat auch ein Zug, den es in der Lösung kaum gibt, eine sinnvolle Range.
  struct Slip { std::vector<float> mass, q; };
  std::map<int, Slip> slip_;
  Buffer<float> pool_;
  int iter_ = 0;
  int levels_ = 2;      // spätere Straßen mit Einsätzen
  bool noBets_ = false;
  float share_[QMAXP + 1] = {};
  float regDisc_ = 1, avgDisc_ = 1;
  std::vector<std::vector<float>> evSum_; // [Knoten] beim Auswerten
  std::vector<char> below_;               // beim Auswerten nur diese Knoten, leer = alle
};

} // namespace ps
