#include "app.hpp"
#include "classify.hpp"
#include "assets.hpp"
#include "equity.hpp"
#include "kernels.hpp"
#include "platform.hpp"
#include "views.hpp"
#include "zip.hpp"
#include <fstream>

namespace ps {

const char *const APP_VERSION = "1.2.1";
static const std::string OK = "{\"ok\":true}";

static std::string hex(uint64_t v) { char b[24]; std::snprintf(b, sizeof b, "%016llx", static_cast<unsigned long long>(v)); return b; }
static std::string idOf(const std::string &key) { uint64_t h = 1469598103934665603ull; for (char c : key) h = (h ^ uint8_t(c)) * 1099511628211ull; return hex(h); }
static std::string need(const Json &j, const char *k, const char *what) { std::string s = j[k].str(); if (s.empty()) throw std::runtime_error(std::string(what) + " fehlt."); return s; }

App::App(const std::string &dataDir, const std::string &webDir)
    : data_(dataDir), web_(webDir), store_(dataDir + "/pokersolver.db"), book_(dataDir + "/preflop"), analyzer_(store_, book_), rng_(uint64_t(unixTime()) * 7919 + 17) {
  makeDirs(data_ + "/preflop"); makeDirs(data_ + "/loesungen");
  last_ = nowSeconds();
  routes();
  if (store_.openCount() && store_.setting("auto", "1") == "1") startAnalysis();
}

App::~App() {
  pfStop_ = true;
  if (pfTh_.joinable()) pfTh_.join();
  analyzer_.stop(); report_.stop();
  std::lock_guard<std::mutex> g(spotMx_);
  if (spot_) spot_->stop();
}

bool App::idleFor(double s) {
  if (busy_ || pfRun_ || analyzer_.running()) return false;
  { std::lock_guard<std::mutex> g(spotMx_); if (spot_ && spot_->running()) return false; }
  return nowSeconds() - last_ > s;
}

int App::threads() { const int t = std::atoi(store_.setting("threads", "0").c_str()); return t > 0 ? std::min(t, cpuThreads()) : cpuCores(); }
void App::startAnalysis() { if (store_.openCount()) analyzer_.start(threads()); }

// ---- Anfragen ------------------------------------------------------------------
void App::handle(const HttpRequest &q, HttpResponse &r) {
  last_ = nowSeconds();
  if (q.path.compare(0, 5, "/api/") != 0) { asset(q, r); return; }
  struct Busy { std::atomic<int> &n; explicit Busy(std::atomic<int> &x) : n(x) { n++; } ~Busy() { n--; } } busy(busy_);
  auto fail = [&](int status, const std::string &text) { r.status = status; JsonOut o; o.obj().kv("error", text).end(); r.body = o.s; };
  const auto &table = q.method == "GET" ? get_ : post_;
  const auto it = table.find(q.path.substr(5));
  if (it == table.end()) { fail(404, "Diese Funktion gibt es nicht."); return; }
  try {
    Json j;
    if (q.method != "GET" && !q.body.empty() && q.path != "/api/import") j = Json::parse(q.body);
    r.body = it->second(q, j);
    if (q.path == "/api/hand/raw") r.type = "text/plain; charset=utf-8";
  } catch (const std::bad_alloc &) { fail(500, "Der Arbeitsspeicher reicht dafür nicht.");
  } catch (const std::exception &e) { fail(400, e.what()); }
  last_ = nowSeconds();
}

void App::asset(const HttpRequest &q, HttpResponse &r) {
  std::string path = q.path == "/" ? "index.html" : q.path.substr(1);
  static const std::map<std::string, std::string> types = {{"html", "text/html; charset=utf-8"}, {"js", "text/javascript; charset=utf-8"}, {"css", "text/css; charset=utf-8"}, {"woff2", "font/woff2"}, {"svg", "image/svg+xml"}, {"png", "image/png"}, {"txt", "text/plain; charset=utf-8"}, {"ico", "image/x-icon"}};
  const size_t dot = path.rfind('.');
  const auto t = types.find(dot == std::string::npos ? "" : path.substr(dot + 1));
  bool ok = q.method == "GET" || q.method == "HEAD";
  if (ok && t != types.end() && path.find("..") == std::string::npos && path.find('\\') == std::string::npos) {
    if (!web_.empty()) ok = readFile(web_ + "/" + path, r.body);
    else if (const Asset *a = findAsset(path)) r.body.assign(a->data, a->size);
    else ok = false;
  } else ok = false;
  if (!ok) { r.status = 404; r.type = "text/plain; charset=utf-8"; r.body = "Nicht gefunden"; return; }
  r.type = t->second;
  r.header.push_back({"Content-Security-Policy", "default-src 'none'; script-src 'self'; style-src 'self' 'unsafe-inline'; img-src 'self' data:; font-src 'self'; connect-src 'self'; base-uri 'none'; form-action 'none'; frame-ancestors 'none'"});
}

std::string App::info() {
  JsonOut o; o.obj().kv("app", "pokersolver").kv("version", APP_VERSION).kv("os", osName()).kv("cpu", cpuName()).kv("cores", cpuCores()).kv("cpuThreads", cpuThreads()).kv("kernel", K->name)
      .kv("memory", uint64_t(totalMemory())).kv("free", uint64_t(availableMemory())).kv("data", data_).kv("threads", threads()).kv("menu", menuEntry()).end();
  return o.s;
}

// ---- Import --------------------------------------------------------------------
std::string App::importData(const std::string &name, const std::string &data) {
  Store::ImportResult sum; int files = 0;
  auto add = [&](const std::string &text) {
    const auto r = store_.import(text); files++;
    sum.added += r.added; sum.known += r.known; sum.skipped += r.skipped; sum.broken += r.broken; sum.noHero += r.noHero;
    for (auto &x : r.rooms) sum.rooms[x.first] += x.second;
    for (auto &x : r.reasons) sum.reasons[x.first] += x.second;
  };
  if (isZip(data)) readZip(data, [&](const std::string &, const std::string &text) { add(text); }); else add(data);
  store_.noteImport(name.empty() ? "Eingefügter Text" : name, sum);
  if (sum.added && store_.setting("auto", "1") == "1") startAnalysis();
  JsonOut o; o.obj().kv("files", files).kv("added", sum.added).kv("known", sum.known).kv("skipped", sum.skipped).kv("broken", sum.broken).kv("noHero", sum.noHero);
  o.key("rooms").arr(); for (auto &x : sum.rooms) o.arr().val(x.first).val(x.second).endArr(); o.endArr();
  o.key("reasons").arr(); for (auto &x : sum.reasons) o.arr().val(x.first).val(x.second).endArr(); o.endArr().end();
  return o.s;
}

std::string App::importFolder(const std::string &path) {
  namespace fs = std::filesystem;
  std::error_code ec; const fs::path dir = toPath(path);
  if (!fs::is_directory(dir, ec)) throw std::runtime_error("Diesen Ordner gibt es nicht.");
  store_.setSetting("folder", path);
  std::vector<fs::path> files; size_t seen = 0;
  for (fs::recursive_directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec)) {
    if (++seen > 200000) break;
    if (it.depth() > 6) { it.disable_recursion_pending(); continue; }
    if (!it->is_regular_file(ec)) continue;
    std::string e = it->path().extension().string(); for (char &c : e) c = char(std::tolower(uint8_t(c)));
    if (e == ".txt" || e == ".zip") files.push_back(it->path());
  }
  std::sort(files.begin(), files.end());
  Store::ImportResult sum; int used = 0;
  for (auto &f : files) {
    const auto size = fs::file_size(f, ec); if (ec || size > (512u << 20)) continue;
    std::ifstream in(f, std::ios::binary); std::string data((std::istreambuf_iterator<char>(in)), {});
    auto add = [&](const std::string &text) { const auto r = store_.import(text); sum.added += r.added; sum.known += r.known; sum.skipped += r.skipped + r.broken; sum.noHero += r.noHero; if (r.added + r.known) used++; };
    try { if (isZip(data)) readZip(data, [&](const std::string &, const std::string &t) { add(t); }); else add(data); } catch (const std::exception &) {}
  }
  store_.noteImport("Ordner " + dir.filename().string(), sum);
  if (sum.added && store_.setting("auto", "1") == "1") startAnalysis();
  JsonOut o; o.obj().kv("files", int(files.size())).kv("used", used).kv("added", sum.added).kv("known", sum.known).kv("skipped", sum.skipped).kv("noHero", sum.noHero).end();
  return o.s;
}

// ---- Preflop -------------------------------------------------------------------
PfConfig App::preflopConfig(const Json &j) {
  const ReviewSettings set = store_.reviewSettings();
  const int n = std::clamp(j["players"].integer(6), 2, PF_MAXP);
  PfConfig c = PreflopBook::standard(n, float(std::clamp(j["depth"].num(100), 1.0, 1000.0)), set, float(std::clamp(j["ante"].num(0), 0.0, 5.0)), float(std::clamp(j["sb"].num(0.5), 0.0, 1.0)));
  if (j["stacks"].size() == size_t(n)) { c.stack = j["stacks"].floats(); for (float &x : c.stack) x = std::clamp(x, 0.5f, 1000.f); }
  auto num = [&](const char *k, float &v, double lo, double hi) { if (j[k].type == Json::Num) v = float(std::clamp(j[k].num(), lo, hi)); };
  num("bbAnte", c.bbAnte, 0, 5); num("cap", c.rakeCap, 0, 1000); num("dropFrom", c.dropFrom, 0, 1000); num("drop", c.drop, 0, 100);
  if (j["rake"].type == Json::Num) c.rake = float(std::clamp(j["rake"].num(), 0.0, 20.0) / 100);
  num("open", c.open, 2, 20); num("openSb", c.openSb, 2, 20); if (j.has("openBtn")) num("openBtn", c.openBtn, 2, 20); else if (j.has("open")) c.openBtn = c.open;
  num("iso", c.iso, 2, 20); num("isoPer", c.isoPer, 0, 10); num("threeIp", c.threeIp, 2, 10); num("threeOop", c.threeOop, 2, 10); num("perCaller", c.perCaller, 0, 5); num("fourIp", c.fourIp, 2, 6); num("fourOop", c.fourOop, 2, 6); num("jamBelow", c.jamBelow, 0, 1000);
  if (j.has("limp")) c.limpAll = j["limp"].boolean(true);
  c.pushFold = j["pushFold"].boolean(false);
  for (auto &x : j["payouts"].a) c.payouts.push_back(std::clamp(x.num(), 0.0, 1e9));
  for (auto &x : j["others"].a) c.others.push_back(float(std::clamp(x.num(), 0.0, 1e6)));
  if (!c.payouts.empty()) {
    c.rake = c.rakeCap = c.drop = c.dropFrom = 0;
    if (c.payouts.size() > size_t(n) + c.others.size()) c.payouts.resize(size_t(n) + c.others.size());
    if (size_t(n) + c.others.size() > 24) throw std::runtime_error("Für ICM sind höchstens 24 Stacks möglich.");
  }
  if (c.pushFold) { c.rake = c.drop = 0; }
  return c;
}

std::string App::pending() { return "{\"pending\":true}"; }

std::shared_ptr<const Preflop> App::preflop(const PfConfig &c) {
  const std::string id = idOf(c.key());
  std::lock_guard<std::mutex> g(pfMx_);
  auto keep = [&](std::shared_ptr<const Preflop> p) {
    pfOpen_[id] = {p, ++pfClock_};
    while (pfOpen_.size() > 5) { auto old = pfOpen_.begin(); for (auto it = pfOpen_.begin(); it != pfOpen_.end(); ++it) if (it->second.second < old->second.second) old = it; pfOpen_.erase(old); }
    return p;
  };
  if (auto it = pfOpen_.find(id); it != pfOpen_.end()) { it->second.second = ++pfClock_; return it->second.first; }
  if (pfRun_) { if (pfKey_ == id) return nullptr; pfStop_ = true; }
  if (pfTh_.joinable()) pfTh_.join();
  if (auto it = pfOpen_.find(id); it != pfOpen_.end()) return it->second.first;
  if (book_.has(c)) { Pool one(1); return keep(book_.get(c, one)); }
  pfStop_ = false; pfRun_ = true; pfDone_ = 0; pfTotal_ = c.iterations; pfError_.clear(); pfKey_ = id;
  const int th = threads();
  pfTh_ = std::thread([this, c, th] {
    try { Pool pool(th); book_.get(c, pool, [this](int d, int t) { pfDone_ = d; pfTotal_ = t; return !pfStop_; }); }
    catch (const std::exception &e) { if (!pfStop_) { std::lock_guard<std::mutex> g2(pfMx_); pfError_ = e.what(); } }
    pfRun_ = false;
  });
  return nullptr;
}

std::string App::preflopStatus() {
  JsonOut o; o.obj().kv("running", bool(pfRun_)).kv("done", int(pfDone_)).kv("total", int(pfTotal_));
  if (!pfRun_) { std::lock_guard<std::mutex> g(pfMx_); if (!pfError_.empty()) o.kv("error", pfError_); }
  o.end(); return o.s;
}

static std::vector<int> pathOf(const std::string &s) { std::vector<int> v; size_t i = 0; while (i < s.size()) { size_t e = s.find('.', i); if (e == std::string::npos) e = s.size(); if (e > i) v.push_back(std::atoi(s.substr(i, e - i).c_str())); i = e + 1; } return v; }

// ---- Üben ----------------------------------------------------------------------
std::string App::practiceNext(const HttpRequest &q) {
  const std::string skip = q.q("nicht");
  auto cards = store_.dueCards(12, q.q("group"));
  if (cards.size() > 1) cards.erase(std::remove_if(cards.begin(), cards.end(), [&](auto &c) { return std::to_string(c.id) == skip; }), cards.end());
  for (auto &c : cards) {
    Hand h; std::string review; bool star;
    if (!store_.hand(c.hand, h, review, star)) continue;
    const Json j = Json::parse(review);
    for (auto &d : j["decisions"].a) {
      if (d["i"].integer(-1) != c.idx) continue;
      JsonOut o; o.obj().kv("id", c.id).kv("handId", c.hand).kv("index", c.idx).kv("reps", c.reps).kv("lapses", c.lapses).kv("star", star).key("hand").raw(handJson(h));
      o.key("decision").obj().kv("street", d["street"].integer()).kv("spot", d["spot"].str()).kv("group", d["group"].str()).kv("pot", d["pot"].num()).kv("call", d["call"].num()).kv("put", d["put"].num()).kv("stack", d["stack"].num()).kv("ip", d["ip"].boolean());
      if (d.has("madeName")) o.kv("madeName", d["madeName"].str()).kv("drawName", d["drawName"].str());
      o.key("options").arr(); for (auto &x : d["options"].a) o.obj().kv("kind", x["kind"].str()).kv("to", x["to"].num()).kv("allin", x["allin"].boolean()).end();
      o.endArr().end().end();
      return o.s;
    }
  }
  return "{\"none\":true}";
}

std::string App::practiceAnswer(const Json &j) {
  Hand h; std::string review; bool star; const int64_t hand = int64_t(j["hand"].num()); const int idx = j["index"].integer(-1), pick = j["option"].integer(-1);
  if (!store_.hand(hand, h, review, star)) throw std::runtime_error("Diese Hand gibt es nicht mehr.");
  const Json rv = Json::parse(review);
  for (auto &x : rv["decisions"].a) {
    if (x["i"].integer(-1) != idx) continue;
    if (pick < 0 || size_t(pick) >= x["options"].size()) throw std::runtime_error("Diese Aktion gibt es nicht.");
    Decision d; d.index = idx; d.street = x["street"].integer(); d.pot = float(x["pot"].num()); d.toCall = float(x["call"].num()); d.put = float(x["put"].num()); d.stack = float(x["stack"].num());
    d.spot = x["spot"].str(); d.group = x["group"].str(); d.villain = x["villain"].str(); d.players = x["players"].integer(2); d.ip = x["ip"].boolean(); d.quality = x["quality"].integer(1); d.equity = float(x["eq"].num(-1)); d.made = x["made"].integer(-1); d.draw = x["draw"].integer(0);
    for (auto &y : x["options"].a) { Option o; const std::string k = y["kind"].str(); o.act.kind = k == "fold" ? ActKind::Fold : k == "check" ? ActKind::Check : k == "call" ? ActKind::Call : k == "bet" ? ActKind::Bet : ActKind::Raise; o.act.to = float(y["to"].num()); o.act.allin = y["allin"].boolean(); o.ev = float(y["ev"].num()); o.freq = float(y["f"].num()); d.options.push_back(o); }
    d.playedAt = pick; d.options[size_t(pick)].played = true; judge(d);
    const int64_t id = int64_t(j["id"].num());
    if (id) store_.answerCard(id, d.verdict == RIGHT ? 2 : d.verdict == CLOSE ? 1 : 0);
    store_.noteAnswer("fehler", d.group, d.spot, d.loss, d.pot, int(d.verdict), std::to_string(hand));
    JsonOut o; o.obj().key("decision"); decisionJson(o, d); o.kv("was", x["played"].integer(-1)).end();
    return o.s;
  }
  throw std::runtime_error("Diese Entscheidung gibt es nicht mehr.");
}

// Ranges aller Entscheidungen einer Hand. Rechnet die Hand mit denselben
// Einstellungen noch einmal, damit die Zahlen zur gespeicherten Bewertung passen.
const App::HandView &App::handView(int64_t id) {
  auto it = ranges_.find(id);
  if (it != ranges_.end()) return it->second;
  Hand h; std::string review; bool star;
  if (!store_.hand(id, h, review, star)) throw std::runtime_error("Diese Hand gibt es nicht.");
  // Eine Hand kann mehrmals gerechnet werden: am Ende zählt die Rechnung, die auch in der Bewertung steht
  HandView all; ReviewHook hook; std::map<std::pair<int, int>, std::pair<std::string, std::string>> made;
  const std::string me = h.hero >= 0 ? h.players[h.hero].pos : "";
  hook.pre = [&](const Decision &d, const PreView &v) { all.ranges[d.index] = preflopRanges(v, me); };
  hook.post = [&](const Decision &d, const Quick &Q, int node, int hero, const std::vector<std::string> &names) {
    auto &to = made[{d.index, d.pass}]; to.first = quickRanges(Q, node, hero, names);
    if (Q.n != 2) return;
    SpotConfig c; const QuickConfig &q = Q.cfg;
    c.name = me + " gegen " + d.villain + ", " + d.spot; c.board.clear(); for (int x : q.board) c.board += cardStr(x);
    for (int p = 0; p < 2; p++) { Range r = q.range[size_t(p)]; float top = 0; for (float x : r.w) top = std::max(top, x); if (top > 0) for (float &x : r.w) x /= top; c.range[p] = formatRange(r); }
    c.pot = q.pot; c.stack = std::min(q.rem[0], q.rem[1]); c.rake = q.rake; c.rakeCap = q.rakeCap;
    // Wirklich gespielte erste Einsätze dieser Straße in Prozent vom Pot
    const int s = Q.street; double in[2] = {}; int bets = 0;
    for (size_t k = 0; k < q.path.size(); k++) {
      const Act &a = q.path[k]; const int p = q.pathPlayer[k]; if (p < 0 || p > 1) break;
      if (a.kind == ActKind::Bet && !a.allin) { char b[24]; std::snprintf(b, sizeof b, "%.0f", double(a.to) / q.pot * 100); c.size[s][p][0] = b; }
      else if (a.kind == ActKind::Raise && !a.allin && bets == 1 && in[1 - p] > 0) { char b[24]; std::snprintf(b, sizeof b, "%.1fx", double(a.to) / in[1 - p]); c.size[s][p][1] = b; }
      if (a.kind == ActKind::Bet || a.kind == ActKind::Raise) bets++;
      if (a.kind != ActKind::Fold && a.kind != ActKind::Check) in[p] = a.kind == ActKind::Call ? in[1 - p] : double(a.to);
    }
    std::string way; int nd = node; for (; nd > 0; nd = Q.tree[nd].parent) { const Act &a = Q.tree[nd].act; way = actionName(a.kind) + std::string(way.empty() ? "" : ".") + way; }
    JsonOut o; o.obj().key("config"); c.toJson(o); o.kv("hero", hero).kv("street", s + 1).kv("way", way).end(); to.second = o.s;
  };
  Pool pool(threads());
  const HandReview done = reviewHand(h, book_, pool, store_.reviewSettings(), {}, &hook);
  for (auto &d : done.decisions) if (const auto x = made.find({d.index, d.pass}); d.street && x != made.end()) { all.ranges[d.index] = x->second.first; if (!x->second.second.empty()) all.spot[d.index] = x->second.second; }
  if (rangeOrder_.size() >= 8) { ranges_.erase(rangeOrder_.front()); rangeOrder_.erase(rangeOrder_.begin()); }
  rangeOrder_.push_back(id);
  return ranges_[id] = std::move(all);
}
std::string App::handRanges(int64_t id, int index) {
  std::lock_guard<std::mutex> g(rangeMx_);
  const auto &m = handView(id).ranges; const auto x = m.find(index);
  if (x == m.end()) throw std::runtime_error("Zu dieser Entscheidung gibt es keine Ranges.");
  return x->second;
}
std::string App::handSpot(int64_t id, int index) {
  std::lock_guard<std::mutex> g(rangeMx_);
  const auto &m = handView(id).spot; const auto x = m.find(index);
  if (x == m.end()) throw std::runtime_error("Der genaue Solver rechnet nur mit zwei Spielern nach dem Flop.");
  return x->second;
}

// ---- Solver --------------------------------------------------------------------
std::shared_ptr<Spot> App::spot() { std::lock_guard<std::mutex> g(spotMx_); if (!spot_) throw std::runtime_error("Es ist kein Spot offen."); return spot_; }

std::string App::spotFile(const std::string &name) const {
  std::string n = name; while (!n.empty() && n.back() == ' ') n.pop_back(); while (!n.empty() && n.front() == ' ') n.erase(0, 1);
  if (n.empty() || n.size() > 120) throw std::runtime_error("Bitte einen Namen mit 1 bis 120 Zeichen angeben.");
  return data_ + "/loesungen/" + idOf(n) + ".spot";
}
std::string App::spotFiles() {
  JsonOut o; o.arr();
  for (auto &name : listFiles(data_ + "/loesungen", ".spot")) {
    const std::string f = data_ + "/loesungen/" + name; Json i; if (!Spot::readInfo(f, i)) continue;
    std::error_code ec; const auto size = std::filesystem::file_size(toPath(f), ec);
    const Json &c = i["config"];
    o.obj().kv("name", c["name"].str()).kv("board", c["board"].str()).kv("pot", c["pot"].num()).kv("stack", c["stack"].num()).kv("time", int64_t(i["time"].num())).kv("expl", i["expl"].num(-1), 3).kv("iter", i["iter"].integer()).kv("size", ec ? uint64_t(0) : uint64_t(size)).end();
  }
  o.endArr(); return o.s;
}

static std::vector<int> cardsOf(const std::string &s, size_t most, const char *what) {
  auto v = parseCards(s); if (v.size() > most) throw std::runtime_error(std::string(what) + ": zu viele Karten."); return v;
}

std::string App::equity(const Json &j) {
  std::vector<Range> r; for (auto &x : j["ranges"].a) { r.push_back(parseRange(x.str())); if (r.back().empty()) throw std::runtime_error("Range " + std::to_string(r.size()) + " ist leer."); }
  if (r.size() < 2 || r.size() > 9) throw std::runtime_error("Bitte zwei bis neun Ranges angeben.");
  const auto board = cardsOf(j["board"].str(), 5, "Board"), dead = cardsOf(j["dead"].str(), 20, "Tote Karten");
  if (board.size() == 1 || board.size() == 2) throw std::runtime_error("Ein Board hat 0, 3, 4 oder 5 Karten.");
  uint64_t used = 0; for (auto *v : {&board, &dead}) for (int c : *v) { if (used & cardBit(c)) throw std::runtime_error("Die Karte " + cardStr(c) + " kommt doppelt vor."); used |= cardBit(c); }
  Pool pool(threads()); const double t0 = nowSeconds();
  const EquityResult e = rangeEquity(r, board, dead, pool, rng_.next());
  JsonOut o; o.obj().kv("exact", e.exact).kv("boards", e.boards).kv("error", e.error, 3).kv("seconds", nowSeconds() - t0, 3).key("sides").arr();
  for (size_t k = 0; k < e.side.size(); k++) {
    const auto &s = e.side[k]; std::array<double, NCLASS> a{}, w{};
    for (int c = 0; c < NCOMBO; c++) if (c < int(s.hand.size()) && s.hand[size_t(c)] >= 0 && r[k].w[size_t(c)] > 0) { a[COMBO.cls[c]] += double(s.hand[size_t(c)]) * r[k].w[size_t(c)]; w[COMBO.cls[c]] += r[k].w[size_t(c)]; }
    o.obj().kv("equity", s.equity, 6).kv("win", s.win, 6).kv("tie", s.tie, 6).kv("combos", r[k].combos()).key("cls").arr();
    for (int c = 0; c < NCLASS; c++) if (w[size_t(c)] > 0) o.val(a[size_t(c)] / w[size_t(c)], 4); else o.null();
    o.endArr();
    if (board.size() >= 3) { // was die Range auf dem Board getroffen hat
      std::vector<double> made(M_COUNT, 0.0), draw(D_COUNT, 0.0); double all = 0;
      for (int c = 0; c < NCOMBO; c++) { const double x = r[k].w[size_t(c)]; if (x <= 0 || ((cardBit(COMBO.c1[c]) | cardBit(COMBO.c2[c])) & used)) continue; const HandKind q = classify(board, COMBO.c1[c], COMBO.c2[c]); made[q.made] += x; draw[q.draw] += x; all += x; }
      if (all > 0) { for (double &x : made) x /= all; for (double &x : draw) x /= all; o.list("made", made, 4).list("draw", draw, 4); }
    }
    o.end();
  }
  o.endArr().end(); return o.s;
}

// ---- Alle Funktionen der Oberfläche --------------------------------------------
void App::routes() {
  auto G = [&](const char *p, Fn f) { get_[p] = std::move(f); };
  auto P = [&](const char *p, Fn f) { post_[p] = std::move(f); };
  using Q = const HttpRequest &; using J = const Json &;

  G("ping", [](Q, J) { return std::string("{\"app\":\"pokersolver\"}"); });
  G("info", [this](Q, J) { return info(); });
  P("quit", [this](Q, J) { quit_ = true; return OK; });
  P("menu", [this](Q, J j) {
    const std::string icon = data_ + "/symbol.svg"; std::string svg;
    if (const Asset *a = findAsset("icon.svg")) svg.assign(a->data, a->size);
    if (j["on"].boolean()) writeFile(icon, svg);
    setMenuEntry(j["on"].boolean(), icon); return OK;
  });
  G("settings", [this](Q, J) {
    const ReviewSettings r = store_.reviewSettings();
    JsonOut o; o.obj().key("review").obj().kv("rake", 100.0 * r.rake, 4).kv("cap", r.rakeCap, 4).kv("dropFrom", r.dropFrom, 4).kv("drop", r.drop, 4).kv("open", r.open, 4).kv("openSb", r.openSb, 4).end().key("ui").raw(store_.setting("ui", "{}")).kv("auto", store_.setting("auto", "1") == "1").kv("threads", std::atoi(store_.setting("threads", "0").c_str())).kv("folder", store_.setting("folder")).end();
    return o.s;
  });
  P("settings", [this](Q, J j) {
    if (j.has("review")) {
      const Json &r = j["review"]; JsonOut o; o.obj(); for (const char *k : {"rake", "cap", "dropFrom", "drop", "open", "openSb"}) if (r[k].type == Json::Num) o.kv(k, r[k].num(), 8); o.end();
      store_.setSetting("review", o.s);
      std::lock_guard<std::mutex> g(rangeMx_); ranges_.clear(); rangeOrder_.clear();
    }
    if (j.has("ui")) { JsonOut o; o.obj(); for (auto &x : j["ui"].o) { std::string k; for (char c : x.first) if (std::isalnum(uint8_t(c))) k += c; if (k.empty() || k.size() > 40) continue; if (x.second.type == Json::Num) o.kv(k.c_str(), x.second.num(), 9); else if (x.second.type == Json::Bool) o.kv(k.c_str(), x.second.b); else if (x.second.type == Json::Str && x.second.s.size() < 4000) o.kv(k.c_str(), x.second.s); } o.end(); store_.setSetting("ui", o.s); }
    if (j.has("auto")) store_.setSetting("auto", j["auto"].boolean() ? "1" : "0");
    if (j.has("threads")) store_.setSetting("threads", std::to_string(std::clamp(j["threads"].integer(), 0, 256)));
    return OK;
  });

  // Hände
  G("overview", [this](Q, J) { return store_.overview(); });
  G("filters", [this](Q, J) { return store_.filters(); });
  G("hands", [this](Q q, J) { return store_.hands(q); });
  G("stats", [this](Q q, J) { return store_.stats(q); });
  G("graph", [this](Q q, J) { return store_.graph(q); });
  G("leaks", [this](Q q, J) { return store_.leaks(q); });
  G("hand", [this](Q q, J) {
    Hand h; std::string review; bool star; const int64_t id = std::atoll(q.q("id").c_str());
    if (!store_.hand(id, h, review, star)) throw std::runtime_error("Diese Hand gibt es nicht.");
    JsonOut o; o.obj().kv("id", id).kv("star", star).key("hand").raw(handJson(h)).key("review").raw(review).end(); return o.s;
  });
  G("hand/raw", [this](Q q, J) { return store_.raw(std::atoll(q.q("id").c_str())); });
  G("hand/ranges", [this](Q q, J) { return handRanges(std::atoll(q.q("id").c_str()), std::atoi(q.q("i").c_str())); });
  G("hand/spot", [this](Q q, J) { return handSpot(std::atoll(q.q("id").c_str()), std::atoi(q.q("i").c_str())); });
  P("hand/star", [this](Q, J j) { store_.star(int64_t(j["id"].num()), j["on"].boolean()); return OK; });
  P("hands/delete", [this](Q q, J) { const bool on = analyzer_.running(); analyzer_.stop(); store_.removeHands(q); { std::lock_guard<std::mutex> g(rangeMx_); ranges_.clear(); rangeOrder_.clear(); } if (on) startAnalysis(); return OK; });
  P("import", [this](Q q, J) { return importData(q.q("name"), q.body); });
  P("import/folder", [this](Q, J j) { return importFolder(need(j, "path", "Der Ordner")); });
  G("analyze", [this](Q, J) { return analyzer_.status(); });
  P("analyze/start", [this](Q, J) { store_.setSetting("auto", "1"); startAnalysis(); return OK; });
  P("analyze/stop", [this](Q, J) { store_.setSetting("auto", "0"); analyzer_.stop(); return OK; });
  P("analyze/reset", [this](Q, J j) { analyzer_.stop(); store_.resetReviews(j["all"].boolean(true)); { std::lock_guard<std::mutex> g(rangeMx_); ranges_.clear(); rangeOrder_.clear(); } startAnalysis(); return OK; });

  // Üben
  G("practice", [this](Q, J) { return store_.practice(); });
  G("practice/next", [this](Q q, J) { return practiceNext(q); });
  P("practice/answer", [this](Q, J j) { return practiceAnswer(j); });
  // Antworten, die die Oberfläche selbst bewertet: gemalte Ranges und Spiel gegen die offene Lösung
  P("practice/note", [this](Q, J j) {
    const std::string k = j["kind"].str(), g = j["group"].str(), s = j["spot"].str(); if ((k != "ranges" && k != "loesung") || g.size() > 120 || s.size() > 200) throw std::runtime_error("Unbekannte Übung.");
    store_.noteAnswer(k, g, s, std::clamp(j["loss"].num(), 0.0, 1e4), std::clamp(j["pot"].num(), 0.0, 1e5), std::clamp(j["verdict"].integer(3), 0, 3), ""); return OK;
  });
  P("play/start", [this](Q, J j) {
    const PlayConfig c = PlayConfig::fromJson(j);
    const ReviewSettings set = store_.reviewSettings();
    auto p = preflop(PreflopBook::standard(c.players, c.depth, set)); if (!p) return pending();
    uint64_t seed; { std::lock_guard<std::mutex> g(playMx_); seed = rng_.next(); }
    auto x = std::make_shared<Play>(c, p, set, seed); const std::string id = hex(seed);
    { std::lock_guard<std::mutex> g(playMx_); plays_[id] = x; playOrder_.push_back(id); while (playOrder_.size() > 4) { plays_.erase(playOrder_.front()); playOrder_.erase(playOrder_.begin()); } }
    return "{\"id\":\"" + id + "\",\"state\":" + x->state() + "}";
  });
  P("play/act", [this](Q, J j) {
    std::shared_ptr<Play> p; { std::lock_guard<std::mutex> g(playMx_); auto it = plays_.find(j["id"].str()); if (it != plays_.end()) p = it->second; }
    if (!p) throw std::runtime_error("Diese Übungshand ist nicht mehr offen.");
    std::lock_guard<std::mutex> g(playMx_);
    const Decision &d = p->act(j["option"].integer(-1));
    store_.noteAnswer("spiel", d.group, d.spot, d.loss, d.pot, int(d.verdict), "");
    return p->state();
  });
  G("play/ranges", [this](Q q, J) { std::lock_guard<std::mutex> g(playMx_); auto it = plays_.find(q.q("id")); if (it == plays_.end()) throw std::runtime_error("Diese Übungshand ist nicht mehr offen."); return it->second->ranges(std::atoi(q.q("i").c_str())); });
  P("quiz/next", [this](Q, J j) {
    const int n = std::clamp(j["players"].integer(6), 2, PF_MAXP); const float depth = float(std::clamp(j["depth"].num(100), 5.0, 300.0));
    auto p = preflop(PreflopBook::standard(n, depth, store_.reviewSettings())); if (!p) return pending();
    std::vector<std::string> pos; for (auto &x : j["pos"].a) pos.push_back(x.str());
    Quiz z; { std::lock_guard<std::mutex> g(playMx_); if (!pickQuiz(*p, pos, j["situation"].integer(-1), rng_, z)) throw std::runtime_error("Zu dieser Auswahl gibt es keine Fragen."); }
    const PfNode &x = p->t[z.node]; JsonOut o; o.obj().kv("combo", z.combo).kv("n", n).kv("player", int(x.player)).kv("depth", depth);
    o.key("cards").arr().val(cardStr(COMBO.c1[z.combo])).val(cardStr(COMBO.c2[z.combo])).endArr();
    o.key("path").arr(); for (int a : z.path) o.val(a); o.endArr().key("line").arr();
    { int nd = 0; for (int a : z.path) { const PfNode &y = p->t[nd]; const Act &k = p->t[y.first + a].act; o.obj().kv("pos", p->pos(y.player)).kv("kind", actionName(k.kind)).kv("to", k.to).kv("allin", k.allin).end(); nd = y.first + a; } }
    o.endArr().key("players").arr(); for (int i = 0; i < n; i++) o.obj().kv("pos", p->pos(i)).kv("put", x.put[i]).kv("stack", p->cfg.stack[size_t(i)] - x.put[i]).kv("folded", bool(x.folded >> i & 1)).end();
    o.endArr().key("options").arr(); for (int a = 0; a < x.nAct; a++) { const Act &k = p->t[x.first + a].act; o.obj().kv("kind", actionName(k.kind)).kv("to", k.to).kv("allin", k.allin).end(); } o.endArr().end();
    return o.s;
  });
  P("quiz/answer", [this](Q, J j) {
    auto p = preflop(PreflopBook::standard(std::clamp(j["players"].integer(6), 2, PF_MAXP), float(std::clamp(j["depth"].num(100), 5.0, 300.0)), store_.reviewSettings())); if (!p) return pending();
    std::vector<int> path; for (auto &x : j["path"].a) path.push_back(x.integer());
    int node; const Decision d = quizDecision(*p, path, j["combo"].integer(-1), j["option"].integer(-1), node);
    store_.noteAnswer("preflop", d.group, d.spot, d.loss, d.pot, int(d.verdict), "");
    JsonOut o; o.obj().key("decision"); decisionJson(o, d); o.key("node").raw(preflopNodeJson(*p, node, path)).end(); return o.s;
  });

  // Solver
  P("spot/estimate", [](Q, J j) { return Spot(SpotConfig::fromJson(j["config"])).estimate(); });
  P("spot/start", [this](Q, J j) {
    std::lock_guard<std::mutex> g(spotMx_);
    if (spot_) spot_->stop();
    spot_.reset(); spotName_.clear();
    auto s = std::make_shared<Spot>(SpotConfig::fromJson(j["config"]));
    s->start(j["threads"].integer() > 0 ? std::min(j["threads"].integer(), cpuThreads()) : threads()); spot_ = s;
    return s->status();
  });
  P("spot/continue", [this](Q, J j) { auto s = spot(); s->stop(); s->cfg.target = std::clamp(j["target"].num(s->cfg.target), 0.01, 20.0); s->cfg.maxIter = std::clamp(j["maxIter"].integer(s->cfg.maxIter), 10, 100000); s->start(threads()); return s->status(); });
  P("spot/stop", [this](Q, J) { auto s = spot(); s->stop(); return s->status(); });
  P("spot/close", [this](Q, J) { std::lock_guard<std::mutex> g(spotMx_); if (spot_) spot_->stop(); spot_.reset(); spotName_.clear(); return OK; });
  G("spot/status", [this](Q, J) { std::shared_ptr<Spot> s; { std::lock_guard<std::mutex> g(spotMx_); s = spot_; } return s ? s->status() : std::string("{\"none\":true}"); });
  G("spot/config", [this](Q, J) { auto s = spot(); JsonOut o; s->cfg.toJson(o); return o.s; });
  G("spot/node", [this](Q q, J) { return spot()->node(q.q("path"), q.q("alle") == "1"); });
  G("spot/runouts", [this](Q q, J) { return spot()->runouts(q.q("path")); });
  P("spot/lock", [this](Q, J j) { auto s = spot(); s->lockNode(j); return s->status(); });
  P("spot/unlock", [this](Q, J j) { auto s = spot(); s->unlockNode(j["path"].str()); return s->status(); });
  G("spot/files", [this](Q, J) { return spotFiles(); });
  P("spot/save", [this](Q, J j) { auto s = spot(); const std::string name = need(j, "name", "Der Name"); const std::string f = spotFile(name); s->cfg.name = name; s->save(f); return OK; });
  P("spot/load", [this](Q, J j) {
    const std::string f = spotFile(need(j, "name", "Der Name"));
    std::lock_guard<std::mutex> g(spotMx_); if (spot_) spot_->stop(); spot_.reset();
    spot_ = std::shared_ptr<Spot>(Spot::load(f)); JsonOut o; o.obj().key("config"); spot_->cfg.toJson(o); o.key("status").raw(spot_->status()).end(); return o.s;
  });
  P("spot/delete", [this](Q, J j) { removeFile(spotFile(need(j, "name", "Der Name"))); return OK; });
  P("report/start", [this](Q, J j) {
    std::vector<FlopPick> flops;
    if (j["flops"].size()) { for (auto &x : j["flops"].a) { const auto c = parseCards(x.str()); if (c.size() != 3) throw std::runtime_error("Ein Flop hat drei Karten."); flops.push_back({{c[0], c[1], c[2]}, 1}); } }
    else flops = flopSubset(j["count"].integer(25));
    report_.start(SpotConfig::fromJson(j["config"]), flops, j["exact"].boolean(), threads()); return OK;
  });
  P("report/stop", [this](Q, J) { report_.stop(); return OK; });
  G("report/status", [this](Q q, J) { return report_.status(size_t(std::max(0, std::atoi(q.q("from", "0").c_str())))); });

  // Preflop
  P("preflop/open", [this](Q, J j) {
    const PfConfig c = preflopConfig(j["config"]); const std::string id = idOf(c.key()); auto p = preflop(c);
    JsonOut o; o.obj().kv("id", id).kv("ready", p != nullptr); if (p) o.kv("nodes", int(p->t.size())); o.end(); return o.s;
  });
  G("preflop/status", [this](Q, J) { return preflopStatus(); });
  P("preflop/stop", [this](Q, J) { pfStop_ = true; return OK; });
  G("preflop/node", [this](Q q, J) {
    std::shared_ptr<const Preflop> p; { std::lock_guard<std::mutex> g(pfMx_); auto it = pfOpen_.find(q.q("id")); if (it != pfOpen_.end()) { p = it->second.first; it->second.second = ++pfClock_; } }
    if (!p) throw std::runtime_error("Diese Preflop-Lösung ist nicht mehr offen.");
    const auto path = pathOf(q.q("path")); const int nd = preflopNode(*p, path); if (nd < 0) throw std::runtime_error("Diesen Weg gibt es nicht.");
    return preflopNodeJson(*p, nd, path);
  });
  P("icm", [](Q, J j) {
    std::vector<double> s, p; for (auto &x : j["stacks"].a) s.push_back(std::max(0.0, x.num())); for (auto &x : j["payouts"].a) p.push_back(std::max(0.0, x.num()));
    if (s.size() < 2 || s.size() > 24) throw std::runtime_error("Bitte 2 bis 24 Stacks angeben.");
    double sum = 0; for (double x : s) sum += x; if (sum <= 0) throw std::runtime_error("Die Stacks sind leer.");
    if (p.size() > s.size()) p.resize(s.size());
    const auto v = icmValues(s, p); double prize = 0; for (double x : p) prize += x;
    JsonOut o; o.obj().list("value", v, 7).kv("prize", prize, 9).key("chip").arr(); for (double x : s) o.val(prize * x / sum, 7); o.endArr();
    // Equity, ab der ein All-in gegen jeden anderen lohnt (ohne tote Chips)
    if (s.size() <= 10 && prize > 0) {
      o.key("need").arr();
      for (size_t a = 0; a < s.size(); a++) {
        o.arr();
        for (size_t b = 0; b < s.size(); b++) {
          double q = 0;
          if (a != b) { const double e = std::min(s[a], s[b]); auto w = s, l = s; w[a] += e; w[b] -= e; l[a] -= e; l[b] += e; const double up = icmValues(w, p)[a] - v[a], down = v[a] - icmValues(l, p)[a]; q = up + down > 0 ? down / (up + down) : 0.5; }
          o.val(q, 4);
        }
        o.endArr();
      }
      o.endArr();
    }
    o.end(); return o.s;
  });

  // Werkzeuge
  P("equity", [this](Q, J j) { return equity(j); });
  P("range/parse", [](Q, J j) {
    const Range r = parseRange(j["text"].str()); const auto c = r.classes(); bool suits = false;
    for (int i = 0; i < NCOMBO; i++) suits |= std::fabs(r.w[size_t(i)] - c[COMBO.cls[i]]) > 0.004f;
    JsonOut o; o.obj().list("cls", c, 3).kv("combos", r.combos(), 6).kv("suits", suits); if (suits) o.list("w", r.w, 3); o.end(); return o.s;
  });
  P("range/format", [](Q, J j) {
    Range r; if (j["w"].size() == size_t(NCOMBO)) { for (int i = 0; i < NCOMBO; i++) r.w[size_t(i)] = float(std::clamp(j["w"][size_t(i)].num(), 0.0, 1.0)); }
    else if (j["cls"].size() == size_t(NCLASS)) { float c[NCLASS]; for (int i = 0; i < NCLASS; i++) c[i] = float(std::clamp(j["cls"][size_t(i)].num(), 0.0, 1.0)); r = Range::fromClasses(c); }
    else throw std::runtime_error("Range unvollständig.");
    JsonOut o; o.obj().kv("text", formatRange(r)).kv("combos", r.combos(), 6).end(); return o.s;
  });
  G("range/order", [](Q, J) { JsonOut o; o.arr(); for (uint8_t c : strengthOrder()) o.val(int(c)); o.endArr(); return o.s; });
  G("items", [this](Q q, J) { return store_.items(q.q("kind")); });
  P("items/save", [this](Q, J j) { const std::string k = need(j, "kind", "Die Art"), n = need(j, "name", "Der Name"); if (n.size() > 120 || j["data"].str().size() > 200000) throw std::runtime_error("Der Eintrag ist zu lang."); store_.saveItem(k, n, j["data"].str()); return OK; });
  P("items/delete", [this](Q, J j) { store_.removeItem(need(j, "kind", "Die Art"), need(j, "name", "Der Name")); return OK; });
}

} // namespace ps
