#include "report.hpp"
#include "equity.hpp"
#include "platform.hpp"
#include "quick.hpp"

namespace ps {

std::vector<FlopPick> flopSubset(int count) {
  // Verschiedene Flops: Farben so umbenennen, dass der kleinste Code entsteht
  std::map<std::array<int, 3>, double> all;
  std::array<int, 4> pm{0, 1, 2, 3};
  std::vector<std::array<int, 4>> perms; do perms.push_back(pm); while (std::next_permutation(pm.begin(), pm.end()));
  for (int a = 0; a < 52; a++) for (int b = a + 1; b < 52; b++) for (int c = b + 1; c < 52; c++) {
    std::array<int, 3> best{99, 99, 99};
    for (auto &p : perms) {
      std::array<int, 3> k{mkCard(rankOf(a), p[suitOf(a)]), mkCard(rankOf(b), p[suitOf(b)]), mkCard(rankOf(c), p[suitOf(c)])};
      std::sort(k.begin(), k.end(), std::greater<int>());
      best = std::min(best, k);
    }
    all[best] += 1;
  }
  struct Item { std::array<int, 3> c; double w; };
  std::map<int, std::vector<Item>> strata; // nach Farben und Paaren getrennt
  for (auto &x : all) {
    Texture t = textureOf({x.first[0], x.first[1], x.first[2]});
    strata[t.suits * 2 + (t.paired ? 1 : 0)].push_back({x.first, x.second});
  }
  std::vector<FlopPick> out;
  if (count >= int(all.size())) { for (auto &x : all) out.push_back({x.first, x.second}); }
  else for (auto &s : strata) {
    auto &v = s.second;
    std::sort(v.begin(), v.end(), [](const Item &a, const Item &b) {
      for (int i = 0; i < 3; i++) if (rankOf(a.c[i]) != rankOf(b.c[i])) return rankOf(a.c[i]) > rankOf(b.c[i]);
      return a.c > b.c;
    });
    double W = 0; for (auto &x : v) W += x.w;
    const int n = std::clamp(int(std::lround(count * W / 22100)), 1, int(v.size()));
    double acc = 0; int k = 0;
    for (size_t i = 0; i < v.size() && k < n; i++) { acc += v[i].w; if (acc >= (k + 0.5) * W / n) { out.push_back({v[i].c, W / n}); k++; while (k < n && acc >= (k + 0.5) * W / n) { out.back().weight += W / n; k++; } } }
  }
  std::sort(out.begin(), out.end(), [](const FlopPick &a, const FlopPick &b) { return a.cards > b.cards; });
  return out;
}

static std::string flopName(const std::array<int, 3> &c) { return cardStr(c[0]) + cardStr(c[1]) + cardStr(c[2]); }

static std::vector<float> fractions(const std::string &sizes, float pot, float stack) {
  std::vector<float> v;
  for (auto &s : parseSizes(sizes)) switch (s.kind) {
    case SizeSpec::Pot: v.push_back(s.v); break;
    case SizeSpec::Mult: v.push_back(s.v); break;
    case SizeSpec::Chips: v.push_back(s.v / pot); break;
    case SizeSpec::Geo: { float n = s.v > 0 ? s.v : 3; v.push_back((std::pow(1 + 2 * stack / pot, 1 / n) - 1) / 2); break; }
    case SizeSpec::AllIn: v.push_back(stack / pot); break;
  }
  std::sort(v.begin(), v.end());
  return v;
}

FlopReport::Row FlopReport::fast(const FlopPick &p, Pool &one) const {
  QuickConfig q; q.board = {p.cards[0], p.cards[1], p.cards[2]};
  for (int k = 0; k < 2; k++) { Range r = parseRange(cfg_.range[k]); r.removeCards(q.board); q.range.push_back(r); q.rem.push_back(cfg_.stack); }
  q.pot = cfg_.pot; q.rake = cfg_.rake; q.rakeCap = cfg_.rakeCap; q.hero = 1;
  q.heroBets = fractions(cfg_.size[0][1][0], cfg_.pot, cfg_.stack);
  q.villainBets = cfg_.size[0][0][2] == "=" ? fractions(cfg_.size[0][0][0], cfg_.pot, cfg_.stack) : fractions(cfg_.size[0][0][2], cfg_.pot, cfg_.stack);
  q.iterations = 1500; q.riversPerTurn = 8;
  Quick Q(q); Q.solve(); Q.evaluate(0); Q.evaluate(1);
  Row r; r.flop = flopName(p.cards); r.weight = p.weight;
  auto eq = rangeEquity(q.range, q.board, {}, one);
  auto freq = [&](int node, int player, std::vector<double> &f) {
    const auto &sg = Q.strategyAt(node); auto re = Q.reachAt(player, node); const int A = Q.tree[node].nAct, H = Q.H[player];
    f.assign(A, 0); double m = 0;
    for (int h = 0; h < Q.M[player]; h++) { m += re[h]; for (int a = 0; a < A; a++) f[a] += double(re[h]) * sg[size_t(a) * H + h]; }
    if (m > 0) for (double &x : f) x /= m;
  };
  for (int k = 0; k < 2; k++) { r.ev[k] = Q.averageValue(k); r.eq[k] = eq.side[k].equity; }
  // Die Schnellrechnung verteilt den Pot nicht ganz exakt: auf den echten Pot bringen
  const double s = r.ev[0] + r.ev[1]; if (s > 0 && cfg_.rake <= 0) for (double &x : r.ev) x *= cfg_.pot / s;
  freq(0, 0, r.f[0]);
  if (Q.tree[Q.tree[0].first].kind == QKind::Action) freq(Q.tree[0].first, 1, r.f[1]);
  return r;
}

FlopReport::Row FlopReport::slow(const FlopPick &p, Pool &pool) const {
  SpotConfig c = cfg_; c.board = flopName(p.cards);
  HuSolver S(c.build());
  if (S.memoryNeeded() + (size_t(250) << 20) > availableMemory()) throw std::runtime_error("Für die genaue Rechnung reicht der Arbeitsspeicher nicht. Die schnelle Rechnung geht immer.");
  for (int i = 1; i <= c.maxIter && !stop_; i++) { S.iterate(pool); if (i >= 16 && i % 16 == 0 && S.exploitability(pool) / c.pot * 100 <= c.target) break; }
  HuSolver::StreetView v; S.viewStreet(0, 0, S.hs[0].w.data(), S.hs[1].w.data(), pool, v);
  Row r; r.flop = c.board; r.weight = p.weight;
  auto mean = [&](int node, int k, auto &&f) { double a = 0, m = 0; for (int h = 0; h < S.hs[k].m; h++) { double w = double(v.reach[k][node][h]) * v.mass[k][node][h]; a += w * f(h); m += w; } return m > 0 ? a / m : 0; };
  for (int k = 0; k < 2; k++) {
    r.ev[k] = mean(0, k, [&](int h) { return v.mass[k][0][h] > 1e-9f ? double(v.cfv[k][0][h]) / v.mass[k][0][h] : 0.0; });
    std::vector<float> e(S.H[k]), m(S.H[k]); S.equity(0, k, v.reach[1 - k][0].data(), e.data(), m.data());
    r.eq[k] = mean(0, k, [&](int h) { return double(e[h]); });
  }
  const TNode &x = S.bt.trees[0].n[0];
  for (int a = 0; a < x.nAct; a++) r.f[0].push_back(mean(0, 0, [&](int h) { return double(v.sigma[0][size_t(a) * S.H[0] + h]); }));
  const int ip = x.first; const TNode &y = S.bt.trees[0].n[ip];
  if (y.kind == NodeKind::Action) for (int a = 0; a < y.nAct; a++) r.f[1].push_back(mean(ip, 1, [&](int h) { return double(v.sigma[ip][size_t(a) * S.H[1] + h]); }));
  return r;
}

void FlopReport::start(const SpotConfig &c, std::vector<FlopPick> f, bool exact, int threads) {
  stop();
  SpotConfig t = c; t.board = "Ks7h2d"; t.build(); // Eingaben prüfen
  cfg_ = c; flops_ = std::move(f); exact_ = exact; threads_ = std::max(1, threads);
  rows_.clear(); error_.clear(); stop_ = false; running_ = true; t0_ = nowSeconds(); t1_ = 0;
  // Namen der Aktionen aus dem genauen Baum bzw. aus dem Schnell-Baum
  names_[0].clear(); names_[1].clear();
  th_ = std::thread([this] { work(); });
}

void FlopReport::stop() { stop_ = true; if (th_.joinable()) th_.join(); running_ = false; }

void FlopReport::work() {
  try {
    // Große Unterschiede zuerst zeigen: Reihenfolge mischen
    Rng g(11); std::vector<int> ord(flops_.size()); for (size_t i = 0; i < ord.size(); i++) ord[i] = int(i);
    for (size_t i = ord.size(); i > 1; i--) std::swap(ord[i - 1], ord[g.below(uint32_t(i))]);
    { // Aktionsnamen einmal bestimmen
      if (exact_) { SpotConfig c = cfg_; c.board = "Ks7h2d"; HuSolver S(c.build()); const auto &n = S.bt.trees[0].n; int nd = 0; for (int k = 0; k < 2 && n[nd].kind == NodeKind::Action; k++) { for (int a = 0; a < n[nd].nAct; a++) names_[k].push_back(actStr(n[n[nd].first + a].act)); nd = n[nd].first; } }
      else {
        QuickConfig q; q.board = {47, 21, 1}; q.range = {Range::full(), Range::full()}; q.rem = {cfg_.stack, cfg_.stack}; q.pot = cfg_.pot; q.hero = 1; q.iterations = 0; q.riversPerTurn = 1;
        q.heroBets = fractions(cfg_.size[0][1][0], cfg_.pot, cfg_.stack); q.villainBets = cfg_.size[0][0][2] == "=" ? fractions(cfg_.size[0][0][0], cfg_.pot, cfg_.stack) : fractions(cfg_.size[0][0][2], cfg_.pot, cfg_.stack);
        Quick Q(q); int nd = 0; for (int k = 0; k < 2 && Q.tree[nd].kind == QKind::Action; k++) { for (int a = 0; a < Q.tree[nd].nAct; a++) names_[k].push_back(actStr(Q.tree[Q.tree[nd].first + a].act)); nd = Q.tree[nd].first; }
      }
    }
    auto put = [&](Row r) { std::lock_guard<std::mutex> l(mx_); rows_.push_back(std::move(r)); };
    Pool pool(threads_);
    if (exact_) { for (int i : ord) { if (stop_) break; put(slow(flops_[i], pool)); } }
    else pool.run(int(ord.size()), [&](int i, int) { if (stop_) return; static thread_local Pool one(1); put(fast(flops_[ord[i]], one)); });
  } catch (const std::bad_alloc &) { std::lock_guard<std::mutex> l(mx_); error_ = "Der Arbeitsspeicher reicht nicht."; } catch (const std::exception &e) { std::lock_guard<std::mutex> l(mx_); error_ = e.what(); }
  t1_ = nowSeconds();
  running_ = false;
}

std::string FlopReport::status(size_t from) {
  std::lock_guard<std::mutex> l(mx_);
  JsonOut o; const double sec = (t1_ > 0 ? t1_ : nowSeconds()) - t0_;
  o.obj().kv("running", bool(running_)).kv("total", int64_t(flops_.size())).kv("done", int64_t(rows_.size())).kv("seconds", t0_ > 0 ? sec : 0.0, 4).kv("pot", cfg_.pot).kv("exact", exact_);
  if (!error_.empty()) o.kv("error", error_);
  o.key("names").arr(); for (auto &n : names_) { o.arr(); for (auto &x : n) o.val(x); o.endArr(); } o.endArr();
  o.key("rows").arr();
  for (size_t i = from; i < rows_.size(); i++) { const Row &r = rows_[i]; o.arr().val(r.flop).val(r.weight, 4).val(r.ev[0], 4).val(r.ev[1], 4).val(r.eq[0], 4).val(r.eq[1], 4); for (auto &f : r.f) { o.arr(); for (double x : f) o.val(x, 3); o.endArr(); } o.endArr(); }
  o.endArr().end();
  return o.s;
}

} // namespace ps
