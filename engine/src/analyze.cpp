#include "analyze.hpp"
#include "platform.hpp"
#include "views.hpp"

namespace ps {

void Analyzer::start(int threads) {
  if (running_) return;
  stop();
  stop_ = false; running_ = true; threads_ = std::max(1, threads);
  done_ = 0; refined_ = 0; failed_ = 0; handSec_ = pfSec_ = 0; pfSolved_ = 0; error_.clear();
  th_ = std::thread([this] { lowerThreadPriority(); try { work(); } catch (const std::exception &e) { std::lock_guard<std::mutex> g(mx_); error_ = e.what(); } running_ = false; });
}
void Analyzer::stop() { stop_ = true; if (th_.joinable()) th_.join(); running_ = false; }

void Analyzer::work() {
  Pool pool(threads_, true);
  const ReviewSettings set = store_.reviewSettings();
  // Alle Preflop-Lösungen, die diese Hände brauchen und die noch fehlen
  auto missing = [&](const std::vector<std::string> &raws) {
    std::vector<PfConfig> v; std::map<std::string, bool> seen;
    for (auto &t : raws) try { for (auto &c : preflopConfigsFor(parseHand(t), set)) if (!seen[c.key()]) { seen[c.key()] = true; if (!book_.has(c)) v.push_back(c); } } catch (const std::exception &) {}
    return v;
  };
  while (!stop_) {
    const auto groups = store_.openGroups();
    if (groups.empty()) break;
    { std::vector<std::string> r; for (auto &g : groups) r.push_back(store_.raw(g.sample)); const int left = int(missing(r).size()); std::lock_guard<std::mutex> l(mx_); pfLeft_ = left; }
    const auto ids = store_.openHands(groups[0].key, 3000);
    std::vector<std::string> raws; for (auto id : ids) raws.push_back(store_.raw(id));
    for (auto &c : missing(raws)) {
      { std::lock_guard<std::mutex> l(mx_); char b[96]; std::snprintf(b, sizeof b, "%d Spieler, %g bb", c.n, double(c.stack[0])); detail_ = b; phase_ = "preflop"; pfDone_ = 0; pfTotal_ = c.iterations; }
      const double t0 = nowSeconds();
      try { book_.get(c, pool, [&](int d, int t) { pfDone_ = d; pfTotal_ = t; return !stop_; }); }
      catch (const std::exception &) { if (stop_) return; } // die betroffenen Hände melden den Fehler selbst, der Rest läuft weiter
      std::lock_guard<std::mutex> l(mx_); pfSec_ += nowSeconds() - t0; pfSolved_++; pfLeft_ = std::max(0, pfLeft_ - 1);
    }
    { std::lock_guard<std::mutex> l(mx_); phase_ = "hands"; phaseStart_ = nowSeconds(); }
    std::mutex out; std::vector<Store::Reviewed> buf; double last = nowSeconds();
    auto flush = [&](bool force) { // nur mit gesperrtem out aufrufen
      if (buf.empty() || (!force && buf.size() < 100 && nowSeconds() - last < 1.0)) return;
      store_.saveReviews(buf); buf.clear(); last = nowSeconds();
    };
    pool.run(int(ids.size()), [&](int i, int) {
      if (stop_) return;
      static thread_local Pool one(1);
      Store::Reviewed x; x.id = ids[size_t(i)];
      try {
        x.r = reviewHand(parseHand(raws[size_t(i)]), book_, one, set);
        for (auto &d : x.r.decisions) if (d.quality == 2) { refined_++; break; }
      } catch (const std::exception &e) { x.r = HandReview{}; x.r.note = std::string("Nicht bewertet: ") + e.what(); failed_++; }
      x.json = reviewJson(x.r);
      std::lock_guard<std::mutex> l(out);
      buf.push_back(std::move(x)); done_++; flush(false);
    });
    { std::lock_guard<std::mutex> l(out); flush(true); }
    { std::lock_guard<std::mutex> l(mx_); handSec_ += nowSeconds() - phaseStart_; phaseStart_ = 0; }
  }
}

std::string Analyzer::status() {
  const int open = store_.openCount();
  std::lock_guard<std::mutex> l(mx_);
  JsonOut o; o.obj().kv("running", bool(running_)).kv("open", open).kv("done", int(done_)).kv("refined", int(refined_)).kv("failed", int(failed_));
  if (running_) {
    const double hs = handSec_ + (phaseStart_ > 0 ? nowSeconds() - phaseStart_ : 0);
    o.kv("phase", phase_).kv("detail", detail_);
    if (phase_ == "preflop") o.kv("pfDone", int(pfDone_)).kv("pfTotal", int(pfTotal_));
    o.kv("tables", pfLeft_);
    if (done_ > 20 && hs > 2) { const double per = hs / done_; o.kv("perSec", 1 / per, 4).kv("eta", per * open + (pfSolved_ ? pfSec_ / pfSolved_ : 25) * pfLeft_, 5); }
  }
  if (!error_.empty()) o.kv("error", error_);
  o.end();
  return o.s;
}

} // namespace ps
