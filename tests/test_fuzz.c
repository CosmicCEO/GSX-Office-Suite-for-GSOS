/* Hostile-input tests: random bytes and mutated valid files must never crash, leak or trip sanitizers.
 * Loaders may fail with an error code; when they succeed, the result must be usable (layout, save, free). */
#include "t.h"
#include "../core/gsx_deck.h"
#include "../core/gsx_grid.h"

static gx_u16 mfn(void *ctx, gx_u8 font, gx_u16 size8, gx_u8 face, gx_u8 ch) { (void)ctx; (void)font; (void)face; (void)ch; return (gx_u16)(size8 / 2); }
static unsigned rs = 12345;
static unsigned rnd(void) { rs = rs * 1103515245u + 12345u; return rs >> 8; }

static void test_random_bytes(void) {
  gx_u32 i, k;
  for (i = 0; i < 3000; i++) {
    gx_u32 n = rnd() % 300; gx_u8 *b = (gx_u8 *)malloc(n + 8); gx_node *l = NULL;
    for (k = 0; k < n; k++) b[k] = (gx_u8)rnd();
    if (i % 2 && n >= 8) memcpy(b, GX_MAGIC, 8);          /* get past the magic check half the time */
    if (!gx_parse(b, n, &l)) gx_node_free_list(l);
    { gx_wdoc *w = NULL; gx_grid *g = NULL; gx_deck *d = NULL;
      if (!gx_wdoc_load(b, n, &w)) gx_wdoc_free(w);
      if (!gx_grid_load(b, n, &g)) gx_grid_free(g);
      if (!gx_deck_load(b, n, &d)) gx_deck_free(d); }
    free(b);
  }
  CHECK(1);
}
static void test_mutated_word(void) {
  gx_wdoc *d = gx_wdoc_new(); gx_wbuf w; gx_u32 i; gx_table *t;
  gx_story_insert(d->body, 0, "Hello world\rSecond paragraph with more text to wrap around a bit\r", 66);
  gx_story_format(d->body, 0, 5, GP_FACE, (gx_u8[]){GF_BOLD}, 1);
  t = gx_wdoc_insert_table(d, d->body->tlen - 1, 2, 2);
  if (t) { gx_story *c = gx_common_find_story(&d->c, t->cells[0].story_oid); if (c) gx_story_insert(c, 0, "cell", 4); }
  gx_wb_init(&w); CHECK_EQ(gx_wdoc_save(d, &w), 0); gx_wdoc_free(d);
  for (i = 0; i < 8000; i++) {
    gx_u8 *m = (gx_u8 *)malloc(w.len); gx_u32 len = w.len, k, nm = 1 + (i % 5); gx_wdoc *h = NULL;
    memcpy(m, w.p, w.len);
    for (k = 0; k < nm; k++) m[rnd() % len] = (gx_u8)rnd();
    if (i % 9 == 0) len = rnd() % w.len;
    if (!gx_wdoc_load(m, len, &h)) {
      gx_layout L; gx_wbuf o2; memset(&L, 0, sizeof L);
      if (!gx_layout_doc(h, mfn, NULL, &L)) gx_layout_free(&L);
      gx_wb_init(&o2); gx_wdoc_save(h, &o2); gx_wb_free(&o2);
      { gx_wbuf t2; gx_wb_init(&t2); gx_wdoc_to_text(h, &t2); gx_wb_free(&t2); }
      gx_wdoc_free(h);
    }
    free(m);
  }
  gx_wb_free(&w); CHECK(1);
}
static void test_mutated_grid_formulas(void) {
  /* mutate formula token bytes specifically: build a file with formulas, flip bytes, load + recalc */
  gx_grid *g = gx_grid_new(); gx_wbuf w; gx_u32 i; int ep;
  gx_grid_set_input(g, g->sheets[0], 0, 0, "5"); gx_grid_set_formula(g, g->sheets[0], 1, 0, "IF(A1>2,SUM(A1:A1)*2,VLOOKUP(A1,A1:A1,1,FALSE))&\"x\"", &ep);
  gx_grid_set_formula(g, g->sheets[0], 2, 0, "A1+A2+A3", &ep); gx_grid_recalc(g);
  gx_wb_init(&w); gx_grid_save(g, &w); gx_grid_free(g);
  for (i = 0; i < 8000; i++) {
    gx_u8 *m = (gx_u8 *)malloc(w.len); gx_u32 k, nm = 1 + (i % 3); gx_grid *h = NULL;
    memcpy(m, w.p, w.len);
    for (k = 0; k < nm; k++) m[rnd() % w.len] = (gx_u8)rnd();
    if (!gx_grid_load(m, w.len, &h)) { gx_grid_recalc(h); { gx_wbuf o; gx_wb_init(&o); gx_grid_export_csv(h, h->sheets[0], &o, ',', 1); gx_wb_free(&o); } gx_grid_free(h); }
    free(m);
  }
  gx_wb_free(&w); CHECK(1);
}
static void test_formula_text_garbage(void) {
  gx_grid *g = gx_grid_new(); gx_u32 i, k;
  for (i = 0; i < 20000; i++) {
    char b[40]; gx_u32 n = rnd() % 30; int ep;
    for (k = 0; k < n; k++) { static const char al[] = "()+-*/^&%<>=,:;$!'\" AZaz09.TRUEIFSUM"; b[k] = al[rnd() % (sizeof al - 1)]; }
    b[n] = 0; gx_grid_set_formula(g, g->sheets[0], i % 50, (gx_u16)(i % 7), b, &ep);
    if (i % 500 == 0) gx_grid_recalc(g);
  }
  gx_grid_recalc(g); gx_grid_free(g); CHECK(1);
}
/* A second STYL chunk after the real one: empty, then with a style that is cut off. */
static void test_second_styles(void) {
  gx_wdoc *d = gx_wdoc_new(), *h; gx_wbuf w; gx_u8 cnt; gx_u32 at = 8;
  gx_wb_init(&w); CHECK_EQ(gx_wdoc_save(d, &w), 0); gx_wdoc_free(d);
  while (memcmp(w.p + at, "STYL", 4)) at += 8 + (w.p[at + 4] | ((gx_u32)w.p[at + 5] << 8));
  at += 8 + (w.p[at + 4] | ((gx_u32)w.p[at + 5] << 8));
  for (cnt = 0; cnt < 2; cnt++) {
    gx_u8 *m = (gx_u8 *)malloc(w.len + 9); gx_wbuf o; int rc;
    memcpy(m, w.p, at); memcpy(m + at, "STYL\1\0\0\0", 8); m[at + 8] = cnt; memcpy(m + at + 9, w.p + at, w.len - at);
    rc = gx_wdoc_load(m, w.len + 9, &h); free(m); CHECK_EQ(rc, cnt ? GX_E_FORMAT : GX_OK);
    if (!rc) { CHECK_EQ(h->c.nstyles, 0); gx_wb_init(&o); CHECK_EQ(gx_wdoc_save(h, &o), 0); gx_wb_free(&o); gx_wdoc_free(h); }
  }
  gx_wb_free(&w);
}
int main(void) { RUN(test_random_bytes); RUN(test_second_styles); RUN(test_mutated_word); RUN(test_mutated_grid_formulas); RUN(test_formula_text_garbage); DONE(); }
