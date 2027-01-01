// Postflop-Solver für zwei Spieler (Discounted CFR mit Vektoren über alle Hände).
#pragma once
#include "eval.hpp"
#include "kernels.hpp"
#include "pool.hpp"
#include "ranges.hpp"
#include "tree.hpp"
#include <iosfwd>

namespace ps {

struct HandSet {
  int m = 0, n = 0; // echte Zahl, aufgefüllte Zahl (Vielfaches von 8)
  std::vector<uint16_t> combo;
  std::vector<uint8_t> c1, c2;
  std::vector<float> w;
  std::vector<int16_t> same;       // gleiche Karten beim Gegner, sonst dessen n
  std::vector<int16_t> at;         // Kombination -> Handindex oder -1
  std::vector<uint16_t> with[52];  // Hände, die eine Karte enthalten
  SideCards cards() const { return {c1.data(), c2.data(), n, m}; }
};

struct ChanceChild {
  int card = 0, board = 0;
  // Karten, die sich nur in der Farbe unterscheiden: (Karte, Farbtausch oder -1)
  std::vector<std::pair<int, int>> members;
};

struct Board {
  int street = 0;
  std::vector<int> cards;
  uint64_t mask = 0;
  std::array<uint8_t, 4> suitClass{};
  std::vector<ChanceChild> ch;
  int order = -1;  // River: Nummer der Sortierung
  int sym = -1;    // Nummer der Farbsymmetrie, -1 = keine
};

struct HuConfig {
  std::vector<int> board;
  Range range[2]; // 0 = OOP, 1 = IP
  TreeConfig tree;
  bool compress = true;   // 16 statt 32 Bit je Wert
  bool useIso = true;     // Farbsymmetrie nutzen
};

struct Discount { float alpha, beta, gamma; };

class HuSolver {
public:
  explicit HuSolver(const HuConfig &c);

  // Speicherbedarf in Bytes, bevor allocate() gerufen wird
  size_t memoryNeeded() const { return memNeed_; }
  void allocate();
  bool allocated() const { return !sS_.empty(); }

  // Eine Iteration (beide Spieler nacheinander)
  void iterate(Pool &pool);
  int iterations() const { return iter_; }
  // Summe der Abweichungsgewinne / 2, in Chips
  double exploitability(Pool &pool);

  // Ergebnisse einer Straße an einem Board: Werte jeder Hand an jedem Knoten.
  struct StreetView {
    int tree = 0, board = 0;
    std::vector<std::vector<float>> reach[2]; // [Spieler][Knoten] eigene Reichweite
    std::vector<std::vector<float>> cfv[2];   // [Spieler][Knoten] Wert * Gegnermasse
    std::vector<std::vector<float>> mass[2];  // [Spieler][Knoten] mögliche Gegnermasse
    std::vector<std::vector<float>> sigma;    // [Knoten] Strategie A*H
    // Für Karten nach dieser Straße: [Knoten][Kind] je Spieler
    std::map<int, std::vector<std::vector<float>>> childCfv[2];
  };
  void viewStreet(int tree, int board, const float *reach0, const float *reach1, Pool &pool,
                  StreetView &v, bool wantChildren = false);
  void averageStrategy(int tree, int node, int board, float *sig) const;
  // Equity jeder Hand gegen eine Reichweite des Gegners
  void equity(int board, int p, const float *oppReach, float *eq, float *mass);

  void lock(int tree, int node, int board, const float *sigma, const uint8_t *mask);
  void unlock(int tree, int node, int board);
  bool isLocked(int tree, int node, int board) const;
  void clearLocks() { locks_.clear(); treeLocked_.assign(bt.trees.size(), 0); }
  void resetRegrets(); // nach Änderungen neu beginnen

  const HuConfig cfg;
  BetTree bt;
  HandSet hs[2];
  std::vector<Board> boards;
  int firstBoard[3] = {-1, -1, -1}, numBoards[3] = {0, 0, 0};
  std::vector<int16_t> perm[2][6]; // Farbtausch (cd ch cs dh ds hs)
  int H[2] = {0, 0};

  // Durchschnittsstrategien in 8 Bit. load() braucht dieselbe Einstellung wie beim Speichern.
  bool save(std::ostream &out, const std::function<void(double)> &progress = {}) const;
  bool load(std::istream &in);

private:
  enum Mode { CFR, EV, BR };
  struct Ctx { Arena arena; std::vector<float *> lane, S, All; };
  struct Order { std::vector<uint16_t> idx[2], rank[2]; };
  struct Sym { std::vector<uint16_t> flat[2]; std::vector<uint32_t> start[2]; };

  template <Mode M> void street(int t, int b, int p, const float *reach, float *out, Ctx &c,
                                Pool *pool, StreetView *view);
  template <Mode M> void strategyAt(int t, const TNode &x, int node, int b, float *sig) const;
  void buildBoards();
  void buildOrders();
  void buildSym();
  void buildAllin(Pool *pool);
  void terminalPay(const TNode &x, int p, float &lose, float &half) const;
  size_t slotOf(const StreetTree &T, const TNode &x, int b) const {
    return T.slotBase + size_t(b - firstBoard[T.street]) * T.nAction + x.slot;
  }
  size_t offOf(const StreetTree &T, const TNode &x, int b) const {
    return T.base + size_t(b - firstBoard[T.street]) * T.stride + x.off;
  }
  void turnMatrix(int cardOrBoard, const std::vector<int> &cards, int8_t *M) const;
  void clearConflicts8(int8_t *M) const;

  std::vector<Order> orders_;
  std::vector<Sym> syms_;
  Buffer<int16_t> r16_; Buffer<uint16_t> s16_;
  Buffer<float> r32_, s32_;
  Buffer<float> sR_, sS_; // Skalierung je Knoten und Board
  Buffer<int16_t> flopM_;
  std::vector<Buffer<int8_t>> turnM_;
  bool needFlopM_ = false, needTurnM_ = false;
  size_t values_ = 0, slots_ = 0, memNeed_ = 0;
  int iter_ = 0;
  Discount disc_{};
  std::vector<std::unique_ptr<Ctx>> ctx_;
  Ctx &ctx(int i);
  struct LockData { std::vector<float> sig; std::vector<uint8_t> mask; };
  std::map<uint64_t, LockData> locks_;
  std::vector<uint8_t> treeLocked_;
  static uint64_t lockKey(int t, int n, int b) { return (uint64_t(t) << 40) | (uint64_t(n) << 20) | uint64_t(b); }
  std::mutex mtx_;
};

int suitPair(int a, int b); // 0..5

} // namespace ps
