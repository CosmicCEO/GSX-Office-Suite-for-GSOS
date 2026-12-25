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
    gx_u32 n = rnd() % 300; gx_u8 *b = (gx_u8 *)malloc(n ? n : 1); gx_node *l = NULL;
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
/* ---- in-place parsing: the file is untrusted, and the nodes point into it ---- */
/* gx_parse as it was when it copied every chunk: the two must give the same answer for any bytes. */
static int ref_seq(const gx_u8 *p, gx_u32 len, int depth, gx_u32 *count, gx_node **out, int top, int *saw_end) {
  gx_rbuf r; gx_node *head = NULL, **tail = &head; int rc = GX_OK;
  gx_rb_init(&r, p, len);
  while (!gx_rb_eof(&r)) {
    const gx_u8 *tg = gx_rb_take(&r, 4), *pl; gx_u32 sf = gx_rb_u32(&r), size = sf & 0x00FFFFFFu; gx_u8 fl = (gx_u8)(sf >> 24); gx_node *n; int i;
    if (r.err) { rc = GX_E_TRUNC; break; }
    for (i = 0; i < 4; i++) if (!((tg[i] >= 'A' && tg[i] <= 'Z') || (tg[i] >= 'a' && tg[i] <= 'z'))) rc = GX_E_FORMAT;
    if (rc) break;
    if (fl & 0xF8) { rc = GX_E_FORMAT; break; }
    pl = gx_rb_take(&r, size);
    if (!pl && size) { rc = GX_E_TRUNC; break; }
    if (++*count > GX_MAX_NODES) { rc = GX_E_LIMIT; break; }
    if (top && !memcmp(tg, "ENDS", 4)) { *saw_end = 1; break; }
    n = gx_node_new((const char *)tg, fl); *tail = n; tail = &n->next;
    if (fl & GX_F_GROUP) {
      if (depth + 1 > GX_MAX_DEPTH) { rc = GX_E_LIMIT; break; }
      if ((rc = ref_seq(pl, size, depth + 1, count, &n->kids, 0, saw_end))) break;
    } else if (size) gx_node_set(n, pl, size);
  }
  if (rc) { gx_node_free_list(head); head = NULL; }
  *out = head; return rc;
}
static int ref_parse(const gx_u8 *p, gx_u32 len, gx_node **out) {
  gx_u32 count = 0; int saw_end = 0, rc;
  *out = NULL;
  if (len < 8 || memcmp(p, GX_MAGIC, 8)) return GX_E_MAGIC;
  rc = ref_seq(p + 8, len - 8, 0, &count, out, 1, &saw_end);
  if (!rc && !saw_end) { gx_node_free_list(*out); *out = NULL; rc = GX_E_TRUNC; }
  return rc;
}
static int same_tree(const gx_node *a, const gx_node *b, const gx_u8 *lo, const gx_u8 *hi) {
  for (; a && b; a = a->next, b = b->next) {
    if (memcmp(a->tag, b->tag, 5) || a->flags != b->flags || a->len != b->len || (a->len != 0) != (a->data != NULL)) return 0;
    if (a->len && (a->data < lo || a->len > (gx_u32)(hi - a->data) || memcmp(a->data, b->data, a->len))) return 0;     /* in the file, not a copy */
    if (!same_tree(a->kids, b->kids, lo, hi)) return 0;
  }
  return !a && !b;
}
static int agrees(const gx_u8 *b, gx_u32 n) {
  gx_node *a, *r; int x = gx_parse(b, n, &a), y = ref_parse(b, n, &r), same = x == y && same_tree(a, r, b, b + n);
  gx_node_free_list(a); gx_node_free_list(r); return same;
}
/* Offsets of the chunk headers, so damage can be aimed at them. */
static gx_u32 headers(const gx_u8 *b, gx_u32 at, gx_u32 end, gx_u32 *off, gx_u32 n) {
  while (at + 8 <= end) {
    gx_u32 size = b[at + 4] | ((gx_u32)b[at + 5] << 8) | ((gx_u32)b[at + 6] << 16);
    if (n < 400) off[n++] = at;
    if (b[at + 7] & GX_F_GROUP) n = headers(b, at + 8, at + 8 + size, off, n);
    at += 8 + size;
  }
  return n;
}
/* Damaged and cut copies of a good file. Each is as long as its data, and gone before the document is used. */
static void damage(gx_wbuf *w, int fam) {
  gx_u32 off[400], noff = headers(w->p, 8, w->len, off, 0), i, k, bad = 0, loaded = 0, left = 0, unsound = 0;
  CHECK(noff > 5);
  for (i = 0; i < 8000; i++) {
    gx_u32 len = w->len, cut = 0, from = 0; gx_u8 *m; gx_wbuf o; gx_wdoc *d = NULL; gx_grid *g = NULL; gx_deck *s = NULL; int rc;
    if (i % 4 == 1) len = rnd() % (w->len + 1);                                          /* cut short */
    if (i % 4 == 2) { from = off[rnd() % noff]; cut = 1 + rnd() % 24; if (cut > len - from) cut = len - from; len -= cut; }     /* a piece missing */
    m = (gx_u8 *)malloc(len ? len : 1); memcpy(m, w->p, from ? from : len); if (from) memcpy(m + from, w->p + from + cut, len - from);
    if (i % 4 == 0 || i % 4 == 3) for (k = 0; k <= i % 3; k++) {
      gx_u32 at = off[rnd() % noff] + (i % 4 ? 4 + rnd() % 4 : rnd() % 40);
      if (at < len) m[at] = (gx_u8)(i % 8 < 4 ? rnd() : m[at] ^ (1u << (rnd() % 8)));     /* tags, sizes, flags, first bytes */
    }
    if (!agrees(m, len)) bad++;
    rc = fam == GFAM_WORD ? gx_wdoc_load(m, len, &d) : fam == GFAM_GRID ? gx_grid_load(m, len, &g) : gx_deck_load(m, len, &s);
    free(m);
    if (rc) { if (d || g || s) left++; continue; }
    if (!g) for (k = 0; k < (d ? d->c.nstories : s->c.nstories); k++) if (gx_story_check(d ? d->c.stories[k] : s->c.stories[k])) unsound++;
    loaded++; gx_wb_init(&o);
    if (d) { gx_wdoc_save(d, &o); gx_wdoc_free(d); } else if (g) { gx_grid_save(g, &o); gx_grid_free(g); } else { gx_deck_save(s, &o); gx_deck_free(s); }
    gx_wb_free(&o);
  }
  CHECK_EQ(bad, 0); CHECK_EQ(left, 0); CHECK_EQ(unsound, 0); CHECK(loaded > 0 && loaded < 8000);
  gx_wb_free(w);
}
static gx_node *unknown(void) {          /* a chunk from some later version, with one inside it: it must outlive the file */
  gx_node *g = gx_node_new("zzzz", GX_F_GROUP), *k = gx_node_new("yyyy", 0);
  gx_node_set(k, "kept", 4); gx_node_add_kid(g, k); return g;
}
static void test_damaged_word(void) {
  gx_wdoc *d = gx_wdoc_new(); gx_wbuf w; gx_table *t; gx_u8 bold = GF_BOLD;
  gx_story_insert(d->body, 0, "One\rTwo with more text\r", 23); gx_story_format(d->body, 0, 3, GP_FACE, &bold, 1);
  gx_story_insert_marker(d->body, 2, GM_FOREIGN, "\003\342\202\254", 4);
  t = gx_wdoc_insert_table(d, d->body->tlen - 1, 2, 2); CHECK(t != NULL);
  t->extras = unknown(); d->body->extras = unknown(); d->c.extras = unknown();
  gx_wb_init(&w); CHECK_EQ(gx_wdoc_save(d, &w), 0); gx_wdoc_free(d); damage(&w, GFAM_WORD);
}
static void test_damaged_grid(void) {
  gx_grid *g = gx_grid_new(); gx_wbuf w; int ep;
  gx_grid_set_input(g, g->sheets[0], 0, 0, "5"); gx_grid_set_input(g, g->sheets[0], 1, 1, "text"); gx_grid_set_formula(g, g->sheets[0], 2, 0, "A1*2", &ep);
  g->sheets[0]->extras = unknown(); g->c.extras = unknown();
  gx_wb_init(&w); CHECK_EQ(gx_grid_save(g, &w), 0); gx_grid_free(g); damage(&w, GFAM_GRID);
}
static void test_damaged_deck(void) {
  gx_deck *d = gx_deck_new(); gx_wbuf w;
  CHECK_EQ(gx_deck_add_slide(d, d->layouts[1].oid, 0, NULL), 0); d->slides[0].extras = unknown(); d->c.extras = unknown();
  gx_wb_init(&w); CHECK_EQ(gx_deck_save(d, &w), 0); gx_deck_free(d); damage(&w, GFAM_DECK);
}
/* Single bytes and lengths up to the last byte and past it. The buffer is exactly as long as its data. */
static void test_read_to_the_end(void) {
  static const gx_u8 data[4] = { 0x7F, 0x80, 0x01, 0x05 }; gx_u32 n; gx_rbuf r;
  for (n = 0; n <= 4; n++) {
    gx_u8 *b = (gx_u8 *)malloc(n ? n : 1); gx_u32 i;
    memcpy(b, data, n);
    gx_rb_init(&r, b, n);
    for (i = 0; i < n; i++) CHECK_EQ(gx_rb_u8(&r), data[i]);
    CHECK_EQ(r.err, 0); CHECK(gx_rb_eof(&r));
    CHECK_EQ(gx_rb_u8(&r), 0); CHECK_EQ(r.err, GX_E_TRUNC); CHECK_EQ(r.pos, n);
    gx_rb_init(&r, b, n);                                  /* 127, then 128 in two bytes, then 5 */
    CHECK_EQ(gx_rb_vu(&r), n > 0 ? 127 : 0); CHECK_EQ(r.err, n > 0 ? GX_OK : GX_E_TRUNC);
    CHECK_EQ(gx_rb_vu(&r), n > 2 ? 128 : 0); CHECK_EQ(r.err, n > 2 ? GX_OK : GX_E_TRUNC);
    CHECK_EQ(gx_rb_vu(&r), n > 3 ? 5 : 0); CHECK_EQ(r.err, n > 3 ? GX_OK : GX_E_TRUNC);
    r.pos = 0; r.err = GX_E_FORMAT;                        /* after an error nothing is read, even where there is data */
    CHECK_EQ(gx_rb_u8(&r), 0); CHECK_EQ(gx_rb_vu(&r), 0); CHECK_EQ(r.pos, 0); CHECK_EQ(r.err, GX_E_FORMAT);
    free(b);
  }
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
/* Loading checks a story while it reads it. Each of these is wrong in one way only. */
static void test_story_checks(void) {
#define PART(x) x, sizeof x - 1
  static const struct { const char *text; gx_u32 nt; const char *pars; gx_u32 np; const char *runs; gx_u32 nr; const char *mrks; gx_u32 nm; int rc; } T[] = {
    { PART("a\rb\rc\r"), PART("\2\0\0\2\0\0\2\0\0"), PART("\6\0\0"), NULL, 0, GX_OK },
    { PART("a\034\r"), PART("\3\0\0"), PART("\3\0\0"), PART("\1\0\0\0"), GX_OK },
    { PART("a\rb\rc\r"), PART("\2\0\0\4\0\0"), PART("\6\0\0"), NULL, 0, GX_E_FORMAT },                /* two CRs in one paragraph */
    { PART("a\rb\rc\r"), PART("\1\0\0\3\0\0\2\0\0"), PART("\6\0\0"), NULL, 0, GX_E_FORMAT },         /* one that does not end in a CR */
    { PART("a\rb\rc\r"), PART("\2\0\0\2\0\0"), PART("\6\0\0"), NULL, 0, GX_E_FORMAT },                /* too short in all */
    { PART("a\rb\rc\r"), PART("\2\0\0\2\0\0\3\0\0"), PART("\6\0\0"), NULL, 0, GX_E_FORMAT },         /* too long */
    { PART("a\rb\rc\r"), PART("\4\0\0\376\377\377\377\17\0\0\4\0\0"), PART("\6\0\0"), NULL, 0, GX_E_FORMAT },    /* lengths that wrap round to the right sum */
    { PART("a\rb\rc\r"), PART("\2\0\0\2\0\0\2\0\0"), PART("\4\0\0\376\377\377\377\17\0\0\4\0\0"), NULL, 0, GX_E_FORMAT },
    { PART("a\rb\rc\r"), PART("\2\0\0\2\0\0\2\0\0"), PART("\5\0\0"), NULL, 0, GX_E_FORMAT },         /* runs too short */
    { PART("a\034\r"), PART("\3\0\0"), PART("\3\0\0"), NULL, 0, GX_E_FORMAT },                            /* a marker without a record */
    { PART("a\034\r"), PART("\3\0\0"), PART("\3\0\0"), PART("\1\0\0"), GX_E_FORMAT },                    /* a record cut off */
    { PART("a\034\r"), PART("\3\0\0"), PART("\3\0\0"), PART("\1\0\0\0\0"), GX_E_FORMAT },                /* a byte too many */
    { PART("ab\r"), PART("\3\0\0"), PART("\3\0\0"), PART("\1\0\0\0"), GX_E_FORMAT },                      /* a record without a marker */
    { PART("a\rb"), PART("\2\0\0\1\0\0"), PART("\3\0\0"), NULL, 0, GX_E_FORMAT },                       /* no final CR */
  };
  gx_u32 i;
  for (i = 0; i < sizeof T / sizeof T[0]; i++) {
    static const char *const tag[5] = { "SHDR", "TEXT", "PARS", "RUNS", "MRKS" }; gx_node *g = gx_node_new("STRY", GX_F_GROUP); gx_story *s; int k, rc;
    for (k = 0; k < (T[i].mrks ? 5 : 4); k++) {
      gx_node *x = gx_node_new(tag[k], 0); gx_node_add_kid(g, x);
      switch (k) { case 0: gx_node_set(x, "\7\0\0\0\0", 5); break; case 1: gx_node_set(x, T[i].text, T[i].nt); break; case 2: gx_node_set(x, T[i].pars, T[i].np); break;
        case 3: gx_node_set(x, T[i].runs, T[i].nr); break; default: gx_node_set(x, T[i].mrks, T[i].nm); }
    }
    s = gx_story_from_node(g, &rc); gx_node_free_list(g);
    CHECK_EQ(rc, T[i].rc); CHECK(!s == (rc != 0)); if (s) { CHECK_EQ(gx_story_check(s), 0); gx_story_free(s); }
  }
}
/* One group in another, and the most chunks a file may have: at the limit, and one past it. */
static void test_parse_limits(void) {
  int depth; gx_u32 i, n;
  for (depth = 7; depth <= 9; depth++) {
    gx_u8 b[8 + 9 * 8 + 8]; gx_u32 len = 8; int k; gx_node *l;
    memcpy(b, GX_MAGIC, 8);
    for (k = 0; k < depth; k++, len += 8) { memcpy(b + len, "GRUP\0\0\0\4", 8); b[len + 4] = (gx_u8)((depth - 1 - k) * 8); }
    memcpy(b + len, "ENDS\0\0\0\0", 8); len += 8;
    CHECK(agrees(b, len)); CHECK_EQ(gx_parse(b, len, &l), depth <= GX_MAX_DEPTH ? GX_OK : GX_E_LIMIT); gx_node_free_list(l);
  }
  for (n = GX_MAX_NODES; n <= GX_MAX_NODES + 1; n++) {
    gx_u8 *b = (gx_u8 *)malloc(8 + n * 8); gx_node *l;
    memcpy(b, GX_MAGIC, 8);
    for (i = 0; i < n; i++) memcpy(b + 8 + i * 8, i + 1 < n ? "abcd\0\0\0\0" : "ENDS\0\0\0\0", 8);
    CHECK(agrees(b, 8 + n * 8)); CHECK_EQ(gx_parse(b, 8 + n * 8, &l), n <= GX_MAX_NODES ? GX_OK : GX_E_LIMIT); gx_node_free_list(l);
    free(b);
  }
}
int main(void) { RUN(test_random_bytes); RUN(test_read_to_the_end); RUN(test_parse_limits); RUN(test_second_styles); RUN(test_story_checks); RUN(test_damaged_word); RUN(test_damaged_grid); RUN(test_damaged_deck); RUN(test_mutated_word); RUN(test_mutated_grid_formulas); RUN(test_formula_text_garbage); DONE(); }
