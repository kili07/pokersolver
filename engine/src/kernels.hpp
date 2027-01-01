// Rechenkerne: die wenigen Schleifen, in denen fast die ganze Zeit steckt.
// kernels.inc wird mehrfach übersetzt (Basis und AVX2+FMA), beim Start
// wählt selectKernels() die passende Fassung. Es gehen nur nackte Zeiger hinein.
#pragma once
#include <cstddef>
#include <cstdint>

namespace ps {

constexpr int LANES = 8; // so viele Reichweiten-Vektoren rechnet der Showdown auf einmal

// Hände eines Spielers, nach Stärke auf einem festen River sortiert.
struct SideOrder {
  const uint16_t *idx;  // Handindex, aufsteigend nach Stärke
  const uint16_t *rank; // Stärke, gleiche Zahl = gleich stark
  int n;
};
struct SideCards {
  const uint8_t *c1, *c2; // Karten je Handindex
  int n;                  // Zahl der Hände, aufgefüllt auf ein Vielfaches von 8
  int m;                  // tatsächliche Zahl der Hände
};

// ---- Schnell-Solver -------------------------------------------------------
// Spätere Straßen laufen über einen festen kleinen Setzbaum ("Vorlage"), der für
// 8 Pots gleichzeitig gerechnet wird. Datenlage: Zeile = Hand, Spalte = Pot.
constexpr int QMAXP = 6;
struct QTNode {
  int8_t kind;     // 0 Aktion, 1 weiter (nächste Straße oder Showdown), 2 alle anderen haben gefoldet
  int8_t seat;     // wer handelt bzw. wer den Pot bekommt
  int8_t bettor;   // Sitz des Setzers oder -1
  uint8_t in;      // Sitze, die noch dabei sind
  int16_t kid[2];  // 0 = Check/Fold, 1 = Bet/Call
  int16_t slot;    // Nummer des Aktionsknotens
  int16_t cont;    // Nummer des Ausgangs bei kind 1
};
struct QTemplate {
  int m, nNodes, nSlots, nCont;
  const QTNode *nodes;
};
// Speicher einer Straße: reg/avg [slot][aktion][klasse][8]
struct QStore {
  float *reg, *avg;
  const QStore *next; // je Ausgang ein Folgespeicher, nullptr auf dem River
};
struct QEnv {
  int N, p, levels;          // Spieler, rechnender Spieler, Zahl der späteren Straßen
  int H[QMAXP], M[QMAXP];    // Hände aufgefüllt / echt
  const uint8_t *c1[QMAXP], *c2[QMAXP];
  const int16_t *same[QMAXP]; // Hand des rechnenden Spielers in der Liste von i
  const float *wt;           // Gewicht je Hand des rechnenden Spielers
  const uint8_t *bucket[2][QMAXP];
  const uint16_t *with[2][QMAXP]; int nWith[2][QMAXP]; // durch die neue Karte unmöglich
  SideOrder order[QMAXP];    // Stärke-Reihenfolge auf dem River
  int K[2];
  float corr[2];             // gleicht durch neue Karten entfallene Gegnerhände aus
  const QTemplate *tmpl;     // Index = Zahl der Spieler
  float betFrac[2];
  float forceAllin;          // All-in, wenn danach weniger als dieser Anteil vom Pot übrig bleibt
  float rake, rakeCap;
  float share[QMAXP + 1];    // Ausgleich beim Showdown mit mehreren Gegnern, Index = Zahl der Spieler
  float regDisc, avgDisc, avgAdd;
  bool train;                // sonst mit Durchschnittsstrategien auswerten
  float *pool; size_t poolRows; // Arbeitsspeicher in Zeilen zu 8 Werten
};
// Ein Runout nach Klassen, Grundlage der schnellen Lernschritte. Hände werden zu
// Klassen zusammengefasst, Karten der Hände schließen sich dort nicht mehr aus.
struct QClasses {
  const uint16_t *hand, *cls; int n; // mögliche Hände: Nummer, Turn-Klasse * 256 + River-Klasse
  const uint8_t *strat;              // River-Klasse -> Strategieklasse
  const float *weight;               // Gewicht der Range je Klasse: erst 256 River-, dann 256 Turn-Klassen
};
struct QTrain {
  int p, levels;
  QClasses c[QMAXP];
  const float *wt;     // Gewicht je Hand des rechnenden Spielers
  int Kt, Kr, Kv;      // Strategieklassen Turn und River, Wertklassen River
  float corr;          // gleicht durch neue Karten entfallene Gegnerhände aus
  const QTemplate *tmpl;
  float betFrac[2], forceAllin, rake, rakeCap;
  float regDisc, avgDisc, avgAdd;
  float *pool;
};
struct QLanes { // Stand der 8 Pots zu Beginn der Straße
  float pot[8];
  float put[QMAXP][8], rem[QMAXP][8]; // je Spieler
};

struct Kernels {
  const char *name;
  // Strategie aus Regrets (Regret Matching). H ist immer ein Vielfaches von 8.
  void (*match16)(const int16_t *r, int A, int H, float *sig);
  void (*match32)(const float *r, int A, int H, float *sig);
  // Durchschnittsstrategie normieren
  void (*norm16)(const uint16_t *s, int A, int H, float *sig);
  void (*norm32)(const float *s, int A, int H, float *sig);
  // v = Summe sig*cfv, danach Regrets und Strategiesumme fortschreiben.
  // own: eigene Reichweite als Gewicht der Strategiesumme oder nullptr.
  void (*update16)(int16_t *r, float *rs, uint16_t *s, float *ss, const float *sig,
                   const float *const *cfv, float *v, float *tmp, int A, int H,
                   float alpha, float beta, float gamma, const float *own);
  void (*update32)(float *r, float *s, const float *sig, const float *const *cfv, float *v,
                   int A, int H, float alpha, float beta, float gamma, const float *own);
  void (*mix)(const float *sig, const float *const *cfv, float *v, int A, int H);
  void (*maxOf)(const float *const *cfv, float *v, int A, int H);
  void (*mul)(const float *a, const float *b, float *out, int H);
  void (*add)(float *a, const float *b, int H);
  void (*axpy)(float *out, const float *x, float k, int H);          // out += k*x
  void (*lin2)(float *out, const float *a, float ka, const float *b, float kb, int H);
  // Showdown für bis zu 8 gegnerische Reichweiten zugleich.
  // S = 2*Gewinnmasse + Gleichstandsmasse, All = gesamte mögliche Gegnermasse.
  void (*showdown)(const float *const *reach, int lanes, const SideOrder &opp, const SideCards &oppC,
                   const SideOrder &me, const SideCards &meC, const int16_t *same,
                   float *const *S, float *const *All, float *work);
  // Nur die mögliche Gegnermasse (Karten schließen sich aus)
  void (*blockers)(const float *const *reach, int lanes, const SideCards &oppC,
                   const SideCards &meC, const int16_t *same, float *const *All, float *work);
  // y = M*x (M: Zeilen = eigene Hände) bzw. y = -M^T*x
  void (*matvec8)(const int8_t *M, int rows, int cols, const float *x, float *y);
  void (*matvec8t)(const int8_t *M, int rows, int cols, const float *x, float *y);
  void (*matvec16)(const int16_t *M, int rows, int cols, const float *x, float *y);
  void (*matvec16t)(const int16_t *M, int rows, int cols, const float *x, float *y);
  // out[l] = M*in[l] für k Vektoren zugleich. M liegt in Streifen zu 16 Zeilen, darin Spalte für Spalte.
  void (*strips)(const float *M, int cols, int strips, const float *const *in, float *const *out, int k);
  // Paarvergleich auf einem Board: M[i][j] += (a>b) - (a<b); Rang < 0 = Hand unmöglich
  void (*pairs8)(int8_t *M, const int16_t *ra, int rows, const int16_t *rb, int cols);
  void (*pairs16)(int16_t *M, const int16_t *ra, int rows, const int16_t *rb, int cols);
  // Rechnet eine Vorlage für 8 Pots. players: Spieler je Sitz, reach: Zeilen je Sitz
  // (nur Gegner), dead: Masse gefoldeter Gegner je Hand oder nullptr. Ergebnis in out (Zeilen).
  void (*qstreet)(const QEnv &E, int level, int m, const int8_t *players, const QLanes &L, const QStore &st,
                  const float *const *reach, const float *dead, float *out);
  // Lernschritt für 8 Pots auf Klassenebene, addiert den Wert jeder eigenen Hand zu out
  void (*qtrain)(const QTrain &E, int m, const int8_t *players, const QLanes &L, const QStore &st,
                 const float *const *reach, float *out);
  void (*toRows8)(const float *const *cols, int lanes, int H, float *rows);
  void (*toCols8)(const float *rows, int lanes, int H, float *const *cols);
  bool (*anyPos)(const float *x, int H); // gibt es einen Eintrag > 0?
  float (*sum)(const float *x, int H);
  float (*dot)(const float *a, const float *b, int H);
};

extern const Kernels *K;
void selectKernels(bool allowAvx2 = true);

} // namespace ps
