// Karten: 0..51 = Rang*4 + Farbe. Rang 0 = Zwei ... 12 = Ass. Farben c d h s.
#pragma once
#include "common.hpp"

namespace ps {

using Card = uint8_t;
constexpr int NCOMBO = 1326;
constexpr int NCLASS = 169;

inline int rankOf(int c) { return c >> 2; }
inline int suitOf(int c) { return c & 3; }
inline int mkCard(int r, int s) { return r * 4 + s; }

inline int comboIndex(int a, int b) {
  if (a > b) std::swap(a, b);
  return b * (b - 1) / 2 + a;
}

struct ComboTable {
  Card c1[NCOMBO], c2[NCOMBO]; // c1 < c2
  uint8_t cls[NCOMBO];         // Startklasse 0..168
  uint8_t clsCount[NCLASS];
  ComboTable();
};
extern const ComboTable COMBO;

// Startklassen wie in der 13x13-Matrix: Zeile/Spalte 0 = Ass.
// Diagonale = Paare, rechts oben = suited, links unten = offsuit.
inline int classIndex(int row, int col) { return row * 13 + col; }
int classOf(int a, int b);
std::string className(int cls);

const char RANKS[] = "23456789TJQKA";
const char SUITS[] = "cdhs";

inline int parseRank(char c) {
  if (c >= '2' && c <= '9') return c - '2';
  switch (c) {
  case 'T': case 't': return 8;
  case 'J': case 'j': return 9;
  case 'Q': case 'q': return 10;
  case 'K': case 'k': return 11;
  case 'A': case 'a': return 12;
  }
  return -1;
}
inline int parseSuit(char c) {
  switch (c) {
  case 'c': case 'C': return 0;
  case 'd': case 'D': return 1;
  case 'h': case 'H': return 2;
  case 's': case 'S': return 3;
  }
  return -1;
}
inline std::string cardStr(int c) { return {RANKS[rankOf(c)], SUITS[suitOf(c)]}; }
std::string comboStr(int idx);
// Liest "Ah Kd 2c", "AhKd2c" oder mit Kommas. Wirft bei Fehlern.
std::vector<int> parseCards(const std::string &s);

inline uint64_t cardBit(int c) { return 1ull << (suitOf(c) * 16 + rankOf(c)); }

} // namespace ps
