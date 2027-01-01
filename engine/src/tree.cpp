#include "tree.hpp"
#include <cctype>

namespace ps {

std::vector<SizeSpec> parseSizes(const std::string &s) {
  std::vector<SizeSpec> out;
  std::string t;
  auto flush = [&] {
    if (t.empty()) return;
    std::string u;
    for (char c : t) u += char(std::tolower(static_cast<unsigned char>(c)));
    t.clear();
    if (u == "a" || u == "allin" || u == "all-in") { out.push_back({SizeSpec::AllIn, 0}); return; }
    if (u == "e") { out.push_back({SizeSpec::Geo, 0}); return; }
    char *end = nullptr;
    float v = std::strtof(u.c_str(), &end);
    std::string suf = end;
    if (end == u.c_str() || !(v > 0)) throw std::runtime_error("Einsatzgröße unverständlich: " + u);
    if (suf.empty() || suf == "%") out.push_back({SizeSpec::Pot, v / 100});
    else if (suf == "x") out.push_back({SizeSpec::Mult, v});
    else if (suf == "e") out.push_back({SizeSpec::Geo, v});
    else if (suf == "c" || suf == "bb") out.push_back({SizeSpec::Chips, v});
    else throw std::runtime_error("Einsatzgröße unverständlich: " + u);
  };
  for (char c : s) {
    if (c == ',' || c == ' ' || c == ';' || c == '/') flush();
    else t += c;
  }
  flush();
  return out;
}

std::string actStr(const Act &a) {
  char b[32];
  switch (a.kind) {
  case ActKind::Fold: return "f";
  case ActKind::Check: return "x";
  case ActKind::Call: return "c";
  case ActKind::Bet: std::snprintf(b, sizeof b, "b%.2f", double(a.to)); return b;
  case ActKind::Raise: std::snprintf(b, sizeof b, "r%.2f", double(a.to)); return b;
  default: return "";
  }
}

namespace {
struct Builder {
  BetTree &bt;
  const TreeConfig &c;
  explicit Builder(BetTree &t) : bt(t), c(t.cfg) {}

  // Zustand einer Straße während des Aufbaus
  struct St {
    float base;       // Beitrag je Spieler zu Beginn der Straße
    int prevAggr;     // letzter Angreifer der Vorstraße, -1 = keiner
    std::string hist; // Aktionsfolge aller Vorstraßen
  };

  int newStreet(int street, float base, int prevAggr, const std::string &hist, int ptree, int pnode) {
    int id = int(bt.trees.size());
    if (id > 200000) throw std::runtime_error("Der Setzbaum ist zu groß. Bitte weniger Einsatzgrößen wählen.");
    bt.trees.emplace_back();
    bt.trees[id].street = street;
    bt.trees[id].parentTree = ptree;
    bt.trees[id].parentNode = pnode;
    TNode r;
    r.put[0] = r.put[1] = base;
    bt.trees[id].n.push_back(r);
    St st{base, prevAggr, hist};
    grow(id, 0, st, 0, false, 0, -1, "");
    // Folgestraßen erst jetzt, damit die Knoten dieser Straße zusammenliegen
    for (size_t i = 0; i < bt.trees[id].n.size(); i++) {
      if (bt.trees[id].n[i].kind != NodeKind::Chance) continue;
      TNode nd = bt.trees[id].n[i];
      int aggr = lastAggr(id, int(i));
      std::string h = hist + local(id, int(i)) + "| ";
      int nx = newStreet(street + 1, nd.put[0], aggr, h, id, int(i));
      bt.trees[id].n[i].next = nx;
    }
    return id;
  }

  int lastAggr(int t, int i) const {
    const auto &n = bt.trees[t].n;
    while (i > 0) {
      int p = n[i].parent;
      if (n[i].act.kind == ActKind::Bet || n[i].act.kind == ActKind::Raise) return n[p].player;
      i = p;
    }
    return -1;
  }
  std::string local(int t, int i) const {
    const auto &n = bt.trees[t].n;
    std::vector<std::string> v;
    while (i > 0) { v.push_back(actStr(n[i].act)); i = n[i].parent; }
    std::string s;
    for (auto it = v.rbegin(); it != v.rend(); ++it) s += *it + " ";
    return s;
  }

  // bets: Einsätze und Raises bisher, checked: Gegner hat schon gecheckt
  void grow(int t, int i, const St &st, int player, bool checked, int bets, int aggr, const std::string &loc) {
    auto *T = &bt.trees[t];
    const int street = T->street;
    TNode nd = T->n[i];
    const float me = nd.put[player], op = nd.put[1 - player];
    const float pot = c.pot + me + op, toCall = op - me;
    const float left = c.stack - me;
    const float eps = 1e-4f * std::max(1.f, c.pot);
    std::vector<TNode> kids;
    auto child = [&](NodeKind k, Act a, float put) {
      TNode x;
      x.kind = k; x.act = a; x.parent = i;
      x.put[0] = nd.put[0]; x.put[1] = nd.put[1];
      x.put[player] = put;
      kids.push_back(x);
    };
    auto closing = [&](float put) { // beide sind fertig mit dieser Straße
      if (put >= c.stack - eps) return street == 2 ? NodeKind::Showdown : NodeKind::AllIn;
      return street == 2 ? NodeKind::Showdown : NodeKind::Chance;
    };
    if (toCall <= eps) {
      child(checked ? closing(me) : NodeKind::Action, {ActKind::Check, false, me - st.base}, me);
    } else {
      child(NodeKind::Fold, {ActKind::Fold, false, me - st.base}, me);
      kids.back().player = uint8_t(player);
      child(closing(op), {ActKind::Call, op >= c.stack - eps, op - st.base}, op);
    }

    const bool canBet = left > eps && c.stack - op > eps && (c.maxBets <= 0 || bets < c.maxBets);
    if (canBet) {
      const StreetSizes &sz = c.sizes[street][player];
      const std::vector<SizeSpec> *L = &sz.raise;
      if (toCall <= eps) {
        bool donk = player == 0 && bets == 0 && !checked && st.prevAggr == 1;
        L = donk && sz.useDonk ? &sz.donk : &sz.bet;
      }
      std::vector<float> to; // Gesamtbeitrag nach der Aktion
      const float afterCall = pot + std::max(0.f, toCall);
      const float lastInc = bets > 0 ? std::max(op - me, 0.f) : 0.f;
      auto addTo = [&](float x, bool exact) {
        if (x >= c.stack - eps) { to.push_back(c.stack); return; }
        float minTo = op + std::max(lastInc, exact ? 0.f : 0.01f * c.pot);
        if (!exact) x = std::max(x, minTo);
        if (x <= op + eps) return;
        float newPot = c.pot + 2 * x;
        if (!exact && c.stack - x < c.forceAllin * newPot) x = c.stack;
        to.push_back(std::min(x, c.stack));
      };
      auto cu = c.custom.find(st.hist + loc);
      bool replace = cu != c.custom.end() && cu->second.replace;
      if (!replace)
        for (const auto &s : *L) {
          float x = 0;
          switch (s.kind) {
          case SizeSpec::Pot: x = op + s.v * afterCall; break;
          case SizeSpec::Mult: x = toCall > eps ? st.base + s.v * (op - st.base) : op + s.v * afterCall; break;
          case SizeSpec::Geo: {
            float n = s.v > 0 ? s.v : float(3 - street);
            float rest = c.stack - op;
            x = op + (std::pow(1 + 2 * rest / afterCall, 1 / n) - 1) / 2 * afterCall;
            break;
          }
          case SizeSpec::AllIn: x = c.stack; break;
          case SizeSpec::Chips: x = toCall > eps ? st.base + s.v : op + s.v; break;
          }
          addTo(x, false);
        }
      if (!replace && c.addAllin > 0 && (c.stack - op) <= c.addAllin * afterCall + eps && !L->empty()) to.push_back(c.stack);
      if (cu != c.custom.end()) for (float x : cu->second.to) addTo(st.base + x, true);
      std::sort(to.begin(), to.end());
      std::vector<float> keep;
      for (float x : to) {
        if (!keep.empty()) {
          float d = x - keep.back();
          bool isCustom = false;
          if (cu != c.custom.end())
            for (float y : cu->second.to) if (std::fabs(st.base + y - keep.back()) < eps) isCustom = true;
          if (d < eps) continue;
          if (d < c.merge * afterCall) { // zu ähnlich: gesetzte Größe gewinnt, sonst die größere
            if (isCustom) continue;
            keep.back() = x;
            continue;
          }
        }
        keep.push_back(x);
      }
      for (float x : keep)
        child(NodeKind::Action, {toCall > eps || bets > 0 ? ActKind::Raise : ActKind::Bet, x >= c.stack - eps, x - st.base}, x);
    }

    int first = int(T->n.size());
    T->n[i].player = uint8_t(player);
    T->n[i].first = first;
    T->n[i].nAct = uint8_t(kids.size());
    for (auto &k : kids) T->n.push_back(k);
    for (size_t a = 0; a < kids.size(); a++) {
      if (kids[a].kind != NodeKind::Action) continue;
      bool isBet = kids[a].act.kind == ActKind::Bet || kids[a].act.kind == ActKind::Raise;
      std::string l2 = loc + actStr(kids[a].act) + " ";
      grow(t, first + int(a), st, 1 - player, !isBet, bets + (isBet ? 1 : 0), isBet ? player : aggr, l2);
    }
  }
};
} // namespace

void BetTree::build(const TreeConfig &c) {
  cfg = c;
  trees.clear();
  if (!(cfg.pot > 0)) throw std::runtime_error("Der Pot muss größer als 0 sein.");
  if (!(cfg.stack > 0)) throw std::runtime_error("Der Stack muss größer als 0 sein.");
  Builder b(*this);
  b.newStreet(cfg.startStreet, 0, -1, "", -1, -1);
  actionNodes = 0;
  for (auto &T : trees) {
    for (int p = 0; p < 2; p++) {
      int lanes = 1;
      T.n[0].lane[p] = 0;
      for (size_t i = 0; i < T.n.size(); i++) {
        TNode &x = T.n[i];
        if (x.kind != NodeKind::Action) continue;
        for (int a = 0; a < x.nAct; a++) T.n[x.first + a].lane[p] = x.player == p ? x.lane[p] : int16_t(lanes++);
      }
      T.nLanes[p] = lanes;
      std::vector<bool> need(lanes, false);
      for (auto &x : T.n)
        if (x.kind == NodeKind::Fold || x.kind == NodeKind::Showdown || x.kind == NodeKind::AllIn) need[x.lane[p]] = true;
      T.foldLanes[p].clear();
      for (int l = 0; l < lanes; l++) if (need[l]) T.foldLanes[p].push_back(l);
    }
    T.nAction = 0;
    for (auto &x : T.n) if (x.kind == NodeKind::Action) { x.slot = T.nAction++; actionNodes++; }
  }
}

void BetTree::layout(const int H[2]) {
  for (auto &T : trees) {
    size_t o = 0;
    for (auto &x : T.n)
      if (x.kind == NodeKind::Action) { x.off = uint32_t(o); o += size_t(x.nAct) * H[x.player]; }
    T.stride = o;
  }
}

std::string BetTree::history(int t, int i) const {
  std::string s;
  while (t >= 0) {
    std::vector<std::string> v;
    const auto &n = trees[t].n;
    while (i > 0) { v.push_back(actStr(n[i].act)); i = n[i].parent; }
    std::string loc;
    for (auto it = v.rbegin(); it != v.rend(); ++it) loc += *it + " ";
    s = s.empty() ? loc : loc + "| " + s;
    i = trees[t].parentNode; t = trees[t].parentTree;
  }
  return s;
}

} // namespace ps
