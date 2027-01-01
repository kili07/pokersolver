// Liest Dateien und prüft jede Hand; ohne Argumente laufen die eingebauten Beispiele aller Räume.
#include "../src/hh.hpp"
#include "../src/platform.hpp"
using namespace ps;
static int bad = 0;
#define CHECK(x) do { if (!(x)) { bad++; printf("FEHLER Zeile %d: %s\n", __LINE__, #x); } } while (0)
static bool near(double a, double b) { return std::fabs(a - b) < 1e-6; }
static const char *STARS = R"(PokerStars Hand #100: Hold'em No Limit ($0.05/$0.10 USD) - 2020/01/02 12:00:00 CET [2020/01/02 6:00:00 ET]
Table 'Alpha II' 6-max Seat #3 is the button
Seat 1: big: fish ($10 in chips)
Seat 2: Hero ($12.35 in chips)
Seat 3: carl ($9.10 in chips)
Seat 4: dora ($10 in chips)
Seat 5: emil ($1,010 in chips)
Seat 6: weg ($10 in chips) is sitting out
dora: posts small blind $0.05
emil: posts big blind $0.10
*** HOLE CARDS ***
Dealt to Hero [Ah Kd]
big: fish: folds
Hero: raises $0.20 to $0.30
carl: folds
dora: folds
emil: calls $0.20
*** FLOP *** [Kc 7d 2s]
emil: checks
Hero: bets $0.40
emil: raises $0.80 to $1.20
Hero: calls $0.80
*** TURN *** [Kc 7d 2s] [3h]
emil: checks
Hero: checks
*** RIVER *** [Kc 7d 2s 3h] [9c]
emil: bets $2
Hero: raises $8.85 to $10.85 and is all-in
emil: folds
Uncalled bet ($8.85) returned to Hero
Hero collected $6.75 from pot
Hero: doesn't show hand
*** SUMMARY ***
Total pot $7.05 | Rake $0.30
Board [Kc 7d 2s 3h 9c]
Seat 2: Hero collected ($6.75)
)";
static const char *STARST = R"(PokerStars Hand #101: Tournament #555, $1.00+$0.10 USD Hold'em No Limit - Level IV (50/100) - 2020/01/02 12:00:00 CET
Table '555 1' 9-max Seat #1 is the button
Seat 1: a (1500 in chips)
Seat 2: b (400 in chips)
Seat 3: Hero (2000 in chips)
a: posts the ante 10
b: posts the ante 10
Hero: posts the ante 10
b: posts small blind 50
Hero: posts big blind 100
*** HOLE CARDS ***
Dealt to Hero [Qs Qd]
a: folds
b: raises 290 to 390 and is all-in
Hero: calls 290
*** FLOP *** [2c 3d 4h]
*** TURN *** [2c 3d 4h] [5s]
*** RIVER *** [2c 3d 4h 5s] [9c]
*** SHOW DOWN ***
b: shows [Ac Kc] (a straight, Ace to Five)
Hero: shows [Qs Qd] (a pair of Queens)
b collected 810 from pot
*** SUMMARY ***
Total pot 810 | Rake 0
Board [2c 3d 4h 5s 9c]
)";
static const char *WINA = R"(Winamax Poker - CashGame - HandId: #12-34-1577963000 - Holdem no limit (0.01€/0.02€) - 2020/01/02 11:00:00 UTC
Table: 'Nice 01' 5-max (real money) Seat #2 is the button
Seat 1: Hero (2€)
Seat 2: x y z (3.10€)
Seat 3: paul (2€)
*** ANTE/BLINDS ***
paul posts small blind 0.01€
Hero posts big blind 0.02€
Dealt to Hero [9h 9d]
*** PRE-FLOP *** 
x y z raises 0.04€ to 0.06€
paul folds
Hero calls 0.04€
*** FLOP *** [9c 7d 2s]
Hero checks
x y z bets 0.08€
Hero raises 0.16€ to 0.24€
x y z folds
Hero collected 0.27€ from pot
*** SUMMARY ***
Total pot 0.29€ | Rake 0.02€
Board: [9c 7d 2s]
)";
static const char *E888 = R"(***** 888poker Hand History for Game 777 *****
$0.01/$0.02 Blinds No Limit Holdem - *** 02 01 2020 12:00:00
Table Berlin 6 Max (Real Money)
Seat 3 is the button
Total number of players : 3
Seat 1: Hero ( $2 )
Seat 3: k ( $2.50 )
Seat 5: m ( $1.10 )
m posts small blind [$0.01]
Hero posts big blind [$0.02]
** Dealing down cards **
Dealt to Hero [ Ah, Td ]
k raises [$0.06]
m calls [$0.05]
Hero calls [$0.04]
** Dealing flop ** [ Tc, 7d, 2s ]
m checks
Hero bets [$0.10]
k calls [$0.10]
m folds
** Dealing turn ** [ 5c ]
Hero checks
k checks
** Dealing river ** [ 6h ]
Hero checks
k checks
** Summary **
k shows [ Th, 9h ]
Hero shows [ Ah, Td ]
Hero collected [ $0.36 ]
)";
static const char *PARTY = R"(***** Hand History for Game 888 *****
$0.01/$0.02 USD NL Texas Hold'em - Thursday, January 02, 12:00:00 CET 2020
Table Wien (Real Money)
Seat 1 is the button
Total number of players : 2/6
Seat 1: Hero ( $2.00 USD )
Seat 4: q ( $2.50 USD )
Hero posts small blind [$0.01 USD].
q posts big blind [$0.02 USD].
** Dealing down cards **
Dealt to Hero [  Ah Td ]
Hero raises [$0.05 USD]
q folds
Hero does not show cards.
Hero wins $0.08 USD
)";
static const char *WPN = R"(Hand #999 - Holdem(No Limit) - $0.01/$0.02 - 2020/01/02 11:00:00 UTC
Rom 6-max Seat #1 is the button
Seat 1: Hero ($2.00)
Seat 2: r ($2.00)
Seat 3: s ($2.00)
r posts the small blind $0.01
s posts the big blind $0.02
*** HOLE CARDS ***
Dealt to Hero [Ah Td]
Hero raises $0.06 to $0.06
r folds
s calls $0.04
*** FLOP *** [2c 3d 4h]
s checks
Hero bets $0.05
s folds
Uncalled bet ($0.05) returned to Hero
Hero collected $0.12 from main pot
*** SUMMARY ***
Total pot $0.13 | Rake $0.01
Board [2c 3d 4h]
)";
static const char *IGN = R"(Ignition Hand #4242 TBL#77 HOLDEM No Limit - 2020-01-02 11:00:00
Seat 1: Dealer ($5 in chips)
Seat 3: Small Blind [ME] ($4 in chips)
Seat 4: Big Blind ($6 in chips)
Dealer : Set dealer [1]
Small Blind  [ME] : Small Blind $0.02
Big Blind : Big blind $0.05
*** HOLE CARDS ***
Dealer : Card dealt to a spot [2h 7d]
Small Blind  [ME] : Card dealt to a spot [Ah Ad]
Big Blind : Card dealt to a spot [Kh Kd]
Dealer : Folds
Small Blind  [ME] : Raises $0.13 to $0.15
Big Blind : All-in(raise) $5.95 to $6
Small Blind  [ME] : All-in $3.85
Big Blind : Return uncalled portion of bet $2
*** FLOP *** [2c 3d 4h]
*** TURN *** [2c 3d 4h] [9s]
*** RIVER *** [2c 3d 4h 9s] [Tc]
Small Blind  [ME] : Showdown [Ah Ad] (One pair)
Big Blind : Showdown [Kh Kd] (One pair)
Small Blind  [ME] : Hand result $7.60
*** SUMMARY ***
Total Pot($8)
)";
// Besonderheiten, die in echten Dateien vorkommen
static const char *WPN2 = R"(Hand #1000 - Holdem(No Limit) - $0.05/$0.10 - 2020/01/02 11:00:00 UTC
Blitz Poker 6-max Seat #1 is the button
Seat 1: a ($10.00)
Seat 2: b ($10.00)
Seat 3: Hero ($10.00)
b posts the small blind $0.05
Hero posts the big blind $0.10
*** HOLE CARDS ***
Dealt to Hero [6s 3s]
a raises $0.30 to $0.30
b folds
Hero folds
Uncalled bet ($0.20) returned to a
a does not show
*** SUMMARY ***
Total pot $0.25
Seat 1: a (button) did not show and won $0.25
Seat 2: b (small blind) folded on the Pre-Flop
Seat 3: Hero (big blind) folded on the Pre-Flop
)";
static const char *WPNALT = R"(Game started at: 2016/8/8 16:26:41
Game ID: 1001 0.01/0.02 (PRR) Rom - 5 (Hold'em)
Seat 1 is the button
Seat 1: Anna Bo (2).
Seat 2: Player7 (2.02).
Seat 5: Hero (1).
Player Player7 has small blind (0.01)
Player Hero has big blind (0.02)
Player Player7 received a card.
Player Player7 received a card.
Player Hero received card: [Ad]
Player Hero received card: [10s]
Player Anna Bo raises (0.06)
Player Player7 folds
Player Hero calls (0.04)
*** FLOP ***: [Ks 2d 7c]
Player Hero checks
Player Anna Bo bets (0.08)
Player Hero folds
Uncalled bet (0.08) returned to Anna Bo
Player Anna Bo mucks cards
------ Summary ------
Pot: 0.12. Rake 0.01
Board: [Ks 2d 7c]
*Player Anna Bo mucks (does not show cards). Bets: 0.06. Collects: 0.12. Wins: 0.06.
Player Player7 does not show cards.Bets: 0.01. Collects: 0. Loses: 0.01.
Player Hero does not show cards.Bets: 0.06. Collects: 0. Loses: 0.06.
Game ended at: 2016/8/8 16:27:19
)";
static const char *WPNLIMIT = R"(Game started at: 2016/8/8 16:26:41
Game ID: 1002 2/4 Rom (Hold'em)
Seat 1 is the button
Seat 1: a (200).
Seat 2: b (202).
Player a has small blind (1)
Player b has big blind (2)
Player a folds
------ Summary ------
Pot: 2
)";
static const char *WINAT = R"(Winamax Poker - Tournament "Test" buyIn: 1€ + 0€ level: 1 - HandId: #77-1-1 - Holdem no limit (5/10/20) - 2020/01/02 10:00:00 UTC
Table: 'Test(9)#001' 3-max (real money) Seat #1 is the button
Seat 1: Hero (6000)
Seat 2: y (3000)
Seat 3: z (5000)
*** ANTE/BLINDS ***
Hero posts ante 5
y posts ante 5
z posts ante 5
y posts small blind 10
z posts big blind 20
Dealt to Hero [Ah Kd]
*** PRE-FLOP ***
Hero raises 5975 to 5995 and is all-in
y calls 2985 and is all-in
z folds
*** FLOP *** [2c 3d 4h]
*** TURN *** [2c 3d 4h][9s]
*** RIVER *** [2c 3d 4h 9s][Tc]
*** SHOW DOWN ***
Hero shows [Ah Kd] (High card : Ace)
y shows [Qh Kc] (High card : King)
Hero collected 6025 from pot
*** SUMMARY ***
Total pot 6.03k | No rake
Board: [2c 3d 4h 9s Tc]
)";
static const char *PARTYNEU = R"(***** Hand History For Game 17700001abc *****
0.10/0.25 Texas Holdem Game Table (NL) - Mon Feb 09 12:55:26 EST 2026
Table Table 74 (Real Money) -- Seat 1 is the button
Total number of players : 3/6
Seat 1: Anna ($56.64)
Seat 2: Ben Ho ($19.93)
Seat 3: Hero ($20.20)
Ben Ho posts small blind (0.10)
Hero posts big blind (0.25)
** Dealing down cards **
Dealt to Hero [ 9c, 9h ]
Anna raises 0.60 to 0.60
Ben Ho folds
Hero calls (0.35)
** Dealing Flop ** :  [ Jc, 7d, 6c ]
Hero checks
Anna bets (0.90)
Hero raises 2.70 to 2.70
Anna folds
** Summary **
Main Pot: $2.97 Rake: $0.13
Board: [ Jc, 7d, 6c ]
Anna balance $55.14, lost $1.50 (folded)
Ben Ho balance $19.83, lost $0.10 (folded)
Hero balance $21.67, bet $3.30, collected $4.77, net +$1.47[ 9c, 9h ] [ a pair of nines ]
)";
static const char *PARTYTURNIER = R"(***** Hand History for Game 103 *****
NL Texas Hold'em $11 USD Buy-in Trny: 59 Level: 7  Blinds-Antes(1,000/2,000 -100) - Friday, April 01, 11:44:54 CEST 2011
Table Turbo #16 (Real Money)
Seat 5 is the button
Total number of players : 3/6
Seat 5: Hero ( 14,520 )
Seat 4: u ( 7,480 )
Seat 1: v ( 9,000 )
Trny: 59 Level: 7
Blinds-Antes(1,000/2,000 -100)
Hero posts ante [100]
u posts ante [100]
v posts ante [100]
** Dealing down cards **
Dealt to Hero [  Jh Kh ]
Hero is all-In  [14,420]
v folds
u folds
Hero does not show cards.
Hero wins 17,720 chips
)";
static const char *E888PUNKT = R"(#Game No : 105
***** 888poker Hand History for Game 105 *****
1.000 $/2.000 $ Blinds No Limit Holdem - *** 24 06 2012 21:05:24
Tournament #389 0,01 € - Table #29 (Real Money)
Seat 7 is the button
Total number of players : 2
Seat 1: Hero ( 1.123.698 $ )
Seat 7: w 10 ( 24.685 $ )
w 10 posts small blind [1.000 $]
Hero posts big blind [2.000 $]
** Dealing down cards **
Dealt to Hero [ Ks, Ac ]
w 10 raises [23.685 $]
Hero calls [22.685 $]
** Dealing flop ** [ Jd, 6s, Js ]
** Dealing turn ** [ 3c ]
** Dealing river ** [ Qd ]
** Summary **
w 10 shows [ Kd, 6d ]
Hero shows [ Ks, Ac ]
w 10 collected [ 49.370 $ ]
)";
static const char *IGNBLIND = R"(Bodog.eu Hand #4243: HOLDEM Tournament #32 TBL#1, No Limit- Level 4 (50/100) - 2013-01-11 03:36:25
Seat 3: Dealer [ME] (5,566 in chips)
Seat 5: Small Blind (1,335 in chips)
Seat 6: Big Blind (19 in chips)
Dealer [ME] : Set dealer/Bring in spot [3]
Small Blind : Ante/Small blind 50
Big Blind : All-in 19
*** HOLE CARDS ***
Dealer [ME] : Card dealt to a spot [6c 3d]
Small Blind : Card dealt to a spot [2d Th]
Big Blind : Card dealt to a spot [5d 7d]
Dealer [ME] : Raises 200 to 200
Dealer [ME] : Raises 200 to 200
Small Blind : Folds
Dealer [ME] : Return uncalled portion of bet 150
*** FLOP *** [Kh Kc As]
*** TURN *** [Kh Kc As] [5c]
*** RIVER *** [Kh Kc As 5c] [9d]
Big Blind : Showdown [Kh Kc 5d 5c As] (Two pair)
Dealer [ME] : Showdown [Kh Kc As 9d 6c] (One pair)
Big Blind : Hand Result 57
Dealer [ME] : Hand Result-Side Pot 62
*** SUMMARY ***
Total Pot(119)
)";
static Hand one(const char *t) { ParseStats s; Hand r; int n = 0; parseHands(std::string(t) + "\n\n", s, [&](Hand &&h) { r = std::move(h); n++; }); if (n != 1) { bad++; for (auto &x : s.reasons) printf("FEHLER: %s\n", x.first.c_str()); } return r; }
int main(int argc, char **argv) {
  if (argc > 1) {
    ParseStats s; double net = 0; int n = 0; double t0 = nowSeconds(); size_t bytes = 0;
    for (int i = 1; i < argc; i++) { std::string t; readFile(argv[i], t); bytes += t.size(); parseHands(t, s, [&](Hand &&h) { if (h.hero >= 0) { net += h.players[h.hero].net() / h.bb; n++; } }); }
    printf("%d Hände, %d übersprungen, %d mit Unstimmigkeit, Hero netto %.1f bb, %.1f MB in %.2f s\n", s.hands, s.skipped, s.broken, net, bytes / 1e6, nowSeconds() - t0);
    for (auto &r : s.reasons) printf("  %s: %d\n", r.first.c_str(), r.second);
    return 0;
  }
  Hand h = one(STARS);
  CHECK(h.ok); CHECK(h.players.size() == 5); CHECK(h.players[h.hero].name == "Hero"); CHECK(h.players[h.hero].pos == "CO"); CHECK(near(h.players[h.hero].net(), 6.75 - 3.5)); CHECK(h.players[0].name == "big: fish" && h.players[0].pos == "UTG"); CHECK(h.board.size() == 5); CHECK(near(h.players[4].stack, 1010)); CHECK(h.time == 1577966400);
  h = one(STARST);
  CHECK(h.ok); CHECK(h.tournament && h.tourney == "555"); CHECK(near(h.bb, 100)); CHECK(near(h.ante, 10)); CHECK(near(h.players[1].net(), 410)); CHECK(h.players[1].cards[0] >= 0); CHECK(h.players[h.hero].pos == "BB");
  h = one(WINA); CHECK(h.ok); CHECK(h.room == "Winamax"); CHECK(near(h.bb, 0.02)); CHECK(h.players[h.hero].pos == "BB"); CHECK(near(h.players[1].put, 0.14)); CHECK(h.currency == "€");
  h = one(E888); CHECK(h.ok); CHECK(h.board.size() == 5); CHECK(near(h.players[h.hero].net(), 0.36 - 0.16)); CHECK(h.players[h.hero].pos == "BB"); CHECK(near(h.rake, 0.02));
  h = one(PARTY); CHECK(h.players[h.hero].pos == "BTN"); CHECK(h.time == 1577966400); CHECK(near(h.players[h.hero].put, 0.02) && near(h.players[h.hero].net(), 0.02));
  h = one(WPN); CHECK(h.ok); CHECK(h.players[h.hero].pos == "BTN"); CHECK(near(h.players[h.hero].net(), 0.06));
  h = one(IGN); CHECK(h.players[h.hero].pos == "SB"); CHECK(near(h.bb, 0.05)); CHECK(near(h.players[h.hero].net(), 3.6)); CHECK(near(h.players[2].put, 4)); CHECK(h.players[0].cards[0] >= 0);
  h = one(WPN2); CHECK(h.ok); CHECK(h.table == "Blitz Poker"); CHECK(near(h.players[0].net(), 0.15)); CHECK(near(h.players[h.hero].net(), -0.1));
  h = one(WPNALT); CHECK(h.ok); CHECK(h.id == "1001" && h.room == "WPN"); CHECK(h.players[h.hero].pos == "BB" && h.players[h.hero].cards[0] >= 0); CHECK(near(h.players[0].net(), 0.06)); CHECK(near(h.rake, 0.01)); CHECK(h.time == 1470673601); CHECK(near(h.players[1].stack, 2.02));
  { ParseStats st; int n = 0; parseHands(std::string(WPNALT) + "\n" + WPNLIMIT, st, [&](Hand &&x) { n++; CHECK(x.raw.rfind("Game started at:", 0) == 0); }); CHECK(n == 1); CHECK(st.skipped == 1 && st.reasons.count("kein No Limit")); }
  { std::string t = WPNALT; t.replace(t.find("0.01/0.02 (PRR) Rom - 5"), 23, "0.01/0.02 $5 Regular, Table 1"); h = one(t.c_str()); CHECK(h.tournament && h.table == "$5 Regular, Table 1"); }
  { std::string t = STARS; const size_t a = t.find('(', t.find("No Limit")), b = t.find(')', a); const std::string in = t.substr(a + 1, b - a - 1); t.replace(a + 1, b - a - 1, in.substr(0, in.find(' ')) + " - $3.60 Cap - USD"); h = one(t.c_str()); CHECK(near(h.ante, 0)); for (auto &p : h.players) CHECK(p.stack <= 3.6001); }
  h = one(WINAT); CHECK(h.ok); CHECK(near(h.players[h.hero].net(), 3025)); CHECK(near(h.pot, 6025)); CHECK(near(h.ante, 5) && near(h.bb, 20));
  h = one(PARTYNEU); CHECK(h.ok); CHECK(h.time == 1770641726); CHECK(near(h.players[h.hero].net(), 1.47)); CHECK(near(h.pot, 3.1) && near(h.rake, 0.13)); CHECK(h.players[1].name == "Ben Ho" && h.players[1].pos == "SB"); CHECK(h.maxSeats == 6);
  h = one(PARTYTURNIER); CHECK(h.ok); CHECK(h.tournament && h.tourney == "59"); CHECK(near(h.bb, 2000) && near(h.ante, 100)); CHECK(h.players[h.hero].pos == "BTN"); CHECK(near(h.players[h.hero].net(), 3200)); { bool all = false; for (auto &a : h.acts) all |= a.player == h.hero && a.allin; CHECK(all); }
  h = one(E888PUNKT); CHECK(h.ok); CHECK(near(h.bb, 2000)); CHECK(near(h.players[h.hero].stack, 1123698)); CHECK(near(h.players[h.hero].net(), -24685)); CHECK(h.players[h.hero].pos == "BB");
  h = one(IGNBLIND); CHECK(h.ok); CHECK(h.id == "4243"); CHECK(near(h.sb, 50) && near(h.bb, 100) && near(h.ante, 0)); CHECK(near(h.players[h.hero].net(), 12)); CHECK(h.players[h.hero].pos == "BTN");
  printf(bad ? "%d FEHLER\n" : "ALLES OK\n", bad);
  return bad != 0;
}
