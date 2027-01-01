#include "store.hpp"
#include "../third_party/sqlite/sqlite3.h"
#include "platform.hpp"

namespace ps {

// ---- SQLite ------------------------------------------------------------------
Db::Db(const std::string &file) {
  if (sqlite3_open_v2(file.c_str(), &db_, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_FULLMUTEX, nullptr) != SQLITE_OK) {
    std::string m = db_ ? sqlite3_errmsg(db_) : "kein Speicher"; sqlite3_close(db_);
    throw std::runtime_error("Die Datenbank lässt sich nicht öffnen: " + m);
  }
  sqlite3_busy_timeout(db_, 5000);
}
Db::~Db() { sqlite3_close(db_); }
void Db::exec(const char *sql) {
  char *e = nullptr;
  if (sqlite3_exec(db_, sql, nullptr, nullptr, &e) != SQLITE_OK) { std::string m = e ? e : "?"; sqlite3_free(e); throw std::runtime_error("Datenbank: " + m); }
}
int64_t Db::lastId() const { return sqlite3_last_insert_rowid(db_); }
int Db::changes() const { return sqlite3_changes(db_); }
Db::Stmt::Stmt(Db &d, const std::string &sql) : db_(d.db_) {
  if (sqlite3_prepare_v2(db_, sql.c_str(), int(sql.size()), &s_, nullptr) != SQLITE_OK) throw std::runtime_error(std::string("Datenbank: ") + sqlite3_errmsg(db_));
}
Db::Stmt::~Stmt() { sqlite3_finalize(s_); }
Db::Stmt &Db::Stmt::b(int64_t v) { sqlite3_bind_int64(s_, ++n_, v); return *this; }
Db::Stmt &Db::Stmt::b(double v) { sqlite3_bind_double(s_, ++n_, v); return *this; }
Db::Stmt &Db::Stmt::b(const std::string &v) { sqlite3_bind_text(s_, ++n_, v.data(), int(v.size()), SQLITE_TRANSIENT); return *this; }
bool Db::Stmt::row() {
  const int r = sqlite3_step(s_);
  if (r == SQLITE_ROW) return true;
  if (r == SQLITE_DONE) return false;
  throw std::runtime_error(std::string("Datenbank: ") + sqlite3_errmsg(db_));
}
void Db::Stmt::reset() { sqlite3_reset(s_); sqlite3_clear_bindings(s_); n_ = 0; }
int64_t Db::Stmt::i(int c) const { return sqlite3_column_int64(s_, c); }
double Db::Stmt::d(int c) const { return sqlite3_column_double(s_, c); }
bool Db::Stmt::null(int c) const { return sqlite3_column_type(s_, c) == SQLITE_NULL; }
std::string Db::Stmt::s(int c) const { auto p = sqlite3_column_text(s_, c); return p ? std::string(reinterpret_cast<const char *>(p), size_t(sqlite3_column_bytes(s_, c))) : ""; }

namespace { struct Tx { Db &d; bool ok = false; explicit Tx(Db &x) : d(x) { d.exec("BEGIN IMMEDIATE"); } void commit() { d.exec("COMMIT"); ok = true; } ~Tx() { if (!ok) try { d.exec("ROLLBACK"); } catch (...) {} } }; }
#define LOCK std::lock_guard<std::recursive_mutex> lock_(mx_)

Store::Store(const std::string &file) : db_(file) {
  db_.exec("PRAGMA journal_mode=WAL; PRAGMA synchronous=NORMAL; PRAGMA temp_store=MEMORY; PRAGMA cache_size=-32000;");
  db_.exec(R"(
CREATE TABLE IF NOT EXISTS settings(key TEXT PRIMARY KEY, value TEXT) WITHOUT ROWID;
CREATE TABLE IF NOT EXISTS hands(
  id INTEGER PRIMARY KEY, room TEXT, hid TEXT, time INTEGER, stakes TEXT, cur TEXT, bb REAL, tourn INTEGER, players INTEGER, pos TEXT, cards TEXT, cls INTEGER, board TEXT,
  net REAL, ev REAL, rake REAL, flags INTEGER, last INTEGER, pot REAL, grp TEXT, state INTEGER DEFAULT 0, loss REAL DEFAULT 0, worst REAL DEFAULT 0, nerr INTEGER DEFAULT 0, note TEXT, review TEXT, star INTEGER DEFAULT 0, raw TEXT,
  UNIQUE(room, hid));
CREATE INDEX IF NOT EXISTS hands_time ON hands(time);
CREATE INDEX IF NOT EXISTS hands_state ON hands(state, grp);
CREATE TABLE IF NOT EXISTS decisions(
  hand INTEGER, idx INTEGER, street INTEGER, grp TEXT, spot TEXT, played INTEGER, best INTEGER, loss REAL, pot REAL, verdict INTEGER, quality INTEGER, players INTEGER, ip INTEGER, sf REAL, sc REAL, sr REAL,
  PRIMARY KEY(hand, idx)) WITHOUT ROWID;
CREATE INDEX IF NOT EXISTS dec_grp ON decisions(grp, spot);
CREATE TABLE IF NOT EXISTS cards(id INTEGER PRIMARY KEY, hand INTEGER, idx INTEGER, grp TEXT, spot TEXT, loss REAL, due INTEGER, ease REAL DEFAULT 2.3, interval INTEGER DEFAULT 0, reps INTEGER DEFAULT 0, lapses INTEGER DEFAULT 0, last INTEGER, UNIQUE(hand, idx));
CREATE INDEX IF NOT EXISTS cards_due ON cards(due);
CREATE TABLE IF NOT EXISTS answers(id INTEGER PRIMARY KEY, time INTEGER, kind TEXT, grp TEXT, spot TEXT, loss REAL, pot REAL, verdict INTEGER, hand TEXT);
CREATE TABLE IF NOT EXISTS items(kind TEXT, name TEXT, time INTEGER, data TEXT, PRIMARY KEY(kind, name)) WITHOUT ROWID;
CREATE TABLE IF NOT EXISTS imports(id INTEGER PRIMARY KEY, time INTEGER, name TEXT, added INTEGER, known INTEGER, skipped INTEGER);
)");
  Db::Stmt s(db_, "SELECT 1 FROM pragma_table_info('hands') WHERE name='rake'");
  if (!s.row()) db_.exec("ALTER TABLE hands ADD COLUMN rake REAL");
}

std::string Store::setting(const std::string &k, const std::string &def) { LOCK; Db::Stmt s(db_, "SELECT value FROM settings WHERE key=?"); s.b(k); return s.row() ? s.s(0) : def; }
void Store::setSetting(const std::string &k, const std::string &v) { LOCK; Db::Stmt s(db_, "INSERT INTO settings VALUES(?,?) ON CONFLICT(key) DO UPDATE SET value=excluded.value"); s.b(k).b(v); s.run(); }

ReviewSettings Store::reviewSettings() {
  ReviewSettings r;
  try {
    Json j = Json::parse(setting("review", "{}"));
    r.rake = float(std::clamp(j["rake"].num(5), 0.0, 20.0) / 100); r.rakeCap = float(std::max(0.0, j["cap"].num(0)));
    r.dropFrom = float(std::max(0.0, j["dropFrom"].num(30))); r.drop = float(std::max(0.0, j["drop"].num(1)));
    r.open = float(std::clamp(j["open"].num(2.5), 2.0, 6.0)); r.openSb = float(std::clamp(j["openSb"].num(3), 2.0, 6.0));
  } catch (const std::exception &) {}
  return r;
}

// ---- Import ------------------------------------------------------------------
// Hände mit denselben Preflop-Lösungen gehören zusammen
std::string groupKey(const Hand &h) {
  const auto v = preflopConfigsFor(h, ReviewSettings{});
  if (v.empty()) return "-";
  std::vector<float> depth; for (auto &c : v) depth.push_back(c.stack[0]);
  std::sort(depth.begin(), depth.end());
  char b[80]; std::snprintf(b, sizeof b, "%d/%g/%g/%d", v[0].n, double(v[0].ante), double(v[0].sb), int(h.tournament));
  std::string k = b; for (float d : depth) { std::snprintf(b, sizeof b, "/%g", double(d)); k += b; }
  return k;
}
static std::string trimNum(double v) { char b[32]; std::snprintf(b, sizeof b, "%.10g", v); return b; }

Store::ImportResult Store::import(const std::string &text) {
  ImportResult r; ParseStats st;
  struct Row { Hand h; HandReview f; std::string grp; };
  std::vector<Row> rows;
  auto flush = [&] {
    if (rows.empty()) return;
    LOCK; Tx tx(db_);
    Db::Stmt s(db_, "INSERT OR IGNORE INTO hands(room,hid,time,stakes,cur,bb,tourn,players,pos,cards,cls,board,net,ev,rake,flags,last,pot,grp,state,note,raw) VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)");
    for (auto &x : rows) {
      const Hand &h = x.h; const HPlayer &p = h.players[h.hero];
      std::string board; for (int c : h.board) board += cardStr(c);
      const std::string stakes = h.tournament ? "Turnier" : trimNum(h.sb) + "/" + trimNum(h.bb);
      const bool usable = x.grp != "-" && p.cards[0] >= 0;
      s.b(h.room).b(h.id).b(h.time).b(stakes).b(h.currency).b(h.bb).b(int(h.tournament)).b(int(h.players.size())).b(p.pos).b(p.cards[0] >= 0 ? cardStr(p.cards[0]) + cardStr(p.cards[1]) : "").b(p.cards[0] >= 0 ? classOf(p.cards[0], p.cards[1]) : -1).b(board)
          .b(x.f.net).b(x.f.evNet).b(rakePaid(h)).b(x.f.flags).b(x.f.lastStreet).b(h.pot / h.bb).b(x.grp).b(usable ? 0 : 2).b(usable ? "" : "Nicht bewertbar").b(h.raw);
      s.run();
      if (db_.changes()) r.added++; else r.known++;
    }
    tx.commit(); rows.clear();
  };
  parseHands(text, st, [&](Hand &&h) {
    if (h.hero < 0) { r.noHero++; return; }
    Row x; basicFacts(h, x.f); x.grp = groupKey(h); x.h = std::move(h);
    rows.push_back(std::move(x));
    if (rows.size() >= 500) flush();
  });
  flush();
  r.skipped = st.skipped; r.broken = st.broken; r.rooms = st.rooms; r.reasons = st.reasons;
  return r;
}
void Store::noteImport(const std::string &name, const ImportResult &r) { LOCK; Db::Stmt s(db_, "INSERT INTO imports(time,name,added,known,skipped) VALUES(?,?,?,?,?)"); s.b(unixTime()).b(name).b(r.added).b(r.known).b(r.skipped + r.noHero); s.run(); }

// ---- Filter ------------------------------------------------------------------
// Alle Werte werden gebunden, nichts aus der Adresse landet direkt im SQL.
Store::Where Store::where(const HttpRequest &q) {
  Where w; w.sql = " WHERE 1";
  auto num = [&](const char *key, const char *sql) { std::string v = q.q(key); if (v.empty()) return; w.sql += std::string(" AND ") + sql; w.args.push_back({0, v}); };
  auto txt = [&](const char *key, const char *sql) { std::string v = q.q(key); if (v.empty()) return; w.sql += std::string(" AND ") + sql; w.args.push_back({1, v}); };
  num("id", "h.id = ?"); num("from", "h.time >= ?"); num("to", "h.time < ?"); num("tourn", "h.tourn = ?"); num("players", "h.players = ?"); num("last", "h.last >= ?");
  num("flags", "(h.flags & ?1x) = ?1x"); num("minloss", "h.worst >= ?");
  // Mehrfach benutzte Parameter ausschreiben
  size_t at; while ((at = w.sql.find("(h.flags & ?1x) = ?1x")) != std::string::npos) { w.sql.replace(at, 21, "(h.flags & ?) = ?"); w.args.insert(w.args.end() - (q.q("minloss").empty() ? 0 : 1), {0, q.q("flags")}); break; }
  txt("stakes", "h.stakes = ?"); txt("room", "h.room = ?"); txt("pos", "h.pos = ?"); txt("cur", "h.cur = ?");
  if (q.q("star") == "1") w.sql += " AND h.star = 1";
  const std::string v = q.q("result");
  if (v == "fehler") w.sql += " AND h.nerr > 0"; else if (v == "ohne") w.sql += " AND h.state = 1 AND h.nerr = 0"; else if (v == "offen") w.sql += " AND h.state = 0"; else if (v == "gewonnen") w.sql += " AND h.net > 0"; else if (v == "verloren") w.sql += " AND h.net < 0";
  if (!q.q("group").empty()) { w.sql += " AND EXISTS(SELECT 1 FROM decisions d WHERE d.hand = h.id AND d.grp = ?" + std::string(v == "fehler" ? " AND d.verdict = 2" : "") + ")"; w.args.push_back({1, q.q("group")}); }
  if (!q.q("spot").empty()) { w.sql += " AND EXISTS(SELECT 1 FROM decisions d WHERE d.hand = h.id AND d.spot = ?" + std::string(v == "fehler" ? " AND d.verdict = 2" : "") + ")"; w.args.push_back({1, q.q("spot")}); }
  std::string s = q.q("q");
  if (!s.empty()) {
    // Startklasse (AKs), Range (TT+, AQs+), genaue Karten (AhKd) oder Handnummer
    bool done = false;
    try { Range r = parseRange(s); auto c = r.classes(); std::string in; for (int k = 0; k < NCLASS; k++) if (c[k] > 0) in += (in.empty() ? "" : ",") + std::to_string(k);
      if (!in.empty() && r.combos() < 1300) { if (s.size() == 4 && parseSuit(s[1]) >= 0 && parseSuit(s[3]) >= 0 && parseRank(s[0]) >= 0 && parseRank(s[2]) >= 0) { auto k = parseCards(s); w.sql += " AND h.cards IN (?,?)"; w.args.push_back({1, cardStr(k[0]) + cardStr(k[1])}); w.args.push_back({1, cardStr(k[1]) + cardStr(k[0])}); } else w.sql += " AND h.cls IN (" + in + ")"; done = true; }
    } catch (const std::exception &) {}
    if (!done) { w.sql += " AND h.hid LIKE ?"; w.args.push_back({1, "%" + s + "%"}); }
  }
  return w;
}
void Store::bind(Db::Stmt &s, const Where &w) { for (auto &a : w.args) if (a.first == 0) s.b(std::strtod(a.second.c_str(), nullptr)); else s.b(a.second); }

// ---- Ansichten ---------------------------------------------------------------
std::string Store::hands(const HttpRequest &q) {
  LOCK; Where w = where(q);
  static const std::map<std::string, std::string> order = {{"zeit", "h.time DESC, h.id DESC"}, {"alt", "h.time, h.id"}, {"verlust", "h.worst DESC, h.time DESC"}, {"netto", "h.net"}, {"gewinn", "h.net DESC"}, {"pot", "h.pot DESC"}};
  auto o = order.find(q.q("sort", "zeit"));
  const int limit = std::clamp(std::atoi(q.q("limit", "100").c_str()), 1, 500), off = std::max(0, std::atoi(q.q("offset", "0").c_str()));
  JsonOut j; j.obj();
  { Db::Stmt s(db_, "SELECT COUNT(*), TOTAL(h.net), TOTAL(h.ev), TOTAL(h.loss), TOTAL(h.nerr), SUM(h.state=0) FROM hands h" + w.sql); bind(s, w); s.row(); j.kv("total", s.i(0)).kv("net", s.d(1)).kv("ev", s.d(2)).kv("loss", s.d(3)).kv("errors", s.i(4)).kv("open", s.i(5)); }
  // Ist nach einer Lage gefiltert, zählt der Fehler in dieser Lage und nicht der schlimmste der ganzen Hand
  const std::string g = q.q("group"), sp = q.q("spot"); const bool in = !g.empty() || !sp.empty();
  const std::string of = std::string(" FROM decisions d WHERE d.hand=h.id") + (g.empty() ? "" : " AND d.grp=?") + (sp.empty() ? "" : " AND d.spot=?");
  const std::string more = in ? ",(SELECT d.loss" + of + " AND d.verdict=2 ORDER BY d.loss DESC LIMIT 1) AS here,(SELECT d.idx" + of + " ORDER BY d.verdict=2 DESC, d.loss DESC LIMIT 1)" : "";
  Db::Stmt s(db_, "SELECT h.id,h.time,h.stakes,h.cur,h.pos,h.cards,h.board,h.net,h.ev,h.nerr,h.loss,h.last,h.flags,h.players,h.room,h.star,h.state,h.pot,h.worst,h.tourn" + more + " FROM hands h" + w.sql + " ORDER BY " + (o == order.end() ? order.at("zeit") : in && o->first == "verlust" ? "here DESC, h.time DESC" : o->second) + " LIMIT " + std::to_string(limit) + " OFFSET " + std::to_string(off));
  if (in) for (int k = 0; k < 2; k++) { if (!g.empty()) s.b(g); if (!sp.empty()) s.b(sp); }
  bind(s, w); j.key("rows").arr();
  while (s.row()) {
    j.obj().kv("id", s.i(0)).kv("time", s.i(1)).kv("stakes", s.s(2)).kv("cur", s.s(3)).kv("pos", s.s(4)).kv("cards", s.s(5)).kv("board", s.s(6)).kv("net", s.d(7)).kv("ev", s.d(8)).kv("err", s.i(9)).kv("loss", s.d(10)).kv("last", s.i(11)).kv("flags", s.i(12)).kv("players", s.i(13)).kv("room", s.s(14)).kv("star", s.i(15) != 0).kv("state", s.i(16)).kv("pot", s.d(17)).kv("worst", s.d(18)).kv("tourn", s.i(19) != 0);
    if (in && !s.null(20)) j.kv("here", s.d(20));
    if (in && !s.null(21)) j.kv("at", s.i(21));
    j.end();
  }
  j.endArr().end();
  return j.s;
}

std::string Store::filters() {
  LOCK; JsonOut j; j.obj();
  struct { const char *key, *sql; } L[] = {{"stakes", "SELECT stakes, COUNT(*) FROM hands GROUP BY stakes ORDER BY MIN(bb)"}, {"rooms", "SELECT room, COUNT(*) FROM hands GROUP BY room ORDER BY 2 DESC"}, {"pos", "SELECT pos, COUNT(*) FROM hands GROUP BY pos ORDER BY 2 DESC"}, {"players", "SELECT players, COUNT(*) FROM hands GROUP BY players ORDER BY players"}, {"groups", "SELECT grp, COUNT(*) FROM decisions GROUP BY grp ORDER BY 2 DESC"}};
  for (auto &l : L) { j.key(l.key).arr(); Db::Stmt s(db_, l.sql); while (s.row()) j.arr().val(s.s(0)).val(s.i(1)).endArr(); j.endArr(); }
  Db::Stmt s(db_, "SELECT MIN(time), MAX(time), COUNT(*) FROM hands"); s.row(); j.kv("first", s.i(0)).kv("lastTime", s.i(1)).kv("count", s.i(2)).end();
  return j.s;
}

// Hände mit einem Urteil. Beim Neubewerten gilt das alte, bis das neue da ist.
#define JUDGED "(h.state=1 OR (h.state=0 AND h.review IS NOT NULL))"
static const char *STAT_SQL = "COUNT(*), TOTAL(h.net), TOTAL(h.ev), TOTAL(h.loss), SUM(" JUDGED "), TOTAL(h.nerr),"
  "SUM((h.flags&1)!=0),SUM((h.flags&2)!=0),SUM((h.flags&4)!=0),SUM((h.flags&8)!=0),SUM((h.flags&16)!=0),SUM((h.flags&32)!=0),SUM((h.flags&64)!=0),SUM((h.flags&512)!=0),SUM((h.flags&1024)!=0),SUM((h.flags&2048)!=0),SUM((h.flags&4096)!=0),SUM((h.flags&8192)!=0),SUM((h.flags&16384)!=0),SUM((h.flags&16)!=0 AND (h.flags&256)!=0),TOTAL(h.net*h.bb)";
static void statRow(JsonOut &j, const Db::Stmt &s, int c) {
  static const char *K[] = {"n", "net", "ev", "loss", "reviewed", "errors", "vpip", "pfr", "bet3", "bet3c", "flop", "sd", "wonsd", "steal", "stealc", "fold3", "faced3", "cbet", "cbetc", "wonflop", "money"};
  for (int k = 0; k < 21; k++) j.kv(K[k], s.d(c + k), 9);
}
std::string Store::stats(const HttpRequest &q) {
  LOCK; Where w = where(q); JsonOut j; j.obj();
  { Db::Stmt s(db_, std::string("SELECT ") + STAT_SQL + " FROM hands h" + w.sql); bind(s, w); s.row(); j.key("all").obj(); statRow(j, s, 0); j.end(); }
  for (auto &g : {std::pair<const char *, const char *>{"pos", "h.pos"}, {"stakes", "h.stakes"}, {"cls", "h.cls"}, {"days", "date(h.time,'unixepoch','localtime')"}}) {
    j.key(g.first).arr(); Db::Stmt s(db_, std::string("SELECT ") + g.second + "," + STAT_SQL + " FROM hands h" + w.sql + " GROUP BY 1 ORDER BY " + (std::string(g.first) == "days" ? "1 DESC" : "2 DESC")); bind(s, w);
    while (s.row()) { j.obj().kv("key", s.s(0)); if (std::string(g.first) == "cls") j.kv("n", s.i(1)).kv("net", s.d(2)).kv("ev", s.d(3)).kv("vpip", s.i(7)).kv("loss", s.d(4)); else statRow(j, s, 1); j.end(); }
    j.endArr();
  }
  j.end(); return j.s;
}

void Store::fillRake() {
  if (rakeFilled_) return;
  std::vector<std::pair<int64_t, double>> v;
  { Db::Stmt s(db_, "SELECT id, raw FROM hands WHERE rake IS NULL"); while (s.row()) { double x = 0; try { x = rakePaid(parseHand(s.s(1))); } catch (const std::exception &) {} v.push_back({s.i(0), x}); } }
  if (!v.empty()) { Tx tx(db_); Db::Stmt s(db_, "UPDATE hands SET rake=? WHERE id=?"); for (auto &x : v) { s.b(x.second).b(x.first); s.run(); } tx.commit(); }
  rakeFilled_ = true;
}

std::string Store::graph(const HttpRequest &q) {
  LOCK; fillRake(); Where w = where(q);
  int64_t n; { Db::Stmt s(db_, "SELECT COUNT(*) FROM hands h" + w.sql); bind(s, w); s.row(); n = s.i(0); }
  const int64_t step = std::max<int64_t>(1, n / 500);
  Db::Stmt s(db_, "SELECT h.net, h.ev, h.loss, h.time, (h.flags&32)!=0, h.rake FROM hands h" + w.sql + " ORDER BY h.time, h.id"); bind(s, w);
  JsonOut j; j.obj().kv("n", n).key("points").arr().arr().val(0).val(0).val(0).val(0).val(0).val(0).val(0).endArr();
  double net = 0, ev = 0, loss = 0, sd = 0, rake = 0; int64_t k = 0;
  while (s.row()) { net += s.d(0); ev += s.d(1); loss += s.d(2); rake += s.d(5); if (s.i(4)) sd += s.d(0); k++; if (k % step == 0 || k == n) j.arr().val(k).val(net, 6).val(ev, 6).val(loss, 6).val(s.i(3)).val(sd, 6).val(rake, 6).endArr(); }
  j.endArr().end(); return j.s;
}

std::string Store::leaks(const HttpRequest &q) {
  LOCK; Where w = where(q); JsonOut j; j.obj();
  const std::string sum = "COUNT(*), SUM(d.verdict=2), SUM(d.verdict=1), TOTAL(CASE WHEN d.verdict=2 THEN d.loss END), TOTAL(d.played=0), TOTAL(d.played=1), TOTAL(d.played=2), TOTAL(d.sf), TOTAL(d.sc), TOTAL(d.sr), SUM(d.verdict=2 AND d.played=0), SUM(d.verdict=2 AND d.played=1 AND d.best=0), SUM(d.verdict=2 AND d.played=1 AND d.best=2), SUM(d.verdict=2 AND d.played=2 AND d.best<2), SUM(d.verdict=2 AND d.played=2 AND d.best=2), TOTAL(CASE WHEN d.verdict=2 THEN d.loss*d.loss END), SUM(d.played!=0 AND 0)";
  auto put = [&](const Db::Stmt &s, int c) { static const char *K[] = {"n", "err", "close", "loss", "pf", "pc", "pr", "sf", "sc", "sr", "overfold", "overcall", "passive", "overraise", "size", "loss2"}; for (int k = 0; k < 16; k++) j.kv(K[k], s.d(c + k), 7); };
  { Db::Stmt s(db_, "SELECT COUNT(*) FROM hands h" + w.sql + " AND " JUDGED); bind(s, w); s.row(); j.kv("hands", s.i(0)); }
  { j.key("groups").arr(); Db::Stmt s(db_, "SELECT d.grp, MIN(d.street)," + sum + " FROM hands h JOIN decisions d ON d.hand=h.id" + w.sql + " AND d.verdict<3 GROUP BY d.grp ORDER BY 6 DESC"); bind(s, w); while (s.row()) { j.obj().kv("group", s.s(0)).kv("street", s.i(1)); put(s, 2); j.end(); } j.endArr(); }
  { j.key("spots").arr(); Db::Stmt s(db_, "SELECT d.spot, d.grp, MIN(d.street)," + sum + " FROM hands h JOIN decisions d ON d.hand=h.id" + w.sql + " AND d.verdict<3 GROUP BY d.spot, d.grp ORDER BY 7 DESC LIMIT 200"); bind(s, w); while (s.row()) { j.obj().kv("spot", s.s(0)).kv("group", s.s(1)).kv("street", s.i(2)); put(s, 3); j.end(); } j.endArr(); }
  j.end(); return j.s;
}

std::string Store::overview() {
  LOCK; JsonOut j; j.obj();
  { Db::Stmt s(db_, "SELECT COUNT(*), SUM(state=0), SUM(state=1), SUM(nerr>0), MAX(time), SUM(state=2) FROM hands"); s.row(); j.kv("hands", s.i(0)).kv("open", s.i(1)).kv("reviewed", s.i(2)).kv("withErrors", s.i(3)).kv("lastTime", s.i(4)).kv("unusable", s.i(5)); }
  { Db::Stmt s(db_, "SELECT COUNT(*), SUM(due<=?) FROM cards"); s.b(unixTime()); s.row(); j.kv("cards", s.i(0)).kv("due", s.i(1)); }
  { j.key("imports").arr(); Db::Stmt s(db_, "SELECT time,name,added,known,skipped FROM imports ORDER BY id DESC LIMIT 8"); while (s.row()) j.obj().kv("time", s.i(0)).kv("name", s.s(1)).kv("added", s.i(2)).kv("known", s.i(3)).kv("skipped", s.i(4)).end(); j.endArr(); }
  j.end(); return j.s;
}

bool Store::hand(int64_t id, Hand &h, std::string &review, bool &star) {
  std::string raw;
  { LOCK; Db::Stmt s(db_, "SELECT raw, review, star FROM hands WHERE id=?"); s.b(id); if (!s.row()) return false; raw = s.s(0); review = s.s(1); star = s.i(2) != 0; }
  h = parseHand(raw); return true;
}
std::string Store::raw(int64_t id) { LOCK; Db::Stmt s(db_, "SELECT raw FROM hands WHERE id=?"); s.b(id); return s.row() ? s.s(0) : ""; }
void Store::star(int64_t id, bool on) { LOCK; Db::Stmt s(db_, "UPDATE hands SET star=? WHERE id=?"); s.b(int(on)).b(id); s.run(); }
void Store::removeHands(const HttpRequest &q) {
  LOCK; Where w = where(q);
  if (w.args.empty() && q.q("alle") != "1") throw std::runtime_error("Nichts ausgewählt.");
  Tx tx(db_);
  for (const char *t : {"DELETE FROM decisions WHERE hand IN (SELECT h.id FROM hands h", "DELETE FROM cards WHERE hand IN (SELECT h.id FROM hands h"}) { Db::Stmt s(db_, t + w.sql + ")"); bind(s, w); s.run(); }
  Db::Stmt s(db_, "DELETE FROM hands WHERE id IN (SELECT h.id FROM hands h" + w.sql + ")"); bind(s, w); s.run();
  tx.commit();
}

// ---- Analyse -----------------------------------------------------------------
std::vector<Store::Group> Store::openGroups() {
  LOCK; std::vector<Group> v; Db::Stmt s(db_, "SELECT grp, COUNT(*), MAX(id) FROM hands WHERE state=0 GROUP BY grp ORDER BY 2 DESC"); while (s.row()) v.push_back({s.s(0), int(s.i(1)), s.i(2)}); return v;
}
std::vector<int64_t> Store::openHands(const std::string &g, int limit) { LOCK; std::vector<int64_t> v; Db::Stmt s(db_, "SELECT id FROM hands WHERE state=0 AND grp=? ORDER BY time DESC LIMIT ?"); s.b(g).b(limit); while (s.row()) v.push_back(s.i(0)); return v; }
int Store::openCount() { LOCK; Db::Stmt s(db_, "SELECT COUNT(*) FROM hands WHERE state=0"); s.row(); return int(s.i(0)); }
int Store::totalCount() { LOCK; Db::Stmt s(db_, "SELECT COUNT(*) FROM hands"); s.row(); return int(s.i(0)); }
void Store::resetReviews(bool all) { LOCK; db_.exec(all ? "UPDATE hands SET state=0 WHERE state=1" : "UPDATE hands SET state=0 WHERE state=1 AND nerr>0"); }

static int actGroup(ActKind k) { return k == ActKind::Fold ? 0 : k == ActKind::Check || k == ActKind::Call ? 1 : 2; }
void Store::saveReviews(const std::vector<Reviewed> &v) {
  if (v.empty()) return;
  LOCK; Tx tx(db_);
  Db::Stmt up(db_, "UPDATE hands SET state=1, loss=?, worst=?, nerr=?, note=?, review=? WHERE id=?"), dl(db_, "DELETE FROM decisions WHERE hand=?"), dc(db_, "DELETE FROM cards WHERE hand=? AND reps=0");
  Db::Stmt in(db_, "INSERT OR REPLACE INTO decisions VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)"), ca(db_, "INSERT OR IGNORE INTO cards(hand,idx,grp,spot,loss,due) VALUES(?,?,?,?,?,?)");
  const int64_t now = unixTime();
  for (auto &x : v) {
    int err = 0; dl.b(x.id); dl.run(); dc.b(x.id); dc.run();
    for (auto &d : x.r.decisions) {
      if (d.verdict == WRONG) err++;
      if (d.playedAt < 0 || d.bestAt < 0) continue;
      double f[3] = {}; for (auto &o : d.options) f[actGroup(o.act.kind)] += o.freq;
      in.b(x.id).b(d.index).b(d.street).b(d.group).b(d.spot).b(actGroup(d.options[d.playedAt].act.kind)).b(actGroup(d.options[d.bestAt].act.kind)).b(double(d.loss)).b(double(d.pot)).b(int(d.verdict)).b(d.quality).b(d.players).b(int(d.ip)).b(f[0]).b(f[1]).b(f[2]); in.run();
      if (d.verdict == WRONG) { ca.b(x.id).b(d.index).b(d.group).b(d.spot).b(double(d.loss)).b(now); ca.run(); }
    }
    up.b(x.r.loss).b(x.r.worst).b(err).b(x.r.note).b(x.json).b(x.id); up.run();
  }
  tx.commit();
}

// ---- Üben --------------------------------------------------------------------
std::vector<Store::Card> Store::dueCards(int limit, const std::string &group) {
  LOCK; std::vector<Card> v;
  Db::Stmt s(db_, std::string("SELECT id,hand,idx,due,ease,interval,reps,lapses,spot,loss FROM cards WHERE due<=?") + (group.empty() ? "" : " AND grp=?") + " ORDER BY reps>0 DESC, loss DESC LIMIT ?");
  s.b(unixTime()); if (!group.empty()) s.b(group); s.b(limit);
  while (s.row()) v.push_back({s.i(0), s.i(1), int(s.i(2)), s.i(3), s.d(4), int(s.i(5)), int(s.i(6)), int(s.i(7)), s.s(8), s.d(9)});
  return v;
}
void Store::answerCard(int64_t id, int grade) {
  LOCK; double ease; int iv, reps, lapses;
  { Db::Stmt s(db_, "SELECT ease,interval,reps,lapses FROM cards WHERE id=?"); s.b(id); if (!s.row()) return; ease = s.d(0); iv = int(s.i(1)); reps = int(s.i(2)); lapses = int(s.i(3)); }
  // Abstände in Tagen: 1, 3, dann mal Leichtigkeit. Falsch: in zehn Minuten noch einmal.
  int64_t due = unixTime();
  if (grade == 0) { iv = 0; ease = std::max(1.4, ease - 0.2); lapses++; due += 600; }
  else { iv = iv == 0 ? 1 : iv == 1 ? 3 : int(std::lround(iv * (grade == 1 ? 1.4 : ease))); if (grade == 2) ease = std::min(2.8, ease + 0.05); iv = std::min(iv, 365); due += int64_t(iv) * 86400 - 3 * 3600; }
  Db::Stmt s(db_, "UPDATE cards SET ease=?,interval=?,reps=?,lapses=?,due=?,last=? WHERE id=?"); s.b(ease).b(iv).b(reps + 1).b(lapses).b(due).b(unixTime()).b(id); s.run();
}
void Store::noteAnswer(const std::string &kind, const std::string &group, const std::string &spot, double loss, double pot, int verdict, const std::string &hand) {
  LOCK; Db::Stmt s(db_, "INSERT INTO answers(time,kind,grp,spot,loss,pot,verdict,hand) VALUES(?,?,?,?,?,?,?,?)"); s.b(unixTime()).b(kind).b(group).b(spot).b(loss).b(pot).b(verdict).b(hand); s.run();
}
std::string Store::practice() {
  LOCK; JsonOut j; const int64_t now = unixTime(); j.obj();
  { Db::Stmt s(db_, "SELECT COUNT(*), SUM(due<=?), SUM(interval>=21), MIN(CASE WHEN due>? THEN due END), SUM(reps>0) FROM cards"); s.b(now).b(now); s.row(); j.kv("cards", s.i(0)).kv("due", s.i(1)).kv("solid", s.i(2)).kv("next", s.i(3)).kv("seen", s.i(4)); }
  { j.key("groups").arr(); Db::Stmt s(db_, "SELECT grp, COUNT(*), SUM(due<=?), TOTAL(loss) FROM cards GROUP BY grp ORDER BY 4 DESC"); s.b(now); while (s.row()) j.obj().kv("group", s.s(0)).kv("cards", s.i(1)).kv("due", s.i(2)).kv("loss", s.d(3)).end(); j.endArr(); }
  { j.key("days").arr(); Db::Stmt s(db_, "SELECT CAST(strftime('%s',time,'unixepoch','localtime') AS INTEGER)/86400, COUNT(*), SUM(verdict=0), SUM(verdict=2), TOTAL(loss) FROM answers WHERE time>? GROUP BY 1 ORDER BY 1"); s.b(now - 60 * 86400); while (s.row()) j.arr().val(s.i(0)).val(s.i(1)).val(s.i(2)).val(s.i(3)).val(s.d(4), 5).endArr(); j.endArr(); }
  { j.key("kinds").arr(); Db::Stmt s(db_, "SELECT kind, grp, COUNT(*), SUM(verdict=0), SUM(verdict=2), TOTAL(loss) FROM answers WHERE time>? GROUP BY 1,2 ORDER BY 3 DESC LIMIT 60"); s.b(now - 60 * 86400); while (s.row()) j.obj().kv("kind", s.s(0)).kv("group", s.s(1)).kv("n", s.i(2)).kv("right", s.i(3)).kv("wrong", s.i(4)).kv("loss", s.d(5)).end(); j.endArr(); }
  j.end(); return j.s;
}

std::string Store::items(const std::string &kind) { LOCK; JsonOut j; j.arr(); Db::Stmt s(db_, "SELECT name,time,data FROM items WHERE kind=? ORDER BY name COLLATE NOCASE"); s.b(kind); while (s.row()) j.obj().kv("name", s.s(0)).kv("time", s.i(1)).kv("data", s.s(2)).end(); j.endArr(); return j.s; }
void Store::saveItem(const std::string &kind, const std::string &name, const std::string &data) { LOCK; Db::Stmt s(db_, "INSERT INTO items VALUES(?,?,?,?) ON CONFLICT(kind,name) DO UPDATE SET time=excluded.time, data=excluded.data"); s.b(kind).b(name).b(unixTime()).b(data); s.run(); }
void Store::removeItem(const std::string &kind, const std::string &name) { LOCK; Db::Stmt s(db_, "DELETE FROM items WHERE kind=? AND name=?"); s.b(kind).b(name); s.run(); }

} // namespace ps
