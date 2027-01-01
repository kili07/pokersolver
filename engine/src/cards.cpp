#include "cards.hpp"
#include "eval.hpp"

namespace ps {

int classOf(int a, int b) {
  int ra = rankOf(a), rb = rankOf(b);
  if (ra < rb) std::swap(ra, rb);
  int hi = 12 - ra, lo = 12 - rb; // hi <= lo
  if (ra == rb) return classIndex(hi, hi);
  return suitOf(a) == suitOf(b) ? classIndex(hi, lo) : classIndex(lo, hi);
}

ComboTable::ComboTable() {
  std::memset(clsCount, 0, sizeof clsCount);
  for (int b = 1; b < 52; b++)
    for (int a = 0; a < b; a++) {
      int i = b * (b - 1) / 2 + a;
      c1[i] = Card(a); c2[i] = Card(b);
      cls[i] = uint8_t(classOf(a, b));
      clsCount[cls[i]]++;
    }
}
const ComboTable COMBO;

std::string className(int cls) {
  int r = cls / 13, c = cls % 13;
  std::string s;
  if (r == c) { s += RANKS[12 - r]; s += RANKS[12 - r]; return s; }
  int hi = std::min(r, c), lo = std::max(r, c);
  s += RANKS[12 - hi]; s += RANKS[12 - lo];
  s += c > r ? 's' : 'o';
  return s;
}

std::string comboStr(int i) { return cardStr(COMBO.c2[i]) + cardStr(COMBO.c1[i]); }

std::vector<int> parseCards(const std::string &s) {
  std::vector<int> out;
  size_t i = 0;
  while (i < s.size()) {
    char ch = s[i];
    if (ch == ' ' || ch == ',' || ch == '|' || ch == '[' || ch == ']' || ch == '\t') { i++; continue; }
    if (i + 1 >= s.size()) throw std::runtime_error("Karte unvollständig: " + s);
    int r;
    if (ch == '1' && s[i + 1] == '0' && i + 2 < s.size()) { r = 8; i++; }
    else r = parseRank(ch);
    int u = parseSuit(s[i + 1]);
    if (r < 0 || u < 0) throw std::runtime_error("Unbekannte Karte: " + s);
    int c = mkCard(r, u);
    if (std::find(out.begin(), out.end(), c) != out.end())
      throw std::runtime_error("Karte doppelt: " + cardStr(c));
    out.push_back(c);
    i += 2;
  }
  return out;
}

StraightTable::StraightTable() {
  for (int m = 0; m < 8192; m++) {
    int hi = 0;
    for (int top = 12; top >= 4; top--) {
      int need = 0x1F << (top - 4);
      if ((m & need) == need) { hi = 1 << top; break; }
    }
    if (!hi && (m & 0x100F) == 0x100F) hi = 1 << 3; // A2345, Fünf hoch
    t[m] = uint16_t(hi);
  }
}
const StraightTable STRAIGHT;

const char *categoryName(int c) {
  static const char *n[] = {"High Card", "Paar", "Zwei Paare", "Drilling", "Straße",
                            "Flush", "Full House", "Vierling", "Straight Flush"};
  return n[c];
}

} // namespace ps
