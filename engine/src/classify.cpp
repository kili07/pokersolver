#include "classify.hpp"

namespace ps {

const char *const MADE_NAMES[M_COUNT] = {"Nichts", "Ass hoch", "Schwaches Paar", "Mittleres Paar", "Top Pair, schwacher Kicker", "Top Pair, guter Kicker", "Overpair", "Zwei Paare", "Trips", "Set", "Straße", "Flush", "Full House", "Vierling", "Straight Flush"};
const char *const DRAW_NAMES[D_COUNT] = {"kein Draw", "Backdoor-Flushdraw", "Gutshot", "Offener Straßendraw", "Flushdraw", "Nut-Flushdraw", "Kombi-Draw"};

static uint32_t ranksOf(uint64_t m) { return uint32_t((m | m >> 16 | m >> 32 | m >> 48) & 0x1FFF); }

HandKind classify(const std::vector<int> &board, int c1, int c2) {
  HandKind k;
  const int n = int(board.size());
  if (n < 3) return k;
  const uint64_t bm = maskOf(board.data(), n), hm = cardBit(c1) | cardBit(c2), all = bm | hm;
  const uint32_t v = evalMask(all), vb = evalMask(bm);
  int cnt[13] = {}; for (int c : board) cnt[rankOf(c)]++;
  const int r1 = std::max(rankOf(c1), rankOf(c2)), r2 = std::min(rankOf(c1), rankOf(c2));
  int cat = categoryOf(v); const int bc = categoryOf(vb);
  std::vector<int> br; for (int r = 12; r >= 0; r--) if (cnt[r]) br.push_back(r);
  // Kategorien, die schon das Board allein hat, zählen nicht als eigene Hand
  if (cat >= 4 && cat == bc && (v & 0x3FFFFFF) == (vb & 0x3FFFFFF)) cat = 0;
  else if (cat == 8) { k.made = M_SFLUSH; return k; }
  else if (cat == 7 && bc != 7) { k.made = M_QUADS; return k; }
  else if (cat == 6 && (bc != 6 || (v & 0x3FFFFFF) != (vb & 0x3FFFFFF))) { k.made = M_FULL; return k; }
  else if (cat == 5) k.made = M_FLUSH;
  else if (cat == 4) k.made = M_STRAIGHT;
  if (k.made < M_STRAIGHT) {
    const bool pocket = r1 == r2;
    if (pocket && cnt[r1] == 1) k.made = M_SET;
    else if (!pocket && (cnt[r1] == 2 || cnt[r2] == 2)) k.made = M_TRIPS;
    else if (!pocket && cnt[r1] == 1 && cnt[r2] == 1) k.made = M_TWOPAIR;
    else if (pocket) {
      int above = 0; for (int r : br) above += r > r1;
      k.made = above == 0 ? M_OVERPAIR : above == 1 ? M_MIDPAIR : M_LOWPAIR;
    } else if (cnt[r1] || cnt[r2]) {
      const int pr = cnt[r1] ? r1 : r2, kick = cnt[r1] ? r2 : r1;
      const int pos = int(std::find(br.begin(), br.end(), pr) - br.begin());
      if (pos == 0) { int better = 0; for (int r = 12; r > kick; r--) better += !cnt[r]; k.made = better <= 2 ? M_TOPPAIR : M_TOPPAIR_WEAK; }
      else k.made = pos == 1 ? M_MIDPAIR : M_LOWPAIR;
    } else k.made = r1 == 12 ? M_ACEHIGH : M_NOTHING;
  }
  if (n == 5 || k.made >= M_FLUSH) return k;
  // Draws
  int flush = 0; bool nut = false, back = false;
  for (int s = 0; s < 4; s++) {
    const uint32_t b = uint32_t(bm >> (16 * s) & 0x1FFF), h = uint32_t(hm >> (16 * s) & 0x1FFF);
    const int t = popcount(b | h);
    if (!h) continue;
    if (t == 4) { flush = 1; uint32_t miss = ~(b) & 0x1FFF; nut = hiBit(miss) & h; }
    if (t == 3 && n == 3 && popcount(h) == 2) back = true;
  }
  int outs = 0;
  if (k.made < M_STRAIGHT) {
    const uint32_t a = ranksOf(all), b = ranksOf(bm);
    for (int r = 0; r < 13; r++) {
      if (a >> r & 1) continue;
      const uint32_t s = STRAIGHT.t[a | 1u << r], sb = STRAIGHT.t[b | 1u << r];
      if (s && s > sb) outs++;
    }
  }
  if (flush && outs) k.draw = D_COMBO;
  else if (flush) k.draw = nut ? D_NUTFLUSH : D_FLUSH;
  else if (outs >= 2) k.draw = D_OESD;
  else if (outs == 1) k.draw = D_GUTSHOT;
  else if (back) k.draw = D_BACKDOOR;
  return k;
}

Texture textureOf(const std::vector<int> &board) {
  Texture t; int cnt[13] = {}, su[4] = {};
  for (int c : board) { t.paired |= cnt[rankOf(c)]++ > 0; su[suitOf(c)]++; t.high = std::max(t.high, rankOf(c)); }
  t.suits = 0; for (int x : su) t.suits += x > 0;
  // Wie viele Karten fehlen für die beste mögliche Straße?
  int best = 0;
  for (int lo = -1; lo <= 8; lo++) { int have = 0; for (int r = lo; r < lo + 5; r++) have += cnt[r < 0 ? 12 : r] > 0; best = std::max(best, have); }
  t.gap = 5 - best;
  return t;
}

} // namespace ps
