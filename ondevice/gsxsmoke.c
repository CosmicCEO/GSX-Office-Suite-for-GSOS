/* GSX on-device smoke test (text mode). Build with ORCA/C; see ondevice/README.md.
 * Exercises the Grid core (formulas, SANE doubles, number formats) and the GSX save/load
 * round trip. Prints one line per check; the last line says how many failed.
 * Written for a 16-bit-int target: no long long, no designated initializers. */
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "gsx_grid.h"

static int fails = 0, checks = 0;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static gx_grid *G;
static gx_sheet *S;

static void F(const char *ref, const char *f) {
  gx_u32 r; gx_u16 c; int ep = 0;
  gx_grid_parse_ref(ref, &r, &c);
  CHECK(gx_grid_set_formula(G, S, r, c, f, &ep) == 0);
}
static void IN(const char *ref, const char *t) {
  gx_u32 r; gx_u16 c;
  gx_grid_parse_ref(ref, &r, &c);
  CHECK(gx_grid_set_input(G, S, r, c, t) == 0);
}
static double numat(const char *ref) {
  gx_u32 r; gx_u16 c; gx_gcell *x;
  gx_grid_parse_ref(ref, &r, &c);
  x = gx_sheet_cell(S, r, c);
  if (!x) return -9999.0;
  if (x->type == GC_FORMULA) return x->ctype == GC_NUM ? x->cnum : -9998.0;
  return x->num;
}
static int near_(double a, double b) { return fabs(a - b) < 1e-9; }
static void show(int line, const char *what, double got, double want) {
  /* prints what the device computed, so a failure says more than "FAIL" */
  printf("  line %d %s: got %.12g want %.12g\n", line, what, got, want);
}
#define NEAR(ref, want) do { double g_ = numat(ref); checks++; if (!near_(g_, (want))) { fails++; show(__LINE__, ref, g_, (want)); } } while (0)

static void numf(const char *code, double v, char *out) {
  gx_wbuf w; unsigned n;
  gx_wb_init(&w);
  gx_numfmt(code, v, &w);
  n = (unsigned)(w.len < 60 ? w.len : 60);
  if (n) memcpy(out, w.p, n);
  out[n] = 0;
  gx_wb_free(&w);
}

int main(void) {
  char buf[64];
  gx_wbuf w;
  gx_grid *H = 0;
  int rc;

  printf("GSX smoke test: sizeof int=%u long=%u double=%u\n",
         (unsigned)sizeof(int), (unsigned)sizeof(long), (unsigned)sizeof(double));
  G = gx_grid_new();
  S = G->sheets[0];

  F("A1", "1+2*3");          F("A2", "-2^2");       F("A3", "2^3^2");
  F("A4", "10/4");           F("A5", "ROUND(1.005,2)");
  IN("B1", "10"); IN("B2", "20"); IN("B3", "30");
  F("C1", "SUM(B1:B3)");     F("C2", "AVERAGE(B1:B3)");
  F("C3", "IF(B1>5,1,2)");   F("C4", "$B$1+B$2");
  IN("D1", "100000");        F("D2", "D1*D1");      /* > 32767 and > 65535: int overflow check */
  F("D3", "SQRT(2)");
  gx_grid_recalc(G);

  NEAR("A1", 7.0);
  NEAR("A2", 4.0);
  NEAR("A3", 64.0);
  NEAR("A4", 2.5);
  NEAR("A5", 1.01);
  NEAR("C1", 60.0);
  NEAR("C2", 20.0);
  NEAR("C3", 1.0);
  NEAR("C4", 30.0);
  NEAR("D2", 10000000000.0);
  NEAR("D3", 1.4142135623731);

  /* raw double <-> bytes: 1.0 is 00 00 00 00 00 00 F0 3F in IEEE binary64, little-endian */
  { gx_wbuf d; gx_rbuf rb; double back, want101 = 1.01; static const gx_u8 one[8] = {0,0,0,0,0,0,0xF0,0x3F};
    gx_wb_init(&d); gx_wb_f64(&d, 1.0);
    CHECK(d.len == 8 && memcmp(d.p, one, 8) == 0);
    printf("1.0 bytes: %02x %02x %02x %02x %02x %02x %02x %02x\n", d.p[0], d.p[1], d.p[2], d.p[3], d.p[4], d.p[5], d.p[6], d.p[7]);
    gx_wb_f64(&d, 7.0); gx_wb_f64(&d, want101); gx_rb_init(&rb, d.p, d.len); gx_rb_f64(&rb);
    back = gx_rb_f64(&rb); CHECK(back == 7.0); back = gx_rb_f64(&rb); CHECK(back == want101);
    gx_wb_free(&d); }

  numf("0.00", 3.14159, buf);        CHECK(strcmp(buf, "3.14") == 0);
  numf("#,##0", 1234567.0, buf);     CHECK(strcmp(buf, "1,234,567") == 0);
  numf("0%", 0.256, buf);            CHECK(strcmp(buf, "26%") == 0);

  /* save, reload, recalculate, compare */
  gx_wb_init(&w);
  rc = gx_grid_save(G, &w);          CHECK(rc == 0);
  printf("saved %lu bytes\n", (unsigned long)w.len);
  rc = gx_grid_load(w.p, w.len, &H); CHECK(rc == 0 && H != 0);
  if (H) {
    gx_sheet *saved = S;
    G = H; S = H->sheets[0];
    gx_grid_recalc(H);
    NEAR("A1", 7.0);
    NEAR("C1", 60.0);
    NEAR("D2", 10000000000.0);
    G = H; (void)saved;
    gx_grid_free(H);
  }
  gx_wb_free(&w);

  printf("%d checks, %d failed\n", checks, fails);
  return fails ? 1 : 0;
}
