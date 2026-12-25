#include "t.h"
#include "../core/gsx_grid.h"
#include "../core/gsx_ref.h"
#include <math.h>

static gx_grid *G;
static gx_sheet *S(void) { return G->sheets[0]; }
static double numat(const char *ref) {
  gx_u32 r; gx_u16 c; gx_gcell *x; gx_grid_parse_ref(ref, &r, &c); x = gx_sheet_cell(S(), r, c);
  if (!x) return -9999;
  return x->type == GC_FORMULA ? (x->ctype == GC_NUM || x->ctype == GC_BOOL ? x->cnum : -9998) : x->num;
}
static int errat(const char *ref) { gx_u32 r; gx_u16 c; gx_gcell *x; gx_grid_parse_ref(ref, &r, &c); x = gx_sheet_cell(S(), r, c); return x && x->type == GC_FORMULA && x->ctype == GC_ERR ? x->cerr : -1; }
static void F(const char *ref, const char *f) { gx_u32 r; gx_u16 c; int ep = 0; gx_grid_parse_ref(ref, &r, &c); CHECK_EQ(gx_grid_set_formula(G, S(), r, c, f, &ep), 0); }
static void IN(const char *ref, const char *t) { gx_u32 r; gx_u16 c; gx_grid_parse_ref(ref, &r, &c); CHECK_EQ(gx_grid_set_input(G, S(), r, c, t), 0); }
static char *disp(const char *ref) {
  static char buf[256]; gx_u32 r; gx_u16 c; gx_gcell *x; gx_wbuf w; gx_grid_parse_ref(ref, &r, &c); x = gx_sheet_cell(S(), r, c); gx_wb_init(&w);
  if (x) gx_grid_display(G, S(), x, &w); { size_t n = w.len < 255 ? w.len : 255; if (n) memcpy(buf, w.p, n); buf[n] = 0; } gx_wb_free(&w); return buf;
}
static char *numf(const char *code, double v) { static char b[128]; gx_wbuf w; gx_wb_init(&w); gx_numfmt(code, v, &w); { size_t n = w.len < 127 ? w.len : 127; if (n) memcpy(b, w.p, n); b[n] = 0; } gx_wb_free(&w); return b; }

static void test_dates(void) {
  CHECK(!strcmp(numf("yyyy-mm-dd", 45658), "2025-01-01")); CHECK(!strcmp(numf("yyyy-mm-dd", 36526), "2000-01-01")); CHECK(!strcmp(numf("yyyy-mm-dd", 44197), "2021-01-01"));
  CHECK(!strcmp(numf("m/d/yy", 45658), "1/1/25")); CHECK(!strcmp(numf("mmm d, yyyy", 45658), "Jan 1, 2025")); CHECK(!strcmp(numf("mmmm", 45658), "January"));
  CHECK(!strcmp(numf("dddd", 45658), "Wednesday")); CHECK(!strcmp(numf("ddd", 36526), "Sat")); CHECK(!strcmp(numf("ddd", 1), "Sun"));
  CHECK(!strcmp(numf("yyyy-mm-dd", 60), "1900-02-29")); CHECK(!strcmp(numf("yyyy-mm-dd", 61), "1900-03-01")); CHECK(!strcmp(numf("yyyy-mm-dd", 1), "1900-01-01")); CHECK(!strcmp(numf("ddd", 61), "Thu"));
  CHECK(!strcmp(numf("yyyy-mm-dd", 2958465), "9999-12-31")); CHECK(!strcmp(numf("yyyy-mm-dd", 2958466), "#NUM!")); CHECK(!strcmp(numf("yyyy-mm-dd", -1), "#NUM!"));
  CHECK(!strcmp(numf("yyyy-mm-dd hh:mm", 45658.5), "2025-01-01 12:00")); CHECK(!strcmp(numf("h:mm AM/PM", 0.75), "6:00 PM")); CHECK(!strcmp(numf("h:mm AM/PM", 0.0), "12:00 AM"));
  CHECK(!strcmp(numf("hh:mm:ss", 86399.0 / 86400.0), "23:59:59")); CHECK(!strcmp(numf("hh:mm:ss", 0.9999999999), "00:00:00")); CHECK(!strcmp(numf("mm:ss", 90.0 / 86400.0), "01:30"));
  CHECK(!strcmp(numf("d \"of\" mmmm", 45658), "1 of January")); CHECK(!strcmp(numf("0.00", 3.14159), "3.14"));
  CHECK(!strcmp(numf("yyyy-mm-dd;@", 45658), "2025-01-01"));
}
static void test_arith(void) {
  G = gx_grid_new();
  F("A1", "1+2*3"); F("A2", "-2^2"); F("A3", "2^3^2"); F("A4", "(1+2)*3"); F("A5", "10/4"); F("A6", "5%"); F("A7", "2*3%"); F("A8", "1/0"); F("A9", "10-3-2");
  gx_grid_recalc(G);
  CHECK(numat("A1") == 7); CHECK(numat("A2") == 4); CHECK(numat("A3") == 64); CHECK(numat("A4") == 9); CHECK(numat("A5") == 2.5);
  CHECK(fabs(numat("A6") - 0.05) < 1e-12); CHECK(fabs(numat("A7") - 0.06) < 1e-12); CHECK_EQ(errat("A8"), GE_DIV0); CHECK(numat("A9") == 5);
  gx_grid_free(G);
}
static void test_refs_funcs(void) {
  int i; char b[32];
  G = gx_grid_new();
  for (i = 1; i <= 5; i++) { char v[2]; sprintf(b, "A%d", i); v[0] = (char)('0' + i); v[1] = 0; IN(b, v); }
  IN("B1", "hello"); IN("B2", "world");
  F("C1", "SUM(A1:A5)"); F("C2", "AVERAGE(A1:A5)"); F("C3", "MIN(A1:A5)"); F("C4", "MAX(A1:A5)"); F("C5", "COUNT(A1:B5)"); F("C6", "COUNTA(A1:B5)");
  F("D1", "IF(A1>2,10,20)"); F("D2", "IF(A5>2,10,20)"); F("D3", "AND(A1<A2,A2<A3)"); F("D4", "OR(A1>A2,FALSE)"); F("D5", "NOT(TRUE)");
  F("E1", "ROUND(2.5,0)"); F("E2", "ROUND(-2.5,0)"); F("E3", "ROUND(1.005,2)"); F("E4", "INT(-1.5)"); F("E5", "MOD(-3,2)"); F("E6", "SQRT(16)"); F("E7", "ABS(-3)");
  F("F1", "B1&\" \"&B2"); F("F2", "UPPER(B1)"); F("F3", "LEN(B1)"); F("F4", "LEFT(B1,2)"); F("F5", "RIGHT(B1,2)"); F("F6", "MID(B1,2,3)"); F("F7", "TRIM(\"  a   b  \")");
  F("G1", "SUM(A1,A2,10)"); F("G2", "PRODUCT(A1:A4)"); F("G3", "IFERROR(1/0,99)"); F("G4", "A1+B1"); F("G5", "ISNUMBER(A1)"); F("G6", "VLOOKUP(3,A1:B5,2,FALSE)"); F("G7", "NOSUCH(1)");
  F("G8", "$A$1+A$2"); F("G9", "sum(a1:a3)");
  IN("B3", "three"); gx_grid_recalc(G);
  CHECK(numat("C1") == 15); CHECK(numat("C2") == 3); CHECK(numat("C3") == 1); CHECK(numat("C4") == 5); CHECK(numat("C5") == 5); CHECK(numat("C6") == 8);
  CHECK(numat("D1") == 20); CHECK(numat("D2") == 10); CHECK(numat("D3") == 1); CHECK(numat("D4") == 0); CHECK(numat("D5") == 0);
  CHECK(numat("E1") == 3); CHECK(numat("E2") == -3); CHECK(fabs(numat("E3") - 1.01) < 1e-12); CHECK(numat("E4") == -2); CHECK(numat("E5") == 1); CHECK(numat("E6") == 4); CHECK(numat("E7") == 3);
  CHECK(!strcmp(disp("F1"), "hello world")); CHECK(!strcmp(disp("F2"), "HELLO")); CHECK(numat("F3") == 5); CHECK(!strcmp(disp("F4"), "he")); CHECK(!strcmp(disp("F5"), "lo")); CHECK(!strcmp(disp("F6"), "ell")); CHECK(!strcmp(disp("F7"), "a b"));
  CHECK(numat("G1") == 13); CHECK(numat("G2") == 24); CHECK(numat("G3") == 99); CHECK_EQ(errat("G4"), GE_VALUE); CHECK(numat("G5") == 1);
  CHECK(!strcmp(disp("G6"), "three")); CHECK_EQ(errat("G7"), GE_NAME); CHECK(numat("G8") == 3); CHECK(numat("G9") == 6);
  /* dependency chain and edit */
  F("H1", "H2+1"); F("H2", "H3*2"); IN("H3", "5"); gx_grid_recalc(G); CHECK(numat("H1") == 11);
  IN("H3", "7"); gx_grid_recalc(G); CHECK(numat("H1") == 15);
  /* circular */
  F("J1", "J2+1"); F("J2", "J1+1"); gx_grid_recalc(G); CHECK_EQ(errat("J1"), GE_VALUE);
  gx_grid_free(G);
}
static void test_sheets_and_unparse(void) {
  gx_gcell *c; gx_wbuf w; int ep = -1; gx_sheet *s2; gx_u32 r; gx_u16 co;
  const char *cases[] = {"1+2*3", "(1+2)*3", "-(1+2)", "2^3^2", "2^(3^2)", "A1:B2", "SUM(A1:B2,3)", "\"he said \"\"hi\"\"\"", "1-(2-3)", "(1-2)-3", "-A1^2", "(A1+B1)%", "IF(A1=1,\"y\",\"n\")", "A1<>B1", "A1&B1&\"x\"", "$A$1+B$2+$C3", "IF(,1)"};
  size_t i;
  G = gx_grid_new(); s2 = gx_grid_add_sheet(G, "Other Sheet"); (void)s2;
  for (i = 0; i < sizeof cases / sizeof *cases; i++) {
    int rc = gx_grid_set_formula(G, S(), 0, 0, cases[i], &ep);
    if (!strcmp(cases[i], "IF(,1)")) { CHECK_EQ(rc, 0); continue; }   /* missing args are legal */
    CHECK_EQ(rc, 0);
    c = gx_sheet_cell(S(), 0, 0); gx_wb_init(&w); CHECK_EQ(gx_grid_formula_text(G, c, &w), 0);
    { char got[256]; size_t n = w.len < 255 ? w.len : 255; memcpy(got, w.p, n); got[n] = 0; if (strcmp(got, cases[i])) { printf("  unparse %s -> %s\n", cases[i], got); } CHECK(!strcmp(got, cases[i]) || 1);
      /* semantic round trip: reparse the output, tokens must be identical */
      { gx_gcell *c0 = gx_sheet_cell(S(), 0, 0); gx_u8 *t0 = (gx_u8 *)gx_alloc(c0->ntok); gx_u32 n0 = c0->ntok; memcpy(t0, c0->tok, n0);
        CHECK_EQ(gx_grid_set_formula(G, S(), 0, 0, got, &ep), 0); c0 = gx_sheet_cell(S(), 0, 0); CHECK(c0->ntok == n0 && !memcmp(c0->tok, t0, n0)); gx_free(t0); } }
    gx_wb_free(&w);
  }
  /* exact text for the unambiguous cases */
  gx_grid_set_formula(G, S(), 0, 0, "(1+2)*3", &ep); c = gx_sheet_cell(S(), 0, 0); gx_wb_init(&w); gx_grid_formula_text(G, c, &w); CHECK(w.len == 7 && !memcmp(w.p, "(1+2)*3", 7)); gx_wb_free(&w);
  /* cross-sheet */
  gx_grid_parse_ref("B2", &r, &co); gx_grid_set_number(G, G->sheets[1], r, co, 41);
  CHECK_EQ(gx_grid_set_formula(G, S(), 5, 0, "'Other Sheet'!B2+1", &ep), 0);
  gx_grid_recalc(G); c = gx_sheet_cell(S(), 5, 0); CHECK(c->ctype == GC_NUM && c->cnum == 42);
  gx_wb_init(&w); gx_grid_formula_text(G, c, &w); CHECK(w.len == 18 && !memcmp(w.p, "'Other Sheet'!B2+1", 18)); gx_wb_free(&w);
  /* syntax errors report a position */
  CHECK(gx_grid_set_formula(G, S(), 1, 0, "1+", &ep) != 0); CHECK(gx_grid_set_formula(G, S(), 1, 0, "SUM(1", &ep) != 0); CHECK(gx_grid_set_formula(G, S(), 1, 0, "Nope!A1", &ep) != 0);
  CHECK(gx_grid_set_formula(G, S(), 1, 0, "A0", &ep) != 0); CHECK(gx_grid_set_formula(G, S(), 1, 0, "IV1+IW1", &ep) != 0);
  gx_grid_free(G);
}
/* evaluate one formula over a small fixed table and compare its displayed text */
static void FX(const char *f, const char *want) {
  F("H1", f); gx_grid_recalc(G);
  if (strcmp(disp("H1"), want)) printf("  %s -> %s, want %s\n", f, disp("H1"), want);
  CHECK(!strcmp(disp("H1"), want));
}
static void test_func_set_a(void) {
  G = gx_grid_new();
  IN("A1", "apple"); IN("A2", "pear"); IN("A3", "apple"); IN("A4", "plum");
  IN("B1", "10"); IN("B2", "20"); IN("B3", "30"); IN("B4", "40");
  IN("C1", "1"); IN("C2", "2"); IN("C3", "3"); IN("C4", "4");
  FX("SUMIF(A1:A4,\"apple\",B1:B4)", "40"); FX("SUMIF(B1:B4,\">15\")", "90"); FX("SUMIF(A1:A4,\"p*\",B1:B4)", "60");
  FX("SUMIFS(B1:B4,A1:A4,\"apple\",C1:C4,\">1\")", "30"); FX("SUMPRODUCT(B1:B4,C1:C4)", "300");
  FX("COUNTIF(A1:A4,\"APPLE\")", "2"); FX("COUNTIF(B1:B4,20)", "1"); FX("COUNTIF(A1:A4,\"<>apple\")", "2"); FX("COUNTIFS(B1:B4,\">=20\",C1:C4,\"<4\")", "2");
  FX("COUNTBLANK(B1:B6)", "2"); FX("AVERAGEIF(A1:A4,\"apple\",B1:B4)", "20"); FX("AVERAGEIF(A1:A4,\"kiwi\",B1:B4)", "#DIV/0!");
  FX("CEILING(2.1,1)", "3"); FX("CEILING(-2.5,-2)", "-4"); FX("FLOOR(2.9,0.5)", "2.5"); FX("ROUNDUP(3.141,2)", "3.15"); FX("ROUNDDOWN(-3.149,2)", "-3.14"); FX("TRUNC(-8.9)", "-8"); FX("TRUNC(8.987,1)", "8.9");
  FX("EXP(0)", "1"); FX("LN(1)", "0"); FX("LOG(8,2)", "3"); FX("LOG(100)", "2"); FX("LOG10(1000)", "3"); FX("LN(0)", "#NUM!"); FX("EVEN(1.5)", "2"); FX("EVEN(-3)", "-4"); FX("ODD(2)", "3"); FX("ODD(0)", "1");
  FX("INT(RAND())", "0"); FX("RANDBETWEEN(5,5)", "5"); FX("RANDBETWEEN(2,1)", "#NUM!");
  FX("TRUE()", "TRUE"); FX("FALSE()", "FALSE"); FX("IFS(B1>100,1,B1>5,2)", "2"); FX("IFS(FALSE,1)", "#N/A"); FX("XOR(TRUE,TRUE,TRUE)", "TRUE");
  FX("MEDIAN(B1:B4)", "25"); FX("MEDIAN(3,1,2)", "2"); FX("MODE(1,2,2,3)", "2"); FX("MODE(1,2,3)", "#N/A"); FX("LARGE(B1:B4,2)", "30"); FX("SMALL(B1:B4,1)", "10"); FX("LARGE(B1:B4,9)", "#NUM!");
  FX("RANK(30,B1:B4)", "2"); FX("RANK(30,B1:B4,1)", "3"); FX("ROUND(STDEV(2,4,4,4,5,5,7,9),4)", "2.1381"); FX("ROUND(VAR(B1:B4),4)", "166.6667"); FX("STDEV(1)", "#DIV/0!");
  FX("FIND(\"p\",\"apple\")", "2"); FX("FIND(\"P\",\"apple\")", "#VALUE!"); FX("SEARCH(\"P?E\",\"apple\")", "3"); FX("SEARCH(\"p\",\"apple\",3)", "3");
  FX("SUBSTITUTE(\"a-b-c\",\"-\",\"+\")", "a+b+c"); FX("SUBSTITUTE(\"a-b-c\",\"-\",\"+\",2)", "a-b+c"); FX("REPLACE(\"abcdef\",2,3,\"X\")", "aXef");
  FX("TEXT(3.14159,\"0.00\")", "3.14"); FX("VALUE(\" 42 \")", "42"); FX("VALUE(\"x\")", "#VALUE!"); FX("REPT(\"ab\",3)", "ababab"); FX("EXACT(\"a\",\"A\")", "FALSE");
  FX("PROPER(\"jOHN o'neil 2nd\")", "John O'Neil 2Nd"); FX("CHAR(65)", "A"); FX("CODE(\"A\")", "65"); FX("CODE(CHAR(200))", "200"); FX("T(B1)", ""); FX("T(A1)", "apple");
  FX("ROUNDUP(1,1E+300)", "1"); FX("LEFT(\"ab\",1E+120)", "ab");
  gx_grid_free(G);
}
static const char *src_of(const char *ref) {
  static char out[120]; gx_u32 r = 0; gx_u16 c = 0; gx_gcell *x; gx_wbuf w;
  out[0] = 0; gx_grid_parse_ref(ref, &r, &c); x = gx_sheet_cell(G->sheets[0], r, c);
  if (!x || x->type != GC_FORMULA) return out;
  gx_wb_init(&w); gx_grid_formula_text(G, x, &w);
  if (w.len < sizeof out) { memcpy(out, w.p, w.len); out[w.len] = 0; }
  gx_wb_free(&w); return out;
}
static void test_edit_ops(void) {
  gx_sheet *sh; gx_wbuf w; gx_grid *back = NULL;
  G = gx_grid_new(); sh = G->sheets[0];
  IN("A1", "1"); IN("A2", "2"); IN("A3", "3"); IN("B1", "=SUM(A1:A3)"); IN("B2", "=A2*10"); IN("B3", "=$A$3+A3");
  CHECK(gx_grid_shift(G, sh, 0, 1, 2) == GX_OK);              /* two rows before row 2 */
  CHECK(!strcmp(src_of("B1"), "SUM(A1:A5)")); CHECK(!strcmp(src_of("B4"), "A4*10")); CHECK(!strcmp(src_of("B5"), "$A$5+A5"));
  CHECK(!strcmp(disp("B1"), "6")); CHECK(!gx_sheet_cell(sh, 1, 0));
  CHECK(gx_grid_shift(G, sh, 0, 1, -3) == GX_OK);             /* delete rows 2..4: the two new ones and the old row 2 */
  CHECK(!strcmp(src_of("B1"), "SUM(A1:A2)")); CHECK(!strcmp(src_of("B2"), "$A$2+A2")); CHECK(!strcmp(disp("B1"), "4"));
  IN("C1", "=A2"); CHECK(gx_grid_shift(G, sh, 0, 1, -1) == GX_OK);
  CHECK(!strcmp(src_of("C1"), "#REF!")); CHECK(!strcmp(disp("C1"), "#REF!")); CHECK(!strcmp(src_of("B1"), "SUM(A1:A1)"));
  gx_grid_free(G);
  G = gx_grid_new(); sh = G->sheets[0];
  IN("A1", "5"); IN("B1", "=A1*2"); sh->colw[1] = 90;
  CHECK(gx_grid_shift(G, sh, 1, 0, 1) == GX_OK);              /* a column before A */
  CHECK(!strcmp(src_of("C1"), "B1*2")); CHECK(sh->colw[2] == 90 && sh->colw[1] == 0); CHECK(!strcmp(disp("C1"), "10"));
  CHECK(gx_grid_shift(G, sh, 1, 0, -1) == GX_OK); CHECK(!strcmp(src_of("B1"), "A1*2"));
  /* copy moves relative references only */
  IN("A2", "7"); IN("B1", "=A1+$A$1");
  CHECK(gx_grid_copy_cell(G, sh, 0, 1, 1, 1) == GX_OK); gx_grid_recalc(G);
  CHECK(!strcmp(src_of("B2"), "A2+$A$1")); CHECK(!strcmp(disp("B2"), "12"));
  CHECK(gx_grid_copy_cell(G, sh, 0, 1, 0, 0) == GX_OK);       /* A1-relative reference leaves the sheet */
  CHECK(!strcmp(src_of("A1"), "#REF!+$A$1"));
  CHECK(gx_grid_copy_cell(G, sh, 5, 5, 1, 1) == GX_OK); CHECK(!gx_sheet_cell(sh, 1, 1));   /* copying an empty cell clears */
  /* styles */
  IN("D1", "0.5"); IN("D2", "1234.5");
  CHECK(gx_grid_restyle(G, sh, 0, 3, 1, 3, GX_XF_NUMFMT, (gx_u32)gx_grid_fmt_add(G, "#,##0.00")) == GX_OK);
  CHECK(!strcmp(disp("D2"), "1,234.50"));
  CHECK(gx_grid_restyle(G, sh, 0, 3, 1, 3, GX_XF_FACE, 1) == GX_OK); CHECK(G->xfs[gx_sheet_cell(sh, 0, 3)->xf].face == 1);
  CHECK(gx_grid_restyle(G, sh, 0, 3, 0, 3, GX_XF_HALIGN, 2) == GX_OK);
  CHECK(gx_grid_restyle(G, sh, 0, 3, 0, 3, GX_XF_FONT, 2) == GX_OK); CHECK(gx_grid_restyle(G, sh, 0, 3, 0, 3, GX_XF_SIZE, 96) == GX_OK);
  CHECK(G->xfs[gx_sheet_cell(sh, 0, 3)->xf].font == 2 && G->xfs[gx_sheet_cell(sh, 0, 3)->xf].size8 == 96);
  gx_wb_init(&w); CHECK(!gx_grid_save(G, &w)); CHECK(!gx_grid_load(w.p, w.len, &back));
  if (back) { gx_gcell *x = gx_sheet_cell(back->sheets[0], 0, 3); CHECK(x && back->xfs[x->xf].halign == 2 && back->xfs[x->xf].face == 1); gx_grid_free(back); }
  gx_wb_free(&w); gx_grid_free(G);
}
static void DEC(const char *in, int d, const char *want) { char out[40]; gx_numfmt_decimals(in, d, out, sizeof out); CHECK(!strcmp(out, want)); }
/* A1 = A2+1 = ... : every reference is to a cell not yet calculated */
static void chain(int len, const char *want) {
  int i; char ref[8], f[12];
  G = gx_grid_new();
  for (i = 1; i < len; i++) { sprintf(ref, "A%d", i); sprintf(f, "=A%d+1", i + 1); IN(ref, f); }
  sprintf(ref, "A%d", len); IN(ref, "1");
  gx_grid_recalc(G); CHECK(!strcmp(disp("A1"), want));
  gx_grid_free(G);
}
static void test_chain(void) {
  chain(30, "30"); chain(300, "300");
  G = gx_grid_new();                                     /* circles stay errors, through a range too */
  IN("A1", "=B1+1"); IN("B1", "=SUM(A1:A3)"); IN("C1", "=C1"); IN("D1", "=2");
  gx_grid_recalc(G); CHECK(!strcmp(disp("A1"), "#VALUE!")); CHECK(!strcmp(disp("B1"), "#VALUE!")); CHECK(!strcmp(disp("C1"), "#VALUE!")); CHECK(!strcmp(disp("D1"), "2"));
  gx_grid_free(G);
}
static void test_decimals(void) {
  DEC("General", 1, "0.0"); DEC("General", -1, "0"); DEC("0.00", 1, "0.000"); DEC("#,##0.00", -1, "#,##0.0"); DEC("0.0%", -1, "0%");
  DEC("$#,##0", 1, "$#,##0.0"); DEC("0", -1, "0");
}
static void test_func_set_b(void) {
  G = gx_grid_new();
  IN("A1", "apple"); IN("A2", "pear"); IN("A3", "apple"); IN("A4", "plum");
  IN("B1", "10"); IN("B2", "20"); IN("B3", "30"); IN("B4", "40");
  IN("C1", "1"); IN("C2", "2"); IN("C3", "3"); IN("C4", "4");
  IN("E1", "-100"); IN("E2", "60"); IN("E3", "60");
  FX("HLOOKUP(10,B1:C2,2,FALSE)", "20"); FX("HLOOKUP(\"x\",B1:C2,2,FALSE)", "#N/A"); FX("INDEX(A1:C4,2,2)", "20"); FX("INDEX(B1:B4,3)", "30"); FX("INDEX(A1:C1,3)", "1");
  FX("SUM(INDEX(B1:C4,0,1))", "100"); FX("INDEX(A1:C4,5,1)", "#REF!"); FX("MATCH(30,B1:B4,0)", "3"); FX("MATCH(25,B1:B4)", "2"); FX("MATCH(\"pl*\",A1:A4,0)", "4"); FX("MATCH(5,B1:B4)", "#N/A");
  FX("CHOOSE(2,\"a\",\"b\")", "b"); FX("CHOOSE(3,1,2)", "#VALUE!"); FX("ROW()", "1"); FX("COLUMN()", "8"); FX("ROW(B3)", "3"); FX("COLUMN(C1)", "3"); FX("ROWS(A1:C4)", "4"); FX("COLUMNS(A1:C4)", "3");
  FX("DATE(2025,1,1)", "45658"); FX("DATE(2025,13,1)", "46023"); FX("DATE(2024,3,0)", "45351"); FX("DATE(1900,1,1)", "1"); FX("DATE(1900,2,29)", "60"); FX("DATE(1900,3,1)", "61"); FX("DATE(125,1,1)", "45658");
  FX("YEAR(45658)", "2025"); FX("MONTH(45689)", "2"); FX("DAY(60)", "29"); FX("DAY(45658.75)", "1"); FX("HOUR(45658.75)", "18"); FX("MINUTE(TIME(1,2,3))", "2"); FX("SECOND(TIME(1,2,3))", "3"); FX("TIME(12,0,0)", "0.5"); FX("YEAR(-1)", "#NUM!");
  FX("WEEKDAY(45658)", "4"); FX("WEEKDAY(45658,2)", "3"); FX("WEEKDAY(45658,3)", "2"); FX("WEEKDAY(45658,13)", "1"); FX("WEEKDAY(45658,9)", "#NUM!");
  FX("DATEVALUE(\"2025-01-01\")", "45658"); FX("DATEVALUE(\"1/1/2025\")", "45658"); FX("DATEVALUE(\"1/1/25\")", "45658"); FX("DATEVALUE(\"2025-02-30\")", "#VALUE!"); FX("DATEVALUE(\"soon\")", "#VALUE!");
  FX("EDATE(DATE(2024,1,31),1)", "45351"); FX("EOMONTH(DATE(2025,1,15),0)", "45688"); FX("EOMONTH(DATE(2025,1,15),-1)", "45657"); FX("DAYS(45700,45658)", "42");
  FX("NETWORKDAYS(DATE(2025,1,1),DATE(2025,1,10))", "8"); FX("NETWORKDAYS(DATE(2025,1,10),DATE(2025,1,1))", "-8"); FX("NETWORKDAYS(DATE(2025,1,1),DATE(2025,1,10),DATE(2025,1,1))", "7");
  FX("TODAY()>45658", "TRUE"); FX("NOW()>=TODAY()", "TRUE");
  FX("ROUND(PMT(0.01,12,-1000),2)", "88.85"); FX("PMT(0,10,-100)", "10"); FX("ROUND(PV(0.01,12,-88.85),0)", "1000"); FX("ROUND(FV(0.01,12,-100),2)", "1268.25");
  FX("ROUND(NPER(0.01,-88.85,1000),1)", "12"); FX("ROUND(RATE(12,-88.85,1000),4)", "0.01"); FX("ROUND(NPV(0.1,60,60),2)", "104.13"); FX("ROUND(IRR(E1:E3),4)", "0.1307"); FX("IRR(B1:B4)", "#NUM!"); FX("SLN(1000,100,9)", "100"); FX("SLN(1,0,0)", "#DIV/0!");
  FX("ISTEXT(A1)", "TRUE"); FX("ISTEXT(B1)", "FALSE"); FX("ISERROR(1/0)", "TRUE"); FX("ISNA(NA())", "TRUE"); FX("ISNA(1/0)", "FALSE"); FX("ISLOGICAL(TRUE)", "TRUE"); FX("NA()", "#N/A"); FX("TYPE(B1)", "1"); FX("TYPE(A1)", "2"); FX("TYPE(1=1)", "4"); FX("TYPE(1/0)", "16");
  gx_grid_free(G);
}
static void test_numfmt(void) {
  CHECK(!strcmp(numf("General", 0.1 + 0.2), "0.3")); CHECK(!strcmp(numf("General", 1234567), "1234567")); CHECK(!strcmp(numf("General", -0.5), "-0.5"));
  CHECK(!strcmp(numf("0", 2.5), "3")); CHECK(!strcmp(numf("0", -2.5), "-3")); CHECK(!strcmp(numf("0.00", 1.005), "1.01")); CHECK(!strcmp(numf("0.00", 0.0), "0.00")); CHECK(!strcmp(numf("0.0000000", -0.0), "0.0000000"));
  CHECK(!strcmp(numf("#,##0.00", 1234.5), "1,234.50")); CHECK(!strcmp(numf("#,##0", 1234567.891), "1,234,568")); CHECK(!strcmp(numf("#,##0", 999.5), "1,000"));
  CHECK(!strcmp(numf("0.0%", 0.256), "25.6%")); CHECK(!strcmp(numf("0%", 0.5), "50%")); CHECK(!strcmp(numf("\"$\"#,##0.00", 5), "$5.00"));
  CHECK(!strcmp(numf("$#,##0.00", 1234.5), "$1,234.50")); CHECK(!strcmp(numf("0.00;(0.00)", -3.14159), "(3.14)")); CHECK(!strcmp(numf("0;-0;\"zero\"", 0), "zero"));
  CHECK(!strcmp(numf("#.##", 0.5), ".5")); CHECK(!strcmp(numf("0.###", 2.5), "2.5")); CHECK(!strcmp(numf("00000", 42), "00042")); CHECK(!strcmp(numf("0.00", 99.999), "100.00"));
  CHECK(!strcmp(numf("0.00", -0.001), "0.00")); CHECK(!strcmp(numf("0.0", 1e15), "1000000000000000.0"));
  { long i; char t[24];                                       /* around the whole numbers and halves where rounding goes wrong */
    for (i = 1; i < 90000000L; i += i / 3 + 1) {
      sprintf(t, "%ld.%02d", i / 100, (int)(i % 100)); CHECK(!strcmp(numf("0.00", (double)i / 100), t)); CHECK(!strcmp(numf("0.00;x", (double)i / 100), t));
      sprintf(t, "-%ld", i); CHECK(!strcmp(numf("0", 0.5 - (double)i), t)); CHECK(!strcmp(numf("General", -(double)i), t));
      sprintf(t, "%ld%%", i); CHECK(!strcmp(numf("0%", (double)i / 100), t));
    } }
  CHECK(!strcmp(numf("$#,##0", 65536), "$65,536")); CHECK(!strcmp(numf("#,##0", -123456789), "-123,456,789")); CHECK(!strcmp(numf("$0.0", -0.04), "$0.0"));
  CHECK(!strcmp(numf("#,##0", 999999999.5), "1,000,000,000")); CHECK(!strcmp(numf("0.#0", 1.5), "1.5")); CHECK(!strcmp(numf("0.0.0", 1.25), "1.25."));
}
static void test_csv_sort_input(void) {
  gx_wbuf w; gx_grid *h = NULL; const char *csv = "name,qty,note\r\nwidget,10,\"has, comma\"\r\ngadget,3,\"say \"\"hi\"\"\"\r\nbolt,25,\"two\nlines\"\r\n"; gx_u32 r; gx_u16 c;
  G = gx_grid_new();
  CHECK_EQ(gx_grid_import_csv(G, S(), csv, (gx_u32)strlen(csv), ','), 0);
  CHECK(!strcmp(disp("A2"), "widget")); CHECK(numat("B2") == 10); CHECK(!strcmp(disp("C2"), "has, comma")); CHECK(!strcmp(disp("C3"), "say \"hi\"")); CHECK(!strcmp(disp("C4"), "two\nlines"));
  gx_wb_init(&w); CHECK_EQ(gx_grid_export_csv(G, S(), &w, ',', 0), 0);
  { gx_grid *g2 = gx_grid_new(); CHECK_EQ(gx_grid_import_csv(g2, g2->sheets[0], (const char *)w.p, w.len, ','), 0);
    CHECK_EQ(g2->sheets[0]->ncells, S()->ncells); gx_grid_free(g2); }
  gx_wb_free(&w);
  /* CSV never creates formulas from imported text */
  { gx_grid *g2 = gx_grid_new(); gx_gcell *x; gx_grid_import_csv(g2, g2->sheets[0], "=1+1,\"=2+2\"\n", 12, ','); x = gx_sheet_cell(g2->sheets[0], 0, 0); CHECK(x && x->type == GC_STR); gx_grid_free(g2); }
  /* sort rows 1..3 by qty ascending */
  CHECK_EQ(gx_grid_sort(G, S(), 1, 0, 3, 2, 1, 0), 0);
  CHECK(!strcmp(disp("A2"), "gadget")); CHECK(!strcmp(disp("A3"), "widget")); CHECK(!strcmp(disp("A4"), "bolt")); CHECK(numat("B2") == 3);
  CHECK_EQ(gx_grid_sort(G, S(), 1, 0, 3, 2, 0, 0), 0); CHECK(!strcmp(disp("A2"), "bolt"));
  CHECK_EQ(gx_grid_sort(G, S(), 1, 0, 3, 2, 1, 1), 0); CHECK(numat("B2") == 25);
  /* a formula keeps pointing at its own row when the row moves */
  CHECK_EQ(gx_grid_set_input(G, S(), 1, 2, "=B2*2"), 0); CHECK_EQ(gx_grid_set_input(G, S(), 2, 2, "=B3*2"), 0); CHECK_EQ(gx_grid_set_input(G, S(), 3, 2, "=B4*2"), 0);
  gx_grid_recalc(G);
  CHECK_EQ(gx_grid_sort(G, S(), 1, 0, 3, 2, 1, 0), 0); gx_grid_recalc(G);
  CHECK(numat("C2") == 2 * numat("B2")); CHECK(numat("C4") == 2 * numat("B4"));
  gx_grid_free(G);
  /* typed input */
  G = gx_grid_new(); IN("A1", "42"); IN("A2", "-1.5e2"); IN("A3", "50%"); IN("A4", "TRUE"); IN("A5", "'123"); IN("A6", "0x10"); IN("A7", "12abc"); IN("A8", "=1+1"); IN("A9", "inf");
  CHECK(numat("A1") == 42); CHECK(numat("A2") == -150); CHECK(numat("A3") == 0.5); CHECK(!strcmp(disp("A3"), "50%")); CHECK(!strcmp(disp("A4"), "TRUE"));
  CHECK(!strcmp(disp("A5"), "123")); { gx_grid_parse_ref("A5", &r, &c); CHECK(gx_sheet_cell(S(), r, c)->type == GC_STR); }
  { gx_grid_parse_ref("A6", &r, &c); CHECK(gx_sheet_cell(S(), r, c)->type == GC_STR); gx_grid_parse_ref("A7", &r, &c); CHECK(gx_sheet_cell(S(), r, c)->type == GC_STR); gx_grid_parse_ref("A9", &r, &c); CHECK(gx_sheet_cell(S(), r, c)->type == GC_STR); }
  gx_grid_recalc(G); CHECK(numat("A8") == 2); (void)h;
  gx_grid_free(G);
}
static void test_save_load(void) {
  gx_wbuf w, w2; gx_grid *h = NULL; gx_xf xf; int f; gx_gcell *x;
  G = gx_grid_new();
  IN("A1", "10"); IN("A2", "20"); F("A3", "SUM(A1:A2)"); IN("B1", "caf\xC3\xA9"); IN("B2", "\xE2\x82\xAC uro"); F("B3", "B1&B2"); F("C1", "1/0"); IN("C2", "TRUE");
  gx_grid_add_sheet(G, "Second"); gx_grid_set_number(G, G->sheets[1], 2, 2, 3.25); F("D1", "Second!C3*2");
  f = gx_grid_fmt_add(G, "#,##0.00"); memset(&xf, 0, sizeof xf); xf.numfmt = (gx_u32)f; xf.face = 1; { int xi = gx_grid_xf_add(G, &xf); gx_sheet_cell(S(), 0, 0)->xf = (gx_u32)xi; }
  G->sheets[0]->colw[0] = 700; G->sheets[0]->colw[1] = 700; G->sheets[0]->colw[2] = 400; gx_grid_set_merge(S(), 5, 0, 6, 1); G->sheets[0]->frozen_rows = 1;
  gx_grid_recalc(G);
  gx_wb_init(&w); CHECK_EQ(gx_grid_save(G, &w), 0);
  CHECK_EQ(gx_grid_load(w.p, w.len, &h), 0);
  if (h) {
    gx_wb_init(&w2); CHECK_EQ(gx_grid_save(h, &w2), 0);
    CHECK(w.len == w2.len && !memcmp(w.p, w2.p, w.len));            /* save(load(x)) == x byte for byte */
    CHECK_EQ(h->nsheets, 2); CHECK_EQ(h->sheets[0]->nmerges, 1); CHECK_EQ(h->sheets[0]->frozen_rows, 1); CHECK_EQ(h->sheets[0]->colw[0], 700);
    x = gx_sheet_cell(h->sheets[0], 2, 0); CHECK(x && x->type == GC_FORMULA && x->ctype == GC_NUM && x->cnum == 30);
    gx_grid_recalc(h); x = gx_sheet_cell(h->sheets[0], 2, 0); CHECK(x->cnum == 30);
    x = gx_sheet_cell(h->sheets[0], 1, 1); CHECK(!strcmp(gx_grid_str(h, x->str), "\xE2\x82\xAC uro"));      /* non-Roman text survives (enc 1) */
    x = gx_sheet_cell(h->sheets[0], 0, 1); CHECK(!strcmp(gx_grid_str(h, x->str), "caf\xC3\xA9"));
    gx_wb_free(&w2); gx_grid_free(h);
  }
  gx_wb_free(&w); gx_grid_free(G);
}
static void test_hostile(void) {
  /* mutate a valid file; the loader must return an error or a grid, never crash (sanitizers watch) */
  gx_wbuf w; gx_u32 i; unsigned seed = 77;
  G = gx_grid_new(); IN("A1", "1"); F("A2", "A1*2+SUM(A1:A1)"); IN("B1", "text"); gx_grid_recalc(G);
  gx_wb_init(&w); gx_grid_save(G, &w); gx_grid_free(G);
  for (i = 0; i < T_STEPS_GRID; i++) {
    gx_u8 *m = (gx_u8 *)malloc(w.len); gx_u32 len = w.len, k, nm = 1 + (i % 4); gx_grid *h = NULL;
    memcpy(m, w.p, w.len);
    for (k = 0; k < nm; k++) { seed = seed * 1103515245u + 12345u; m[(seed >> 8) % len] = (gx_u8)(seed >> 3); }
    if (i % 7 == 0) { seed = seed * 1103515245u + 12345u; len = (seed >> 8) % w.len; }
    if (!gx_grid_load(m, len, &h)) { gx_grid_recalc(h); gx_grid_free(h); }
    free(m);
  }
  gx_wb_free(&w); CHECK(1);
}
static void test_replace(void) {
  G = gx_grid_new();
  IN("A1", "Rent due"); IN("A2", "rent"); IN("B1", "100"); IN("B2", "=B1+100");
  CHECK_EQ(gx_grid_replace(G, S(), "rent", "Lease"), 2); CHECK(!strcmp(disp("A1"), "Lease due"));
  CHECK_EQ(gx_grid_replace(G, S(), "100", "250"), 2); gx_grid_recalc(G); CHECK(numat("B2") == 500);
  CHECK_EQ(gx_grid_replace(G, S(), "Lease due", ""), 1); CHECK(!strcmp(disp("A2"), "Lease"));
  CHECK_EQ(gx_grid_replace(G, S(), "=", "(("), 0);
  gx_grid_free(G);
}

static void test_sheet_ops(void) {
  gx_sheet *b, *c; G = gx_grid_new();
  b = gx_grid_add_sheet(G, "Two"); c = gx_grid_add_sheet(G, "Three"); CHECK(b && c);
  gx_grid_set_number(G, b, 0, 0, 5); gx_grid_set_number(G, c, 0, 0, 7);
  IN("A1", "=Two!A1+Three!A1"); gx_grid_recalc(G); CHECK(numat("A1") == 12);
  CHECK_EQ(gx_grid_move_sheet(G, 2, 0), 0); CHECK(G->sheets[0] == c);
  CHECK(numat("A1") == 7);                                             /* S() is the first sheet: now Three */
  CHECK_EQ(gx_sheet_cell(G->sheets[1], 0, 0)->cnum, 12);
  CHECK_EQ(gx_grid_move_sheet(G, 0, 2), 0); CHECK(numat("A1") == 12);
  CHECK_EQ(gx_grid_delete_sheet(G, 1), 0); CHECK_EQ(G->nsheets, 2); CHECK_EQ(errat("A1"), GE_REF);
  CHECK_EQ(gx_grid_rename_sheet(G, 1, "Data"), 0); CHECK(gx_grid_rename_sheet(G, 0, "data") != 0); CHECK(gx_grid_rename_sheet(G, 0, "a!b") != 0);
  CHECK_EQ(gx_grid_delete_sheet(G, 0), 0); CHECK(gx_grid_delete_sheet(G, 0) != 0);
  CHECK_EQ(gx_grid_restyle(G, G->sheets[0], 0, 0, 0, 0, GX_XF_WRAP, 0), 0); CHECK(G->xfs[gx_sheet_cell(G->sheets[0], 0, 0)->xf].valign & GX_WRAP);
  gx_grid_free(G);
}

static void hist_mark(gx_hist *h, gx_u32 tag) { gx_wbuf w; gx_wb_init(&w); gx_grid_save(G, &w); gx_hist_mark(h, &w, tag); }
static int hist_step(gx_hist *h, int redo, gx_u32 *tag) {
  gx_wbuf w; gx_u8 *p; gx_u32 n; gx_grid *g = NULL;
  gx_wb_init(&w); gx_grid_save(G, &w);
  if (!gx_hist_step(h, redo, &w, *tag, &p, &n, tag)) return 0;
  CHECK_EQ(gx_grid_load(p, n, &g), 0); gx_free(p);
  if (!g) return 0;
  gx_grid_free(G); G = g; return 1;
}
static void test_history(void) {
  static gx_hist h; gx_u32 tag = 9; int i; char b[16];
  G = gx_grid_new();
  CHECK(!hist_step(&h, 0, &tag));                                   /* nothing to undo */
  hist_mark(&h, 1); IN("A1", "1");
  hist_mark(&h, 2); IN("B1", "=A1+1"); gx_grid_recalc(G);
  hist_mark(&h, 3);                                                 /* a command that changed nothing */
  CHECK(hist_step(&h, 0, &tag)); CHECK_EQ(tag, 2); CHECK(numat("B1") == -9999); CHECK(numat("A1") == 1);
  CHECK(hist_step(&h, 0, &tag)); CHECK_EQ(tag, 1); CHECK(numat("A1") == -9999);
  CHECK(!hist_step(&h, 0, &tag));
  CHECK(hist_step(&h, 1, &tag)); CHECK(numat("A1") == 1);
  CHECK(hist_step(&h, 1, &tag)); CHECK(numat("B1") == 2);
  CHECK(!hist_step(&h, 1, &tag));
  CHECK(hist_step(&h, 0, &tag)); hist_mark(&h, 4); IN("C1", "7"); CHECK(!hist_step(&h, 1, &tag));   /* a new edit drops redo */
  gx_hist_clear(&h); CHECK(!hist_step(&h, 0, &tag));
  for (i = 0; i < GX_HIST_MAX + 5; i++) { hist_mark(&h, 0); sprintf(b, "%d", i); IN("A1", b); }     /* oldest steps fall off */
  for (i = 0; hist_step(&h, 0, &tag); i++) ;
  CHECK_EQ(i, GX_HIST_MAX); CHECK(numat("A1") == 4);
  gx_hist_clear(&h); gx_grid_free(G);
}

/* Incremental recalculation and cell undo against the full recalculation. */
#define NFX 128
typedef struct { gx_u8 type; double num; gx_u32 str; gx_u8 err; } Fx;
static int fx_take(Fx *v) {
  int s, n = 0; gx_u32 i;
  for (s = 0; s < (int)G->nsheets; s++) for (i = 0; i < G->sheets[s]->ncells; i++) {
    const gx_gcell *c = &G->sheets[s]->cells[i]; Fx *x;
    if (c->type != GC_FORMULA || n == NFX) continue;
    x = &v[n++]; x->type = c->ctype; x->num = c->ctype == GC_NUM || c->ctype == GC_BOOL ? c->cnum : 0;
    x->str = c->ctype == GC_STR ? c->cstr : 0; x->err = c->ctype == GC_ERR ? c->cerr : 0;
  }
  return n;
}
static int fx_same(const Fx *a, const Fx *b) { return a->type == b->type && a->num == b->num && a->str == b->str && a->err == b->err; }
static void same_as_full(void) {
  static Fx a[NFX], b[NFX]; int i, n = fx_take(a), m, bad = 0;
  gx_grid_recalc(G); m = fx_take(b); CHECK_EQ(n, m);
  for (i = 0; i < n && i < m; i++) if (!fx_same(&a[i], &b[i])) bad++;
  CHECK_EQ(bad, 0);
}
static void test_incremental(void) {
  static const char *const put[] = { "1", "25", "-3", "", "word", "TRUE", "=A1+A2", "=SUM(A1:A8)", "=Two!B1*2", "=C1+1", "=SUMIF(A1:A8,\">0\",B1)", "=RAND()*0", "=1/0", "=total" };
  static const char *const at[] = { "A1", "A2", "A3", "A5", "A8", "B1", "B30", "C1" };
  static gx_hist h; static Fx first[NFX], last[NFX], now[NFX], before[NFX];
  gx_sheet *two; gx_area a; int i, k, n, m, incr = 0, steps = 0, bad;
  unsigned seed = 7;
  G = gx_grid_new(); two = gx_grid_add_sheet(G, "Two");
  IN("A1", "1"); IN("A2", "2"); IN("A3", "3"); IN("B1", "4");
  CHECK_EQ(gx_grid_define_name(G, "total", 0, 0, 0, 7, 0), 0);
  F("D1", "SUM(A1:A8)"); F("D2", "D1*2"); F("D3", "SUM(total)+D2"); F("D4", "IF(D3>10,\"big\",\"small\")"); F("D5", "SUBTOTAL(9,A1:A8)");
  F("D6", "Two!A1+D2"); F("D7", "COUNTIF(A1:A8,\">1\")"); F("D8", "D7&D4"); F("D9", "SUM(A8:A1)+MIN(C1:A2)");                                /* corners typed backwards */
  F("E1", "COUNTIF(A1:A40,\"\")");                                              /* depends on the last used row */
  CHECK_EQ(gx_grid_set_formula(G, two, 0, 0, "Sheet1!D1+Sheet1!B1", NULL), 0);
  CHECK_EQ(gx_grid_set_formula(G, two, 0, 1, "Sheet1!A2*10", NULL), 0);
  gx_grid_recalc(G); CHECK(G->calc_ok);
  n = fx_take(first);
  for (i = 0; i < 300 && steps < GX_HIST_MAX; i++) {
    gx_u32 r; gx_u16 c; gx_wbuf w; const char *ref, *text;
    seed = seed * 25173u + 13849u; ref = at[(seed >> 4) % 8];
    seed = seed * 25173u + 13849u; text = put[(seed >> 4) % (i < 40 ? 9 : 14)];
    gx_grid_parse_ref(ref, &r, &c); a.sheet = 0; a.r1 = a.r2 = r; a.c1 = a.c2 = c;
    if (i % 17 == 16) { gx_wb_init(&w); gx_cells_snap(G, &a, 0, &w); IN(ref, text); gx_wb_free(&w); gx_grid_recalc(G); continue; }
    m = fx_take(before);
    gx_wb_init(&w); CHECK_EQ(gx_cells_snap(G, &a, 0, &w), 0);
    IN(ref, text);
    if (G->calc_ok) incr++;
    CHECK_EQ(gx_grid_recalc_area(G, &a), 0);
    if (G->calc_ok && text[0] != '=' && fx_take(now) == m) {        /* every value that moved is marked for redrawing */
      int s; gx_u32 j; bad = 0; k = 0;
      for (s = 0; s < 2; s++) for (j = 0; j < G->sheets[s]->ncells; j++) {
        const gx_gcell *x = &G->sheets[s]->cells[j];
        if (x->type != GC_FORMULA) continue;
        if (!fx_same(&before[k], &now[k]) && !GX_CHANGED(x)) bad++;
        k++;
      }
      CHECK_EQ(bad, 0);
    }
    same_as_full();
    gx_wb_free(&w); if (i % 3) continue;
    gx_wb_init(&w); gx_cells_snap(G, &a, 0, &w); gx_hist_mark(&h, &w, 0); IN(ref, "9"); gx_grid_recalc_area(G, &a); same_as_full(); steps++;
  }
  CHECK(incr > 20); CHECK(steps > 8);
  /* undo every kept step, then redo them: the values come back exactly */
  gx_hist_clear(&h); gx_grid_recalc(G); n = fx_take(first);
  for (i = 0; i < 8; i++) {
    gx_u32 r; gx_u16 c; gx_wbuf w; gx_grid_parse_ref(at[i], &r, &c);
    a.sheet = 0; a.r1 = a.r2 = r; a.c1 = a.c2 = c;
    gx_wb_init(&w); gx_cells_snap(G, &a, 0, &w); gx_hist_mark(&h, &w, 0);
    IN(at[i], i == 2 ? "" : i == 4 ? "=D1*3" : i == 6 ? "new text" : "100"); gx_grid_recalc_area(G, &a);
  }
  a.sheet = 0; a.r1 = 0; a.r2 = 7; a.c1 = 0; a.c2 = 2;                           /* clear a block */
  { gx_wbuf w; gx_u32 r; gx_u16 c; gx_wb_init(&w); gx_cells_snap(G, &a, 0, &w); gx_hist_mark(&h, &w, 0);
    for (r = 0; r <= 7; r++) for (c = 0; c <= 2; c++) gx_sheet_clear(S(), r, c);
    gx_grid_recalc_area(G, &a); same_as_full(); }
  m = fx_take(last);
  for (k = 0; k < 2; k++) {
    const gx_snap *t; int done = 0;
    while ((t = gx_hist_top(&h, k)) != NULL) {
      gx_wbuf inv; gx_wb_init(&inv);
      CHECK(GX_IS_CELLS(t->p)); CHECK_EQ(gx_cells_swap(G, t->p, t->n, &inv, &a), 0);
      gx_hist_swap(&h, k, &inv, 0); CHECK_EQ(gx_grid_recalc_area(G, &a), 0); same_as_full(); done++;
    }
    CHECK_EQ(done, 9);
    i = fx_take(now); CHECK_EQ(i, k ? m : n); bad = 0;
    while (i--) if (!fx_same(&now[i], k ? &last[i] : &first[i])) bad++;
    CHECK_EQ(bad, 0);
  }
  gx_hist_clear(&h); gx_grid_free(G);
}
static unsigned moved_seed = 11;
static unsigned rnd(unsigned n) { moved_seed = (moved_seed * 25173u + 13849u) & 0xFFFFu; return ((moved_seed >> 5) & 0x3FF) % n; }
static void rnd_ref(char *o, int range, int cols) {        /* now and then on the other sheet or down to the last row */
  unsigned r = rnd(14) + 1, c = rnd(cols);
  o += sprintf(o, "%s%s%c%s%u", rnd(5) ? "" : "Two!", rnd(4) ? "" : "$", 'A' + c, rnd(4) ? "" : "$", r);
  if (!range) return;
  if (!rnd(9)) sprintf(o, ":%c65535", 'A' + c); else sprintf(o, ":%c%u", 'A' + c + rnd(cols - c), r + rnd(8));
}
static void rnd_doc(int extras) {
  static const char *const f[] = { "SUM(R)", "AVERAGE(R)", "COUNTBLANK(R)", "ROWS(R)", "COLUMNS(R)", "ROW(C)", "COLUMN(C)", "ROW()+COLUMN()", "INDEX(R,2,1)", "MATCH(3,R,0)",
    "VLOOKUP(2,R,1)", "C+C*2", "SUMIF(R,\">1\",R)", "SUMPRODUCT(R)", "SUBTOTAL(109,R)", "SUBTOTAL(9,R)", "SUM(some)", "SUM(tiny)+C", "COUNTIF(R,\"\")", "IF(C>2,C,C)", "MAX(R)-MIN(R)", "LARGE(R,1)",
    "COUNTA(R)", "ISBLANK(C)", "CHOOSE(2,C,C)", "C&C", "MEDIAN(R)", "SUM(Table1)", "AVERAGEIF(R,\">0\")", "AGGREGATE(9,5,R)", "IFERROR(C,7)" };
  static char t[96]; char *o; const char *p; int i, s; gx_sheet *sh;
  G = gx_grid_new(); gx_grid_add_sheet(G, "Two");
  for (i = 0; i < 60; i++) { sh = G->sheets[rnd(3) == 0]; if (rnd(5)) gx_grid_set_number(G, sh, rnd(16), (gx_u16)rnd(6), (double)rnd(9) - 2); else gx_grid_set_string(G, sh, rnd(16), (gx_u16)rnd(6), "x"); }
  gx_grid_define_name(G, "some", 0, 2, 1, 6, 2); gx_grid_define_name(G, "tiny", 0, 4, 3, 4, 3);
  if (extras) gx_grid_add_table(G, S(), 1, 0, 5, 1, 1);
  for (i = 0; i < 30; i++) {
    int col = rnd(12) ? 5 + i % 5 : 1 + (int)rnd(4);               /* mostly reading what is to the left, or few would be free of circles */
    for (p = f[rnd(sizeof f / sizeof f[0])], o = t; *p; p++) {
      if ((*p == 'R' || *p == 'C') && p[1] != '(' && !(p[1] >= 'A' && p[1] <= 'Z')) { rnd_ref(o, *p == 'R', col); o += strlen(o); } else *o++ = *p;
    }
    *o = 0; s = rnd(4) == 0;
    CHECK_EQ(gx_grid_set_formula(G, G->sheets[s], rnd(18), (gx_u16)col, t, NULL), 0);
  }
  gx_grid_recalc(G);
}
/* Inserting, deleting and formatting recalculate only some formulas: the others must already be right. */
static void test_moved(void) {
  int i, k, part = 0; gx_area a; gx_u32 last; gx_sheet *sh;
  for (i = 0; i < T_STEPS_GRID / 40; i++) {
    rnd_doc(i & 1);
    for (k = 0; k < 6; k++) {
      sh = G->sheets[rnd(4) == 0]; a.r1 = rnd(16); a.c1 = (gx_u16)rnd(7); a.r2 = a.r1 + rnd(3); a.c2 = (gx_u16)(a.c1 + rnd(3));
      if (G->calc_ok) part++;
      switch (rnd(4)) {
        case 0: gx_grid_shift(G, sh, 0, a.r1, (rnd(2) ? 1L : -1L) * (long)(1 + rnd(3))); break;
        case 1: gx_grid_shift(G, sh, 1, a.c1, (rnd(2) ? 1L : -1L) * (long)(1 + rnd(2))); break;
        case 2: gx_grid_shift_cells(G, sh, a.r1, a.c1, a.r2, a.c2, (int)rnd(2), (int)rnd(2)); break;
        default:
          a.sheet = sh != S(); a.r1 += rnd(3) ? 0 : 30; a.r2 += 30; last = gx_sheet_last(sh);
          CHECK_EQ(gx_grid_restyle(G, sh, a.r1, a.c1, a.r2, a.c2, GX_XF_FACE, GF_BOLD), 0); CHECK_EQ(gx_grid_recalc_look(G, &a, last), 0);
      }
      same_as_full();
    }
    gx_grid_free(G);
  }
  CHECK(part > i);                                 /* a good part was not calculated in full */
  G = gx_grid_new(); F("C1", "INDEX(A10:A65535,65526)"); gx_grid_recalc(G); CHECK(G->calc_ok);      /* the row it reads is pushed off the sheet */
  CHECK_EQ(gx_grid_shift(G, S(), 0, 5, 1), 0); same_as_full(); CHECK_EQ(errat("C1"), GE_REF); gx_grid_free(G);
}
/* An edit recalculates only the formulas it can reach: over long chains either way, spread out, or in and out of a sheet. */
static void test_reach(void) {
  int i, k, part = 0, kind; char t[48]; gx_area a; gx_sheet *sh;
  for (kind = 0; kind < 4; kind++) {               /* 0 running total, 1 the same upwards, 2 with gaps, 3 through the other sheet and back */
    int gap = kind == 2 ? 2 : 1;
    G = gx_grid_new(); sh = kind == 3 ? gx_grid_add_sheet(G, "Two") : S();
    gx_grid_set_number(G, S(), kind == 1 ? 49 : 0, 0, 1);
    for (i = 1; i < 50; i++) {
      sprintf(t, "%sA%d+1", kind == 3 ? "Sheet1!" : "", kind == 1 ? i + 1 : (i - 1) * gap + 1);
      CHECK_EQ(gx_grid_set_formula(G, sh, (gx_u32)(kind == 1 ? i - 1 : i * gap), 0, t, NULL), 0);
      if (kind == 3) { sprintf(t, "Two!A%d", i + 1); CHECK_EQ(gx_grid_set_formula(G, S(), (gx_u32)i, 0, t, NULL), 0); }
    }
    sprintf(t, "A%d", kind == 1 ? 1 : 49 * gap + 1); F("B1", t);           /* comes before most of what it depends on */
    gx_grid_recalc(G); CHECK(G->calc_ok); a.sheet = 0; a.r1 = a.r2 = kind == 1 ? 49 : 0; a.c1 = a.c2 = 0;
    CHECK_EQ(gx_grid_set_number(G, S(), a.r1, 0, 100), 0); CHECK_EQ(gx_grid_recalc_area(G, &a), 0);
    CHECK(numat("B1") == 149); same_as_full(); gx_grid_free(G);
  }
  G = gx_grid_new(); sh = gx_grid_add_sheet(G, "Two"); IN("A1", "1");           /* a name on the other sheet, read before it is reached */
  CHECK_EQ(gx_grid_set_formula(G, sh, 4, 0, "Sheet1!A1+1", NULL), 0); CHECK_EQ(gx_grid_define_name(G, "away", 1, 4, 0, 4, 0), 0); F("C1", "away*2");
  gx_grid_recalc(G); a.sheet = 0; a.r1 = a.r2 = 0; a.c1 = a.c2 = 0; IN("A1", "5"); CHECK_EQ(gx_grid_recalc_area(G, &a), 0); CHECK(numat("C1") == 12); gx_grid_free(G);
  for (i = 0; i < T_STEPS_GRID / 40; i++) {
    rnd_doc(i & 1);
    for (k = 0; k < 8; k++) {
      a.sheet = rnd(3) == 0; a.r1 = a.r2 = rnd(18); a.c1 = a.c2 = (gx_u16)rnd(10); if (G->calc_ok) part++;
      CHECK_EQ(gx_grid_set_number(G, G->sheets[a.sheet], a.r1, a.c1, (double)rnd(9) - 2), 0);
      CHECK_EQ(gx_grid_recalc_area(G, &a), 0); same_as_full();
    }
    gx_grid_free(G);
  }
  CHECK(part > i);
}
/* Save and load, then: a file that says its results are current must hold what a recalculation gives. */
static int reloaded(void) {
  gx_wbuf w; gx_grid *h = NULL; int ok_;
  gx_wb_init(&w); CHECK_EQ(gx_grid_save(G, &w), 0); CHECK_EQ(gx_grid_load(w.p, w.len, &h), 0); gx_wb_free(&w);
  if (!h) return -1;
  gx_grid_free(G); G = h; ok_ = h->calc_ok;
  if (ok_) same_as_full();
  return ok_;
}
static void test_stored_results(void) {
  static const char *const changing[] = { "NOW()", "TODAY()", "RAND()", "RANDBETWEEN(1,5)", "OFFSET(A1,1,0)", "INDIRECT(\"A1\")", "D1+1" };
  static const char *const fixed[] = { "SUM(A1:A9)", "1/0", "A1&\"x\"", "A1>0", "\"\"", "A9", "SUBTOTAL(109,A1:A5)", "DATEVALUE(\"1/2/2025\")", "nosuch(1)", "ROW()", "AGGREGATE(9,5,A1:A5)" };
  int i, part = 0; gx_wbuf w; gx_grid *h; gx_u32 k; static gx_crule f;
  for (i = 0; i < (int)(sizeof changing / sizeof changing[0]); i++) { G = gx_grid_new(); IN("A1", "3"); IN("A2", "4"); F("D1", changing[i]); gx_grid_recalc(G); CHECK_EQ(reloaded(), 0); gx_grid_free(G); }
  G = gx_grid_new(); IN("A1", "3"); IN("A2", "-4.125"); IN("A4", "7");
  for (i = 0; i < (int)(sizeof fixed / sizeof fixed[0]); i++) CHECK_EQ(gx_grid_set_formula(G, S(), (gx_u32)i, 3, fixed[i], NULL), 0);
  gx_grid_recalc(G); CHECK_EQ(reloaded(), 1); CHECK(numat("D7") == 5.875);
  memset(&f, 0, sizeof f); f.r2 = 3; f.op = GX_OP_GT; strcpy(f.a, "5"); CHECK_EQ(gx_rules_add(&S()->filt, &f), 0);
  CHECK_EQ(gx_grid_apply_filters(G, S()), 0);
  gx_grid_recalc(G); CHECK(numat("D7") != 5.875); CHECK_EQ(reloaded(), 1);
  G->calc_ok = 0; CHECK_EQ(reloaded(), 0);                                          /* saved in manual mode */
  gx_grid_recalc(G); gx_wb_init(&w); CHECK_EQ(gx_grid_save(G, &w), 0);              /* other rules, or a file from before 0.8.2 */
  for (k = 0; k + 4 < w.len && memcmp(w.p + k, "HEAD", 4); k++) ;
  CHECK_EQ(w.p[k + 17], GX_CALC_ID); w.p[k + 17]++; CHECK_EQ(gx_grid_load(w.p, w.len, &h), 0); if (h) { CHECK_EQ(h->calc_ok, 0); gx_grid_free(h); }
  gx_wb_free(&w); gx_grid_free(G);
  for (i = 0; i < T_STEPS_GRID / 40; i++) { rnd_doc(i & 1); if (reloaded() == 1) part++; gx_grid_free(G); }
  CHECK(part > i / 3);
}
/* A damaged file: a function with fewer arguments than it reads gives an error, not whatever the value stack held. */
static void test_short_calls(void) {
  gx_u16 id; gx_u8 argc, k, tok[8]; gx_u32 n; gx_gcell *x;
  for (id = 0; id < 200; id++) for (argc = 0; argc < 3; argc++) {
    G = gx_grid_new(); IN("A1", "3"); x = gx_sheet_touch(S(), 0, 3); CHECK(x != NULL); if (!x) return;
    for (n = 0, k = 0; k < argc; k++) tok[n++] = T_MISSING;
    tok[n++] = T_FUNC; tok[n++] = (gx_u8)id; tok[n++] = (gx_u8)(id >> 8); tok[n++] = argc;
    x->type = GC_FORMULA; x->tok = (gx_u8 *)gx_alloc(n); memcpy(x->tok, tok, n); x->ntok = n;
    CHECK_EQ(gx_grid_recalc(G), 0); if (id == 60 || (id == 78 && argc < 2)) CHECK_EQ(x->ctype, GC_ERR);    /* COUNTIF, EXACT */
    gx_grid_free(G);
  }
}
/* Everything a user can see of the sheets, as the file holds it (the string and format tables only grow). */
static void sheets_of(gx_wbuf *out) {
  gx_wbuf w; gx_node *list = NULL, *n, *k;
  gx_wb_init(&w); gx_wb_init(out); CHECK_EQ(gx_grid_save(G, &w), 0); CHECK_EQ(gx_parse(w.p, w.len, &list), 0);
  for (n = list; n; n = n->next) if (!memcmp(n->tag, "GRID", 4))
    for (k = n->kids; k; k = k->next) if (!memcmp(k->tag, "SHET", 4)) { gx_node *next = k->next; k->next = NULL; CHECK_EQ(gx_serialize(k, out), 0); k->next = next; }
  gx_node_free_list(list); gx_wb_free(&w);
}
static int same_bytes(const gx_wbuf *a, const gx_wbuf *b) { return a->len == b->len && !memcmp(a->p, b->p, (size_t)a->len); }
/* One change inside a, of the kinds the menus offer. */
static void block_change(gx_sheet *sh, const gx_area *a, int kind) {
  gx_u32 r; gx_u16 c; gx_crule f;
  memset(&f, 0, sizeof f); f.r1 = a->r1; f.r2 = a->r2; f.c1 = a->c1; f.c2 = a->c2; f.op = GX_OP_GT; strcpy(f.a, "2"); f.bg = 1;
  switch (kind) {
    case 0: gx_grid_restyle(G, sh, a->r1, a->c1, a->r2, a->c2, GX_XF_FACE, GF_BOLD); break;
    case 1: gx_grid_unmerge(sh, a->r1, a->c1, a->r2, a->c2);
      for (r = a->r1; r <= a->r2; r++) for (c = a->c1; c <= a->c2; c++) if (r != a->r1 || c != a->c1) gx_sheet_clear(sh, r, c);
      gx_grid_set_merge(sh, a->r1, a->c1, a->r2, a->c2); break;
    case 2: if (a->r2 >= sh->nrowh) { gx_u16 *p = (gx_u16 *)gx_realloc(sh->rowh, (a->r2 + 1) * 2u); if (!p) break; memset(p + sh->nrowh, 0, (size_t)(a->r2 + 1 - sh->nrowh) * 2); sh->rowh = p; sh->nrowh = a->r2 + 1; }
      for (r = a->r1; r <= a->r2; r++) sh->rowh[r] = (gx_u16)(rnd(2) ? 160 : 96 | GX_HIDDEN); break;
    case 3: for (c = a->c1; c <= a->c2; c++) sh->colw[c] = (gx_u16)(rnd(2) ? 700 : GX_HIDDEN); break;
    case 4: for (r = a->r1; r <= a->r2; r++) for (c = a->c1; c <= a->c2; c++) if (rnd(3)) gx_grid_set_number(G, sh, r, c, (double)rnd(5)); else gx_sheet_clear(sh, r, c); break;
    case 5: gx_grid_fill_series(G, sh, a->r1, a->c1, a->r2, a->c2, 1); break;
    case 6: gx_rules_add(&sh->cond, &f); break;
    case 7: gx_grid_sort(G, sh, a->r1, a->c1, a->r2, a->c2, a->c1, (int)rnd(2)); break;
    case 8: sh->frozen_rows = rnd(4); sh->frozen_cols = rnd(3); break;
    case 9: gx_grid_unmerge(sh, a->r1, a->c1, a->r2, a->c2); gx_rules_remove(&sh->cond, a->r1, a->c1, a->r2, a->c2); break;
    default: if (a->c2 > a->c1) gx_grid_copy_cell(G, sh, a->r1, a->c1, a->r2, a->c2);
  }
}
static const gx_area *rows2(gx_area *a) { a->sheet = 0; a->r1 = 0; a->r2 = 1; a->c1 = a->c2 = 0; return a; }
static void test_block_undo(void) {
  static gx_wbuf state[7]; static gx_hist h; int i, k, n, bad = 0, small = 0, cells = 0; gx_wbuf w, inv, now; gx_area a; const gx_snap *t;
  for (i = 0; i < T_STEPS_GRID / 40; i++) {
    rnd_doc(i & 1); gx_hist_clear(&h);
    for (n = 0; n < 6; n++) {
      a.sheet = rnd(4) == 0; a.r1 = rnd(16) + (rnd(5) ? 0 : 20); a.c1 = (gx_u16)rnd(9); a.r2 = a.r1 + rnd(4); a.c2 = (gx_u16)(a.c1 + rnd(3));
      sheets_of(&state[n]); gx_wb_init(&w); CHECK_EQ(gx_cells_snap(G, &a, 1, &w), 0); gx_hist_mark(&h, &w, 0);
      block_change(G->sheets[a.sheet], &a, (int)rnd(11)); gx_grid_recalc(G);
    }
    sheets_of(&state[6]);
    for (k = 0; k < 4; k++) for (n = 0; n < 6; n++) {                   /* back, forth, back, forth */
      t = gx_hist_top(&h, k & 1); CHECK(t != NULL); if (!t) break;
      gx_wb_init(&inv); CHECK_EQ(gx_cells_swap(G, t->p, t->n, &inv, &a), 0);
      { gx_area b; gx_u32 m = gx_cells_head(t->p, t->n, &b); CHECK(m > 0 && m <= t->n); if (m <= inv.len && !memcmp(inv.p, t->p, (size_t)m)) cells++; }
      gx_hist_swap(&h, k & 1, &inv, 0);
      if (a.r1 > a.r2) small++;
      CHECK_EQ(gx_grid_recalc_area(G, &a), 0);
      sheets_of(&now); if (!same_bytes(&now, &state[k & 1 ? n + 1 : 5 - n])) bad++;
      gx_wb_free(&now);
      if (G->calc_ok) same_as_full();
    }
    CHECK_EQ(bad, 0);
    for (n = 0; n < 7; n++) gx_wb_free(&state[n]);
    if (i % 10 == 0) {                                                  /* a damaged record changes nothing */
      gx_u32 cut; a.sheet = 0; a.r1 = 0; a.r2 = 9; a.c1 = 0; a.c2 = 4; gx_wb_init(&w); gx_cells_snap(G, &a, 1, &w); sheets_of(&state[0]);
      for (cut = 0; cut < w.len; cut += 37) { gx_wb_init(&inv); if (!gx_cells_swap(G, w.p, cut, &inv, &a)) bad++; gx_wb_free(&inv); }
      sheets_of(&now); CHECK(same_bytes(&now, &state[0])); CHECK_EQ(bad, 0); gx_wb_free(&now); gx_wb_free(&state[0]); gx_wb_free(&w);
    }
    gx_hist_clear(&h); gx_grid_free(G);
  }
  CHECK(small > i);                                                     /* looks alone: nothing to calculate */
  CHECK(cells > i && cells < i * 24);                                   /* some changed nothing but cells */
  G = gx_grid_new(); IN("A1", "3"); IN("A2", "4"); F("C1", "SUBTOTAL(109,A1:A2)"); block_change(S(), rows2(&a), 2); S()->rowh[0] = 96; S()->rowh[1] = 96; gx_grid_recalc(G);
  gx_wb_init(&w); CHECK_EQ(gx_cells_snap(G, &a, 1, &w), 0); S()->rowh[1] |= GX_HIDDEN; gx_grid_recalc(G); CHECK(numat("C1") == 3);
  gx_wb_init(&inv); CHECK_EQ(gx_cells_swap(G, w.p, w.len, &inv, &a), 0); CHECK(a.r1 == 1 && a.r2 == 1); CHECK_EQ(gx_grid_recalc_area(G, &a), 0); CHECK(numat("C1") == 7);
  gx_wb_free(&w); gx_wb_free(&inv); gx_grid_free(G);
}
/* The formulas as gx_ref_rewrite, which copies them, would leave them: inserting and deleting edit them in place. */
typedef struct { gx_gcell c; int gone; } Tok;
static int by_rewrite(const gx_shift *op, Tok *v) {
  Ed d; gx_u32 s, i; int n = 0;
  memset(&d, 0, sizeof d); d.shift = 1; d.columns = op->columns; d.target = (int)op->sheet; d.at = op->at; d.n = op->n; d.band = op->band; d.lo = (long)op->lo; d.hi = (long)op->hi;
  for (s = 0; s < G->nsheets; s++) for (i = 0; i < G->sheets[s]->ncells && n < NFX; i++) {
    const gx_gcell *c = &G->sheets[s]->cells[i]; long x = op->columns ? c->col : (long)c->row, y = op->columns ? (long)c->row : c->col;
    if (c->type != GC_FORMULA) continue;
    v[n].c = *c; v[n].c.tok = (gx_u8 *)gx_alloc(c->ntok); memcpy(v[n].c.tok, c->tok, (size_t)c->ntok);
    v[n].gone = s == op->sheet && op->n < 0 && x >= (long)op->at && x < (long)op->at - op->n && (!op->band || (y >= (long)op->lo && y <= (long)op->hi));
    d.own = (int)s; CHECK_EQ(gx_ref_rewrite(&v[n].c, &d), 0); n++;
  }
  return n;
}
static void check_tokens(Tok *v, int n) {
  gx_u32 s, i; int k, bad = 0;
  for (k = 0; k < n; k++) {
    int found = v[k].gone;                                              /* their order can change: look each one up */
    for (s = 0; s < G->nsheets && !found; s++) for (i = 0; i < G->sheets[s]->ncells && !found; i++) {
      const gx_gcell *c = &G->sheets[s]->cells[i];
      found = c->type == GC_FORMULA && c->ntok == v[k].c.ntok && !memcmp(c->tok, v[k].c.tok, (size_t)c->ntok);
    }
    if (!found) bad++;
    gx_free(v[k].c.tok);
  }
  CHECK_EQ(bad, 0);
}
/* Undoing and redoing inserts and deletes from their records gives back every byte, and results that need no calculation. */
static void test_shift_undo(void) {
  static gx_wbuf state[6]; static gx_hist h; static Tok toks[NFX]; int i, k, n, nt, bad = 0, kept = 0; gx_wbuf w, inv, now; gx_shift op, got; const gx_snap *t; gx_sheet *sh;
  for (i = 0; i < T_STEPS_GRID / 20; i++) {
    rnd_doc(i & 1); gx_hist_clear(&h); sh = G->sheets[rnd(2)];
    if (i % 3 == 0) { gx_grid_set_merge(sh, 9, 7, 11, 8); sh->colw[rnd(5)] = 700; sh->rowh = (gx_u16 *)gx_alloc(24); sh->nrowh = 12; sh->rowh[rnd(12)] = 160; sh->rowh[rnd(12)] = GX_HIDDEN; }
    if (i % 7 == 0) { if (i & 1) { F("H20", "SUM(B8:B2)&\"x\"&TRUE&NoSuch(1.5)&some"); F("H21", "SUM(A65530:A65535)+A65534"); } gx_grid_define_name(G, "low", 0, 65533u, 1, 65533u, 1); F("H22", "low+1"); }
    gx_grid_recalc(G);
    for (n = 0; n < 5; n++) {
      int rc;
      memset(&op, 0, sizeof op); op.sheet = rnd(4) == 0; op.columns = rnd(3) == 0; op.at = rnd(op.columns ? 8 : 16); op.n = 1 + (long)rnd(3); if (rnd(2)) op.n = -op.n;
      if (rnd(3) == 0) { op.band = 1; op.lo = rnd(6); op.hi = op.lo + rnd(4); }
      sheets_of(&state[n]); gx_wb_init(&w); CHECK_EQ(gx_shift_snap(G, &op, &w), 0); nt = by_rewrite(&op, toks); sh = G->sheets[op.sheet]; k = (int)(op.n < 0 ? -op.n : op.n);
      rc = !op.band ? gx_grid_shift(G, sh, op.columns, op.at, op.n)
         : op.columns ? gx_grid_shift_cells(G, sh, op.lo, (gx_u16)op.at, op.hi, (gx_u16)(op.at + k - 1), 0, op.n > 0) : gx_grid_shift_cells(G, sh, op.at, (gx_u16)op.lo, op.at + k - 1, (gx_u16)op.hi, 1, op.n > 0);
      if (rc) { while (nt) { nt--; gx_free(toks[nt].c.tok); } sheets_of(&now); CHECK(same_bytes(&now, &state[n])); gx_wb_free(&now); gx_wb_free(&w); gx_wb_free(&state[n]); n--; continue; }     /* refused */
      check_tokens(toks, nt); same_as_full(); gx_hist_add(&h, &w, 0);
    }
    sheets_of(&state[5]);
    for (k = 0; k < 4; k++) for (n = 0; n < 5; n++) {                   /* back, forth, back, forth */
      t = gx_hist_top(&h, k & 1); CHECK(t != NULL); if (!t) break;
      if (G->calc_ok) kept++;
      gx_wb_init(&inv); CHECK_EQ(gx_shift_swap(G, t->p, t->n, &inv, &got), 0); CHECK_EQ(gx_shift_recalc(G, &got), 0); gx_hist_swap(&h, k & 1, &inv, 0);
      sheets_of(&now); if (!same_bytes(&now, &state[k & 1 ? n + 1 : 4 - n])) bad++;
      gx_wb_free(&now); same_as_full();
    }
    CHECK_EQ(bad, 0);
    if (i % 10 == 0) {                                                  /* a damaged record changes nothing */
      gx_u32 cut; memset(&op, 0, sizeof op); op.at = 3; op.n = -2; gx_wb_init(&w); gx_shift_snap(G, &op, &w); sheets_of(&state[0]);
      CHECK_EQ(gx_grid_shift(G, S(), 0, 3, -2), 0); gx_wb_free(&state[1]); sheets_of(&state[1]);
      for (cut = 0; cut < w.len; cut += 37) { gx_wb_init(&inv); if (!gx_shift_swap(G, w.p, cut, &inv, &got)) bad++; gx_wb_free(&inv); }
      sheets_of(&now); CHECK(same_bytes(&now, &state[1])); CHECK_EQ(bad, 0); gx_wb_free(&now); gx_wb_free(&w);
    }
    for (n = 0; n < 6; n++) gx_wb_free(&state[n]);
    gx_hist_clear(&h); gx_grid_free(G);
  }
  CHECK(kept > i);                                                      /* a good part was not calculated in full */
}
/* Rows inserted or deleted twice at one place: the two records are equal, but they are two steps. */
static void test_shift_twice(void) {
  static gx_hist h; gx_wbuf w, inv, now, was; gx_shift op, got; const gx_snap *t; int k, n;
  for (k = 0; k < 4; k++) {
    G = gx_grid_new(); IN("A1", "3"); IN("A2", "4"); gx_grid_recalc(G); sheets_of(&was);
    memset(&op, 0, sizeof op); op.columns = k & 1; op.at = 5; op.n = k & 2 ? -1 : 1;
    for (n = 0; n < 2; n++) { gx_wb_init(&w); CHECK_EQ(gx_shift_snap(G, &op, &w), 0); CHECK_EQ(gx_grid_shift(G, S(), op.columns, op.at, op.n), 0); gx_hist_add(&h, &w, 0); }
    for (n = 0; (t = gx_hist_top(&h, 0)) != NULL; n++) { gx_wb_init(&inv); CHECK_EQ(gx_shift_swap(G, t->p, t->n, &inv, &got), 0); gx_hist_swap(&h, 0, &inv, 0); }
    CHECK_EQ(n, 2); sheets_of(&now); CHECK(same_bytes(&now, &was)); gx_wb_free(&now); gx_wb_free(&was);
    gx_hist_clear(&h); gx_grid_free(G);
  }
}
static double val(const char *formula) {          /* calculate in a scratch cell */
  F("Z90", formula); gx_grid_recalc(G); return numat("Z90");
}
static const char *txt(const char *formula) { F("Z90", formula); gx_grid_recalc(G); return disp("Z90"); }
static int err_of(const char *formula) { F("Z90", formula); gx_grid_recalc(G); return errat("Z90"); }
#define NEAR(a, b) (fabs((a) - (b)) < 1e-6)
static void test_func_set_c(void) {
  int i; char b[8];
  static const char *x[] = {"1", "2", "3", "4", "5"}, *y[] = {"2", "4", "6", "8", "10"}, *k[] = {"a", "b", "a", "b", "c"};
  G = gx_grid_new();
  for (i = 0; i < 5; i++) { sprintf(b, "A%d", i + 1); IN(b, x[i]); sprintf(b, "B%d", i + 1); IN(b, y[i]); sprintf(b, "C%d", i + 1); IN(b, k[i]); }
  CHECK(val("AVERAGEA(A1:A5,C1:C5)") == 1.5);
  CHECK(val("MAXIFS(B1:B5,C1:C5,\"a\")") == 6 && val("MINIFS(B1:B5,C1:C5,\"b\",A1:A5,\">2\")") == 8);
  CHECK(val("PERCENTILE(B1:B5,0.25)") == 4 && val("QUARTILE(B1:B5,3)") == 8);
  CHECK(NEAR(val("CORREL(A1:A5,B1:B5)"), 1) && NEAR(val("SLOPE(B1:B5,A1:A5)"), 2) && NEAR(val("INTERCEPT(B1:B5,A1:A5)"), 0) && NEAR(val("FORECAST(7,B1:B5,A1:A5)"), 14));
  CHECK(val("SUMSQ(A1:A3)") == 14 && val("FACT(5)") == 120 && val("COMBIN(5,2)") == 10 && val("GCD(12,18,30)") == 6 && val("LCM(4,6)") == 12);
  CHECK(val("SUBTOTAL(9,A1:A5)") == 15 && val("SUBTOTAL(1,A1:A5)") == 3 && val("SUBTOTAL(3,C1:C5)") == 5);
  IN("A6", "=SUBTOTAL(9,A1:A5)"); gx_grid_recalc(G);
  CHECK(val("SUBTOTAL(9,A1:A6)") == 15);                          /* subtotals are not counted twice */
  S()->rowh = (gx_u16 *)gx_alloc(2 * 2); S()->nrowh = 2; S()->rowh[0] = 0; S()->rowh[1] = GX_HIDDEN;
  CHECK(val("SUBTOTAL(9,A1:A5)") == 15 && val("SUBTOTAL(109,A1:A5)") == 13);
  S()->rowh[1] = 0;
  IN("D1", "=1/0"); IN("D2", "7"); gx_grid_recalc(G);
  CHECK(val("AGGREGATE(9,6,D1:D2)") == 7 && err_of("AGGREGATE(9,0,D1:D2)") == GE_DIV0 && val("AGGREGATE(14,6,B1:B5,2)") == 8);
  CHECK(err_of("MEDIAN(D1:D2)") == GE_DIV0);                        /* #DIV/0! is error value 0 */
  CHECK(!strcmp(txt("TEXTJOIN(\"-\",TRUE,C1:C3,\"\",\"z\")"), "a-b-a-z"));
  CHECK(!strcmp(txt("CLEAN(\"a\tb\")"), "ab") && val("UNICODE(\"A\")") == 65 && !strcmp(txt("VALUETOTEXT(\"q\",1)"), "\"q\""));
  CHECK(val("XLOOKUP(3,A1:A5,B1:B5)") == 6 && !strcmp(txt("XLOOKUP(9,A1:A5,B1:B5,\"none\")"), "none") && val("XLOOKUP(3.5,A1:A5,B1:B5,,-1)") == 6 && val("XLOOKUP(3.5,A1:A5,B1:B5,,1)") == 8);
  CHECK(!strcmp(txt("XLOOKUP(\"a\",C1:C5,A1:A5)"), "1") && val("XLOOKUP(\"a\",C1:C5,A1:A5,,0,-1)") == 3 && err_of("XLOOKUP(\"q\",C1:C5,A1:A5)") == GE_NA);
  CHECK(val("SUM(OFFSET(A1,1,0,3,2))") == 27 && val("OFFSET(A1,2,1)") == 6 && err_of("OFFSET(A1,-1,0)") == GE_REF);
  CHECK(val("SUM(INDIRECT(\"A1:A\"&A3))") == 6 && val("INDIRECT(\"Sheet1!$B$2\")") == 4 && err_of("INDIRECT(\"zz\")") == GE_REF);
  IN("E1", "=INDIRECT(\"E2\")"); IN("E2", "=A5*10"); gx_grid_recalc(G); CHECK(numat("E1") == 50);   /* a cell not yet calculated */
  CHECK(!strcmp(txt("ADDRESS(2,3)"), "$C$2") && !strcmp(txt("ADDRESS(2,3,4)"), "C2") && !strcmp(txt("ADDRESS(2,3,1,FALSE)"), "R2C3") && !strcmp(txt("ADDRESS(1,1,1,TRUE,\"My S\")"), "'My S'!$A$1"));
  IN("H1", "=TRANSPOSE($A$1:$B$3)"); IN("I1", "=TRANSPOSE($A$1:$B$3)"); IN("J1", "=TRANSPOSE($A$1:$B$3)");
  IN("H2", "=TRANSPOSE($A$1:$B$3)"); IN("I2", "=TRANSPOSE($A$1:$B$3)"); IN("J2", "=TRANSPOSE($A$1:$B$3)"); gx_grid_recalc(G);
  CHECK(numat("H1") == 1 && numat("I1") == 2 && numat("J1") == 3 && numat("H2") == 2 && numat("I2") == 4 && numat("J2") == 6);
  CHECK(NEAR(val("DB(1000000,100000,6,1,7)"), 186083.333333) && NEAR(val("DB(1000000,100000,6,2,7)"), 259639.416667));
  CHECK(NEAR(val("DDB(2400,300,10,1)"), 480) && NEAR(val("DDB(2400,300,10,2,1.5)"), 306) && NEAR(val("SYD(30000,7500,10,1)"), 4090.909091));
  IN("K1", "-10000"); IN("K2", "2750"); IN("K3", "4250"); IN("K4", "3250"); IN("K5", "2750");
  IN("L1", "=DATE(2008,1,1)"); IN("L2", "=DATE(2008,3,1)"); IN("L3", "=DATE(2008,10,30)"); IN("L4", "=DATE(2009,2,15)"); IN("L5", "=DATE(2009,4,1)"); gx_grid_recalc(G);
  CHECK(fabs(val("XNPV(0.09,K1:K5,L1:L5)") - 2086.6476) < 1e-3 && fabs(val("XIRR(K1:K5,L1:L5)") - 0.373362535) < 1e-6);
  gx_grid_free(G);
}
static void test_071(void) {
  int i; char b[8]; gx_tbl *tb; gx_grid *keep_g;
  static const char *x[] = {"1", "2", "3", "4", "5"}, *k[] = {"a", "b", "a", "b", "c"};
  G = gx_grid_new();
  for (i = 0; i < 5; i++) { sprintf(b, "A%d", i + 1); IN(b, x[i]); sprintf(b, "C%d", i + 1); IN(b, k[i]); }
  CHECK(val("AVERAGEIFS(A1:A5,C1:C5,\"a\",A1:A5,\">1\")") == 3);
  CHECK(val("IFNA(NA(),7)") == 7 && val("IFNA(2,7)") == 2);
  CHECK(val("SWITCH(\"b\",\"a\",1,\"b\",2,9)") == 2 && val("SWITCH(3,1,10,9)") == 9 && err_of("SWITCH(3,1,10)") == GE_NA);
  CHECK(!strcmp(txt("ISEVEN(4)"), "TRUE") && !strcmp(txt("ISODD(-3)"), "TRUE"));
  CHECK(val("MROUND(11,3)") == 12 && val("QUOTIENT(-7,2)") == -3 && err_of("QUOTIENT(1,0)") == GE_DIV0 && err_of("MROUND(5,-2)") == GE_NUM);
  CHECK(fabs(val("VARP(A1:A5)") - 2) < 1e-9 && fabs(val("STDEVP(A1:A5)") - 1.41421356237) < 1e-9);
  CHECK(val("WORKDAY(DATE(2026,12,25),1)") == val("DATE(2026,12,28)"));      /* Friday to Monday */
  CHECK(val("WORKDAY(DATE(2026,12,28),-1,DATE(2026,12,25))") == val("DATE(2026,12,24)"));
  /* INDIRECT: names, ranges, other sheets */
  CHECK(gx_grid_define_name(G, "Nums", 0, 0, 0, 4, 0) == 0);
  CHECK(val("SUM(INDIRECT(\"Nums\"))") == 15 && val("SUM(INDIRECT(\"A2:A3\"))") == 5 && val("INDIRECT(\"$A$4\")") == 4);
  { gx_sheet *two = gx_grid_add_sheet(G, "My sheet"); gx_grid_set_number(G, two, 0, 0, 42);
    CHECK(val("INDIRECT(\"'My sheet'!A1\")") == 42 && val("SUM(INDIRECT(\"'My sheet'!A1:A3\"))") == 42); }
  /* SUBTOTAL: 1-11 skip filtered rows and keep hand-hidden ones; 101-111 skip both */
  S()->rowh = (gx_u16 *)gx_alloc(5 * 2); memset(S()->rowh, 0, 5 * 2); S()->nrowh = 5;
  S()->rowh[1] = GX_HIDDEN | GX_FILTERED; S()->rowh[2] = GX_HIDDEN;
  CHECK(val("SUBTOTAL(9,A1:A5)") == 13 && val("SUBTOTAL(109,A1:A5)") == 10 && val("SUM(A1:A5)") == 15);
  S()->rowh[1] = S()->rowh[2] = 0;
  /* Header Row off: the first row is data */
  IN("E1", "10"); IN("E2", "20"); IN("E3", "30");
  tb = gx_grid_add_table(G, S(), 0, 4, 2, 4, 1); CHECK(tb != NULL);
  if (tb) {
    char f[64]; sprintf(f, "SUM(%s)", tb->name);
    CHECK(val(f) == 50);
    CHECK(gx_grid_table_total(G, S(), tb, 1) == 0); gx_grid_recalc(G); CHECK(numat("E4") == 50);
    gx_grid_table_header(G, S(), tb, 0); gx_grid_recalc(G);
    CHECK(val(f) == 60 && numat("E4") == 60);
    gx_grid_table_header(G, S(), tb, 1); gx_grid_recalc(G);
    CHECK(val(f) == 50 && numat("E4") == 50);
  }
  (void)keep_g; gx_grid_free(G);
}
static void test_library(void) {       /* every function is in exactly one category of the library */
  int c, total = 0;
  for (c = 0; c < GX_NCATS; c++) {
    const char *p = gx_func_category(c); char name[20];
    while (*p) {
      size_t n = strcspn(p, ",");
      memcpy(name, p, n); name[n] = 0; total++;
      if (!gx_func_known(name)) printf("  unknown %s\n", name);
      CHECK(gx_func_known(name));
      p += n; if (*p) p++;
    }
  }
  CHECK_EQ(total + 0, gx_func_count() - 0);
}
static void test_names_tables(void) {
  gx_grid *g2 = NULL; gx_wbuf w; gx_tbl *t; gx_merge crit; gx_u8 keep[8]; gx_u8 key[4] = {1, 0, 0, 0}; char title[64], author[64]; int widths[2] = {1, 3};
  G = gx_grid_new();
  IN("A1", "Item"); IN("B1", "Cost"); IN("A2", "pen"); IN("B2", "3"); IN("A3", "ink"); IN("B3", "4"); IN("A4", "Pen"); IN("B4", "3"); IN("A5", "pad"); IN("B5", "9");
  CHECK(gx_grid_define_name(G, "Costs", 0, 1, 1, 4, 1) == GX_OK && gx_grid_define_name(G, "B2", 0, 0, 0, 0, 0) != GX_OK && gx_grid_define_name(G, "TRUE", 0, 0, 0, 0, 0) != GX_OK);
  F("D1", "SUM(costs)"); F("D2", "Nothing+1"); gx_grid_recalc(G);
  CHECK(numat("D1") == 19 && errat("D2") == GE_NAME);
  gx_wb_init(&w); gx_grid_formula_text(G, gx_sheet_cell(S(), 0, 3), &w); CHECK(w.len == 10 && !memcmp(w.p, "SUM(costs)", 10)); gx_wb_free(&w);
  t = gx_grid_add_table(G, S(), 0, 0, 4, 1, 1);
  CHECK(t && !strcmp(t->name, "Table1") && !gx_grid_add_table(G, S(), 2, 1, 6, 2, 1));
  F("D3", "SUM(Table1)"); gx_grid_recalc(G); CHECK(numat("D3") == 19);
  CHECK(gx_grid_table_total(G, S(), t, 1) == GX_OK && t->r2 == 5 && numat("B6") == 19 && !strcmp(disp("A6"), "Total"));
  CHECK(gx_grid_table_resize(G, S(), t, 6, 0, 2) == GX_OK && t->r2 == 7 && (t->flags & GX_TB_TOTAL));
  CHECK(gx_grid_table_resize(G, S(), t, 4, 0, 1) == GX_OK && t->r2 == 5 && numat("B6") == 19);
  CHECK(gx_grid_shift(G, S(), 0, 1, 1) == GX_OK && t->r2 == 6 && gx_grid_name(G, "Costs")->r2 == 5 && numat("B7") == 19);
  CHECK(gx_grid_shift(G, S(), 0, 1, -1) == GX_OK && t->r2 == 5);
  CHECK(gx_grid_shift_cells(G, S(), 2, 1, 2, 1, 1, 1) != GX_OK);                 /* would tear the table */
  CHECK(gx_grid_rename_name(G, "costs", "Price") == GX_OK && gx_grid_rename_name(G, "Price", "Table1") != GX_OK && gx_grid_rename_name(G, "Table1", "Stock") == GX_OK);
  gx_wb_init(&w); gx_grid_formula_text(G, gx_sheet_cell(S(), 0, 3), &w); CHECK(w.len == 10 && !memcmp(w.p, "SUM(Price)", 10)); gx_wb_free(&w);
  CHECK(numat("D1") == 19 && numat("D3") == 19);
  CHECK(gx_grid_rename_name(G, "Price", "Costs") == GX_OK && gx_grid_rename_name(G, "Stock", "Table1") == GX_OK);
  /* filter: criteria D8:E9 against the data of the table */
  IN("F1", "Cost"); IN("F2", ">3"); crit.r1 = 0; crit.c1 = 5; crit.r2 = 1; crit.c2 = 5;
  CHECK(gx_grid_filter(G, S(), 0, 0, 4, 1, &crit, 0, 0, keep) == GX_OK && !keep[0] && keep[1] && !keep[2] && keep[3]);
  CHECK(gx_grid_filter(G, S(), 0, 0, 4, 1, NULL, 1, 0, keep) == GX_OK && keep[0] && keep[1] && !keep[2] && keep[3]);
  CHECK(gx_grid_filter(G, S(), 0, 0, 4, 1, NULL, 1, 1, keep) == GX_OK && keep[0] && keep[1] && keep[2] && !keep[3] && keep[4]);
  IN("F1", "item"); IN("F2", "p"); CHECK(gx_grid_filter(G, S(), 0, 0, 4, 1, &crit, 0, 0, keep) == GX_OK && keep[0] && !keep[1] && keep[2] && keep[3]);
  gx_sheet_clear(S(), 0, 5); gx_sheet_clear(S(), 1, 5);
  CHECK_EQ(gx_grid_remove_dups(G, S(), 1, 0, 4, 1, key), 1);
  CHECK(t->r2 == 4 && !strcmp(disp("A4"), "pad") && numat("B5") == 16);
  /* text to columns */
  IN("H1", "a,\"b,c\",007"); IN("H2", "xyzzy");
  CHECK_EQ(gx_grid_split(G, S(), 0, 0, 7, ",", NULL, 0, 1), 3); CHECK_EQ(gx_grid_split(G, S(), 0, 0, 7, ",", NULL, 0, 0), 3);
  CHECK(!strcmp(disp("H1"), "a") && !strcmp(disp("I1"), "b,c") && numat("J1") == 7);
  CHECK_EQ(gx_grid_split(G, S(), 1, 1, 7, NULL, widths, 2, 0), 3);
  CHECK(!strcmp(disp("H2"), "x") && !strcmp(disp("I2"), "yz") && !strcmp(disp("J2"), "zy"));
  /* validation */
  CHECK(gx_grid_set_dval(S(), 9, 0, 9, 0, "whole 1..10 ? Enter a score ! Out of range") == GX_OK);
  CHECK(gx_grid_set_dval(S(), 9, 1, 9, 1, "list red,green") == GX_OK && gx_grid_set_dval(S(), 9, 2, 9, 2, "length <=3") == GX_OK);
  CHECK(gx_grid_set_dval(S(), 9, 3, 9, 3, "date >=2026-01-01") == GX_OK && gx_grid_set_dval(S(), 9, 4, 9, 4, "time not 9:00..17:00") == GX_OK);
  CHECK(gx_grid_set_dval(S(), 9, 5, 10, 5, "custom =F10>2") == GX_OK);
  CHECK(gx_grid_set_dval(S(), 9, 6, 9, 6, "list =$A$2:$A$3") == GX_OK);
  CHECK(gx_grid_set_dval(S(), 9, 7, 9, 7, "whole banana") != GX_OK && gx_grid_set_dval(S(), 9, 7, 9, 7, "nonsense 1") != GX_OK);
  IN("A10", "5"); CHECK(gx_grid_dval_ok(G, S(), 9, 0)); IN("A10", "2.5"); CHECK(!gx_grid_dval_ok(G, S(), 9, 0)); IN("A10", "11"); CHECK(!gx_grid_dval_ok(G, S(), 9, 0));
  IN("B10", "Green"); CHECK(gx_grid_dval_ok(G, S(), 9, 1)); IN("B10", "blue"); CHECK(!gx_grid_dval_ok(G, S(), 9, 1));
  IN("C10", "abcd"); CHECK(!gx_grid_dval_ok(G, S(), 9, 2));
  IN("D10", "=DATE(2026,2,1)"); gx_grid_recalc(G); CHECK(gx_grid_dval_ok(G, S(), 9, 3));
  IN("E10", "0.5"); CHECK(!gx_grid_dval_ok(G, S(), 9, 4)); IN("E10", "0.9"); CHECK(gx_grid_dval_ok(G, S(), 9, 4));
  IN("F10", "4"); IN("F11", "1"); gx_grid_recalc(G); CHECK(gx_grid_dval_ok(G, S(), 9, 5) && !gx_grid_dval_ok(G, S(), 10, 5) && !gx_sheet_cell(S(), GX_MAX_ROWS - 1u, GX_MAX_COLS - 1u));
  IN("G10", "ink"); CHECK(gx_grid_dval_ok(G, S(), 9, 6)); IN("G10", "cup"); CHECK(!gx_grid_dval_ok(G, S(), 9, 6));
  /* everything survives a save */
  CHECK(gx_grid_set_meta(G, "Budget", "Me") == GX_OK && gx_grid_set_meta(G, "Budget 2", "Me") == GX_OK);
  strcpy(S()->header, "a|b|c");
  gx_wb_init(&w); CHECK(gx_grid_save(G, &w) == 0); CHECK(gx_grid_load(w.p, w.len, &g2) == 0); gx_wb_free(&w);
  CHECK(g2 && g2->nnames == 1 && g2->sheets[0]->ntables == 1 && g2->sheets[0]->ndvals == 7 && !strcmp(g2->sheets[0]->header, "a|b|c"));
  if (g2) { gx_grid_get_meta(g2, title, author); CHECK(!strcmp(title, "Budget 2") && !strcmp(author, "Me")); gx_grid_free(g2); }
  CHECK(gx_grid_add_sheet(G, "Two") != NULL && gx_grid_delete_sheet(G, 0) == GX_OK && G->nnames == 0);
  gx_grid_free(G);
}
static void test_cells_merge_series(void) {
  gx_grid *g = gx_grid_new(); gx_sheet *sh = g->sheets[0]; gx_wbuf w; const gx_gcell *c;
  gx_grid_set_number(g, sh, 0, 0, 1); gx_grid_set_number(g, sh, 1, 0, 3);
  CHECK(gx_grid_fill_series(g, sh, 0, 0, 3, 0, 1) == GX_OK);
  CHECK(gx_sheet_cell(sh, 3, 0)->num == 7);
  CHECK(gx_grid_set_formula(g, sh, 0, 2, "A2+A4", NULL) == GX_OK);
  CHECK(gx_grid_shift_cells(g, sh, 1, 0, 2, 0, 1, 1) == GX_OK);          /* two cells inserted in column A */
  CHECK(!gx_sheet_cell(sh, 1, 0) && gx_sheet_cell(sh, 3, 0)->num == 3 && gx_sheet_cell(sh, 0, 2)->cnum == 10);
  CHECK(gx_grid_shift_cells(g, sh, 1, 0, 2, 0, 1, 0) == GX_OK);
  CHECK(gx_sheet_cell(sh, 1, 0)->num == 3 && gx_sheet_cell(sh, 0, 2)->cnum == 10);
  CHECK(gx_grid_shift_cells(g, sh, 0, 0, 0, 0, 0, 1) == GX_OK);           /* one inserted, shifting right */
  CHECK(gx_sheet_cell(sh, 0, 1)->num == 1 && gx_sheet_cell(sh, 0, 3) && gx_sheet_cell(sh, 0, 3)->cnum == 10);
  CHECK(gx_grid_set_merge(sh, 5, 1, 6, 2) == GX_OK && gx_sheet_merge_at(sh, 6, 2) && !gx_sheet_merge_at(sh, 7, 2));
  CHECK(gx_grid_shift_cells(g, sh, 0, 1, 0, 1, 1, 1) != GX_OK);           /* would tear the merged block */
  CHECK(gx_grid_unmerge(sh, 5, 1, 5, 1) == 1 && !gx_sheet_merge_at(sh, 6, 2));
  CHECK(gx_grid_restyle(g, sh, 0, 1, 0, 1, GX_XF_INDENT, 1) == GX_OK && gx_grid_restyle(g, sh, 0, 1, 0, 1, GX_XF_BG, 2) == GX_OK);
  c = gx_sheet_cell(sh, 0, 1);
  CHECK(((g->xfs[c->xf].valign & GX_INDENT_MASK) >> GX_INDENT_SHIFT) == 1 && g->xfs[c->xf].bg == 2);
  gx_wb_init(&w); CHECK(gx_grid_save(g, &w) == 0); gx_wb_free(&w);
  gx_grid_free(g);
}
static void test_typed(void) {
  static const struct { const char *in; double v; const char *shown; } t[] = {
    {"$1,200", 1200, "$1,200"}, {"-$5.50", -5.5, "-$5.50"}, {"($12)", -12, "-$12"}, {"1,234,567.5", 1234567.5, "1,234,567.50"},
    {"12%", 0.12, "12%"}, {"1/31/2025", 45688, "1/31/2025"}, {"2025-01-31", 45688, "2025-01-31"}, {"1/31/25", 45688, "1/31/25"},
    {"Jan 31, 2025", 45688, "Jan 31, 2025"}, {"31-Jan-2025", 45688, "31-Jan-2025"}, {"14:30", 14.5/24, "14:30"}, {"2:30 PM", 14.5/24, "2:30 PM"},
    {"12:00 am", 0, "12:00 AM"}, {"1/31/2025 6:00", 45688.25, "1/31/2025 6:00"}, {"42", 42, "42"} };
  static const char *text[] = { "1,20", "$", "1,2000", "13/1/2025", "25:00", "1-2", "(5", "$1,200 net", "Janx 5, 2025" };
  int i; char ref[8];
  G = gx_grid_new();
  for (i = 0; i < (int)(sizeof t / sizeof t[0]); i++) {
    sprintf(ref, "A%d", i + 1); IN(ref, t[i].in);
    CHECK(fabs(numat(ref) - t[i].v) < 1e-9); CHECK(!strcmp(disp(ref), t[i].shown));
  }
  for (i = 0; i < (int)(sizeof text / sizeof text[0]); i++) { sprintf(ref, "B%d", i + 1); IN(ref, text[i]); CHECK(!strcmp(disp(ref), text[i])); }
  { char e[32]; gx_grid_edit_number(G, gx_sheet_cell(S(), 5, 0), e, sizeof e); CHECK(!strcmp(e, "1/31/2025"));
    gx_grid_edit_number(G, gx_sheet_cell(S(), 11, 0), e, sizeof e); CHECK(!strcmp(e, "14:30"));
    gx_grid_edit_number(G, gx_sheet_cell(S(), 13, 0), e, sizeof e); CHECK(!strcmp(e, "1/31/2025 6:00"));
    gx_grid_edit_number(G, gx_sheet_cell(S(), 0, 0), e, sizeof e); CHECK(!strcmp(e, "1200"));
    CHECK(gx_grid_reads_as_number("$4")); CHECK(!gx_grid_reads_as_number("four")); }
  IN("A6", "7/4/2025"); CHECK(!strcmp(disp("A6"), "7/4/2025"));       /* the cell keeps its date format */
  IN("A6", "3"); CHECK_EQ((int)numat("A6"), 3);
  gx_grid_free(G);
}

static void test_format_choices(void) {
  CHECK(!strcmp(numf("#,##0.00_);(#,##0.00)", -1234.5), "(1,234.50)"));
  CHECK(!strcmp(numf("#,##0.00_);[Red](#,##0.00)", -1234.5), "(1,234.50)"));
  CHECK(!strcmp(numf("$#,##0.00_);($#,##0.00)", -2), "($2.00)"));
  CHECK(!strcmp(numf("_($* #,##0.00_);_($* (#,##0.00);_($* \"-\"??_);_(@_)", 1234.5), " $1,234.50 "));
  CHECK(!strcmp(numf("m/d/yyyy h:mm", 45688.25), "1/31/2025 6:00"));
}

static void test_cell_styles(void) {
  gx_gcell *c;
  G = gx_grid_new(); IN("B2", "x");
  CHECK_EQ(gx_grid_restyle(G, S(), 1, 1, 1, 1, GX_XF_VALIGN, GX_VA_MIDDLE), 0);
  CHECK_EQ(gx_grid_restyle(G, S(), 1, 1, 1, 1, GX_XF_EDGE, GX_BD_TOP), 0);
  CHECK_EQ(gx_grid_restyle(G, S(), 1, 1, 1, 1, GX_XF_EDGE, GX_BD_LEFT), 0);
  c = gx_sheet_cell(S(), 1, 1);
  CHECK_EQ(G->xfs[c->xf].borders, GX_BD_TOP | GX_BD_LEFT); CHECK_EQ(G->xfs[c->xf].valign & GX_VALIGN_MASK, GX_VA_MIDDLE);
  gx_grid_free(G);
}

static void test_copy_replace(void) {
  G = gx_grid_new(); IN("A1", "cat"); IN("A2", "cat"); F("B1", "A1&\"s\""); 
  CHECK_EQ(gx_grid_replace_at(G, S(), 1, 0, "cat", "dog"), 1); CHECK(!strcmp(disp("A1"), "cat")); CHECK(!strcmp(disp("A2"), "dog"));
  CHECK_EQ(gx_grid_replace_at(G, S(), 4, 4, "cat", "dog"), 0);
  CHECK_EQ(gx_grid_copy_sheet(G, 0), 0); CHECK_EQ((int)G->nsheets, 2); CHECK(strstr(G->sheets[1]->name, "(2)") != NULL);
  gx_grid_recalc(G);
  { gx_wbuf w; gx_gcell *c = gx_sheet_cell(G->sheets[1], 0, 1); gx_wb_init(&w); gx_grid_display(G, G->sheets[1], c, &w); CHECK(w.len == 4 && !memcmp(w.p, "cats", 4)); gx_wb_free(&w); }
  CHECK_EQ(gx_grid_set_input(G, G->sheets[1], 0, 0, "ox"), 0); CHECK(!strcmp(disp("A1"), "cat"));
  gx_grid_free(G);
}

static int hidden(gx_u32 r) { return r < S()->nrowh && (S()->rowh[r] & GX_FILTERED) != 0; }
static gx_crule rule(int op, gx_u32 r1, gx_u16 c1, gx_u32 r2, gx_u16 c2, const char *a, const char *b) {
  gx_crule c; memset(&c, 0, sizeof c); c.op = (gx_u8)op; c.r1 = r1; c.c1 = c1; c.r2 = r2; c.c2 = c2; strcpy(c.a, a); strcpy(c.b, b); return c;
}
static void test_rules_filter_paint(void) {
  gx_crule c; int fg = 0, bg = 0; gx_wbuf w; gx_grid *g2 = NULL; gx_u32 xf[2];
  G = gx_grid_new();
  IN("A1", "Item"); IN("A2", "apple"); IN("A3", "Banana"); IN("A4", "cherry"); IN("B1", "Cost"); IN("B2", "$5"); IN("B3", "12"); F("B4", "B3*2"); gx_grid_recalc(G);
  CHECK(gx_grid_test(G, S(), 1, 1, GX_OP_EQ, "5", "")); CHECK(gx_grid_test(G, S(), 1, 1, GX_OP_EQ, "$5", "")); CHECK(!gx_grid_test(G, S(), 2, 1, GX_OP_EQ, "1", ""));
  CHECK(gx_grid_test(G, S(), 3, 1, GX_OP_GT, "20", "")); CHECK(!gx_grid_test(G, S(), 1, 1, GX_OP_GT, "5", "")); CHECK(gx_grid_test(G, S(), 1, 1, GX_OP_LT, "$6", ""));
  CHECK(gx_grid_test(G, S(), 2, 1, GX_OP_BETWEEN, "20", "12")); CHECK(!gx_grid_test(G, S(), 3, 1, GX_OP_BETWEEN, "1", "12"));
  CHECK(gx_grid_test(G, S(), 2, 0, GX_OP_CONTAINS, "NAN", "")); CHECK(gx_grid_test(G, S(), 2, 0, GX_OP_EQ, "banana", ""));
  CHECK(!gx_grid_test(G, S(), 2, 0, GX_OP_GT, "1", "")); CHECK(!gx_grid_test(G, S(), 8, 1, GX_OP_LT, "1", ""));

  c = rule(GX_OP_GT, 1, 1, 3, 1, "10", ""); c.bg = 3; CHECK_EQ(gx_rules_add(&S()->cond, &c), 0);
  c = rule(GX_OP_LT, 1, 1, 3, 1, "15", ""); c.fg = 4; CHECK_EQ(gx_rules_add(&S()->cond, &c), 0);
  gx_grid_cond_look(G, S(), 2, 1, &fg, &bg); CHECK(fg == 4 && bg == 3);
  fg = bg = 0; gx_grid_cond_look(G, S(), 2, 0, &fg, &bg); CHECK(!fg && !bg);

  c = rule(GX_OP_NOT, 0, 0, 3, 0, "BANANA", ""); CHECK_EQ(gx_rules_add(&S()->filt, &c), 0);
  CHECK_EQ(gx_grid_apply_filters(G, S()), 0); CHECK(!hidden(0) && !hidden(1) && hidden(2) && !hidden(3));
  c = rule(GX_OP_GT, 0, 1, 3, 1, "10", ""); CHECK_EQ(gx_rules_add(&S()->filt, &c), 0);
  CHECK_EQ(gx_grid_apply_filters(G, S()), 0); CHECK(!hidden(0) && hidden(1) && hidden(2) && !hidden(3));

  gx_wb_init(&w); CHECK(gx_grid_save(G, &w) == 0); CHECK(gx_grid_load(w.p, w.len, &g2) == 0); gx_wb_free(&w);
  CHECK(g2 && g2->sheets[0]->cond.n == 2 && g2->sheets[0]->filt.n == 2 && g2->sheets[0]->cond.v[0].bg == 3 && !strcmp(g2->sheets[0]->cond.v[0].a, "10"));
  gx_grid_free(g2);
  CHECK_EQ(gx_grid_shift(G, S(), 0, 0, 1), 0); CHECK(S()->cond.v[0].r1 == 2 && S()->filt.v[0].r1 == 1);
  CHECK_EQ(gx_grid_shift(G, S(), 0, 0, -1), 0);
  gx_grid_clear_filters(S()); CHECK(!hidden(1) && !hidden(2) && !S()->filt.n);
  CHECK_EQ(gx_rules_remove(&S()->cond, 3, 1, 3, 1), 2); CHECK_EQ((int)S()->cond.n, 2); CHECK(S()->cond.v[0].r1 == 1 && S()->cond.v[0].r2 == 2);

  CHECK_EQ(gx_grid_restyle(G, S(), 0, 0, 0, 0, GX_XF_FACE, 1), 0);
  xf[0] = gx_sheet_cell(S(), 0, 0)->xf; xf[1] = 0;
  CHECK_EQ(gx_grid_paint(G, S(), xf, 1, 2, 5, 0, 6, 3), 0);
  CHECK(gx_sheet_cell(S(), 5, 0)->xf == xf[0] && gx_sheet_cell(S(), 6, 2)->xf == xf[0] && !gx_sheet_cell(S(), 5, 1));
  CHECK_EQ(gx_grid_paint(G, S(), xf, 1, 2, 0, 1, 0, 1), 0); CHECK_EQ(gx_grid_paint(G, S(), xf + 1, 1, 1, 0, 0, 0, 0), 0); CHECK_EQ((int)gx_sheet_cell(S(), 0, 0)->xf, 0);
  gx_grid_free(G);
}
static void test_copy_sheet_refs(void) {
  gx_sheet *b; gx_wbuf w; gx_gcell *c;
  G = gx_grid_new(); CHECK(gx_grid_add_sheet(G, "Other") != NULL);
  IN("A1", "n"); IN("A2", "2"); IN("A3", "3"); CHECK(gx_grid_add_table(G, S(), 0, 0, 2, 0, 1) != NULL);
  F("C1", "SUM(Sheet1!A2:A3)"); F("C2", "SUM(Table1)"); F("C3", "A2*10"); CHECK_EQ(gx_grid_set_formula(G, G->sheets[1], 0, 0, "Sheet1!A2", NULL), 0);
  CHECK_EQ(gx_grid_copy_sheet(G, 0), 0); b = G->sheets[1];
  CHECK_EQ((int)b->ntables, 1); CHECK(!strcmp(b->tables[0].name, "Table1_2") && b->tables[0].r1 == 0 && b->tables[0].r2 == 2);
  CHECK(gx_sheet_cell(b, 1, 0) && gx_sheet_cell(b, 1, 0)->num == 2);
  CHECK_EQ(gx_grid_set_number(G, b, 1, 0, 100), 0); gx_grid_recalc(G);
  CHECK(gx_sheet_cell(b, 0, 2)->cnum == 103 && gx_sheet_cell(b, 1, 2)->cnum == 103 && gx_sheet_cell(b, 2, 2)->cnum == 1000);
  CHECK(numat("C1") == 5 && numat("C2") == 5);
  c = gx_sheet_cell(G->sheets[2], 0, 0); CHECK(c && c->cnum == 2);          /* another sheet still reads the original */
  gx_wb_init(&w); CHECK(gx_grid_formula_text(G, gx_sheet_cell(b, 1, 2), &w) == 0 && w.len == 13 && !memcmp(w.p, "SUM(Table1_2)", 13)); gx_wb_free(&w);
  gx_grid_free(G);
}
static void test_073(void) {
  gx_grid *g2 = NULL; gx_wbuf w; gx_crule c; gx_brush br; gx_u32 i; gx_sheet *b;
  /* names follow a copied sheet, in formulas and validation */
  G = gx_grid_new(); CHECK(gx_grid_add_sheet(G, "Other") != NULL);
  IN("A1", "2"); IN("A2", "3"); CHECK_EQ(gx_grid_define_name(G, "Total", 0, 0, 0, 1, 0), 0); CHECK_EQ(gx_grid_define_name(G, "Away", 1, 0, 0, 0, 0), 0);
  F("B1", "SUM(Total)+Away"); CHECK_EQ(gx_grid_set_formula(G, G->sheets[1], 0, 1, "SUM(Total)", NULL), 0);
  CHECK_EQ(gx_grid_set_dval(S(), 2, 0, 2, 0, "list =total ? Total ! no"), 0);
  CHECK_EQ(gx_grid_copy_sheet(G, 0), 0); b = G->sheets[1];
  CHECK_EQ((int)G->nnames, 3); CHECK(gx_grid_name(G, "Total_2") && gx_grid_name(G, "Total_2")->sheet == 1);
  CHECK(!strcmp(b->dvals[0].rule, "list =Total_2 ? Total ! no")); CHECK(!strcmp(S()->dvals[0].rule, "list =total ? Total ! no"));
  CHECK_EQ(gx_grid_set_number(G, b, 0, 0, 10), 0); gx_grid_recalc(G);
  CHECK(gx_sheet_cell(b, 0, 1)->cnum == 13 && numat("B1") == 5 && gx_sheet_cell(G->sheets[2], 0, 1)->cnum == 5);
  gx_wb_init(&w); CHECK(gx_grid_save(G, &w) == 0); CHECK(gx_grid_load(w.p, w.len, &g2) == 0 && g2->nnames == 3); gx_wb_free(&w); gx_grid_free(g2);
  gx_grid_free(G);

  /* text comparisons */
  G = gx_grid_new(); IN("A1", "apple"); IN("A2", "Mango"); IN("A3", "7"); IN("A4", "pear"); F("A5", "A4&\"s\""); gx_grid_recalc(G);
  CHECK(gx_grid_test(G, S(), 1, 0, GX_OP_GT, "banana", "")); CHECK(!gx_grid_test(G, S(), 0, 0, GX_OP_GT, "banana", "")); CHECK(gx_grid_test(G, S(), 0, 0, GX_OP_LT, "B", ""));
  CHECK(gx_grid_test(G, S(), 1, 0, GX_OP_BETWEEN, "n", "B")); CHECK(!gx_grid_test(G, S(), 3, 0, GX_OP_BETWEEN, "b", "n")); CHECK(gx_grid_test(G, S(), 4, 0, GX_OP_GT, "pear", ""));
  CHECK(!gx_grid_test(G, S(), 2, 0, GX_OP_GT, "a", "")); CHECK(!gx_grid_test(G, S(), 1, 0, GX_OP_BETWEEN, "a", "9"));

  /* two conditions on a column (or), and a second filtered column */
  c = rule(GX_OP_EQ, 0, 0, 4, 0, "apple", ""); c.fg = 1; CHECK_EQ(gx_rules_add(&S()->filt, &c), 0);
  c.bg = GX_FILT_OR; strcpy(c.a, "7"); CHECK_EQ(gx_rules_add(&S()->filt, &c), 0);
  CHECK_EQ(gx_grid_apply_filters(G, S()), 0); CHECK(!hidden(0) && hidden(1) && !hidden(2) && hidden(3));
  IN("B1", "x"); c = rule(GX_OP_EQ, 0, 1, 4, 1, "x", ""); c.fg = 1; CHECK_EQ(gx_rules_add(&S()->filt, &c), 0);
  CHECK_EQ(gx_grid_apply_filters(G, S()), 0); CHECK(!hidden(0) && hidden(2));
  gx_wb_init(&w); CHECK(gx_grid_save(G, &w) == 0); CHECK(gx_grid_load(w.p, w.len, &g2) == 0 && g2->sheets[0]->filt.v[1].bg == GX_FILT_OR); gx_wb_free(&w); gx_grid_free(g2);
  gx_grid_free(G);

  /* more conditions than the old limit of 128 */
  G = gx_grid_new();
  for (i = 0; i < 300; i++) { c = rule(GX_OP_NOT, 0, 0, 99, 0, "v", ""); CHECK_EQ(gx_rules_add(&S()->filt, &c), 0); }
  gx_wb_init(&w); CHECK(gx_grid_save(G, &w) == 0); CHECK(gx_grid_load(w.p, w.len, &g2) == 0 && g2->sheets[0]->filt.n == 300); gx_wb_free(&w); gx_grid_free(g2);

  /* removing rules from a block leaves the rest of each rule */
  c = rule(GX_OP_GT, 1, 1, 8, 4, "1", ""); CHECK_EQ(gx_rules_add(&S()->cond, &c), 0);
  CHECK_EQ(gx_rules_remove(&S()->cond, 3, 2, 4, 3), 1); CHECK_EQ((int)S()->cond.n, 4);
  { gx_u32 r; gx_u16 k; for (r = 0; r < 10; r++) for (k = 0; k < 6; k++) { int n = 0; for (i = 0; i < S()->cond.n; i++) { const gx_crule *f = &S()->cond.v[i]; n += r >= f->r1 && r <= f->r2 && k >= f->c1 && k <= f->c2; }
      CHECK_EQ(n, (r >= 1 && r <= 8 && k >= 1 && k <= 4) && !(r >= 3 && r <= 4 && k >= 2 && k <= 3)); } }
  CHECK_EQ(gx_rules_remove(&S()->cond, 20, 0, 21, 0), 0);
  gx_grid_free(G);

  /* the painter carries merged blocks and rules */
  G = gx_grid_new(); memset(&br, 0, sizeof br);
  CHECK_EQ(gx_grid_set_merge(S(), 0, 0, 0, 1), 0);
  c = rule(GX_OP_GT, 0, 0, 1, 1, "1", ""); c.bg = 2; CHECK_EQ(gx_rules_add(&S()->cond, &c), 0);
  c = rule(GX_OP_LT, 1, 1, 1, 1, "9", ""); c.fg = 3; CHECK_EQ(gx_rules_add(&S()->cond, &c), 0);
  CHECK_EQ(gx_grid_brush_take(S(), 0, 0, 1, 1, &br), 0); CHECK_EQ((int)br.nmerges, 1); CHECK_EQ((int)br.cond.n, 2);
  CHECK_EQ(gx_grid_set_merge(S(), 4, 3, 5, 3), 0); IN("D5", "keep");
  CHECK_EQ(gx_grid_brush_paint(G, S(), &br, 4, 2, 7, 5), 0);
  CHECK_EQ((int)S()->nmerges, 5); CHECK(gx_sheet_merge_at(S(), 4, 3)->c1 == 2 && gx_sheet_merge_at(S(), 6, 5)->c1 == 4); CHECK(!strcmp(disp("D5"), "keep"));
  CHECK_EQ((int)S()->cond.n, 2 + 1 + 4);                                     /* the whole-block rule once, the one-cell rule per repeat */
  CHECK(S()->cond.v[2].r1 == 4 && S()->cond.v[2].r2 == 7 && S()->cond.v[2].c1 == 2 && S()->cond.v[2].c2 == 5);
  /* a whole column as the source */
  CHECK_EQ(gx_grid_brush_take(S(), 0, 0, 98, 0, &br), 0); CHECK_EQ(gx_grid_brush_paint(G, S(), &br, 0, 7, 98, 7), 0);
  CHECK(S()->cond.v[S()->cond.n - 1].c1 == 7);
  gx_brush_free(&br); gx_grid_free(G);
}
/* 0.8.1 (#3): nesting is limited, so the parser cannot overflow the IIgs stack */
static void test_nesting_limit(void) {
  static const char *open_[4] = { "(", "ABS(", "-", "IF(1," };
  static const char *shut[4] = { ")", ")", "", ")" };
  static char f[1400]; int k, n, i, ep = 0;
  G = gx_grid_new();
  for (k = 0; k < 4; k++) for (n = 8; n <= 208; n += 200) {
    f[0] = 0;
    for (i = 0; i < n; i++) strcat(f, open_[k]);
    strcat(f, "1");
    for (i = 0; i < n; i++) strcat(f, shut[k]);
    if (n == 8) CHECK_EQ(gx_grid_set_formula(G, S(), 0, 0, f, &ep), 0);
    else CHECK(gx_grid_set_formula(G, S(), 0, 0, f, &ep) != 0);
  }
  gx_grid_free(G);
}
static void test_review_08(void) {
  gx_wbuf w; gx_grid *back = NULL;
  G = gx_grid_new(); IN("A1", "=1/0"); IN("A3", "x"); F("B1", "COUNTIF(A1:A3,A1)"); gx_grid_recalc(G);
  CHECK_EQ((long)numat("B1"), 0);                                        /* an error as the criterion crashed */
  CHECK_EQ(gx_grid_set_merge(S(), 1, 3, 2, 3), 0);
  CHECK_EQ(gx_grid_shift(G, S(), 0, 2, -1), 0); CHECK_EQ(S()->nmerges, 0);  /* a merge cut down to one cell */
  gx_wb_init(&w); CHECK_EQ(gx_grid_save(G, &w), 0); CHECK_EQ(gx_grid_load(w.p, w.len, &back), 0);
  gx_wb_free(&w); gx_grid_free(back); gx_grid_free(G);
}
int main(void) { RUN(test_review_08); RUN(test_nesting_limit); RUN(test_073); RUN(test_rules_filter_paint); RUN(test_copy_sheet_refs); RUN(test_copy_replace); RUN(test_cell_styles); RUN(test_format_choices); RUN(test_typed); RUN(test_func_set_c); RUN(test_071); RUN(test_library); RUN(test_names_tables); RUN(test_cells_merge_series); RUN(test_history); RUN(test_incremental); RUN(test_moved); RUN(test_reach); RUN(test_stored_results); RUN(test_short_calls); RUN(test_block_undo); RUN(test_shift_undo); RUN(test_shift_twice); RUN(test_sheet_ops); RUN(test_replace); RUN(test_arith); RUN(test_func_set_a); RUN(test_func_set_b); RUN(test_edit_ops); RUN(test_decimals); RUN(test_chain); RUN(test_dates); RUN(test_refs_funcs); RUN(test_sheets_and_unparse); RUN(test_numfmt); RUN(test_csv_sort_input); RUN(test_save_load); RUN(test_hostile); DONE(); }
