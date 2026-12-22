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

int main(void) { RUN(test_objects); RUN(test_history); RUN(test_tables_master_layouts); RUN(test_duplicate); RUN(test_build); RUN(test_roundtrip); RUN(test_outline); RUN(test_hostile); DONE(); }
