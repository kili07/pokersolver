#include "train.hpp"
#include "views.hpp"

namespace ps {

PlayConfig PlayConfig::fromJson(const Json &j) {
  PlayConfig c;
  c.players = std::clamp(j["players"].integer(6), 2, 9); c.depth = float(std::clamp(j["depth"].num(100), 8.0, 300.0));
  c.start = j["start"].str("preflop"); c.hero = j["hero"].str(); c.villain = j["villain"].str(); c.pot = j["pot"].str(); c.place = j["place"].str(); c.role = j["role"].str();
  return c;
}

int Play::sample(const std::vector<double> &w) {
  double s = 0; for (double x : w) s += x;
  double u = rng_.unit() * s;
  for (size_t i = 0; i < w.size(); i++) { u -= w[i]; if (u < 0) return int(i); }
  return int(w.size()) - 1;
}

Play::Play(const PlayConfig &c, std::shared_ptr<const Preflop> p, const ReviewSettings &s, uint64_t seed) : cfg_(c), P_(std::move(p)), set_(s), rng_(seed) {
  n_ = P_->cfg.n;
  const int want = cfg_.start == "flop" ? 1 : cfg_.start == "turn" ? 2 : cfg_.start == "river" ? 3 : 0;
  int slow = 0;
  for (int t = 0; t < 200000; t++) {
    if (!deal()) continue;
    if (want == 0) { advance(false); if (!over_) return; continue; }
    // Bis zur gewünschten Straße spielt der Solver auch für Hero
    while (!over_ && street_ < want) advance(true);
    if (!over_ && street_ == want) { advance(false); if (!over_ && heroTurn()) return; }
    if (street_ >= 1 && ++slow > 12) break;
  }
  throw std::runtime_error("Diese Lage kommt so gut wie nie vor. Bitte die Auswahl lockern.");
}

bool Play::deal() {
  seat_.assign(n_, Seat{}); board_.clear(); street_ = 0; node_ = 0; q_.reset(); way_.clear(); log_.clear(); dec_.clear(); detail_.clear();
  raises_ = callers_ = limpers_ = 0; lastRaiser_ = opener_ = -1; over_ = showdown_ = false; net_.clear();
  ClassRange one; one.fill(1); cls_.assign(n_, one); range_.clear();
  uint64_t used = 0; auto draw = [&] { for (;;) { int c = int(rng_.below(52)); if (!(used & cardBit(c))) { used |= cardBit(c); return c; } } };
  for (auto &s : seat_) { s.c[0] = draw(); s.c[1] = draw(); }
  for (int &c : deck_) c = draw();
  for (int i = 0; i < n_; i++) seat_[i].put = seat_[i].street = P_->t[0].put[i];
  me_ = cfg_.hero.empty() ? int(rng_.below(uint32_t(n_))) : P_->posIndex(cfg_.hero);
  if (me_ < 0) throw std::runtime_error("Diese Position gibt es an diesem Tisch nicht.");
  if (cfg_.start == "preflop") {
    advance(false);
    if (over_ || street_ != 0) return false;
    // Klare Folds sind langweilig: die meisten überspringen
    const int cl = classOf(seat_[me_].c[0], seat_[me_].c[1]); const PfNode &x = P_->t[node_];
    float f = 0, best = -1e9f, fold = 0; for (int a = 0; a < x.nAct; a++) { float e = P_->ev(node_, a, cl); if (P_->t[x.first + a].act.kind == ActKind::Fold) { f = P_->freq(node_, a, cl); fold = e; } else best = std::max(best, e); }
    if (f > 0.97f && fold - best > 0.25f && rng_.unit() > 0.08) return false;
    if (cfg_.pot == "3bet" && raises_ != 2) return false;
    if (cfg_.pot == "srp" && raises_ != 1) return false;
    if (cfg_.pot == "limp" && (raises_ || !limpers_)) return false;
    if (cfg_.pot == "open" && (raises_ || limpers_)) return false;
    return true;
  }
  // Vor dem Flop alles nach Lösung, dann prüfen, ob die Lage passt
  while (!over_ && street_ == 0) {
    const PfNode &x = P_->t[node_];
    if (x.kind != PfKind::Act) break;
    advance(true);
    if (street_ == 0 && P_->t[node_].kind != PfKind::Act) break;
    if (q_) break;
  }
  return !over_ && street_ >= 1;
}

bool Play::heroTurn() const {
  if (over_) return false;
  if (street_ == 0) return P_->t[node_].kind == PfKind::Act && P_->t[node_].player == me_;
  return q_ && q_->tree[node_].kind == QKind::Action && act_[q_->tree[node_].player] == me_;
}

void Play::apply(int s, const Act &a) {
  log_.push_back({street_, s, a});
  if (a.kind == ActKind::Fold) { seat_[s].folded = true; return; }
  if (street_ > 0) { const double d = std::max(0.0, double(a.to) - seat_[s].street); seat_[s].put += d; seat_[s].street = a.to; }
}

// Eine Straße beginnt: Schnell-Solver mit den Ranges aus dem bisherigen Verlauf
void Play::openStreet(bool quick) {
  street_++;
  board_.assign(deck_, deck_ + street_ + 2);
  act_.clear(); for (int i = 0; i < n_; i++) if (!seat_[i].folded) act_.push_back(i);
  std::sort(act_.begin(), act_.end(), [&](int a, int b) { return P_->postOrder(a) < P_->postOrder(b); });
  if (street_ == 1) { range_.assign(n_, Range{}); for (int i : act_) range_[i] = Range::fromClasses(cls_[i].data()); }
  double pot = 0; for (auto &s : seat_) { pot += s.put; s.street = 0; }
  std::vector<Range> rs; std::vector<float> rem; int hi = 0;
  for (size_t k = 0; k < act_.size(); k++) {
    const int i = act_[k]; Range r = range_[i]; r.removeCards(board_);
    if (r.empty()) { r = Range::full(); r.removeCards(board_); }
    const int c = comboIndex(seat_[i].c[0], seat_[i].c[1]); trimRange(r, c); r.w[c] = std::max(r.w[c], 0.02f);
    if (i == me_) hi = int(k);
    rs.push_back(r); rem.push_back(float(P_->cfg.stack[i] - seat_[i].put));
  }
  ReviewEffort e = quick ? ReviewEffort{} : fineEffort();
  QuickConfig q = streetConfig(board_, std::move(rs), std::move(rem), float(pot), hi, set_.rake, set_.rakeCap, e);
  if (act_.size() == 2) q.villainBets = {0.33f, 0.75f};
  q.seed = rng_.next();
  q_ = std::make_unique<Quick>(q); q_->solve(); q_->evaluate(hi);
  node_ = 0; way_.clear();
}

void Play::closeStreet() {
  // Können noch mindestens zwei Spieler setzen?
  int can = 0, left = 0;
  for (int i = 0; i < n_; i++) if (!seat_[i].folded) { left++; if (P_->cfg.stack[i] - seat_[i].put > 0.01) can++; }
  if (left < 2 || street_ == 3 || can < 2) { finish(); return; }
  if (street_ > 0) { const int hi = int(std::find(act_.begin(), act_.end(), me_) - act_.begin()); auto r = rangesAfter(*q_, way_, node_, hi < int(act_.size()) ? hi : -1); for (size_t k = 0; k < act_.size(); k++) range_[act_[k]] = r[k]; }
  else if (street_ == 0 && cfg_.start != "preflop") {
    // Passt der Pot zur gewünschten Übung?
    const bool in = !seat_[me_].folded; bool ok = in && left == 2;
    if (ok) {
      int v = -1; for (int i = 0; i < n_; i++) if (i != me_ && !seat_[i].folded) v = i;
      const bool ip = P_->postOrder(me_) > P_->postOrder(v);
      ok &= cfg_.place.empty() || (cfg_.place == "ip") == ip;
      ok &= cfg_.role.empty() || (cfg_.role == "agg") == (lastRaiser_ == me_);
      ok &= cfg_.villain.empty() || P_->pos(v) == cfg_.villain;
      ok &= cfg_.pot.empty() || (cfg_.pot == "limp" ? raises_ == 0 : cfg_.pot == "srp" ? raises_ == 1 : cfg_.pot == "3bet" ? raises_ == 2 : raises_ == 3);
    }
    if (!ok) { over_ = true; return; }
  }
  openStreet(cfg_.start == "turn" ? street_ < 1 : cfg_.start == "river" ? street_ < 2 : false);
}

void Play::finish() {
  over_ = true;
  double pot = 0; for (auto &s : seat_) pot += s.put;
  net_.assign(n_, 0.0); for (int i = 0; i < n_; i++) net_[i] = -seat_[i].put;
  std::vector<int> in; for (int i = 0; i < n_; i++) if (!seat_[i].folded) in.push_back(i);
  const bool flop = street_ > 0 || in.size() > 1;
  if (in.size() == 1) {
    // Der nicht mitgegangene Teil geht zurück und wird nicht berakt
    double mo = 0; for (int i = 0; i < n_; i++) if (i != in[0]) mo = std::max(mo, seat_[i].put);
    const double back = std::max(0.0, seat_[in[0]].put - mo), p = pot - back; double rake = street_ > 0 ? p * set_.rake : 0; if (set_.rakeCap > 0) rake = std::min(rake, double(set_.rakeCap));
    net_[in[0]] += pot - rake; return;
  }
  showdown_ = true; board_.assign(deck_, deck_ + 5);
  uint64_t bm = maskOf(deck_, 5); std::vector<uint32_t> v(n_, 0);
  for (int i : in) v[i] = evalMask(bm | cardBit(seat_[i].c[0]) | cardBit(seat_[i].c[1]));
  std::vector<double> lv; for (int i : in) lv.push_back(seat_[i].put);
  std::sort(lv.begin(), lv.end()); lv.erase(std::unique(lv.begin(), lv.end()), lv.end());
  double prev = 0, rakeLeft = flop && set_.rakeCap > 0 ? set_.rakeCap : 1e9;
  for (double l : lv) {
    double a = 0; for (auto &s : seat_) a += std::max(0.0, std::min(s.put, l) - prev);
    uint32_t best = 0; std::vector<int> e, w; for (int i : in) if (seat_[i].put >= l - 1e-9) { e.push_back(i); best = std::max(best, v[i]); }
    for (int i : e) if (v[i] == best) w.push_back(i);
    if (e.size() > 1 && flop) { const double k = std::min(a * set_.rake, rakeLeft); rakeLeft -= k; a -= k; }
    for (int i : w) net_[i] += a / double(w.size());
    prev = l;
  }
  double over = 0; for (auto &s : seat_) over += std::max(0.0, s.put - prev); // Einsätze gefoldeter Spieler über dem höchsten Rest
  if (over > 0) net_[in[0]] += over;
}

void Play::advance(bool heroAuto) {
  while (!over_) {
    if (street_ == 0) {
      const PfNode &x = P_->t[node_];
      if (x.kind == PfKind::Act) {
        const int s = x.player;
        if (s == me_ && !heroAuto) return;
        const int cl = classOf(seat_[s].c[0], seat_[s].c[1]);
        std::vector<double> w; for (int a = 0; a < x.nAct; a++) w.push_back(P_->freq(node_, a, cl));
        const int a = sample(w); const Act k = P_->t[x.first + a].act;
        for (int h = 0; h < NCLASS; h++) cls_[s][h] *= P_->freq(node_, a, h) * 0.98f + 0.002f;
        if (k.kind == ActKind::Raise) { raises_++; if (raises_ == 1) opener_ = s; lastRaiser_ = s; callers_ = 0; } else if (k.kind == ActKind::Call) { if (raises_) callers_++; else limpers_++; }
        node_ = x.first + a; for (int i = 0; i < n_; i++) { seat_[i].put = seat_[i].street = P_->t[node_].put[i]; }
        apply(s, k);
        continue;
      }
      if (x.kind == PfKind::FoldOut) { finish(); return; }
      if (seat_[me_].folded && cfg_.start == "preflop") { over_ = true; net_.assign(n_, 0.0); net_[me_] = -seat_[me_].put; return; }
      closeStreet();
      if (heroAuto) return;
      continue;
    }
    const QNode &x = q_->tree[node_];
    if (x.kind == QKind::FoldOut) { finish(); return; }
    if (x.kind == QKind::Continue) { closeStreet(); if (heroAuto) return; continue; }
    const int s = act_[x.player];
    if (s == me_ && !heroAuto) return;
    const int g = q_->at[x.player][comboIndex(seat_[s].c[0], seat_[s].c[1])], H = q_->H[x.player];
    const auto &sg = q_->strategyAt(node_);
    std::vector<double> w; for (int a = 0; a < x.nAct; a++) w.push_back(sg[size_t(a) * H + g]);
    const int a = sample(w); const Act k = q_->tree[x.first + a].act;
    if (k.kind == ActKind::Bet || k.kind == ActKind::Raise) lastRaiser_ = s;
    way_.push_back(node_); node_ = x.first + a; apply(s, k);
    if (seat_[me_].folded) { over_ = true; net_.assign(n_, 0.0); net_[me_] = -seat_[me_].put; return; }
  }
}

const Decision &Play::act(int o) {
  if (!heroTurn()) throw std::runtime_error("Gerade ist nichts zu entscheiden.");
  Decision d;
  if (street_ == 0) {
    const PfNode &x = P_->t[node_];
    if (o < 0 || o >= x.nAct) throw std::runtime_error("Diese Aktion gibt es nicht.");
    const int cl = classOf(seat_[me_].c[0], seat_[me_].c[1]);
    double pot = 0, top = 0; for (int i = 0; i < n_; i++) { pot += x.put[i]; top = std::max(top, double(P_->bet(x, i))); d.players += !seat_[i].folded; } d.players -= 2;
    d.street = 0; d.pot = float(pot); d.toCall = float(top) - P_->bet(x, me_); d.put = x.put[me_]; d.stack = P_->cfg.stack[me_] - x.put[me_];
    preflopSpot(d, P_->pos(me_), raises_, callers_, limpers_, lastRaiser_ >= 0 ? P_->pos(lastRaiser_) : "", opener_ == me_);
    for (int a = 0; a < x.nAct; a++) { Option k; k.act = P_->t[x.first + a].act; k.ev = P_->ev(node_, a, cl) + x.put[me_]; k.freq = P_->freq(node_, a, cl); k.played = a == o; d.options.push_back(k); }
    d.playedAt = o; judge(d);
    PreView v; v.hero = cls_[me_]; for (int i = 0; i < n_; i++) if (i != me_ && !seat_[i].folded) v.others.push_back({P_->pos(i), cls_[i]});
    for (int a = 0; a < x.nAct; a++) { v.actions.push_back(P_->t[x.first + a].act); v.freq.emplace_back(); v.ev.emplace_back(); for (int h = 0; h < NCLASS; h++) { v.freq.back()[h] = P_->freq(node_, a, h); v.ev.back()[h] = P_->ev(node_, a, h) + x.put[me_]; } }
    detail_.push_back(preflopRanges(v, P_->pos(me_)));
    const Act k = P_->t[x.first + o].act;
    for (int h = 0; h < NCLASS; h++) cls_[me_][h] *= P_->freq(node_, o, h) * 0.95f + 0.02f;
    if (k.kind == ActKind::Raise) { raises_++; if (raises_ == 1) opener_ = me_; lastRaiser_ = me_; callers_ = 0; } else if (k.kind == ActKind::Call) { if (raises_) callers_++; else limpers_++; }
    node_ = x.first + o; for (int i = 0; i < n_; i++) seat_[i].put = seat_[i].street = P_->t[node_].put[i];
    apply(me_, k);
    if (k.kind == ActKind::Fold) { over_ = true; net_.assign(n_, 0.0); net_[me_] = -seat_[me_].put; }
  } else {
    const QNode &x = q_->tree[node_]; const int hi = x.player;
    if (o < 0 || o >= x.nAct) throw std::runtime_error("Diese Aktion gibt es nicht.");
    std::vector<std::string> names; for (int i : act_) names.push_back(P_->pos(i));
    d = quickDecision(*q_, node_, hi, comboIndex(seat_[me_].c[0], seat_[me_].c[1]), potTypeName(raises_), lastRaiser_ == me_, names);
    d.playedAt = o; d.options[o].played = true; judge(d);
    detail_.push_back(quickRanges(*q_, node_, hi, names));
    const Act k = q_->tree[x.first + o].act;
    if (k.kind == ActKind::Bet || k.kind == ActKind::Raise) lastRaiser_ = me_;
    way_.push_back(node_); node_ = x.first + o; apply(me_, k);
    if (k.kind == ActKind::Fold) { over_ = true; net_.assign(n_, 0.0); net_[me_] = -seat_[me_].put; }
  }
  d.index = int(log_.size()) - 1;
  dec_.push_back(std::move(d));
  advance(false);
  return dec_.back();
}

std::vector<Option> Play::options() const {
  std::vector<Option> v; if (!heroTurn()) return v;
  if (street_ == 0) { const PfNode &x = P_->t[node_]; for (int a = 0; a < x.nAct; a++) { Option o; o.act = P_->t[x.first + a].act; v.push_back(o); } }
  else { const QNode &x = q_->tree[node_]; for (int a = 0; a < x.nAct; a++) { Option o; o.act = q_->tree[x.first + a].act; v.push_back(o); } }
  return v;
}

std::string Play::state() const {
  JsonOut o; double pot = 0, top = 0; for (auto &s : seat_) { pot += s.put; top = std::max(top, s.street); }
  o.obj().kv("street", street_).kv("over", over_).kv("showdown", showdown_).kv("pot", pot, 5).kv("hero", me_).kv("turn", heroTurn()).kv("put", seat_[me_].street, 5).kv("top", top, 5);
  o.key("players").arr();
  for (int i = 0; i < n_; i++) {
    const Seat &s = seat_[i];
    o.obj().kv("pos", P_->pos(i)).kv("order", i).kv("stack", double(P_->cfg.stack[i]) - s.put, 5).kv("bet", s.street, 5).kv("put", s.put, 5).kv("folded", s.folded).kv("post", P_->postOrder(i));
    if (i == me_ || (over_ && (showdown_ ? !s.folded : true))) o.key("cards").arr().val(cardStr(s.c[0])).val(cardStr(s.c[1])).endArr();
    if (over_ && !net_.empty()) o.kv("net", net_[i], 5);
    o.end();
  }
  o.endArr().key("board").arr(); for (int c : board_) o.val(cardStr(c)); o.endArr();
  o.key("log").arr(); for (auto &l : log_) o.obj().kv("s", l.street).kv("p", l.seat).kv("a", actionName(l.act.kind)).kv("to", l.act.to, 5).kv("allin", l.act.allin).end(); o.endArr();
  o.key("options").arr(); for (auto &x : options()) o.obj().kv("kind", actionName(x.act.kind)).kv("to", x.act.to, 5).kv("allin", x.act.allin).end(); o.endArr();
  o.key("decisions").arr(); for (auto &d : dec_) decisionJson(o, d); o.endArr().end();
  return o.s;
}

std::string Play::ranges(int i) const {
  if (i < 0 || i >= int(detail_.size())) throw std::runtime_error("Diese Entscheidung gibt es nicht.");
  return detail_[size_t(i)];
}

// ---- Preflop-Fragen ----------------------------------------------------------
int preflopNode(const Preflop &P, const std::vector<int> &path) {
  int nd = 0;
  for (int a : path) { const PfNode &x = P.t[nd]; if (x.kind != PfKind::Act || a < 0 || a >= x.nAct) return -1; nd = x.first + a; }
  return nd;
}

bool pickQuiz(const Preflop &P, const std::vector<std::string> &pos, int situation, Rng &g, Quiz &q) {
  std::vector<int> nodes; std::vector<double> w; double sum = 0;
  for (size_t i = 0; i < P.t.size(); i++) {
    const PfNode &x = P.t[i];
    if (x.kind != PfKind::Act || P.reachProb(int(i)) < 5e-5) continue;
    if (!pos.empty() && std::find(pos.begin(), pos.end(), P.pos(x.player)) == pos.end()) continue;
    bool limp = false; for (int k = int(i); k > 0; k = P.t[k].parent) if (P.t[k].act.kind == ActKind::Call && P.t[P.t[k].parent].raises == 0) limp = true;
    const int sit = x.raises == 0 ? (limp ? 4 : 0) : x.raises == 1 ? 1 : x.raises == 2 ? 2 : 3;
    if (situation >= 0 ? sit != situation : false) continue;
    nodes.push_back(int(i)); sum += std::sqrt(P.reachProb(int(i))); w.push_back(sum);
  }
  if (nodes.empty()) return false;
  for (int t = 0; t < 400; t++) {
    const double u = g.unit() * sum; const size_t k = std::min(nodes.size() - 1, size_t(std::lower_bound(w.begin(), w.end(), u) - w.begin()));
    const int nd = nodes[k]; const PfNode &x = P.t[nd];
    q.path.clear(); for (int i = nd; i > 0; i = P.t[i].parent) q.path.insert(q.path.begin(), i - P.t[P.t[i].parent].first);
    // Eigene Range bis hierher
    std::array<double, NCLASS> c{}; double s = 0;
    for (int h = 0; h < NCLASS; h++) {
      double r = COMBO.clsCount[h]; int at = 0; for (int a : q.path) { if (P.t[at].player == x.player) r *= P.freq(at, a, h); at = P.t[at].first + a; }
      float b1 = -1e9f, b2 = -1e9f; for (int a = 0; a < x.nAct; a++) { float e = P.ev(nd, a, h); if (e > b1) { b2 = b1; b1 = e; } else b2 = std::max(b2, e); }
      c[h] = r * (0.04 + std::exp(-double(b1 - b2) / 0.3)); s += c[h];
    }
    if (s < 1e-6) continue;
    double v = g.unit() * s; int h = 0; while (h < NCLASS - 1 && (v -= c[h]) > 0) h++;
    std::vector<int> cs; for (int i = 0; i < NCOMBO; i++) if (COMBO.cls[i] == h) cs.push_back(i);
    q.node = nd; q.combo = cs[g.below(uint32_t(cs.size()))];
    return true;
  }
  return false;
}

Decision quizDecision(const Preflop &P, const std::vector<int> &path, int combo, int choice, int &node) {
  node = preflopNode(P, path);
  if (node < 0 || P.t[node].kind != PfKind::Act || combo < 0 || combo >= NCOMBO) throw std::runtime_error("Diese Frage gibt es nicht.");
  const PfNode &x = P.t[node]; const int me = x.player, cl = COMBO.cls[combo];
  if (choice < 0 || choice >= x.nAct) throw std::runtime_error("Diese Aktion gibt es nicht.");
  int raises = 0, callers = 0, limpers = 0, last = -1, opener = -1, at = 0;
  for (int a : path) { const int s = P.t[at].player; const Act &k = P.t[P.t[at].first + a].act; if (k.kind == ActKind::Raise) { raises++; if (raises == 1) opener = s; last = s; callers = 0; } else if (k.kind == ActKind::Call) { if (raises) callers++; else limpers++; } at = P.t[at].first + a; }
  Decision d; double pot = 0, top = 0; int alive = 0; for (int i = 0; i < P.cfg.n; i++) { pot += x.put[i]; top = std::max(top, double(P.bet(x, i))); alive += !(x.folded >> i & 1); }
  d.pot = float(pot); d.toCall = float(top) - P.bet(x, me); d.put = x.put[me]; d.stack = P.cfg.stack[me] - x.put[me]; d.players = alive;
  preflopSpot(d, P.pos(me), raises, callers, limpers, last >= 0 ? P.pos(last) : "", opener == me);
  for (int a = 0; a < x.nAct; a++) { Option k; k.act = P.t[x.first + a].act; k.ev = P.ev(node, a, cl) + x.put[me]; k.freq = P.freq(node, a, cl); k.played = a == choice; d.options.push_back(k); }
  d.playedAt = choice; judge(d);
  return d;
}

} // namespace ps
