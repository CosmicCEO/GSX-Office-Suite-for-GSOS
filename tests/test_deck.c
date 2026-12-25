#include "t.h"
#include "../core/gsx_deck.h"

static char *txt(const gx_deck *d, const gx_box *b) {
  static char buf[512]; gx_wbuf w; gx_story *s = gx_deck_box_story(d, b); size_t n;
  gx_wb_init(&w); if (s) gx_story_to_utf8(s, &w); if (w.len && w.p[w.len - 1] == '\n') w.len--; n = w.len < 511 ? w.len : 511; if (n) memcpy(buf, w.p, n); buf[n] = 0; gx_wb_free(&w); return buf;
}
static void test_build(void) {
  gx_deck *d = gx_deck_new(); gx_u32 a, b, c; gx_slide *s; gx_trans t;
  CHECK(d != NULL); CHECK_EQ(d->nlayouts, 4); CHECK_EQ(d->nslides, 0);
  CHECK_EQ(gx_deck_add_slide(d, d->layouts[1].oid, 0, &a), 0); CHECK_EQ(gx_deck_add_slide(d, d->layouts[0].oid, 1, &b), 0); CHECK_EQ(gx_deck_add_slide(d, d->layouts[1].oid, 0, &c), 0);
  CHECK_EQ(d->nslides, 3); CHECK_EQ(d->slides[0].oid, c); CHECK_EQ(d->slides[1].oid, a); CHECK_EQ(d->slides[2].oid, b);
  CHECK(gx_deck_add_slide(d, 0xFFFF, 0, NULL) != 0);
  CHECK_EQ(d->slides[0].nboxes, 2); CHECK_EQ(d->slides[0].boxes[0].role, GR_TITLE);
  CHECK_EQ(gx_deck_move_slide(d, 0, 2), 0); CHECK_EQ(d->slides[2].oid, c); CHECK_EQ(d->slides[0].oid, a);
  CHECK(gx_deck_move_slide(d, 0, 9) != 0);
  s = gx_deck_find_slide(d, a); CHECK(s != NULL);
  gx_story_set_utf8(gx_deck_box_story(d, &s->boxes[0]), "Hello deck", 10);
  CHECK(!strcmp(txt(d, &s->boxes[0]), "Hello deck"));
  { gx_box *bx; CHECK_EQ(gx_deck_add_box(d, s, GB_ELLIPSE, 10, 20, 300, 200, &bx), 0); CHECK_EQ(bx->kind, GB_ELLIPSE); CHECK_EQ(bx->ref, 0); CHECK_EQ(s->nboxes, 3); CHECK(gx_deck_add_box(d, s, 99, 0, 0, 1, 1, NULL) != 0); }
  CHECK(gx_deck_notes(d, s, 0) == NULL); gx_story_set_utf8(gx_deck_notes(d, s, 1), "speak slowly", 12);
  memset(&t, 0, sizeof t); t.kind = GT_PUSH; t.duration_ms = 500; t.dir = 2; CHECK_EQ(gx_deck_set_transition(d, s, &t), 0);
  t.kind = 9; CHECK(gx_deck_set_transition(d, s, &t) != 0); CHECK_EQ(s->tran.kind, GT_PUSH);
  { gx_u32 ns = d->c.nstories; CHECK_EQ(gx_deck_delete_slide(d, 2), 0); CHECK_EQ(d->nslides, 2); CHECK(d->c.nstories < ns); }
  gx_deck_free(d);
}
static void test_title_style(void) {            /* replaced title text goes back to the Title style */
  gx_deck *d = gx_deck_new(); gx_story *st; gx_u8 want;
  CHECK_EQ(gx_deck_add_slide(d, d->layouts[0].oid, 0, NULL), 0);
  st = gx_deck_box_story(d, &d->slides[0].boxes[0]); want = st->pars[0].style; CHECK(want != 0);
  CHECK_EQ(gx_story_set_utf8(st, "a\nb", 3), 0); gx_deck_defaults(d);
  CHECK_EQ(st->pars[0].style, want); CHECK_EQ(st->pars[1].style, want);
  gx_deck_free(d);
}

static void test_roundtrip(void) {
  gx_deck *d = gx_deck_new(), *h = NULL; gx_wbuf w, w2; gx_u32 a; gx_slide *s; gx_trans t; gx_node *x;
  gx_deck_add_slide(d, d->layouts[1].oid, 0, &a); gx_deck_add_slide(d, d->layouts[0].oid, 1, NULL);
  s = gx_deck_find_slide(d, a); gx_story_set_utf8(gx_deck_box_story(d, &s->boxes[1]), "bullet one\nbullet two", 21);
  gx_story_set_utf8(gx_deck_notes(d, s, 1), "notes!", 6);
  memset(&t, 0, sizeof t); t.kind = GT_WIPE; t.duration_ms = 400; t.advance = 1; t.delay_ms = 3000; t.dir = 1; gx_deck_set_transition(d, s, &t);
  /* unknown ancillary chunk inside a slide survives */
  x = gx_node_new("xFOO", 0); gx_node_set(x, "abc", 3); gx_node_append(&s->extras, x);
  gx_wb_init(&w); CHECK_EQ(gx_deck_save(d, &w), 0);
  CHECK_EQ(gx_deck_load(w.p, w.len, &h), 0);
  if (h) {
    gx_wb_init(&w2); CHECK_EQ(gx_deck_save(h, &w2), 0); CHECK(w.len == w2.len && !memcmp(w.p, w2.p, w.len));
    CHECK_EQ(h->nslides, 2); s = &h->slides[0]; CHECK_EQ(s->tran.kind, GT_WIPE); CHECK_EQ(s->tran.delay_ms, 3000); CHECK(s->extras && !memcmp(s->extras->tag, "xFOO", 4));
    CHECK(!strcmp(txt(h, &s->boxes[1]), "bullet one\nbullet two")); CHECK(gx_deck_notes(h, s, 0) != NULL);
    gx_wb_free(&w2); gx_deck_free(h);
  }
  { int fam = 0; CHECK_EQ(gx_wdoc_peek_family(w.p, w.len, &fam), 0); CHECK_EQ(fam, GFAM_DECK); }
  { gx_wdoc *wd = NULL; CHECK_EQ(gx_wdoc_load(w.p, w.len, &wd), GX_E_FAMILY); }
  gx_wb_free(&w); gx_deck_free(d);
}
static void test_outline(void) {
  gx_deck *d = gx_deck_new(); const char *o = "Intro\n\tfirst point\n\tsecond point\nMiddle\n\r\n\tonly point\nEnd\n"; gx_wbuf w;
  CHECK_EQ(gx_deck_from_outline(d, o, (gx_u32)strlen(o)), 0); CHECK_EQ(d->nslides, 3);
  CHECK(!strcmp(txt(d, &d->slides[0].boxes[0]), "Intro")); CHECK(!strcmp(txt(d, &d->slides[0].boxes[1]), "first point\nsecond point"));
  CHECK(!strcmp(txt(d, &d->slides[1].boxes[1]), "only point")); CHECK(!strcmp(txt(d, &d->slides[2].boxes[0]), "End"));
  gx_wb_init(&w); CHECK_EQ(gx_deck_to_text(d, &w), 0); CHECK(w.len > 20); gx_wb_free(&w);
  gx_deck_free(d);
}
/* a file in which two slides or two stories have one id is refused, whatever the order of the ids */
static void test_repeated_ids(void) {
  int k, order;
  for (order = 0; order < 2; order++) for (k = 0; k < 7; k++) {
    gx_deck *d = gx_deck_new(), *q = NULL; gx_wbuf w; int i, want = k ? GX_E_FORMAT : GX_OK;
    for (i = 0; i < 4; i++) CHECK_EQ(gx_deck_add_slide(d, d->layouts[1].oid, d->nslides, NULL), 0);
    if (order) {                          /* ids that fall instead of rise */
      gx_story *t = d->c.stories[0]; gx_u32 n = d->c.nstories;
      CHECK_EQ(gx_deck_move_slide(d, 0, 3), 0); CHECK_EQ(gx_deck_move_slide(d, 0, 2), 0); CHECK_EQ(gx_deck_move_slide(d, 0, 1), 0);
      CHECK(d->slides[0].oid > d->slides[1].oid && d->slides[1].oid > d->slides[2].oid);
      d->c.stories[0] = d->c.stories[n - 1]; d->c.stories[n - 1] = t;
    }
    if (k >= 1 && k <= 3) d->slides[k].oid = d->slides[k == 3 ? 1 : 0].oid;
    if (k >= 4) { gx_story *t = gx_common_new_story(&d->c, 0); CHECK(t != NULL); t->oid = d->c.stories[k == 4 ? 0 : k == 5 ? 3 : d->c.nstories - 2]->oid; }   /* one no box uses, so nothing else is wrong */
    gx_wb_init(&w); CHECK_EQ(gx_deck_save(d, &w), 0);
    CHECK_EQ(gx_deck_load(w.p, w.len, &q), want);
    if (q) gx_deck_free(q);
    gx_wb_free(&w); gx_deck_free(d);
  }
}

static void test_hostile(void) {
  gx_deck *d = gx_deck_new(); gx_wbuf w; gx_u32 i; unsigned seed = 5; const char *o = "A\n\tx\nB\n\ty\n";
  gx_deck_from_outline(d, o, (gx_u32)strlen(o)); gx_story_set_utf8(gx_deck_notes(d, &d->slides[0], 1), "n", 1);
  { gx_trans t; memset(&t, 0, sizeof t); t.kind = GT_FADE; gx_deck_set_transition(d, &d->slides[1], &t); }
  gx_wb_init(&w); gx_deck_save(d, &w); gx_deck_free(d);
  for (i = 0; i < T_STEPS_DECK; i++) {
    gx_u8 *m = (gx_u8 *)malloc(w.len); gx_u32 len = w.len, k, nm = 1 + (i % 4); gx_deck *h = NULL;
    memcpy(m, w.p, w.len);
    for (k = 0; k < nm; k++) { seed = seed * 1103515245u + 12345u; m[(seed >> 8) % len] = (gx_u8)(seed >> 3); }
    if (i % 7 == 0) { seed = seed * 1103515245u + 12345u; len = (seed >> 8) % w.len; }
    if (!gx_deck_load(m, len, &h)) { gx_wbuf o2; gx_wb_init(&o2); gx_deck_save(h, &o2); gx_wb_free(&o2); gx_deck_free(h); }
    free(m);
  }
  gx_wb_free(&w); CHECK(1);
}
static void test_duplicate(void) {
  gx_deck *d = gx_deck_new(), *e = NULL; gx_u32 a, b; gx_slide *s, *t; gx_trans tr; gx_wbuf w; gx_u32 i;
  CHECK_EQ(gx_deck_add_slide(d, d->layouts[1].oid, 0, &a), 0);
  s = &d->slides[0]; gx_story_insert(gx_deck_box_story(d, &s->boxes[0]), 0, "One", 3);
  gx_story_insert(gx_deck_notes(d, s, 1), 0, "note", 4);
  memset(&tr, 0, sizeof tr); tr.kind = GT_WIPE; tr.dir = 2; CHECK_EQ(gx_deck_set_transition(d, s, &tr), 0);
  CHECK(gx_deck_duplicate_slide(d, 5, &b) != 0);
  CHECK_EQ(gx_deck_duplicate_slide(d, 0, &b), 0); CHECK_EQ(d->nslides, 2);
  s = &d->slides[0]; t = &d->slides[1];
  CHECK(t->oid == b && b != a); CHECK_EQ(t->nboxes, s->nboxes); CHECK_EQ(t->tran.kind, GT_WIPE); CHECK_EQ(t->tran.dir, 2);
  for (i = 0; i < s->nboxes; i++) { CHECK(t->boxes[i].oid != s->boxes[i].oid); CHECK(t->boxes[i].ref != s->boxes[i].ref); }
  CHECK(!strcmp(txt(d, &t->boxes[0]), txt(d, &s->boxes[0])));
  CHECK(t->notes_oid && t->notes_oid != s->notes_oid);
  gx_story_insert(gx_deck_box_story(d, &t->boxes[0]), 0, "Copy of ", 8);
  CHECK(strncmp(txt(d, &s->boxes[0]), "One", 3) == 0);
  gx_wb_init(&w); CHECK_EQ(gx_deck_save(d, &w), 0); CHECK_EQ(gx_deck_load(w.p, w.len, &e), 0);
  if (e) { CHECK_EQ(e->nslides, 2); gx_deck_free(e); }
  gx_wb_free(&w); gx_deck_free(d);
}
static void test_tables_master_layouts(void) {
  gx_deck *d = gx_deck_new(), *e = NULL; gx_wbuf w; gx_box *b = NULL; gx_story *st;
  CHECK_EQ(d->nlayouts, 4u);
  CHECK_EQ(gx_deck_add_slide(d, d->layouts[3].oid, 0, NULL), 0); CHECK_EQ(d->slides[0].nboxes, 0u);
  CHECK_EQ(gx_deck_add_box(d, &d->slides[0], GB_TABLE, 480, 1500, 4800, 900, &b), 0);
  st = gx_deck_box_story(d, b); CHECK(st); CHECK_EQ(gx_story_set_utf8(st, "a\tb\nc\td", 7), 0);
  CHECK_EQ(gx_deck_master_box(d, GR_FOOTER, "Confidential"), 0); CHECK_EQ(gx_deck_master_box(d, GR_NUMBER, "#"), 0);
  d->masters[0].bg = 0;
  CHECK_EQ(gx_deck_duplicate_slide(d, 0, NULL), 0); CHECK(d->slides[1].boxes[0].ref != d->slides[0].boxes[0].ref);
  gx_wb_init(&w); CHECK_EQ(gx_deck_save(d, &w), 0); CHECK_EQ(gx_deck_load(w.p, w.len, &e), 0); gx_wb_free(&w);
  CHECK(e && e->masters[0].nboxes == 2 && e->masters[0].bg == 0 && e->slides[0].boxes[0].kind == GB_TABLE);
  CHECK(e && gx_deck_box_story(e, &e->slides[0].boxes[0])->tlen == 8);
  CHECK(e && gx_deck_master_find(e, GR_FOOTER) && gx_deck_box_story(e, gx_deck_master_find(e, GR_FOOTER))->tlen == 13);
  CHECK_EQ(gx_deck_master_box(d, GR_FOOTER, NULL), 0); CHECK_EQ(d->masters[0].nboxes, 1u); CHECK(!gx_deck_master_find(d, GR_FOOTER));
  CHECK_EQ(gx_deck_std_layouts(d), 0); CHECK_EQ(d->nlayouts, 4u);
  gx_deck_free(e); gx_deck_free(d);
}

static gx_deck *reload(const gx_deck *d) {
  gx_wbuf w; gx_deck *e = NULL; gx_wb_init(&w); CHECK_EQ(gx_deck_save(d, &w), 0); CHECK_EQ(gx_deck_load(w.p, w.len, &e), 0); gx_wb_free(&w); return e;
}
static void test_dtable(void) {
  gx_deck *d = gx_deck_new(), *e; gx_box *b = NULL; gx_story *st; static gx_dtab t; gx_u32 a, z; gx_u8 fill; int bold;
  gx_deck_add_slide(d, d->layouts[3].oid, 0, NULL);
  gx_deck_add_box(d, &d->slides[0], GB_TABLE, 0, 0, 4000, 900, &b); st = gx_deck_box_story(d, b);
  gx_story_set_utf8(st, "a\tb\nc\td", 7);
  CHECK_EQ(gx_dtab_get(d, b, &t), 0); CHECK(t.rows == 2 && t.cols == 2);
  t.style = 2; t.opts = GTO_HEADER; t.c[1][1].fill = 3; CHECK_EQ(gx_dtab_put(b, &t), 0);
  CHECK_EQ(gx_dtab_insert_col(d, b, 1), 0); CHECK_EQ(gx_dtab_insert_row(d, b, 2), 0); CHECK_EQ(gx_dtab_get(d, b, &t), 0);
  CHECK(t.rows == 3 && t.cols == 3 && t.c[1][2].fill == 3);
  gx_dtab_text(st, 1, 2, &a, &z); CHECK(z - a == 1 && st->text[a] == 'd');
  CHECK_EQ(gx_dtab_insert_row(d, b, 0), 0); CHECK_EQ(gx_dtab_delete_row(d, b, 0), 0); CHECK_EQ(gx_dtab_delete_row(d, b, 2), 0); CHECK_EQ(gx_dtab_delete_col(d, b, 1), 0);
  CHECK_EQ(gx_dtab_get(d, b, &t), 0); CHECK(t.rows == 2 && t.cols == 2);
  gx_dtab_text(st, 1, 1, &a, &z); CHECK(z - a == 1 && st->text[a] == 'd'); CHECK_EQ(st->tlen, 8u);
  CHECK_EQ(gx_dtab_merge(d, b, 0, 0, 0, 1), 0); gx_dtab_get(d, b, &t); CHECK(t.c[0][0].cs == 2 && t.c[0][1].cs == 0);
  gx_dtab_text(st, 0, 0, &a, &z); CHECK(z - a == 3 && !memcmp(st->text + a, "a b", 3));
  CHECK_EQ(gx_dtab_split(d, b, 0, 1, 0), 0); gx_dtab_get(d, b, &t); CHECK(t.c[0][0].cs == 1 && t.c[0][1].cs == 1 && t.cols == 2);
  CHECK_EQ(gx_dtab_split(d, b, 1, 1, 0), 0); gx_dtab_get(d, b, &t); CHECK(t.cols == 3 && t.c[1][1].cs == 1 && t.c[1][2].cs == 1 && t.c[0][1].cs == 2 && t.c[0][2].cs == 0);
  CHECK_EQ(gx_dtab_split(d, b, 1, 0, 1), 0); gx_dtab_get(d, b, &t); CHECK(t.rows == 3 && t.c[1][0].rs == 1 && t.c[2][0].rs == 1 && t.c[1][1].rs == 2 && t.c[2][1].cs == 0);
  CHECK_EQ(gx_dtab_merge(d, b, 1, 0, 2, 0), 0); gx_dtab_get(d, b, &t); CHECK_EQ(t.c[1][0].rs, 2);
  CHECK_EQ(gx_dtab_delete_row(d, b, 1), 0); gx_dtab_get(d, b, &t); CHECK(t.rows == 2 && t.c[1][0].cs == 1 && t.c[1][0].rs == 1);
  gx_dtab_look(&t, 0, 0, &fill, &bold); CHECK(fill == 2 && bold);
  e = reload(d); CHECK(e && gx_dtab_get(e, &e->slides[0].boxes[0], &t) == 0 && t.style == 2 && t.cols == 3); gx_deck_free(e); gx_deck_free(d);
}
static void test_layouts_reset_align_size(void) {
  gx_deck *d = gx_deck_new(), *e; gx_box *b = NULL; gx_u32 mask[2]; int i; gx_slide *s; gx_u8 v = 2;
  i = gx_deck_insert_layout(d, "Mine"); CHECK_EQ(i, 4); CHECK(!strcmp(gx_deck_layout_name(d, 0), "Title Slide"));
  CHECK_EQ(gx_deck_rename_layout(d, 4, "Two"), 0);
  gx_deck_add_slide(d, d->layouts[4].oid, 0, NULL); CHECK(gx_deck_delete_layout(d, 4) != 0);
  s = &d->slides[0]; s->boxes[0].x = 9; gx_story_insert(gx_deck_box_story(d, &s->boxes[0]), 0, "Hi", 2); gx_story_format(gx_deck_box_story(d, &s->boxes[0]), 0, 2, GP_FACE, &v, 1);
  CHECK_EQ(gx_deck_delete_box(d, s, 1), 0); CHECK_EQ(gx_deck_reset_slide(d, 0), 0);
  CHECK(s->nboxes == 2 && s->boxes[0].x == 480); { gx_eff ef; gx_eff_char(&d->c, gx_deck_box_story(d, &s->boxes[0]), 0, &ef); CHECK(ef.face == GF_BOLD); }
  gx_deck_add_box(d, s, GB_RECT, 100, 100, 1000, 500, &b); gx_deck_add_box(d, s, GB_RECT, 2000, 900, 600, 500, &b);
  mask[0] = (1u << 2) | (1u << 3); mask[1] = 0;
  CHECK_EQ(gx_deck_align(d, s, mask, GAL_LEFT), 0); CHECK(s->boxes[2].x == 100 && s->boxes[3].x == 100);
  mask[0] = 1u << 2; CHECK_EQ(gx_deck_align(d, s, mask, GAL_RIGHT), 0); CHECK_EQ(s->boxes[2].x, 4760);
  mask[0] = (1u << 2) | (1u << 3); CHECK_EQ(gx_deck_align(d, s, mask, GAL_DIST_H), 0); CHECK(s->boxes[3].x > 0);
  CHECK_EQ(gx_deck_set_size(d, 7680, 4320), 0); CHECK(d->sw == 7680 && d->layouts[0].ph[0].x == 640);
  e = reload(d); CHECK(e && e->nlayouts == 5 && !strcmp(gx_deck_layout_name(e, 4), "Two") && e->sw == 7680); gx_deck_free(e); gx_deck_free(d);
}
static void test_master_view(void) {
  gx_deck *d = gx_deck_new(), *e; static gx_mview mv; gx_box *b = NULL; gx_u32 ns;
  gx_deck_add_slide(d, d->layouts[1].oid, 0, NULL); gx_deck_master_box(d, GR_FOOTER, "foot");
  ns = d->c.nstories;
  CHECK_EQ(gx_deck_mv_open(d, &mv), 0); CHECK_EQ(d->nslides, 7u);
  CHECK_EQ(d->slides[0].nboxes, 3u);                                     /* footer, title, body */
  d->slides[0].boxes[1].y = 100;                                          /* move the master title */
  gx_deck_add_box(d, &d->slides[1], GB_RECT, 0, 0, 500, 500, &b);         /* art on the title layout */
  CHECK_EQ(gx_deck_delete_box(d, &d->slides[2], 1), 0);                   /* drop the body placeholder */
  CHECK_EQ(gx_deck_mv_close(d, &mv), 0);
  CHECK_EQ(d->nslides, 1u); CHECK_EQ(d->slides[0].boxes[0].y, 100); CHECK_EQ(d->layouts[1].nph, 1u); CHECK_EQ(d->layouts[1].ph[0].y, 100);
  CHECK_EQ(d->layouts[0].nph, 2u); CHECK_EQ(d->layouts[0].nboxes, 1u); CHECK_EQ(d->masters[0].nboxes, 1u); CHECK_EQ(d->nm.nboxes, 2u); CHECK_EQ(d->hm.nboxes, 2u);
  CHECK_EQ(d->c.nstories, ns + 3);                                        /* notes text, header, footer */
  e = reload(d); CHECK(e && e->layouts[0].nboxes == 1 && e->nm.nboxes == 2 && e->hm.nboxes == 2);
  if (e) { CHECK_EQ(gx_deck_mv_open(e, &mv), 0); CHECK_EQ(gx_deck_mv_close(e, &mv), 0); CHECK_EQ(e->c.nstories, ns + 3); }
  gx_deck_free(e); gx_deck_free(d);
}
static void test_themes(void) {
  gx_deck *d = gx_deck_new(), *e; gx_bg bg; int i; gx_box *b = NULL; gx_u8 c;
  gx_deck_add_slide(d, d->layouts[1].oid, 0, NULL);
  for (i = 0; i < GX_NTHEMES; i++) CHECK_EQ(gx_deck_theme(d, i), 0);
  for (i = 0; i < GX_NVARIANTS; i++) CHECK_EQ(gx_deck_variant(d, i), 0);
  CHECK_EQ(gx_deck_theme(d, 1), 0); CHECK_EQ(d->masters[0].nboxes, 1u); CHECK_EQ(gx_deck_theme(d, 0), 0); CHECK_EQ(d->masters[0].nboxes, 0u);
  CHECK(gx_deck_bg_get(d, &d->slides[0], &bg) == 0 && bg.c1 == 1);
  bg.kind = GFILL_GRADIENT; bg.c1 = 2; bg.c2 = 3; gx_deck_bg_set(d, &d->slides[0], &bg); CHECK(gx_deck_bg_get(d, &d->slides[0], &bg) == 1 && bg.c2 == 3);
  e = reload(d); CHECK(e && gx_deck_bg_get(e, &e->slides[0], &bg) == 1 && bg.kind == GFILL_GRADIENT); gx_deck_free(e); gx_deck_free(d);
  /* a deck from before the scheme places: its colours keep their value */
  d = gx_deck_new(); gx_props_del(&d->p, DP_SLOTS); d->c.npalette = 2; gx_deck_add_slide(d, d->layouts[3].oid, 0, NULL);
  c = (gx_u8)gx_common_add_color(&d->c, 0x0F70); gx_deck_add_box(d, &d->slides[0], GB_RECT, 0, 0, 500, 500, &b); b->fill = c;
  CHECK_EQ(gx_deck_colors(d, 1), 0); CHECK_EQ(d->c.palette[d->slides[0].boxes[0].fill], 0x0F70);
  gx_deck_free(d);
}
static void test_text_extras(void) {
  gx_deck *d = gx_deck_new(); gx_story *st, *to; gx_u8 v; gx_eff ef;
  gx_deck_add_slide(d, d->layouts[0].oid, 0, NULL); st = gx_deck_box_story(d, &d->slides[0].boxes[0]); to = gx_deck_box_story(d, &d->slides[0].boxes[1]);
  gx_story_set_utf8(st, "hello world. again", 18);
  CHECK_EQ(gx_story_change_case(st, 0, 18, GX_CASE_SENTENCE), 0); CHECK(!memcmp(st->text, "Hello world. Again", 18));
  CHECK_EQ(gx_story_change_case(st, 0, 5, GX_CASE_TOGGLE), 0); CHECK(!memcmp(st->text, "hELLO", 5));
  v = 2; CHECK_EQ(gx_story_format(st, 0, 5, GP_CAPS, &v, 1), 0); v = 16; CHECK_EQ(gx_story_format(st, 0, 5, GP_SPACING, &v, 1), 0);
  CHECK_EQ(gx_story_paste_from(to, 0, st, 0, 7), 0); gx_eff_char(&d->c, to, 1, &ef); CHECK(ef.caps == 2 && ef.spacing == 16); gx_eff_char(&d->c, to, 6, &ef); CHECK(ef.caps == 0);
  gx_deck_free(d);
}
static gx_u16 ten(void *ctx, gx_u8 f, gx_u16 sz, gx_u8 face, gx_u8 ch) { (void)ctx; (void)f; (void)sz; (void)face; (void)ch; return 80; }
static void test_tabs(void) {
  gx_deck *d = gx_deck_new(); gx_story *st; gx_u8 tabs[3] = { 0x20, 0x03, GTAB_RIGHT };     /* 800 */
  gx_deck_add_slide(d, d->layouts[2].oid, 0, NULL); st = gx_deck_box_story(d, &d->slides[0].boxes[0]);
  gx_story_set_utf8(st, "a\tbcd", 5);
  CHECK_EQ(gx_tab_advance(&d->c, st, 1, 80, ten, NULL), 208);            /* the default stop */
  CHECK_EQ(gx_story_par_prop(st, 0, GP_TABS, tabs, 3), 0);
  CHECK_EQ(gx_tab_advance(&d->c, st, 1, 80, ten, NULL), 800 - 80 - 240);
  gx_deck_free(d);
}
static void test_history(void) {
  static gx_hist h; gx_deck *d = gx_deck_new(), *e = NULL; gx_wbuf w, w2; gx_u8 *p; gx_u32 n, tag; gx_story *st;
  CHECK_EQ(gx_deck_add_slide(d, d->layouts[0].oid, 0, NULL), 0);
  st = gx_deck_box_story(d, &d->slides[0].boxes[0]);
  gx_wb_init(&w); gx_deck_save(d, &w); gx_hist_mark(&h, &w, 0);          /* visit a box and type */
  CHECK_EQ(gx_story_insert(st, 0, (const gx_u8 *)"ab", 2), 0); CHECK_EQ(gx_story_undo(st), 0);
  gx_wb_init(&w); gx_deck_save(d, &w);
  CHECK(!gx_hist_step(&h, 0, &w, 0, &p, &n, &tag));                      /* text undo left nothing to do */
  gx_wb_init(&w); gx_deck_save(d, &w); gx_hist_mark(&h, &w, 0);
  CHECK_EQ(gx_deck_add_slide(d, d->layouts[1].oid, 1, NULL), 0);
  gx_wb_init(&w); gx_deck_save(d, &w);
  CHECK(gx_hist_step(&h, 0, &w, 1, &p, &n, &tag)); CHECK_EQ(gx_deck_load(p, n, &e), 0); gx_free(p); CHECK(e && e->nslides == 1 && tag == 0);
  gx_wb_init(&w2); gx_deck_save(e, &w2);
  CHECK(gx_hist_step(&h, 1, &w2, 0, &p, &n, &tag)); gx_deck_free(e); e = NULL; CHECK_EQ(gx_deck_load(p, n, &e), 0); gx_free(p); CHECK(e && e->nslides == 2 && tag == 1);
  gx_hist_clear(&h); gx_deck_free(e); gx_deck_free(d);
}

/* every slide with its text and notes, in slide order */
static void all_slides(const gx_deck *d, gx_wbuf *w) { gx_wb_init(w); CHECK_EQ(gx_slides_snap(d, 0, d->nslides, 0, w), 0); }
static int slides_are(const gx_deck *d, const gx_wbuf *b) { gx_wbuf a; int r; all_slides(d, &a); r = a.len == b->len && !memcmp(a.p, b->p, (size_t)a.len); gx_wb_free(&a); return r; }
static unsigned long rnd_ = 7; static gx_u32 rnd(gx_u32 n) { rnd_ = (rnd_ * 1103515245UL + 12345UL) & 0x7FFFFFFFUL; return (gx_u32)(rnd_ >> 8) % n; }
/* Edits with a record of only the slides they change, now and then a whole-deck record: undoing them all and doing them
 * all again passes through the same decks. */
#define NREC 12
static void test_slide_records(void) {
  static gx_wbuf was[NREC + 1], rec[NREC]; gx_deck *d = gx_deck_new(), *e; int round, i, k;
  for (i = 0; i < 5; i++) gx_deck_add_slide(d, d->layouts[i % 2].oid, d->nslides, NULL);
  for (round = 0; round < T_STEPS_DECK / 150; round++) {
    for (i = 0; i < NREC; i++) {
      gx_u32 at = rnd(d->nslides), b = 0; gx_slide *s = &d->slides[at]; gx_story *st; gx_u8 v = 1;
      all_slides(d, &was[i]); gx_wb_init(&rec[i]);
      switch (rnd(9)) {
        case 0: gx_slides_snap(d, at, 0, 1, &rec[i]); CHECK_EQ(gx_deck_add_slide(d, d->layouts[rnd(4)].oid, at, NULL), 0); break;
        case 1: if (d->nslides > 1) { gx_slides_snap(d, at, 1, 0, &rec[i]); CHECK_EQ(gx_deck_delete_slide(d, at), 0); } break;
        case 2: gx_slides_snap(d, at + 1, 0, 1, &rec[i]); CHECK_EQ(gx_deck_duplicate_slide(d, at, NULL), 0); break;
        case 3: b = rnd(d->nslides); gx_slides_snap(d, at < b ? at : b, (at < b ? b - at : at - b) + 1, (at < b ? b - at : at - b) + 1, &rec[i]); CHECK_EQ(gx_deck_move_slide(d, at, b), 0); break;
        case 4: gx_slides_snap(d, at, 1, 1, &rec[i]); CHECK_EQ(gx_deck_add_box(d, s, (gx_u8)(rnd(2) ? GB_TEXT : GB_ELLIPSE), 100, 100, 900, 900, NULL), 0); break;
        case 5: if (s->nboxes) { gx_slides_snap(d, at, 1, 1, &rec[i]); CHECK_EQ(gx_deck_delete_box(d, s, rnd(s->nboxes)), 0); } break;
        case 6: gx_slides_snap(d, at, 1, 1, &rec[i]); st = gx_deck_notes(d, s, 1); CHECK_EQ(gx_story_insert(st, 0, "say", 3), 0); gx_props_set(&s->p, SL_HIDDEN, &v, 1); s->tran.kind = GT_WIPE; break;
        case 7: CHECK_EQ(gx_deck_save(d, &rec[i]), 0); gx_deck_theme(d, (int)rnd(GX_NTHEMES)); break;
        default: gx_slides_snap(d, at, 1, 1, &rec[i]);
          for (b = 0; b < s->nboxes; b++) if ((st = gx_deck_box_story(d, &s->boxes[b])) != NULL) { CHECK_EQ(gx_story_insert(st, 0, "ab\rc", 4), 0); gx_story_format(st, 1, 2, GP_FACE, &v, 1); }
      }
    }
    all_slides(d, &was[NREC]);
    for (k = 0; k < 2; k++) for (i = k ? 0 : NREC - 1; k ? i < NREC : i >= 0; i += k ? 1 : -1) {
      gx_wbuf inv; gx_wb_init(&inv);
      if (!rec[i].len) continue;
      if (GX_IS_SLIDES(rec[i].p)) CHECK_EQ(gx_slides_swap(d, rec[i].p, rec[i].len, &inv), 0);
      else {
        CHECK_EQ(gx_deck_save(d, &inv), 0); CHECK_EQ(gx_deck_load(rec[i].p, rec[i].len, &e), 0);
        gx_common_oid_floor(&e->c, d->c.next_oid); gx_deck_free(d); d = e;
      }
      gx_wb_free(&rec[i]); rec[i] = inv;
      CHECK(slides_are(d, &was[i + k]));
    }
    { gx_wbuf w; gx_wb_init(&w); CHECK_EQ(gx_deck_save(d, &w), 0); CHECK_EQ(gx_deck_load(w.p, w.len, &e), 0); gx_deck_free(e); gx_wb_free(&w); }    /* no story lost or twice */
    { gx_u32 n = 0; for (i = 0; i < (int)d->nslides; i++) { gx_slide *s = &d->slides[i]; gx_u32 j; n += s->notes_oid != 0; for (j = 0; j < s->nboxes; j++) n += GX_BOX_HAS_STORY(s->boxes[j].kind); } for (i = 0; i < (int)d->masters[0].nboxes; i++) n += GX_BOX_HAS_STORY(d->masters[0].boxes[i].kind); CHECK_EQ(d->c.nstories, n); }
    for (i = 0; i <= NREC; i++) gx_wb_free(&was[i]);
    for (i = 0; i < NREC; i++) gx_wb_free(&rec[i]);
    while (d->nslides > 8) gx_deck_delete_slide(d, 0);
  }
  { gx_wbuf w, inv, w0; all_slides(d, &w0); gx_wb_init(&w); gx_wb_init(&inv);          /* the change never happened: refused, nothing touched */
    gx_slides_snap(d, 0, 0, 1, &w); CHECK_EQ(gx_slides_swap(d, w.p, w.len, &inv), GX_E_FORMAT); CHECK(slides_are(d, &w0)); gx_wb_free(&w0); gx_wb_free(&w); gx_wb_free(&inv); }
  gx_deck_free(d);
}

static void test_objects(void) {
  gx_deck *d = gx_deck_new(), *c, *e = NULL; gx_box *b = NULL; gx_story *st; gx_eff ef; gx_wbuf w; gx_u32 idx = 9; int red;
  CHECK_EQ(gx_deck_add_slide(d, d->layouts[1].oid, 0, NULL), 0);
  st = gx_deck_box_story(d, &d->slides[0].boxes[1]);                     /* the body box gets bullets */
  gx_eff_par(&d->c, st, 0, &ef); CHECK_EQ(ef.list, GL_BULLET);
  CHECK_EQ(gx_story_insert(st, 0, "a\rb", 3), 0); gx_eff_par(&d->c, st, 2, &ef); CHECK_EQ(ef.list, GL_BULLET);
  { gx_u8 off[2] = { GL_NONE, 0 }; CHECK_EQ(gx_story_par_prop(st, 0, GP_LIST, off, 2), 0); }
  gx_deck_defaults(d); gx_eff_par(&d->c, st, 0, &ef); CHECK_EQ(ef.list, GL_NONE);     /* turned off stays off */
  red = gx_common_add_color(&d->c, 0x0F00);
  CHECK_EQ(gx_deck_add_box(d, &d->slides[0], GB_RECT, 100, 100, 800, 600, &b), 0); b->fill = (gx_u8)red;
  CHECK_EQ(gx_deck_order_box(&d->slides[0], 2, GO_BACK), 0); CHECK_EQ(d->slides[0].boxes[0].kind, GB_RECT);
  CHECK_EQ(gx_deck_order_box(&d->slides[0], 0, GO_FORWARD), 1); CHECK_EQ(d->slides[0].boxes[1].kind, GB_RECT);
  CHECK_EQ(gx_deck_order_box(&d->slides[0], 1, GO_FRONT), 2);
  CHECK_EQ(gx_deck_order_box(&d->slides[0], 2, GO_BACKWARD), 1);
  c = gx_deck_clip(d, 0, -1); CHECK(c && c->nslides == 1 && c->slides[0].nboxes == 3);
  CHECK_EQ(gx_deck_paste_slide(d, c, 1), 0); CHECK_EQ(d->nslides, 2); CHECK(d->slides[0].oid != d->slides[1].oid);
  CHECK(d->slides[0].boxes[2].ref != d->slides[1].boxes[2].ref);          /* its own copy of the text */
  gx_deck_free(c);
  c = gx_deck_clip(d, 0, 2); CHECK(c && c->slides[0].nboxes == 1);
  CHECK_EQ(gx_deck_delete_slide(d, 0), 0);                               /* the clip outlives its source */
  CHECK_EQ(gx_deck_paste_box(d, &d->slides[0], c, &idx), 0); CHECK_EQ(idx, 3);
  st = gx_deck_box_story(d, &d->slides[0].boxes[3]); CHECK(st && st->tlen >= 3 && !memcmp(st->text, "a\rb", 3));
  gx_deck_free(c);
  c = gx_deck_clip(d, 0, 1); e = gx_deck_new(); CHECK_EQ(gx_deck_add_slide(e, e->layouts[0].oid, 0, NULL), 0);   /* into another deck */
  CHECK_EQ(gx_deck_paste_box(e, &e->slides[0], c, &idx), 0);
  { const gx_box *x = &e->slides[0].boxes[idx]; CHECK(x->kind == GB_RECT && x->fill < e->c.npalette && e->c.palette[x->fill] == 0x0F00); }
  CHECK_EQ(gx_deck_paste_slide(e, c, 0), 0);
  gx_wb_init(&w); CHECK_EQ(gx_deck_save(e, &w), 0); gx_deck_free(e); e = NULL; CHECK_EQ(gx_deck_load(w.p, w.len, &e), 0); gx_wb_free(&w);
  gx_deck_free(c); gx_deck_free(e); gx_deck_free(d);
}

/* ---------- 0.7.2 ---------- */
static char cov[64][160]; static int nseg;
static void cover(void *c, int y, int x0, int x1) { (void)c; for (; x0 < x1; x0++) if (y >= 0 && y < 64 && x0 >= 0 && x0 < 160) cov[y][x0] = 1; }
static void segs(void *c, int x0, int y0, int x1, int y1) { (void)c; (void)x0; (void)y0; (void)x1; (void)y1; nseg++; }
static void test_line_geometry(void) {
  gx_thick_seg(20, 30, 100, 30, 6, GLC_FLAT, cover, NULL);
  CHECK(cov[27][20] && cov[32][99] && !cov[26][50] && !cov[33][50] && !cov[30][19] && !cov[30][100]);
  memset(cov, 0, sizeof cov); gx_thick_seg(20, 30, 100, 30, 6, GLC_SQUARE, cover, NULL); CHECK(cov[27][14] && cov[32][105] && !cov[27][13]);
  memset(cov, 0, sizeof cov); gx_thick_seg(20, 30, 100, 30, 6, GLC_ROUND, cover, NULL); CHECK(cov[30][14] && !cov[27][14] && cov[30][105]);
  memset(cov, 0, sizeof cov); gx_thick_frame(10, 10, 100, 40, 4, GLJ_MITER, cover, NULL); CHECK(cov[10][10] && cov[39][99] && cov[25][17] && !cov[25][18] && !cov[25][50]);
  memset(cov, 0, sizeof cov); gx_thick_frame(10, 10, 100, 40, 4, GLJ_BEVEL, cover, NULL); CHECK(!cov[10][10] && !cov[10][25] && cov[10][26] && cov[18][10]);
  memset(cov, 0, sizeof cov); gx_thick_frame(10, 10, 100, 40, 4, GLJ_ROUND, cover, NULL); CHECK(!cov[10][10] && cov[10][26] && cov[18][10]);
  memset(cov, 0, sizeof cov); gx_thick_frame(10, 10, 100, 40, 4, GLJ_ROUND | GLJ_SOLID, cover, NULL); CHECK(!cov[10][10] && cov[25][50] && cov[25][10]);
  nseg = 0; gx_dash_seg(0, 0, 100, 0, 1, GLD_SOLID, segs, NULL); CHECK_EQ(nseg, 1);
  nseg = 0; gx_dash_seg(0, 0, 100, 0, 1, GLD_DOT, segs, NULL); CHECK(nseg > 3);
  nseg = 0; gx_dash_seg(5, 5, 5, 5, 1, GLD_DASH, segs, NULL); CHECK_EQ(nseg, 1);
}
static gx_u16 ten10(void *c, gx_u8 f, gx_u16 s, gx_u8 face, gx_u8 ch) { (void)c; (void)f; (void)s; (void)face; (void)ch; return 10; }
static void test_072(void) {
  gx_deck *d = gx_deck_new(), *e; gx_box *b = NULL; gx_slide *s; gx_u32 i, n; gx_u8 v = 2; gx_story *st, *to; const gx_u8 *p;
  gx_set_now(2026, 12, 22, 14, 5);
  CHECK(!strcmp(gx_date_text(0), "12/22/2026")); CHECK(!strcmp(gx_date_text(1), "Tuesday, December 22, 2026")); CHECK(!strcmp(gx_date_text(7), "2:05 PM"));
  gx_deck_add_slide(d, d->layouts[3].oid, 0, NULL); s = &d->slides[0];
  /* line style and transparency are saved */
  gx_deck_add_box(d, s, GB_RECT, 100, 200, 1000, 500, &b); gx_box_set_linew(b, 2160, d->sh);
  gx_props_set(&b->p, BX_DASH, &v, 1); gx_props_set(&b->p, BX_CAP, &v, 1); gx_props_set(&b->p, BX_JOIN, &v, 1); gx_props_set(&b->p, BX_ALPHA, &v, 1);
  e = reload(d); CHECK(e != NULL);
  if (e) { const gx_box *x = &e->slides[0].boxes[0]; CHECK(x->linew == 6 && gx_props_u8(&x->p, BX_DASH, 0) == 2 && gx_props_u8(&x->p, BX_CAP, 0) == 2 && gx_props_u8(&x->p, BX_JOIN, 0) == 2 && gx_props_u8(&x->p, BX_ALPHA, 0) == 2); gx_deck_free(e); }
  /* duplicate with offset, several times so the box list moves */
  gx_deck_add_box(d, s, GB_TEXT, 500, 600, 1000, 500, &b); gx_story_set_utf8(gx_deck_box_story(d, b), "copy me", 7);
  for (i = 1; i < 9; i++) CHECK_EQ(gx_deck_dup_box(d, s, i, 300, 200, &n), 0);
  CHECK(s->nboxes == 10 && s->boxes[9].x == 500 + 8 * 300 && s->boxes[9].y == 600 + 8 * 200 && s->boxes[9].ref != s->boxes[1].ref && !strcmp(txt(d, &s->boxes[9]), "copy me"));
  CHECK_EQ(gx_deck_dup_box(d, s, 0, 0, 0, &n), 0); CHECK(s->boxes[n].linew == 6 && gx_props_u8(&s->boxes[n].p, BX_DASH, 0) == 2);
  CHECK(gx_deck_dup_box(d, s, 99, 0, 0, NULL) != 0);
  /* replace fonts */
  CHECK_EQ(gx_deck_replace_font(d, "Helvetica", "Courier"), 1); CHECK_EQ(gx_deck_replace_font(d, "Nowhere", "Courier"), 0);
  e = reload(d); CHECK(e && !strcmp(e->c.fonts[0].name, "Courier")); gx_deck_free(e);
  /* date on every slide */
  CHECK_EQ(gx_deck_master_date(d, 3, NULL), 0); b = gx_deck_master_find(d, GR_DATE); CHECK(b != NULL);
  e = reload(d); CHECK(e && (b = gx_deck_master_find(e, GR_DATE)) != NULL);
  if (e && b) {
    st = gx_deck_box_story(e, b); CHECK(st && !strcmp(gx_date_field(st, 0), "December 22, 2026"));
    CHECK(e->c.features & GFT_FIELDS);
    to = gx_story_new(999, 0); CHECK_EQ(gx_story_paste_from(to, 0, st, 0, 1), 0); CHECK(gx_date_field(to, 0) != NULL); CHECK_EQ(gx_story_check(to), 0); gx_story_free(to);
  }
  gx_deck_free(e);
  CHECK_EQ(gx_deck_master_date(d, 0, "Spring"), 0); b = gx_deck_master_find(d, GR_DATE); CHECK(!strcmp(txt(d, b), "Spring"));
  CHECK_EQ(gx_deck_master_date(d, -1, NULL), 0); CHECK(!gx_deck_master_find(d, GR_DATE));
  /* a field wraps as wide as its date */
  { gx_u8 rec[3] = { GFD_DATE, 0, 0 }; gx_layout lay; st = gx_common_new_story(&d->c, 0);
    gx_story_insert_marker(st, 0, GM_FIELD, rec, 3);
    CHECK_EQ(gx_layout_story(&d->c, NULL, st, 16000, 0, ten10, NULL, &lay), 0); CHECK_EQ(lay.lines[0].width, 100); gx_layout_free(&lay); }
  (void)p;
  gx_deck_free(d);
}

static void test_073(void) {
  gx_deck *d = gx_deck_new(), *e; gx_box *b = NULL; gx_slide *s; gx_story *st; gx_u32 n; int px;
  gx_deck_add_slide(d, d->layouts[3].oid, 0, NULL); s = &d->slides[0];
  /* widths are points; a new shape is one old pixel, 3.6 pt on the standard slide */
  gx_deck_add_box(d, s, GB_RECT, 100, 200, 1000, 500, &b);
  CHECK_EQ(gx_box_linew(b, d->sh), 360); CHECK(gx_props_get(&b->p, BX_LINEPT, &n) && n == 2);
  gx_box_set_linew(b, 100, d->sh); CHECK_EQ(gx_box_linew(b, d->sh), 100); CHECK_EQ(b->linew, 1);
  CHECK_EQ(gx_line_px(100, 150, d->sh), 1); CHECK_EQ(gx_line_px(2160, 150, d->sh), 6);
  e = reload(d); CHECK(e && gx_box_linew(&e->slides[0].boxes[0], e->sh) == 100); gx_deck_free(e);
  /* a file with only the pixel width: stored as points, drawn as before at every size */
  gx_props_del(&b->p, BX_LINEPT); b->linew = 8;
  e = reload(d); CHECK(e != NULL);
  if (e) { CHECK(gx_props_get(&e->slides[0].boxes[0].p, BX_LINEPT, &n) != NULL); gx_deck_free(e); }
  { static const int ph[] = { 36, 60, 75, 150, 170, 190, 200 }; static const unsigned sh[] = { 4320, 3240, 5760, 16128, 1000 };
    int i, j, w, bad = 0;
    for (j = 0; j < 5; j++) for (w = 1; w <= 8; w++) for (i = 0; i < 7; i++) {
      b->linew = (gx_u8)w;
      px = (int)(((long)w * ph[i] + 75) / 150); if (px < 1) px = 1;
      if (gx_line_px(gx_box_linew(b, (gx_u16)sh[j]), ph[i], (gx_u16)sh[j]) != px) bad++;
    }
    CHECK_EQ(bad, 0); }
  /* Replace Fonts reaches table text with no font of its own */
  gx_deck_add_box(d, s, GB_TABLE, 500, 600, 3000, 900, &b); gx_story_set_utf8(gx_deck_box_story(d, b), "a\tb\nc\td", 7);
  CHECK(gx_deck_plain_table_text(d)); CHECK(gx_deck_replace_font(d, "Shaston", "Courier") > 0);
  CHECK(!gx_deck_plain_table_text(d));
  e = reload(d); CHECK(e != NULL);
  if (e) {
    gx_eff ef; st = gx_deck_box_story(e, &e->slides[0].boxes[1]); CHECK(st && !gx_story_check(st));
    gx_eff_par(&e->c, st, 4, &ef); gx_eff_char(&e->c, st, 4, &ef);
    CHECK(!strcmp(e->c.fonts[ef.font].name, "Courier")); gx_deck_free(e);
  }
  CHECK_EQ(gx_deck_replace_font(d, "Shaston", "Venice"), 0);
  gx_deck_free(d);
}

static void test_set_layout(void) {      /* 0.8.1: the Layout drop-down changes the current slide */
  gx_deck *d = gx_deck_new(); gx_slide *s; gx_eff ef; gx_u8 v = GF_BOLD;
  CHECK_EQ(gx_deck_std_layouts(d), 0);
  CHECK_EQ(gx_deck_add_slide(d, d->layouts[0].oid, 0, NULL), 0); s = &d->slides[0];
  gx_story_insert(gx_deck_box_story(d, &s->boxes[0]), 0, "Hi", 2); gx_story_format(gx_deck_box_story(d, &s->boxes[0]), 0, 2, GP_FACE, &v, 1);
  gx_story_insert(gx_deck_box_story(d, &s->boxes[1]), 0, "Sub", 3);
  CHECK_EQ(gx_deck_set_layout(d, 0, d->layouts[1].oid), 0); s = &d->slides[0];          /* subtitle text becomes the body */
  CHECK(s->layout_oid == d->layouts[1].oid && s->nboxes == 2 && s->boxes[1].role == GR_BODY && gx_deck_box_story(d, &s->boxes[1])->tlen >= 3);
  CHECK(s->boxes[1].y == d->layouts[1].ph[1].y && s->boxes[1].h == d->layouts[1].ph[1].h);
  gx_eff_char(&d->c, gx_deck_box_story(d, &s->boxes[0]), 0, &ef); CHECK(ef.face == GF_BOLD);       /* formatting stays */
  CHECK_EQ(gx_deck_set_layout(d, 0, d->layouts[3].oid), 0); CHECK_EQ(d->slides[0].nboxes, 2);      /* Blank keeps text */
  gx_deck_add_slide(d, d->layouts[1].oid, 1, NULL);
  CHECK_EQ(gx_deck_set_layout(d, 1, d->layouts[3].oid), 0); CHECK_EQ(d->slides[1].nboxes, 0);      /* empty boxes go */
  CHECK(gx_deck_set_layout(d, 1, 999999u) != 0); CHECK(gx_deck_set_layout(d, 9, d->layouts[0].oid) != 0);
  gx_deck_free(d);
}
int main(void) { RUN(test_set_layout); RUN(test_073); RUN(test_line_geometry); RUN(test_072); RUN(test_dtable); RUN(test_layouts_reset_align_size); RUN(test_master_view); RUN(test_themes); RUN(test_text_extras); RUN(test_tabs); RUN(test_objects); RUN(test_history); RUN(test_slide_records); RUN(test_tables_master_layouts); RUN(test_duplicate); RUN(test_build); RUN(test_title_style); RUN(test_roundtrip); RUN(test_outline); RUN(test_repeated_ids); RUN(test_hostile); DONE(); }
