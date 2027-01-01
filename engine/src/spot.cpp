#include "spot.hpp"
#include "platform.hpp"
#include <cmath>
#include <fstream>

namespace ps {

static const char *const STREETS[3] = {"Flop", "Turn", "River"};

SpotConfig SpotConfig::fromJson(const Json &j) {
  SpotConfig c;
  c.name = j["name"].str(); c.board = j["board"].str(); c.range[0] = j["oop"].str(); c.range[1] = j["ip"].str();
  c.pot = float(j["pot"].num(6)); c.stack = float(j["stack"].num(97)); c.rake = float(j["rake"].num(0)); c.rakeCap = float(j["cap"].num(0));
  for (int s = 0; s < 3; s++) for (int p = 0; p < 2; p++) for (int k = 0; k < 3; k++) c.size[s][p][k] = j["sizes"][size_t(s)][size_t(p)][size_t(k)].str();
  c.addAllin = float(j["addAllin"].num(0)); c.forceAllin = float(j["forceAllin"].num(0.15)); c.merge = float(j["merge"].num(0.1)); c.maxBets = j["maxBets"].integer(0);
  c.target = std::clamp(j["target"].num(0.3), 0.01, 20.0); c.maxIter = std::clamp(j["maxIter"].integer(1000), 1, 100000);
  for (auto &x : j["custom"].o) { TreeConfig::Custom u; u.replace = x.second["replace"].boolean(); u.to = x.second["to"].floats(); c.custom[x.first] = u; }
  return c;
}

void SpotConfig::toJson(JsonOut &o) const {
  o.obj().kv("name", name).kv("board", board).kv("oop", range[0]).kv("ip", range[1]).kv("pot", pot).kv("stack", stack).kv("rake", rake).kv("cap", rakeCap);
  o.key("sizes").arr(); for (int s = 0; s < 3; s++) { o.arr(); for (int p = 0; p < 2; p++) { o.arr(); for (int k = 0; k < 3; k++) o.val(size[s][p][k]); o.endArr(); } o.endArr(); } o.endArr();
  o.kv("addAllin", addAllin).kv("forceAllin", forceAllin).kv("merge", merge).kv("maxBets", maxBets).kv("target", target).kv("maxIter", maxIter);
  o.key("custom").obj(); for (auto &x : custom) { JsonOut k; k.val(x.first); o.raw(k.s); o.s += ':'; JsonOut v; v.obj().kv("replace", x.second.replace).list("to", x.second.to).end(); o.s += v.s; } o.end();
  o.end();
}

HuConfig SpotConfig::build() const {
  HuConfig h;
  h.board = parseCards(board);
  if (h.board.size() < 3 || h.board.size() > 5) throw std::runtime_error("Das Board braucht 3, 4 oder 5 Karten.");
  for (int p = 0; p < 2; p++) {
    h.range[p] = parseRange(range[p]);
    if (h.range[p].empty()) throw std::runtime_error(p ? "Die Range in Position ist leer." : "Die Range ohne Position ist leer.");
  }
  TreeConfig &t = h.tree;
  t.pot = pot; t.stack = stack; t.rake = std::clamp(rake, 0.f, 0.5f); t.rakeCap = std::max(0.f, rakeCap);
  t.addAllin = addAllin; t.forceAllin = forceAllin; t.merge = merge; t.maxBets = maxBets; t.custom = custom;
  for (int s = 0; s < 3; s++) for (int p = 0; p < 2; p++) {
    try {
      StreetSizes &z = t.sizes[s][p];
      z.bet = parseSizes(size[s][p][0]); z.raise = parseSizes(size[s][p][1]);
      z.useDonk = size[s][p][2] != "="; if (z.useDonk) z.donk = parseSizes(size[s][p][2]);
    } catch (const std::exception &e) { throw std::runtime_error(std::string(STREETS[s]) + (p ? ", in Position: " : ", ohne Position: ") + e.what()); }
  }
  return h;
}

Spot::Spot(const SpotConfig &c) : cfg(c), s_(std::make_unique<HuSolver>(c.build())) {}

void Spot::checkMemory(size_t need) const {
  const size_t free = availableMemory();
  if (need + (size_t(250) << 20) <= free) return;
  char b[240]; std::snprintf(b, sizeof b, "Diese Lösung braucht %.1f GB Arbeitsspeicher, frei sind %.1f GB. Weniger Einsatzgrößen, engere Ranges oder ein Start am Turn helfen.", double(need) / 1e9, double(free) / 1e9);
  throw std::runtime_error(b);
}

std::string Spot::estimate() const {
  JsonOut o; size_t rivers = size_t(std::max(1, s_->numBoards[2]));
  o.obj().kv("bytes", int64_t(s_->memoryNeeded())).kv("free", int64_t(availableMemory())).kv("nodes", int64_t(s_->bt.actionNodes)).kv("trees", int64_t(s_->bt.trees.size()))
      .kv("rivers", int64_t(rivers)).kv("hands0", s_->hs[0].m).kv("hands1", s_->hs[1].m).end();
  return o.s;
}

void Spot::start(int threads) {
  if (running_) return;
  stop();
  if (!s_->allocated()) checkMemory(s_->memoryNeeded());
  error_.clear(); stop_ = false; running_ = true;
  if (!pool_ || pool_->size() != threads) pool_ = std::make_unique<Pool>(std::max(1, threads));
  th_ = std::thread([this] { work(); });
}

void Spot::stop() {
  stop_ = true;
  if (th_.joinable()) th_.join();
  running_ = false;
}

void Spot::work() {
  try {
    int next = 0;
    while (!stop_) {
      while (waiting_ > 0 && !stop_) std::this_thread::sleep_for(std::chrono::milliseconds(1));
      std::lock_guard<std::mutex> g(mx_);
      const double t0 = nowSeconds();
      s_->iterate(*pool_);
      iter_ = s_->iterations(); version_++;
      if (!next) next = std::max(8, iter_ + iter_ / 4);
      bool done = iter_ >= cfg.maxIter;
      if (iter_ >= next || done) {
        expl_ = s_->exploitability(*pool_) / cfg.pot * 100;
        next = iter_ + std::max(8, iter_ / 4);
        done |= expl_ <= cfg.target;
        if (!done && !log_.empty() && log_.back().expl > expl_ && iter_ > log_.back().it && cfg.target > 0) { // Ziel aus dem bisherigen Verlauf schätzen, damit nicht zu lange gerechnet wird
          const double k = std::log(log_.back().expl / expl_) / std::log(double(iter_) / log_.back().it), t = iter_ * std::pow(expl_ / cfg.target, 1 / k);
          if (t < next) next = std::max(iter_ + 4, int(std::ceil(t)));
        }
      }
      seconds_ += nowSeconds() - t0;
      if (log_.empty() || expl_ != log_.back().expl) if (expl_ >= 0) log_.push_back({iter_, expl_, seconds_});
      if (done) break;
    }
  } catch (const std::bad_alloc &) { error_ = "Der Arbeitsspeicher reicht nicht."; } catch (const std::exception &e) { error_ = e.what(); }
  running_ = false;
}

std::string Spot::status() {
  // ohne Sperre: Zahlen dürfen eine Iteration alt sein
  JsonOut o;
  o.obj().kv("running", bool(running_)).kv("iter", iter_).kv("maxIter", cfg.maxIter).kv("expl", expl_).kv("target", cfg.target).kv("seconds", seconds_).kv("bytes", int64_t(s_->memoryNeeded())).kv("version", version_).kv("ready", iter_ > 0);
  if (!error_.empty()) o.kv("error", error_);
  if (!running_) { std::lock_guard<std::mutex> g(mx_); o.key("log").arr(); for (auto &e : log_) o.arr().val(e.it).val(e.expl, 4).val(e.sec, 4).endArr(); o.endArr(); o.key("locks").arr(); for (auto &l : locks_) o.obj().kv("path", l.first).kv("text", l.second).end(); o.endArr(); }
  o.end();
  return o.s;
}

void Spot::ensureView(Cursor &c) {
  if (viewsAt_ != version_ || views_.size() > 8) { views_.clear(); viewsAt_ = version_; }
  auto &v = views_[c.prefix];
  if (!v) {
    v = std::make_shared<HuSolver::StreetView>();
    s_->viewStreet(c.tree, c.board, c.reach[0].data(), c.reach[1].data(), *pool_, *v);
  }
  c.view = v;
}

Spot::Cursor Spot::walk(const std::string &path) {
  if (!pool_) pool_ = std::make_unique<Pool>(cpuCores());
  if (!s_->allocated()) throw std::runtime_error("Dieser Spot ist noch nicht gerechnet.");
  Cursor c;
  for (int p = 0; p < 2; p++) c.reach[p].assign(s_->hs[p].w.begin(), s_->hs[p].w.end());
  c.cards = s_->cfg.board;
  ensureView(c);
  std::string done;
  for (size_t i = 0; i < path.size();) {
    size_t e = std::min(path.find('.', i), path.size());
    const std::string tok = path.substr(i, e - i);
    i = e + 1;
    if (tok.empty()) continue;
    const TNode &x = s_->bt.trees[c.tree].n[c.node];
    if (tok[0] == 'a' && tok.size() < 4 && tok.size() > 1 && tok[1] >= '0' && tok[1] <= '9') {
      const int a = std::atoi(tok.c_str() + 1);
      if (x.kind != NodeKind::Action || a < 0 || a >= x.nAct) throw std::runtime_error("Diese Stelle gibt es im Baum nicht.");
      c.node = x.first + a;
    } else {
      auto k = parseCards(tok);
      if (x.kind != NodeKind::Chance || k.size() != 1) throw std::runtime_error("Hier kann keine Karte kommen.");
      for (int b : c.cards) if (b == k[0]) throw std::runtime_error("Die Karte liegt schon auf dem Board.");
      const int cc = mkCard(rankOf(k[0]), c.suit[suitOf(k[0])]);
      const ChanceChild *hit = nullptr; int swap = -1;
      for (auto &ch : s_->boards[c.board].ch) for (auto &m : ch.members) if (m.first == cc) { hit = &ch; swap = m.second; }
      if (!hit) throw std::runtime_error("Karte nicht gefunden.");
      if (swap >= 0) { const int s = suitOf(hit->card), t = suitOf(cc); for (int &q : c.suit) q = q == s ? t : q == t ? s : q; }
      for (int p = 0; p < 2; p++) {
        const auto &r = c.view->reach[p][c.node];
        std::vector<float> n(r.size());
        for (size_t h = 0; h < r.size(); h++) n[h] = swap >= 0 ? r[s_->perm[p][swap][h]] : r[h];
        for (uint16_t h : s_->hs[p].with[hit->card]) n[h] = 0;
        c.reach[p] = std::move(n);
      }
      c.cards.push_back(k[0]);
      c.tree = x.next; c.board = hit->board; c.node = 0;
      c.prefix = done + tok;
      ensureView(c);
    }
    done += tok + ".";
  }
  return c;
}

static const char *kindName(ActKind k) {
  switch (k) { case ActKind::Fold: return "fold"; case ActKind::Check: return "check"; case ActKind::Call: return "call"; case ActKind::Bet: return "bet"; case ActKind::Raise: return "raise"; default: return ""; }
}

std::string Spot::node(const std::string &path, bool all) {
  Wait w(waiting_);
  std::lock_guard<std::mutex> g(mx_);
  Cursor c = walk(path);
  const StreetTree &T = s_->bt.trees[c.tree];
  const TNode &x = T.n[c.node];
  const HuSolver::StreetView &V = *c.view;
  const float base = T.n[0].put[0], pot = cfg.pot + x.put[0] + x.put[1];
  JsonOut o;
  static const char *const KN[] = {"action", "chance", "fold", "showdown", "allin"};
  o.obj().kv("path", path).kv("kind", KN[int(x.kind)]).kv("street", T.street).kv("player", int(x.player)).kv("pot", pot).kv("iter", iter_).kv("running", bool(running_)).kv("hist", s_->bt.history(c.tree, c.node));
  o.key("board").arr(); for (int b : c.cards) o.val(cardStr(b)); o.endArr();
  o.key("put").arr().val(x.put[0] - base).val(x.put[1] - base).endArr();
  o.key("stack").arr().val(cfg.stack - x.put[0]).val(cfg.stack - x.put[1]).endArr();
  o.kv("locked", x.kind == NodeKind::Action && s_->isLocked(c.tree, c.node, c.board));
  if (x.kind == NodeKind::Action) {
    o.key("actions").arr();
    for (int a = 0; a < x.nAct; a++) {
      const TNode &k = T.n[x.first + a]; const float me = x.put[x.player], op = x.put[1 - x.player];
      o.obj().kv("kind", kindName(k.act.kind)).kv("to", k.act.to).kv("allin", k.act.allin);
      if (k.act.kind == ActKind::Bet || k.act.kind == ActKind::Raise) o.kv("pct", double((k.put[x.player] - op) / (pot + op - me)) * 100, 4);
      o.end();
    }
    o.endArr();
  }
  const int A = x.kind == NodeKind::Action ? x.nAct : 0;
  // Reale Kombination -> Hand im Solver
  o.key("players").arr();
  for (int p = 0; p < 2; p++) {
    const HandSet &hs = s_->hs[p]; const int H = s_->H[p];
    const auto &r = V.reach[p][c.node]; const auto &cf = V.cfv[p][c.node]; const auto &ms = V.mass[p][c.node];
    std::vector<float> eq(H), em(H);
    s_->equity(c.board, p, V.reach[1 - p][c.node].data(), eq.data(), em.data());
    std::vector<int> combo, hand; double start = 0; // Gewicht der Range am Anfang, für den Anteil, der hier noch ankommt
    for (int i = 0; i < NCOMBO; i++) {
      const int a = mkCard(rankOf(COMBO.c1[i]), c.suit[suitOf(COMBO.c1[i])]), b = mkCard(rankOf(COMBO.c2[i]), c.suit[suitOf(COMBO.c2[i])]);
      const int h = hs.at[comboIndex(a, b)];
      if (h < 0) continue;
      bool hit = false; for (int q : c.cards) hit |= q == COMBO.c1[i] || q == COMBO.c2[i];
      if (hit) continue;
      start += hs.w[h];
      if (r[h] < 1e-5f && !(all && hs.w[h] > 0)) continue;
      combo.push_back(i); hand.push_back(h);
    }
    double wm = 0, we = 0, wq = 0, wc = 0;
    for (int h : hand) { wm += double(r[h]) * ms[h]; we += double(r[h]) * (cf[h] + ms[h] * x.put[p]); wq += double(r[h]) * ms[h] * eq[h]; wc += r[h]; }
    o.obj().kv("combos", wc).kv("share", start > 0 ? wc / start : 0.0).kv("ev", wm > 0 ? we / wm : 0.0).kv("eq", wm > 0 ? wq / wm : 0.0);
    o.list("c", combo);
    o.key("w").arr(); for (int h : hand) o.val(r[h], 3); o.endArr();
    o.key("v").arr(); for (int h : hand) if (ms[h] > 1e-9f) o.val(cf[h] / ms[h] + x.put[p], 4); else o.null(); o.endArr();
    o.key("q").arr(); for (int h : hand) if (ms[h] > 1e-9f) o.val(eq[h], 3); else o.null(); o.endArr();
    o.key("m").arr(); std::string dr; for (size_t k = 0; k < combo.size(); k++) { HandKind hk = classify(c.cards, COMBO.c1[combo[k]], COMBO.c2[combo[k]]); o.val(int(hk.made)); dr += (k ? "," : "") + std::to_string(int(hk.draw)); } o.endArr();
    o.key("d").raw("[" + dr + "]");
    if (A && x.player == p) {
      const auto &sg = V.sigma[c.node];
      o.key("f").arr(); for (int a = 0; a < A; a++) { double f = 0; for (int h : hand) f += double(r[h]) * ms[h] * sg[size_t(a) * H + h]; o.val(wm > 0 ? f / wm : 0.0); } o.endArr();
      o.key("s").arr(); for (int a = 0; a < A; a++) { o.arr(); for (int h : hand) o.val(sg[size_t(a) * H + h], 3); o.endArr(); } o.endArr();
      o.key("e").arr(); for (int a = 0; a < A; a++) { const auto &kc = V.cfv[p][x.first + a]; o.arr(); for (int h : hand) if (ms[h] > 1e-9f) o.val(kc[h] / ms[h] + x.put[p], 4); else o.null(); o.endArr(); } o.endArr();
    }
    o.end();
  }
  o.endArr().end();
  return o.s;
}

std::string Spot::runouts(const std::string &path) {
  Wait w(waiting_);
  std::lock_guard<std::mutex> g(mx_);
  Cursor c = walk(path);
  const TNode &x = s_->bt.trees[c.tree].n[c.node];
  if (x.kind != NodeKind::Chance) throw std::runtime_error("Hier kommt keine neue Karte.");
  const StreetTree &N = s_->bt.trees[x.next];
  int back[4]; for (int s = 0; s < 4; s++) back[c.suit[s]] = s;
  JsonOut o; o.obj().key("actions").arr();
  // Aktionen des ersten Spielers und des zweiten nach einem Check
  const TNode &r0 = N.n[0]; int ipNode = -1;
  for (int a = 0; a < r0.nAct; a++) if (N.n[r0.first + a].act.kind == ActKind::Check && N.n[r0.first + a].kind == NodeKind::Action) ipNode = r0.first + a;
  for (int nd : {0, ipNode}) { o.arr(); if (nd >= 0) for (int a = 0; a < N.n[nd].nAct; a++) { const Act &k = N.n[N.n[nd].first + a].act; o.obj().kv("kind", kindName(k.kind)).kv("to", k.to).kv("pct", double(k.to / (cfg.pot + x.put[0] + x.put[1])) * 100, 4).kv("allin", k.allin).end(); } o.endArr(); }
  o.endArr().key("cards").arr();
  for (auto &ch : s_->boards[c.board].ch) {
    std::vector<float> r[2];
    for (int p = 0; p < 2; p++) { r[p] = c.view->reach[p][c.node]; for (uint16_t h : s_->hs[p].with[ch.card]) r[p][h] = 0; }
    HuSolver::StreetView v;
    s_->viewStreet(x.next, ch.board, r[0].data(), r[1].data(), *pool_, v);
    JsonOut z;
    z.key("ev").arr();
    for (int p = 0; p < 2; p++) { double a = 0, m = 0; for (int h = 0; h < s_->hs[p].m; h++) { a += double(r[p][h]) * (v.cfv[p][0][h] + v.mass[p][0][h] * x.put[p]); m += double(r[p][h]) * v.mass[p][0][h]; } z.val(m > 0 ? a / m : 0.0); }
    z.endArr().key("eq").arr();
    for (int p = 0; p < 2; p++) { std::vector<float> e(s_->H[p]), m(s_->H[p]); s_->equity(ch.board, p, r[1 - p].data(), e.data(), m.data()); double a = 0, b = 0; for (int h = 0; h < s_->hs[p].m; h++) { a += double(r[p][h]) * m[h] * e[h]; b += double(r[p][h]) * m[h]; } z.val(b > 0 ? a / b : 0.0, 4); }
    z.endArr().key("f").arr();
    for (int nd : {0, ipNode}) {
      z.arr();
      if (nd >= 0) { const TNode &q = N.n[nd]; const int p = q.player, H = s_->H[p]; const auto &re = v.reach[p][nd]; const auto &ms = v.mass[p][nd]; double m = 0; for (int h = 0; h < s_->hs[p].m; h++) m += double(re[h]) * ms[h]; for (int a = 0; a < q.nAct; a++) { double f = 0; for (int h = 0; h < s_->hs[p].m; h++) f += double(re[h]) * ms[h] * v.sigma[nd][size_t(a) * H + h]; z.val(m > 0 ? f / m : 0.0, 4); } }
      z.endArr();
    }
    z.endArr();
    for (auto &m : ch.members) { const int real = mkCard(rankOf(m.first), back[suitOf(m.first)]); o.obj().kv("card", cardStr(real)); o.s += ',' + z.s; o.end(); }
  }
  o.endArr().end();
  return o.s;
}

void Spot::lockNode(const Json &q) {
  stop();
  std::lock_guard<std::mutex> g(mx_);
  if (!s_->allocated()) { checkMemory(s_->memoryNeeded()); s_->allocate(); }
  const std::string path = q["path"].str();
  Cursor c = walk(path);
  const TNode &x = s_->bt.trees[c.tree].n[c.node];
  if (x.kind != NodeKind::Action) throw std::runtime_error("Hier gibt es keine Entscheidung zum Festlegen.");
  const int p = x.player, H = s_->H[p], A = x.nAct;
  std::vector<float> sig(size_t(A) * H, 1.f / float(A)); std::vector<uint8_t> mask(H, 0);
  const Json &cs = q["c"], &st = q["s"];
  if (int(st.size()) != A) throw std::runtime_error("Die Strategie passt nicht zu dieser Stelle.");
  int n = 0;
  for (size_t k = 0; k < cs.size(); k++) {
    const int i = cs[k].integer(-1); if (i < 0 || i >= NCOMBO) continue;
    const int h = s_->hs[p].at[comboIndex(mkCard(rankOf(COMBO.c1[i]), c.suit[suitOf(COMBO.c1[i])]), mkCard(rankOf(COMBO.c2[i]), c.suit[suitOf(COMBO.c2[i])]))];
    if (h < 0) continue;
    double sum = 0; for (int a = 0; a < A; a++) sum += std::max(0.0, st[size_t(a)][k].num());
    if (sum <= 0) continue;
    for (int a = 0; a < A; a++) sig[size_t(a) * H + h] = float(std::max(0.0, st[size_t(a)][k].num()) / sum);
    mask[h] = 1; n++;
  }
  if (!n) throw std::runtime_error("Keine Hand ausgewählt.");
  s_->lock(c.tree, c.node, c.board, sig.data(), mask.data());
  s_->resetRegrets();
  locks_[path] = std::to_string(n) + " Kombinationen";
  iter_ = 0; expl_ = -1; log_.clear(); seconds_ = 0; version_++;
}

void Spot::unlockNode(const std::string &path) {
  stop();
  std::lock_guard<std::mutex> g(mx_);
  if (path == "*") { s_->clearLocks(); locks_.clear(); }
  else { Cursor c = walk(path); s_->unlock(c.tree, c.node, c.board); locks_.erase(path); }
  s_->resetRegrets();
  iter_ = 0; expl_ = -1; log_.clear(); seconds_ = 0; version_++;
}

static const char FILE_MAGIC[8] = {'P', 'S', 'S', 'P', 'O', 'T', '0', '1'};
void Spot::save(const std::string &file) {
  stop();
  std::lock_guard<std::mutex> g(mx_);
  if (!iter_) throw std::runtime_error("Es gibt noch keine Lösung zum Speichern.");
  const std::string tmp = file + ".neu";
  {
    std::ofstream f(toPath(tmp), std::ios::binary | std::ios::trunc);
    if (!f) throw std::runtime_error("Die Datei lässt sich nicht schreiben.");
    JsonOut o; o.obj().key("config"); cfg.toJson(o); o.kv("iter", iter_).kv("expl", expl_).kv("seconds", seconds_).kv("time", unixTime());
    o.key("locks").arr(); for (auto &l : locks_) o.obj().kv("path", l.first).kv("text", l.second).end(); o.endArr().end();
    const uint32_t n = uint32_t(o.s.size());
    f.write(FILE_MAGIC, 8); f.write(reinterpret_cast<const char *>(&n), 4); f.write(o.s.data(), n);
    if (!s_->save(f)) { f.close(); removeFile(tmp); throw std::runtime_error("Speichern fehlgeschlagen, vermutlich ist die Festplatte voll."); }
  }
  std::error_code ec; std::filesystem::rename(toPath(tmp), toPath(file), ec);
  if (ec) { removeFile(file); std::filesystem::rename(toPath(tmp), toPath(file), ec); }
  if (ec) throw std::runtime_error("Die Datei lässt sich nicht schreiben.");
}

static bool readHead(std::istream &f, Json &info) {
  char m[8]; uint32_t n = 0;
  f.read(m, 8); f.read(reinterpret_cast<char *>(&n), 4);
  if (!f || std::memcmp(m, FILE_MAGIC, 8) || n > (16u << 20)) return false;
  std::string s(n, 0); f.read(s.data(), n);
  if (!f) return false;
  try { info = Json::parse(s); } catch (const std::exception &) { return false; }
  return true;
}
bool Spot::readInfo(const std::string &file, Json &info) { std::ifstream f(toPath(file), std::ios::binary); return f && readHead(f, info); }

std::unique_ptr<Spot> Spot::load(const std::string &file) {
  std::ifstream f(toPath(file), std::ios::binary);
  Json info;
  if (!f || !readHead(f, info)) throw std::runtime_error("Die Datei ist keine gespeicherte Lösung.");
  auto s = std::make_unique<Spot>(SpotConfig::fromJson(info["config"]));
  s->checkMemory(s->s_->memoryNeeded() / 2);
  if (!s->s_->load(f)) throw std::runtime_error("Die gespeicherte Lösung ist beschädigt.");
  s->iter_ = info["iter"].integer(1); s->expl_ = info["expl"].num(-1); s->seconds_ = info["seconds"].num(0); s->version_ = 1;
  if (s->expl_ >= 0) s->log_.push_back({s->iter_, s->expl_, s->seconds_});
  for (auto &l : info["locks"].a) s->locks_[l["path"].str()] = l["text"].str();
  return s;
}

} // namespace ps
