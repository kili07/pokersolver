// Preflop-Solver für 2 bis 9 Spieler über 169 Startklassen. Pötte, die den Flop
// sehen, bewertet das Modell aus preflop_model.hpp. Auch für Push/Fold und ICM.
#pragma once
#include "pool.hpp"
#include "ranges.hpp"
#include "tree.hpp"

namespace ps {

constexpr int PF_MAXP = 9;

struct PfConfig {
  int n = 6;
  std::vector<float> stack;     // in bb, in Handlungsreihenfolge (UTG zuerst, BB zuletzt)
  float sb = 0.5f, ante = 0, bbAnte = 0;
  float rake = 0, rakeCap = 0;  // Anteil, Obergrenze in bb (0 = keine)
  float dropFrom = 0, drop = 0; // fester Abzug (bb) ab dieser Potgröße, z. B. Jackpot
  float open = 2.5f, openSb = 3.0f, openBtn = 2.5f;
  float iso = 3.0f, isoPer = 1.0f;    // Raise gegen Limper: iso + isoPer je Limper
  float threeIp = 3.0f, threeOop = 4.0f, perCaller = 1.0f;
  float fourIp = 2.2f, fourOop = 2.5f;
  float jamBelow = 22;          // bis zu diesem Stack ist All-in immer eine Option
  bool limpAll = true;          // Limps aus jeder Position (selten, aber sie kommen vor)
  bool pushFold = false;        // nur All-in oder Fold
  int maxFlop = 3;              // höchstens so viele Spieler in erhöhten Pötten
  int maxLimp = 3;
  std::vector<double> payouts;  // Turnier: Preisgelder, leer = Chips
  std::vector<float> others;    // Turnier: Stacks der übrigen Spieler (bb)
  int iterations = 300;
  float tremble = 0.02f;        // so oft weicht jeder von seinem Plan ab
  std::string key() const;      // eindeutiger Name der Einstellungen
};

enum class PfKind : uint8_t { Act, FoldOut, Flop, AllIn };
struct PfNode {
  PfKind kind = PfKind::Act;
  int8_t player = -1;       // handelt bzw. gewinnt (FoldOut)
  uint8_t nAct = 0;
  uint8_t raises = 0;
  uint16_t folded = 0, allin = 0;
  int first = -1, parent = -1;
  Act act;                  // Aktion, die hierher führt (Beträge in bb)
  float put[PF_MAXP] = {};
  int lane[PF_MAXP] = {};
  int leaf = -1;
  uint32_t off = 0;         // Lage der Strategie (Zahl der Aktionen vor diesem Knoten)
};

class Preflop {
public:
  explicit Preflop(const PfConfig &c);
  void solve(Pool &pool, const std::function<bool(int, int)> &progress = {}); // (fertig, gesamt) -> weiter?
  // Ergebnis je Knoten: Strategie und EV je Aktion (bb, gerechnet ab Beginn der Hand)
  float freq(int node, int a, int cls) const { return sigma_[(size_t(t[node].off) + a) * NCLASS + cls] * (1 / 65535.f); }
  float ev(int node, int a, int cls) const { return ev_[(size_t(t[node].off) + a) * NCLASS + cls] * (1 / 64.f); }
  // Wie freq, aber seltene Aktionen bekommen die Hände, bei denen sie am wenigsten kosten
  void played(int node, int a, float *out) const;
  double reachProb(int node) const { return prob_[node]; } // so oft wird der Knoten erreicht
  double value(int player) const { return value_[player]; } // Ergebnis in bb je Hand
  std::string history(int node) const;
  int child(int node, const Act &a) const; // passendste Aktion, -1 = keine
  size_t memory() const { return nAct_ * NCLASS * 4 * sizeof(float); } // während der Rechnung
  size_t kept() const { return nAct_ * NCLASS * 4 + t.size() * (sizeof(PfNode) + 4); } // danach
  bool save(const std::string &path) const;
  bool load(const std::string &path); // statt solve(); falsch, wenn die Datei nicht passt
  int posIndex(const std::string &pos) const; // "BTN" -> Platz in der Handlungsreihenfolge
  std::string pos(int i) const;
  float dead(int i) const { return std::min(cfg.stack[size_t(i)], cfg.ante) + (i == cfg.n - 1 ? std::min(cfg.bbAnte, std::max(0.f, cfg.stack[size_t(i)] - cfg.ante - 1)) : 0); } // Antes: liegen im Pot, zählen nicht zum Einsatz
  float bet(const PfNode &x, int i) const { return std::max(0.f, x.put[i] - dead(i)); }
  int postOrder(int i) const { return cfg.n == 2 ? 1 - i : (i + 2) % cfg.n; }

  PfConfig cfg;
  std::vector<PfNode> t;

private:
  struct Leaf {
    int node; float pot = 0, net = 0; int k = 0; int8_t who[PF_MAXP] = {};
    struct Side { float c1 = 0, c2 = 0, c3 = 0, d1 = 0, d2 = 0; std::vector<float> c0, d0; };
    std::vector<Side> side;                // Modellwerte je aktivem Spieler (Flop)
    struct Layer { float amount; uint16_t who; };
    std::vector<Layer> layers;             // All-in mit verschiedenen Stacks
    std::vector<float> util;               // ICM: [Spieler][Gewinner]
  };
  void build();
  void buildLeaves();
  void iterate(Pool &pool, bool final);
  float rakeOf(float pot, bool flop, float spr) const;

  std::vector<Leaf> leaves_;
  int nLanes_[PF_MAXP] = {}, laneBase_[PF_MAXP] = {}, lanes_ = 0;
  size_t nAct_ = 0;
  std::vector<uint8_t> laneUse_;           // 1 = Masse nötig, 2 = auch Equity
  std::vector<int> laneOwner_;
  Buffer<float> reg_, avg_, cur_, q_, reach_, mass_, eqm_, leafV_;
  std::vector<size_t> leafOff_;
  std::vector<uint16_t> sigma_; std::vector<int16_t> ev_; // 1/65535 und 1/64 bb
  std::vector<float> prob_;
  std::vector<double> value_;
  int iter_ = 0;
  bool icm_ = false;
};

// Wert der Stacks nach Malmuth-Harville
std::vector<double> icmValues(const std::vector<double> &stacks, const std::vector<double> &payouts);

} // namespace ps
