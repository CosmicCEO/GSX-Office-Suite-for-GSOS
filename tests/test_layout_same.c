/* The layout takes plain text by a short loop with a table of widths. It must give exactly the lines that the loop
 * for any character gives. That loop alone is compiled here a second time, under other names. Host only.
 * test_layout_same FILE.gsx... also compares every story of these Word files and decks. */
#include "t.h"
#include "../core/gsx_doc.h"
#include "../core/gsx_deck.h"

#define gx_layout_zoom ref_zoom
#define gx_eff_par ref_eff_par
#define gx_eff_char ref_eff_char
#define gx_layout_free ref_layout_free
#define gx_glyph_caps ref_glyph_caps
#define gx_line_tab_origin ref_line_tab_origin
#define gx_tab_advance ref_tab_advance
#define gx_set_now ref_set_now
#define gx_date_text ref_date_text
#define gx_date_field ref_date_field
#define gx_table_row_heights ref_table_row_heights
#define gx_layout_story ref_layout_story
#define gx_layout_story_height ref_layout_story_height
#define gx_layout_doc ref_layout_doc
#define gx_layout_update ref_layout_update
#define gx_layout_splice ref_layout_splice
#define gx_layout_row ref_layout_row
#define gx_layout_start ref_layout_start
#define gx_layout_more ref_layout_more
#define gx_layout_cut ref_layout_cut
#define GX_LAYOUT_SLOW 1
#ifndef REF_FILE
#define REF_FILE "../core/gsx_layout.c"
#endif
#include REF_FILE
#undef gx_layout_zoom
#undef gx_eff_par
#undef gx_eff_char
#undef gx_layout_free
#undef gx_glyph_caps
#undef gx_line_tab_origin
#undef gx_tab_advance
#undef gx_set_now
#undef gx_date_text
#undef gx_date_field
#undef gx_table_row_heights
#undef gx_layout_story
#undef gx_layout_story_height
#undef gx_layout_doc
#undef gx_layout_update
#undef gx_layout_splice
#undef gx_layout_row
#undef gx_layout_start
#undef gx_layout_more
#undef gx_layout_cut

static unsigned long seed = 1;
static unsigned rnd(unsigned n) { seed = (seed * 1103515245ul + 12345ul) & 0xFFFFFFFFul; return (unsigned)((seed >> 12) % n); }

/* mode 0: like the apps (whole pixels); 1: any eighth, some widths 0; 2: some characters wider than a page */
static int mmode = 0;
static gx_u16 meas(void *ctx, gx_u8 font, gx_u16 size8, gx_u8 face, gx_u8 ch) {
  unsigned w = (ch * 7u + font * 3u + (face & 31) * 5u) % 11u + 2u + size8 / 24u;
  (void)ctx;
  if (mmode == 0) return (gx_u16)(w * 8u);
  if (mmode == 1) return (gx_u16)(ch % 13 == 0 ? 0 : w * 7u + ch % 5);
  return (gx_u16)(ch % 29 == 0 ? 17000u + w : ch == ' ' && size8 > 150 ? 16300u : w * 8u);
}

static int same(const gx_layout *a, const gx_layout *b) {
  gx_u32 i;
  if (a->nlines != b->nlines || a->npar != b->npar || a->npages != b->npages || a->nsect != b->nsect) return 0;
  for (i = 0; i < a->nlines; i++) {
    const gx_line *x = &a->lines[i], *y = &b->lines[i];
    if (x->start != y->start || x->len != y->len || x->par != y->par || x->x != y->x || x->width != y->width || x->height != y->height
        || x->y != y->y || x->page != y->page || x->justify != y->justify || x->table_oid != y->table_oid
        || x->brk != y->brk || x->slack != y->slack || x->row != y->row || x->rep != y->rep) return 0;
  }
  for (i = 0; i < a->npar; i++) if (a->pary[i] != b->pary[i] || a->parline[i] != b->parline[i]) return 0;
  return 1;
}
static unsigned long nlines = 0;
static int agree(const gx_common *c, const gx_wdoc *d, const gx_story *s, gx_u16 w, gx_u16 page_h) {
  gx_layout a, b; int r;
  CHECK_EQ(gx_layout_story(c, d, s, w, page_h, meas, NULL, &a), 0);
  CHECK_EQ(ref_layout_story(c, d, s, w, page_h, meas, NULL, &b), 0);
  r = same(&a, &b) && (page_h || gx_layout_story_height(c, d, s, w ? w : 900, meas, NULL) == ref_layout_story_height(c, d, s, w ? w : 900, meas, NULL));
  nlines += a.nlines;
  gx_layout_free(&a); gx_layout_free(&b);
  return r;
}

static void fill(gx_wdoc *d, gx_story *s, unsigned n) {          /* text with every kind of byte, then runs and paragraph looks */
  static const char plain[] = "etaoin shrdlu cmfwyp, The Quick-brown fox. well-known  jumps   over;";
  gx_u8 buf[64]; unsigned k, m; gx_u32 at;
  while (n) {
    m = 1 + rnd(60); if (m > n) m = n;
    for (k = 0; k < m; k++) {
      unsigned r = rnd(400);
      buf[k] = r < 6 ? GM_CR : r < 10 ? 9 : r < 12 ? 0x0B : r < 13 ? 0x0C : r < 14 ? GM_COLBREAK : r < 17 ? GM_SOFTHYPHEN : r < 20 ? '-' :
               r < 45 ? (gx_u8)(32 + rnd(224)) : (gx_u8)plain[rnd(sizeof plain - 1)];
    }
    if (rnd(12) == 0) memset(buf, rnd(3) ? 'm' : ' ', m);                    /* a word, or spaces, longer than a line */
    if (rnd(20) == 0) memset(buf, '-', m);
    gx_story_insert(s, rnd(s->tlen), buf, m); n -= m;
  }
  for (k = rnd(5); k; k--) {
    gx_u8 p[4]; unsigned kind = rnd(4); p[0] = p[1] = p[2] = p[3] = 0; at = rnd(s->tlen);
    if (kind == 0) { p[0] = GFD_DATE; p[1] = (gx_u8)rnd(GX_NDATEFMT); gx_story_insert_marker(s, at, GM_FIELD, p, 2); }
    else if (kind == 1) { p[0] = GFD_PAGE; gx_story_insert_marker(s, at, GM_FIELD, p, 1); }
    else if (kind == 2) gx_story_insert_marker(s, at, GM_FOOTREF, p, 4);
    else { gx_wbuf w; gx_wb_init(&w); if (!gx_foreign_payload("\xE2\x9C\x93", 3, &w)) gx_story_insert_marker(s, at, GM_FOREIGN, w.p, w.len); gx_wb_free(&w); }
  }
  for (k = rnd(9); k; k--) {
    gx_u8 v[2]; gx_u32 len = 1 + rnd(rnd(2) ? 6 : 90); at = rnd(s->tlen);
    switch (rnd(7)) {
      case 0: v[0] = (gx_u8)rnd(4); gx_story_format(s, at, len, GP_FONT, v, 1); break;
      case 1: { unsigned z = 8 * (6 + rnd(30)); v[0] = (gx_u8)z; v[1] = (gx_u8)(z >> 8); gx_story_format(s, at, len, GP_SIZE, v, 2); } break;
      case 2: v[0] = (gx_u8)rnd(256); gx_story_format(s, at, len, GP_FACE, v, 1); break;
      case 3: v[0] = (gx_u8)rnd(3); gx_story_format(s, at, len, GP_CAPS, v, 1); break;
      case 4: v[0] = (gx_u8)((int)rnd(60) - 30); gx_story_format(s, at, len, GP_SPACING, v, 1); break;
      case 5: gx_story_set_run_style(s, at, len, d->c.styles[rnd(d->c.nstyles)].id); break;
      default: v[0] = (gx_u8)rnd(16); gx_story_format(s, at, len, GP_COLOR, v, 1); break;
    }
  }
  for (k = rnd(7); k; k--) {
    gx_u8 v[12]; at = rnd(s->tlen);
    switch (rnd(8)) {
      case 0: v[0] = (gx_u8)rnd(4); gx_story_par_prop(s, at, GP_ALIGN, v, 1); break;
      case 1: v[0] = (gx_u8)(1 + rnd(3)); v[1] = (gx_u8)rnd(4); gx_story_par_prop(s, at, GP_LIST, v, 2); break;
      case 2: { int x = (int)rnd(900) - 300; v[0] = (gx_u8)x; v[1] = (gx_u8)(x >> 8); gx_story_par_prop(s, at, (gx_u8)(GP_INDENT_L + rnd(3)), v, 2); } break;
      case 3: v[0] = (gx_u8)rnd(200); v[1] = 0; gx_story_par_prop(s, at, rnd(2) ? GP_SPACE_BEFORE : GP_SPACE_AFTER, v, 2); break;
      case 4: v[0] = (gx_u8)(80 + rnd(170)); v[1] = 0; gx_story_par_prop(s, at, GP_LINE_SPACING, v, 2); break;
      case 5: { unsigned j, n3 = 1 + rnd(3), x = 0; for (j = 0; j < n3; j++) { x += 100 + rnd(900); v[j * 3] = (gx_u8)x; v[j * 3 + 1] = (gx_u8)(x >> 8); v[j * 3 + 2] = (gx_u8)rnd(4); }
                gx_story_par_prop(s, at, GP_TABS, v, n3 * 3); } break;
      default: gx_story_par_style(s, at, d->c.styles[rnd(d->c.nstyles)].id); break;
    }
  }
}

static void one_doc(void) {
  static const gx_u16 zooms[6] = { 100, 100, 100, 150, 200, 73 };
  gx_wdoc *d = gx_wdoc_new(); gx_story *b = d->body; unsigned k, j; int id;
  gx_layout_zoom = ref_zoom = zooms[rnd(6)]; mmode = (int)(rnd(8) == 0 ? 2 : rnd(3) == 0);
  id = gx_common_add_style(&d->c, GS_CHAR, "Odd", 255);
  if (id >= 0) { gx_u8 v[2]; v[0] = (gx_u8)(8 * (8 + rnd(12))); v[1] = 0; gx_props_set(&gx_common_style(&d->c, (gx_u8)id)->props, GP_SIZE, v, 2);
                 v[0] = (gx_u8)rnd(3); gx_props_set(&gx_common_style(&d->c, (gx_u8)id)->props, GP_CAPS, v, 1); }
  fill(d, b, 100 + rnd(900));
  for (k = rnd(3); k; k--) {
    gx_u32 rows = 1 + rnd(4), cols = 1 + rnd(4); gx_table *t = gx_wdoc_insert_table(d, rnd(b->tlen), rows, cols);
    if (!t) continue;
    for (j = 0; j < cols; j++) t->colw[j] = (gx_u16)(60 + rnd(1500));
    for (j = 0; j < rows; j++) t->rowh[j] = (gx_u16)rnd(400);
    for (j = 0; j < rows * cols; j++) if (rnd(4)) fill(d, gx_common_find_story(&d->c, t->cells[j].story_oid), rnd(80));
    if (cols > 1 && rnd(2)) gx_table_merge_right(t, rnd(rows * cols));
    if (rnd(4) == 0) t->cells[rnd(rows * cols)].rowspan = 2;
    if (rnd(3) == 0) {                                          /* a table in a cell */
      gx_table *in = gx_wdoc_insert_table(d, 0, 2, 2); gx_story *cs = gx_common_find_story(&d->c, d->tables[0]->cells[0].story_oid); gx_u8 p[4];
      if (in && cs && in != d->tables[0]) { p[0] = (gx_u8)in->oid; p[1] = (gx_u8)(in->oid >> 8); p[2] = p[3] = 0;
        fill(d, gx_common_find_story(&d->c, in->cells[1].story_oid), 40);
        if (!gx_story_insert(cs, 0, "\r", 1)) gx_story_insert_marker(cs, 0, GM_OBJECT, p, 4); }
    }
  }
  if (rnd(4) == 0) { gx_sect sx; if (gx_sect_break(d, rnd(b->tlen)) == GX_OK) { gx_sect_get(d, 1, &sx); sx.columns = (gx_u8)(1 + rnd(3)); gx_sect_put(d, 1, &sx); } }
  CHECK(agree(&d->c, d, b, 0, 0));
  CHECK(agree(&d->c, d, b, (gx_u16)(30 + rnd(1200)), 0));
  CHECK(agree(&d->c, d, b, (gx_u16)(rnd(2) ? 65535u : 200 + rnd(6000)), 0));
  CHECK(agree(&d->c, NULL, b, (gx_u16)(200 + rnd(6000)), (gx_u16)(300 + rnd(3000))));
  for (k = 0; k < d->ntables; k++) {
    gx_u16 x[16], y[16];
    memset(x, 0, sizeof x); memset(y, 0, sizeof y);
    gx_table_row_heights(&d->c, d, d->tables[k], meas, NULL, x); ref_table_row_heights(&d->c, d, d->tables[k], meas, NULL, y);
    CHECK(!memcmp(x, y, sizeof x));
  }
  gx_wdoc_free(d);
}
static void test_random_documents(void) {
  unsigned k; int was = t_fail;
  gx_set_now(2026, 12, 24, 9, 5); ref_set_now(2026, 12, 24, 9, 5);
  for (k = 1; k <= 1500; k++) { seed = k; one_doc(); if (t_fail != was) { printf("  first at seed %u\n", k); break; } }
  gx_layout_zoom = ref_zoom = 100; mmode = 0;
}

static void compare_file(const char *path) {
  static unsigned char buf[200000]; FILE *f = fopen(path, "rb"); gx_u32 n, k; gx_wdoc *d; gx_deck *p; const gx_common *c; int z;
  CHECK(f != NULL); if (!f) return;
  n = (gx_u32)fread(buf, 1, sizeof buf, f); fclose(f);
  d = NULL; p = NULL;
  if (gx_wdoc_load(buf, n, &d) == 0) c = &d->c; else if (gx_deck_load(buf, n, &p) == 0) c = &p->c; else { CHECK(0); return; }
  for (z = 100; z <= 200; z += 50) {
    gx_layout_zoom = ref_zoom = (gx_u16)z;
    if (d) CHECK(agree(c, d, d->body, 0, 0));
    for (k = 0; k < c->nstories; k++) { CHECK(agree(c, d, c->stories[k], 700, 0)); CHECK(agree(c, d, c->stories[k], 4000, 1500)); }
  }
  gx_layout_zoom = ref_zoom = 100;
  printf("%s: %lu stories\n", path, (unsigned long)c->nstories);
  if (d) gx_wdoc_free(d); else gx_deck_free(p);
}

int main(int argc, char **argv) {
  int i;
  RUN(test_random_documents);
  for (i = 1; i < argc; i++) compare_file(argv[i]);
  printf("%lu lines compared\n", nlines);
  DONE();
}
