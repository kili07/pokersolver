// Setzbaum für zwei Spieler, straßenweise zerlegt.
#pragma once
#include "common.hpp"

namespace ps {

struct SizeSpec {
  enum Kind : uint8_t { Pot, Mult, Geo, AllIn, Chips } kind;
  float v; // Pot: Anteil (0.33), Mult: Vielfaches, Geo: Zahl der Straßen (0 = Rest), Chips: Betrag
};
// "33, 75%, 2.5x, e, 2e, a, 12c" (Prozent vom Pot, Vielfaches, geometrisch, All-in, Chips)
std::vector<SizeSpec> parseSizes(const std::string &s);

struct StreetSizes {
  std::vector<SizeSpec> bet, raise, donk;
  bool useDonk = false; // sonst gelten nach einem Call die normalen Einsatzgrößen
};

enum class ActKind : uint8_t { None, Fold, Check, Call, Bet, Raise };
struct Act {
  ActKind kind = ActKind::None;
  bool allin = false;
  float to = 0; // Beitrag des Spielers auf dieser Straße nach der Aktion
};
std::string actStr(const Act &a); // x, c, f, b3.5, r12

struct TreeConfig {
  int startStreet = 0; // 0 Flop, 1 Turn, 2 River
  float pot = 1, stack = 10;
  float rake = 0, rakeCap = 0; // Cap 0 = ohne Obergrenze
  StreetSizes sizes[3][2];     // [Straße][0 = OOP, 1 = IP]
  float addAllin = 0;          // All-in zusätzlich anbieten, wenn Reststack <= x * Pot
  float forceAllin = 0.15f;    // Einsatz wird All-in, wenn danach weniger als x * Pot übrig bleibt
  float merge = 0.1f;          // Einsätze, die näher als x * Pot beieinander liegen, zusammenlegen
  int maxBets = 0;             // Einsätze und Raises je Straße, 0 = unbegrenzt
  // Eigene Größen an einer bestimmten Stelle, Schlüssel = Aktionsfolge ("x b3.5 | x")
  struct Custom { bool replace; std::vector<float> to; };
  std::map<std::string, Custom> custom;
};

enum class NodeKind : uint8_t { Action, Chance, Fold, Showdown, AllIn };

struct TNode {
  NodeKind kind = NodeKind::Action;
  uint8_t player = 0;  // wer handelt (Action) bzw. wer gefoldet hat (Fold)
  uint8_t nAct = 0;
  int first = -1;      // erstes Kind, Kinder liegen hintereinander
  int parent = -1;
  int next = -1;       // Chance: Nummer des nächsten Straßenbaums
  float put[2] = {0, 0}; // Beiträge seit Beginn
  Act act;             // Aktion, die hierher führt
  uint32_t off = 0;    // Lage im Speicherblock eines Boards (Zahl der Werte)
  uint32_t slot = 0;   // Nummer unter den Aktionsknoten
  int16_t lane[2] = {0, 0}; // Nummer der Gegner-Reichweite, wenn Spieler 0/1 rechnet
};

struct StreetTree {
  int street = 0;
  int parentTree = -1, parentNode = -1;
  std::vector<TNode> n; // Eltern stehen immer vor ihren Kindern
  int nLanes[2] = {1, 1};
  std::vector<int> foldLanes[2]; // Reichweiten, die ein Blatt braucht
  uint32_t nAction = 0;
  size_t stride = 0; // Werte je Board
  size_t base = 0, slotBase = 0;
};

struct BetTree {
  TreeConfig cfg;
  std::vector<StreetTree> trees;
  size_t actionNodes = 0;
  void build(const TreeConfig &c);
  void layout(const int H[2]); // Speicherlage festlegen
  float rakeOf(float pot) const {
    float r = pot * cfg.rake;
    return cfg.rakeCap > 0 ? std::min(r, cfg.rakeCap) : r;
  }
  std::string history(int tree, int node) const;
};

} // namespace ps
