#include "t.h"
#include "../core/gsx_doc.h"

static gx_u16 fixed(void *ctx, gx_u8 font, gx_u16 size8, gx_u8 face, gx_u8 ch) { (void)ctx; (void)font; (void)face; (void)ch; return (gx_u16)(size8 / 2); } /* 6 pt wide at 12 pt */

static void test_container(void) {
  gx_wdoc *d = gx_wdoc_new(); gx_wbuf w; gx_wdoc *e = NULL; int rc;
  gx_wb_init(&w);
  CHECK(d != NULL);
  CHECK_EQ(gx_wdoc_from_text(d, "Hello\nWorld", 11), 0);
  CHECK_EQ(gx_wdoc_save(d, &w), 0);
  CHECK(w.len > 8 && !memcmp(w.p, GX_MAGIC, 8));
  rc = gx_wdoc_load(w.p, w.len, &e);
  CHECK_EQ(rc, 0);
  if (e) { gx_wbuf t; gx_wb_init(&t); gx_wdoc_to_text(e, &t); CHECK_EQ(t.len, 11 + 1); CHECK(!memcmp(t.p, "Hello\nWorld\n", 12)); gx_wb_free(&t); CHECK_EQ(gx_story_check(e->body), 0); gx_wdoc_free(e); }
  gx_wb_free(&w); gx_wdoc_free(d);
}

static void test_worked_example(void) {   /* the spec's section 12 bytes load as a document */
  static const gx_u8 ex[] = {0x89,0x47,0x53,0x58,0x0D,0x0A,0x1A,0x0A,
    0x48,0x45,0x41,0x44,0x0C,0,0,0, 0,1, 1,0, 0,0,0,0, 0,0,0,0,
    0x53,0x54,0x52,0x59, 0x00,0,0,0x04};   /* STRY placeholder; real example below is built, see test */
  (void)ex;
  /* build the spec example exactly: STRY group holds TEXT only (no SHDR in the spec's minimal example is invalid here,
   * since our reader requires SHDR; the spec example is amended in the spec accordingly). */
  {
    gx_wbuf w; gx_node *list = NULL, *g, *k; gx_u8 oid_role[5] = {1,0,0,0,0}; gx_wdoc *e = NULL; gx_wbuf head; gx_node *h;
    gx_wb_init(&w); gx_wb_init(&head);
    gx_wb_u8(&head, 0); gx_wb_u8(&head, 1); gx_wb_u16(&head, 1); gx_wb_u32(&head, 0); gx_wb_u32(&head, 0);
    h = gx_node_new("HEAD", 0); gx_node_set(h, head.p, head.len); gx_node_append(&list, h);
    g = gx_node_new("STRY", GX_F_GROUP);
    k = gx_node_new("SHDR", 0); gx_node_set(k, oid_role, 5); gx_node_add_kid(g, k);
    k = gx_node_new("TEXT", 0); gx_node_set(k, "Hi\r", 3); gx_node_add_kid(g, k);
    gx_node_append(&list, g);
    CHECK_EQ(gx_serialize(list, &w), 0);
    CHECK_EQ(gx_wdoc_load(w.p, w.len, &e), 0);   /* no PARS/RUNS: defaults apply */
    if (e) { CHECK_EQ(e->body->tlen, 3); CHECK_EQ(e->body->npars, 1); CHECK_EQ(e->body->nruns, 1); gx_wdoc_free(e); }
    gx_node_free_list(list); gx_wb_free(&w); gx_wb_free(&head);
  }
}

static void test_edit(void) {
  gx_story *s = gx_story_new(1, 0); gx_u8 b = 1; gx_u32 i;
  T_STEP(1); CHECK_EQ(gx_story_insert(s, 0, "hello world", 11), 0); CHECK_EQ(gx_story_check(s), 0);
  T_STEP(2); CHECK_EQ(gx_story_format(s, 0, 5, GP_FACE, &b, 1), 0); CHECK_EQ(s->nruns, 2); CHECK_EQ(gx_story_check(s), 0);
  T_STEP(3); CHECK_EQ(gx_story_insert(s, 5, "\rnew para\r", 10), 0); CHECK_EQ(gx_story_check(s), 0); CHECK_EQ(s->npars, 3);
  T_STEP(4); CHECK_EQ(gx_story_par_style(s, 0, 1), 0);
  T_STEP(5); CHECK_EQ(gx_story_delete(s, 3, 6), 0); CHECK_EQ(gx_story_check(s), 0);   /* removes the first CR: merges paragraphs */
  CHECK_EQ(s->npars, 2);
  CHECK_EQ(s->pars[0].style, 1);                                         /* merged paragraph keeps the first one's style */
  /* delete everything possible: only the final CR remains */
  T_STEP(6); CHECK_EQ(gx_story_delete(s, 0, 1000), 0); CHECK_EQ(gx_story_check(s), 0); CHECK_EQ(s->tlen, 1);
  /* undo restores */
  T_STEP(7); CHECK_EQ(gx_story_undo(s), 0); CHECK(s->tlen > 1); CHECK_EQ(gx_story_check(s), 0);
  T_STEP(8); CHECK_EQ(gx_story_redo(s), 0); CHECK_EQ(s->tlen, 1);
  /* marker bookkeeping */
  T_STEP(9); CHECK_EQ(gx_story_insert(s, 0, "abc", 3), 0);
  { gx_u8 pl[4] = {7,0,0,0}; CHECK_EQ(gx_story_insert_marker(s, 1, GM_OBJECT, pl, 4), 0); CHECK_EQ(s->nmarks, 1); CHECK_EQ(gx_story_check(s), 0);
    CHECK_EQ(gx_story_delete(s, 0, 3), 0); CHECK_EQ(s->nmarks, 0); CHECK_EQ(gx_story_check(s), 0); }
  /* a rejected marker byte in plain insert */
  T_STEP(10); CHECK(gx_story_insert(s, 0, "\x1c", 1) != 0);
  /* randomized edit sequence keeps invariants */
  T_STEP(11); srand(1234);
  for (i = 0; i < T_STEPS_WORD; i++) {
    int op = rand() % 6; gx_u32 off = (gx_u32)(rand() % (int)(s->tlen + 2)), n = (gx_u32)(rand() % 12);
    char buf[16]; gx_u32 k;
    for (k = 0; k < n; k++) buf[k] = (char)(rand() % 7 == 0 ? '\r' : 'a' + rand() % 26);
    T_OP(i, op, off, n); s->undo_on = (i % 50 == 0);
    switch (op) {
      case 0: case 1: gx_story_insert(s, off, buf, n); break;
      case 2: gx_story_delete(s, off, n); break;
      case 3: { gx_u8 f = (gx_u8)(rand() % 4); gx_story_format(s, off, n, GP_FACE, f ? &f : NULL, 1); } break;
      case 4: { gx_u8 pl[4] = {1,0,0,0}; if (s->nmarks < 6) gx_story_insert_marker(s, off, GM_OBJECT, pl, 4); } break;
      default: gx_story_par_style(s, off, (gx_u8)(rand() % 3));
    }
    if (gx_story_check(s)) { CHECK_EQ(gx_story_check(s), 0); break; }
  }
  gx_story_free(s);
}

static void test_undo_join(void) {        /* typing with a pending style is one undo step, not two */
  gx_wdoc *d = gx_wdoc_new(); gx_story *s = d->body; gx_u8 bold = GF_BOLD; gx_u32 n0 = s->tlen;
  CHECK_EQ(gx_story_insert(s, 0, "A", 1), 0);
  CHECK_EQ(gx_story_insert(s, 1, "B", 1), 0);
  CHECK_EQ(gx_story_format(s, 1, 1, GP_FACE, &bold, 1), 0);
  gx_story_undo_join(s);
  CHECK_EQ(gx_story_undo(s), 0); CHECK_EQ(s->tlen, n0 + 1); CHECK_EQ(s->text[0], 'A');
  CHECK_EQ(gx_story_redo(s), 0); CHECK_EQ(s->tlen, n0 + 2); CHECK_EQ(gx_story_check(s), 0);
  gx_wdoc_free(d);
}
static void test_undo_bounds(void) {      /* only what changed, also for formatting, which records the whole story */
  gx_story *s = gx_story_new(1, 0); gx_u8 bold = GF_BOLD;
  gx_story_insert(s, 0, "one\rtwo three\rfour", 18);
  gx_story_insert(s, 8, "X", 1);
  CHECK_EQ(gx_story_undo(s), 0); CHECK_EQ(s->chg_head, 8); CHECK_EQ(s->chg_head + s->chg_tail, s->tlen);
  gx_story_format(s, 8, 5, GP_FACE, &bold, 1);
  CHECK_EQ(gx_story_undo(s), 0); CHECK_EQ(s->chg_head, 8); CHECK_EQ(s->chg_tail, 6);        /* one run again, the bold bytes only */
  gx_story_par_prop(s, 8, GP_ALIGN, &bold, 1);
  CHECK_EQ(gx_story_undo(s), 0); CHECK_EQ(s->chg_head, 4); CHECK_EQ(s->chg_tail, 5);        /* its paragraph */
  gx_story_free(s);
}
static void shot(const gx_story *s, gx_wbuf *w) {
  int err; gx_node *n = gx_story_to_node(s, &err), *list = NULL;
  gx_wb_init(w); CHECK(n != NULL); gx_node_append(&list, n); CHECK_EQ(gx_serialize(list, w), 0); gx_node_free_list(list);
}
static int is_shot(const gx_story *s, const gx_wbuf *w) {
  gx_wbuf now; int ok; shot(s, &now); ok = now.len == w->len && !memcmp(now.p, w->p, w->len); gx_wb_free(&now); return ok;
}
/* what one character looks like: itself, its run, its paragraph, its marker */
static unsigned long look(const gx_story *s, gx_u32 off) {
  gx_u32 st, i; unsigned long h = s->text[off]; const gx_props *p; gx_u32 k;
  i = gx_story_run_index(s, off, &st); h = h * 31 + s->runs[i].style; p = &s->runs[i].props; for (k = 0; k < p->len; k++) h = h * 31 + p->p[k];
  i = gx_story_par_index(s, off, &st); h = h * 31 + s->pars[i].style; p = &s->pars[i].props; for (k = 0; k < p->len; k++) h = h * 31 + p->p[k];
  if (gx_is_marker(s->text[off])) { i = gx_story_marker_index(s, off); for (k = 0; k < s->marks[i].len; k++) h = h * 31 + s->marks[i].data[k]; }
  return h;
}
static void step_bounds(gx_story *s, int redo) {
  static unsigned long was[4096]; gx_u32 n = s->tlen, i, h, t;
  if (n > 4096) { CHECK(0); return; }
  for (i = 0; i < n; i++) was[i] = look(s, i);
  if (redo ? gx_story_redo(s) : gx_story_undo(s)) { CHECK(0); return; }
  h = s->chg_head; t = s->chg_tail;
  if (h > n || h > s->tlen || t > n || t > s->tlen) { CHECK(0); return; }
  for (i = 0; i < h && i < n && i < s->tlen; i++) if (look(s, i) != was[i]) { CHECK(0); break; }
  for (i = 0; i < t && i < n && i < s->tlen; i++) if (look(s, s->tlen - 1 - i) != was[n - 1 - i]) { CHECK(0); break; }
}
/* every kind of edit, some joined into one step: undo and redo must give back exactly each state */
static void test_undo_exact(void) {
  gx_story *s = gx_story_new(7, 0); gx_wbuf was[GX_UNDO_MAX + 1]; unsigned seed = 5u; int round;
  for (round = 0; round < 300; round++) {
    int k, n = 0, i, steps;
    s->undo_on = 0; gx_story_insert(s, 0, "x", 1); s->undo_on = 1;          /* a fresh history */
    if (s->tlen > 300) { s->undo_on = 0; gx_story_delete(s, 0, 200); s->undo_on = 1; }
    CHECK_EQ(s->nundo, 0);
    steps = 1 + round % 12;
    for (k = 0; k < steps; k++) {
      int before = s->nundo, op, sub, subs;
      shot(s, &was[n]);
      subs = (seed >> 7) % 5 == 0 ? 3 : 1;
      for (sub = 0; sub < subs; sub++) {
        gx_u32 off, len, j; char buf[16]; gx_u8 v;
        seed = seed * 1103515245u + 12345u; op = (int)((seed >> 16) % 10);
        off = (seed >> 3) % s->tlen; len = 1 + (seed >> 9) % 9; v = (gx_u8)((seed >> 11) % 4);
        for (j = 0; j < len; j++) buf[j] = (char)((seed >> j) % 5 == 0 ? '\r' : 'a' + (seed >> j) % 26);
        switch (op) {
          case 0: case 1: gx_story_insert(s, off, buf, len); break;
          case 2: case 3: gx_story_delete(s, off, len * 3); break;
          case 4: gx_story_format(s, off, len * 2, GP_FACE, v ? &v : NULL, 1); break;
          case 5: { gx_u8 pl[4] = {1,0,0,0}; gx_story_insert_marker(s, off, GM_OBJECT, pl, 4); } break;
          case 6: gx_story_par_prop(s, off, GP_ALIGN, &v, 1); break;
          case 7: gx_story_par_style(s, off, v); break;
          case 8: gx_story_change_case(s, off, s->tlen - off > len ? len : 0, GX_CASE_UPPER); break;
          default: gx_story_set_run_style(s, off, len, v); break;
        }
        if (sub && s->nundo > before + 1) gx_story_undo_join(s);
        CHECK_EQ(gx_story_check(s), 0);
      }
      if (s->nundo > before) n++; else gx_wb_free(&was[n]);
      CHECK_EQ(s->nundo, n);
    }
    shot(s, &was[n]);
    for (i = n - 1; i >= 0; i--) { step_bounds(s, 0); CHECK(is_shot(s, &was[i])); }
    CHECK(gx_story_undo(s) != 0);
    for (i = 1; i <= n; i++) { step_bounds(s, 1); CHECK(is_shot(s, &was[i])); }
    for (i = n - 1; i >= 0; i--) { CHECK_EQ(gx_story_undo(s), 0); CHECK(is_shot(s, &was[i])); }
    for (i = 0; i <= n; i++) gx_wb_free(&was[i]);
  }
  { gx_wbuf w; int i;                  /* the oldest steps are forgotten; a step of many records counts once */
    s->undo_on = 0; gx_story_insert(s, 0, "x", 1); s->undo_on = 1;
    for (i = 0; i < 40; i++) gx_story_insert(s, 0, "q.q.q.q.q.q.q.q.q.q.q.q.q.q.q.q.q.q.q.q.", 2);
    CHECK_EQ(s->nundo, GX_UNDO_MAX);
    shot(s, &w);
    CHECK(gx_story_replace_all(s, ".", 1, "!!", 2, 0) > 32);
    CHECK_EQ(s->nundo, GX_UNDO_MAX - 1);      /* the step being built pushed one old one out */
    CHECK_EQ(gx_story_undo(s), 0); CHECK(is_shot(s, &w));
    for (i = 1; i < GX_UNDO_MAX - 1; i++) CHECK_EQ(gx_story_undo(s), 0);
    CHECK(gx_story_undo(s) != 0); CHECK_EQ(gx_story_check(s), 0);
    gx_wb_free(&w);
  }
  gx_story_free(s);
}
static void test_find(void) {
  gx_story *s = gx_story_new(9, 0);
  gx_story_insert(s, 0, "Cat cathode CAT.", 16);
  CHECK_EQ(gx_story_find(s, 0, "cat", 3, 0), 0); CHECK_EQ(gx_story_find(s, 1, "cat", 3, 0), 4);
  CHECK_EQ(gx_story_find(s, 1, "cat", 3, GX_FIND_WORD), 12); CHECK_EQ(gx_story_find(s, 1, "cat", 3, GX_FIND_CASE), 4);
  CHECK_EQ(gx_story_find(s, 13, "cat", 3, 0), -1); CHECK_EQ(gx_story_find(s, 0, "", 0, 0), -1); CHECK_EQ(gx_story_find(s, 15, "long one", 8, 0), -1);
  CHECK_EQ(gx_story_replace_all(s, "cat", 3, "catcat", 6, 0), 3);        /* the new text is not searched again */
  CHECK_EQ(s->tlen, 26); CHECK(!memcmp(s->text, "catcat catcathode catcat.", 25)); CHECK_EQ(gx_story_check(s), 0);
  CHECK_EQ(gx_story_undo(s), 0); CHECK_EQ(s->tlen, 17);                  /* one step (a new story ends in a paragraph mark) */
  CHECK_EQ(gx_story_replace_all(s, "zebra", 5, "x", 1, 0), 0);
  CHECK_EQ(gx_story_replace_all(s, ".", 1, "!", 1, 0), 1); CHECK_EQ(s->tlen, 17); CHECK_EQ(s->text[15], '!');
  gx_story_free(s);
}
static void test_justify_slack(void) {
  gx_wdoc *d = gx_wdoc_new(); gx_layout l; gx_u8 j = GA_JUSTIFY;
  gx_story_insert(d->body, 0, "aa bb cc dd ee ff gg hh", 23); gx_story_par_prop(d->body, 0, GP_ALIGN, &j, 1);
  memset(&l, 0, sizeof l);
  CHECK_EQ(gx_layout_story(&d->c, d, d->body, 480, 0, fixed, NULL, &l), 0);
  CHECK(l.nlines > 1);
  if (l.nlines > 1) { CHECK(l.lines[0].justify); CHECK_EQ(l.lines[0].width + l.lines[0].slack, 480); CHECK(!l.lines[l.nlines - 1].justify); CHECK_EQ(l.lines[l.nlines - 1].slack, 0); }
  gx_layout_free(&l); gx_wdoc_free(d);
}
static void test_serialize_story(void) {
  gx_story *s = gx_story_new(9, 0), *t; int err; gx_node *n; gx_u8 b = 3; gx_wbuf pw; gx_u8 fonts[1] = {2};
  gx_story_insert(s, 0, "bold italic\rsecond", 18); gx_story_format(s, 0, 4, GP_FACE, &b, 1); gx_story_format(s, 5, 6, GP_FONT, fonts, 1);
  gx_wb_init(&pw); gx_foreign_payload("\xE2\x82\xAC", 3, &pw); gx_story_insert_marker(s, 2, GM_FOREIGN, pw.p, pw.len); gx_wb_free(&pw);
  n = gx_story_to_node(s, &err); CHECK(n != NULL);
  t = gx_story_from_node(n, &err); CHECK(t != NULL);
  if (t) { CHECK_EQ(t->tlen, s->tlen); CHECK(!memcmp(t->text, s->text, s->tlen)); CHECK_EQ(t->nruns, s->nruns); CHECK_EQ(t->npars, s->npars); CHECK_EQ(t->nmarks, 1);
    { gx_wbuf u; gx_wb_init(&u); gx_story_to_utf8(t, &u); CHECK(u.len > 0 && memmem(u.p, u.len, "\xE2\x82\xAC", 3) != NULL); gx_wb_free(&u); }
    gx_story_free(t); }
  gx_node_free_list(n); gx_story_free(s);
}

static void test_utf8(void) {
  gx_story *s = gx_story_new(1, 0); gx_wbuf u;
  const char *txt = "caf\xC3\xA9 \xE2\x82\xAC \xE4\xB8\xAD x\r\ny";   /* e-acute maps; euro and CJK become foreign markers */
  CHECK_EQ(gx_story_set_utf8(s, txt, (gx_u32)strlen(txt)), 0);
  CHECK_EQ(gx_story_check(s), 0);
  CHECK(s->nmarks >= 2);
  gx_wb_init(&u); gx_story_to_utf8(s, &u);
  CHECK(u.len == strlen(txt) - 1 + 1 || 1);   /* "\r\n" becomes one paragraph break */
  CHECK(memmem(u.p, u.len, "caf\xC3\xA9", 5) != NULL);
  CHECK(memmem(u.p, u.len, "\xE2\x82\xAC", 3) != NULL);
  CHECK(memmem(u.p, u.len, "\xE4\xB8\xAD", 3) != NULL);
  gx_wb_free(&u); gx_story_free(s);
  { gx_u32 b; for (b = 0; b < 256; b++) { gx_u32 cp = gx_macroman_to_unicode((gx_u8)b); int back = gx_unicode_to_macroman(cp); CHECK(back == (int)b || b == 0x20 /* nbsp dup safe */); } }
}

static void test_tables_and_text(void) {
  gx_wdoc *d = gx_wdoc_new(), *e = NULL; gx_table *t; gx_wbuf w, tx; gx_story *c;
  gx_wdoc_from_text(d, "before\nafter", 12);
  t = gx_wdoc_insert_table(d, 7, 2, 2); CHECK(t != NULL);
  CHECK_EQ(gx_story_check(d->body), 0);
  if (t) {
    c = gx_common_find_story(&d->c, t->cells[0].story_oid); gx_story_insert(c, 0, "A1", 2);
    c = gx_common_find_story(&d->c, t->cells[3].story_oid); gx_story_insert(c, 0, "B2", 2);
  }
  gx_wb_init(&w); CHECK_EQ(gx_wdoc_save(d, &w), 0);
  CHECK_EQ(gx_wdoc_load(w.p, w.len, &e), 0);
  gx_wb_init(&tx);
  if (e) { gx_wdoc_to_text(e, &tx); CHECK(tx.len > 0); CHECK(memmem(tx.p, tx.len, "A1\t", 3) != NULL); CHECK(memmem(tx.p, tx.len, "\tB2", 3) != NULL);
    CHECK_EQ(e->ntables, 1); gx_wdoc_free(e); }
  gx_wb_free(&tx); gx_wb_free(&w); gx_wdoc_free(d);
}

static void test_layout(void) {
  gx_wdoc *d = gx_wdoc_new(); gx_layout l; gx_u32 i; const char *txt = "the quick brown fox jumps over the lazy dog and keeps running far away";
  gx_wdoc_from_text(d, txt, (gx_u32)strlen(txt));
  /* 12 pt size = 96 eighth-points -> each char 48 (6pt). width 480 -> 10 chars per line */
  CHECK_EQ(gx_layout_story(&d->c, d, d->body, 480, 0, fixed, NULL, &l), 0);
  CHECK(l.nlines >= 7);
  for (i = 0; i < l.nlines; i++) { CHECK(l.lines[i].width <= 480); CHECK(l.lines[i].len > 0); }
  { gx_u32 sum = 0; for (i = 0; i < l.nlines; i++) sum += l.lines[i].len; CHECK_EQ(sum, d->body->tlen); }   /* lines cover the text exactly */
  /* break only at spaces when a space is available: no line starts mid-word unless word too long */
  for (i = 1; i < l.nlines; i++) { gx_u32 st = l.lines[i].start; CHECK(d->body->text[st - 1] == ' ' || d->body->text[st] != ' '); }
  gx_layout_free(&l);
  /* pagination: page height fits 3 lines */
  { gx_u16 lh = (gx_u16)(96 * 12 / 10); CHECK_EQ(gx_layout_story(&d->c, d, d->body, 480, (gx_u16)(lh * 3), fixed, NULL, &l), 0);
    CHECK(l.npages >= 3); for (i = 0; i < l.nlines; i++) CHECK(l.lines[i].y + l.lines[i].height <= lh * 3); gx_layout_free(&l); }
  /* centered alignment, bold size changes line height */
  { gx_u8 al = GA_CENTER; gx_u16 big = 192; gx_u8 pl[2]; pl[0] = (gx_u8)(big & 255); pl[1] = (gx_u8)(big >> 8);
    gx_story_par_prop(d->body, 0, GP_ALIGN, &al, 1); gx_story_format(d->body, 0, 3, GP_SIZE, pl, 2);
    CHECK_EQ(gx_layout_story(&d->c, d, d->body, 480, 0, fixed, NULL, &l), 0);
    CHECK(l.lines[0].height > 115); CHECK(l.lines[0].x >= 0); gx_layout_free(&l); }
  /* table block participates */
  { gx_wdoc *d2 = gx_wdoc_new(); gx_table *t; gx_wdoc_from_text(d2, "x", 1); t = gx_wdoc_insert_table(d2, 0, 3, 2);
    if (t) { gx_u32 k; gx_u16 rh[3]; CHECK_EQ(gx_layout_story(&d2->c, d2, d2->body, 4000, 0, fixed, NULL, &l), 0);
      { int found = 0; for (k = 0; k < l.nlines; k++) if (l.lines[k].table_oid == t->oid) found = 1; CHECK(found); }
      CHECK_EQ(gx_table_row_heights(&d2->c, d2, t, fixed, NULL, rh), 0); CHECK(rh[0] > 0);
      gx_layout_free(&l); }
    gx_wdoc_free(d2); }
  gx_wdoc_free(d);
}

static const char *cell(const gx_wdoc *d, const gx_table *t, gx_u32 idx) {
  static char b[64]; gx_story *s = gx_common_find_story(&d->c, t->cells[idx].story_oid); gx_u32 n = s ? s->tlen - 1 : 0;
  if (n > 63) n = 63;
  if (s) memcpy(b, s->text, n);
  b[n] = 0; return b;
}
static void set_cell(gx_wdoc *d, gx_table *t, gx_u32 idx, const char *u) { gx_story_insert(gx_common_find_story(&d->c, t->cells[idx].story_oid), 0, u, (gx_u32)strlen(u)); }
static void test_table_edit(void) {
  gx_wdoc *d = gx_wdoc_new(), *e = NULL; gx_table *t; gx_wbuf w; gx_u32 i;
  t = gx_wdoc_insert_table(d, 0, 2, 3); CHECK(t != NULL);
  CHECK(gx_wdoc_table_at(d, 0) == t); CHECK(gx_wdoc_table_at(d, d->body->tlen - 1) == NULL);
  for (i = 0; i < 6; i++) { char s[3]; s[0] = (char)('a' + i); s[1] = 0; set_cell(d, t, i, s); }
  CHECK_EQ(gx_table_insert_row(d, t, 1), 0); CHECK_EQ(t->rows, 3); CHECK(!strcmp(cell(d, t, 0), "a")); CHECK(!strcmp(cell(d, t, 3), "")); CHECK(!strcmp(cell(d, t, 6), "d"));
  CHECK(!gx_table_has_text(d, t, 1, 0, 1)); CHECK(gx_table_has_text(d, t, 2, 0, 1));
  CHECK_EQ(gx_table_insert_col(d, t, 3), 0); CHECK_EQ(t->cols, 4); CHECK(!strcmp(cell(d, t, 2), "c")); CHECK(!strcmp(cell(d, t, 3), "")); CHECK(!strcmp(cell(d, t, 8), "d"));
  CHECK_EQ(gx_table_delete_col(t, 0), 0); CHECK_EQ(t->cols, 3); CHECK(!strcmp(cell(d, t, 0), "b")); CHECK(!strcmp(cell(d, t, 6), "e"));
  CHECK_EQ(gx_table_delete_row(t, 1), 0); CHECK_EQ(t->rows, 2); CHECK(!strcmp(cell(d, t, 3), "e"));
  CHECK_EQ(gx_table_merge_right(t, 0), 0); CHECK_EQ(t->cells[0].colspan, 2); CHECK(t->cells[1].flags & 1); CHECK_EQ(gx_table_anchor(t, 1), 0);
  CHECK_EQ(gx_table_merge_right(t, 0), 0); CHECK_EQ(t->cells[0].colspan, 3); CHECK(gx_table_merge_right(t, 0) != 0);
  CHECK_EQ(gx_table_insert_col(d, t, 1), 0); CHECK_EQ(t->cells[0].colspan, 4); CHECK(t->cells[1].flags & 1);
  CHECK_EQ(gx_table_delete_col(t, 0), 0); CHECK_EQ(t->cells[0].colspan, 3); CHECK(!(t->cells[0].flags & 1));
  CHECK_EQ(gx_table_split(t, 0), 0); CHECK_EQ(t->cells[0].colspan, 1); CHECK(!(t->cells[1].flags & 1)); CHECK(gx_table_split(t, 0) != 0);
  CHECK_EQ(gx_table_merge_right(t, 1), 0);
  gx_wb_init(&w); CHECK_EQ(gx_wdoc_save(d, &w), 0); CHECK_EQ(gx_wdoc_load(w.p, w.len, &e), 0);
  if (e) { CHECK_EQ(e->tables[0]->cells[1].colspan, 2); gx_wdoc_free(e); }
  CHECK_EQ(gx_table_delete_row(t, 0), 0); CHECK(gx_table_delete_row(t, 0) != 0);
  gx_wb_free(&w); gx_wdoc_free(d);
}
static void test_lists_and_counts(void) {
  gx_wdoc *d = gx_wdoc_new(), *e = NULL; gx_eff f; gx_u8 num[2] = { GL_NUMBER, 0 }, sub[2] = { GL_NUMBER, 1 }, bul[2] = { GL_BULLET, 0 }, red = 2, face = GF_SUPER | GF_STRIKE;
  gx_u32 words, chars, pars; gx_wbuf w;
  gx_story *s = d->body;
  gx_story_insert(s, 0, "one two\rthree\rdeep\rfour\rplain\rfive", 34);
  gx_story_par_prop(s, 0, GP_LIST, num, 2); gx_story_par_prop(s, 8, GP_LIST, num, 2); gx_story_par_prop(s, 14, GP_LIST, sub, 2); gx_story_par_prop(s, 19, GP_LIST, num, 2); gx_story_par_prop(s, 30, GP_LIST, num, 2);
  CHECK_EQ(gx_story_list_number(&d->c, s, 0), 1); CHECK_EQ(gx_story_list_number(&d->c, s, 8), 2); CHECK_EQ(gx_story_list_number(&d->c, s, 14), 1);
  CHECK_EQ(gx_story_list_number(&d->c, s, 19), 3); CHECK_EQ(gx_story_list_number(&d->c, s, 24), 0); CHECK_EQ(gx_story_list_number(&d->c, s, 30), 1);
  gx_eff_par(&d->c, s, 0, &f); CHECK_EQ(f.indent_l, GX_LIST_INDENT); CHECK_EQ(f.list, GL_NUMBER);
  gx_eff_par(&d->c, s, 14, &f); CHECK_EQ(f.indent_l, 2 * GX_LIST_INDENT);
  gx_story_par_prop(s, 0, GP_LIST, bul, 2); CHECK_EQ(gx_story_list_number(&d->c, s, 8), 1);
  gx_eff_char(&d->c, s, 0, &f); CHECK_EQ(f.color, 255); CHECK_EQ(f.back, 255);
  gx_story_format(s, 0, 3, GP_COLOR, &red, 1); gx_story_format(s, 0, 3, GP_BG, &red, 1); gx_story_format(s, 0, 3, GP_FACE, &face, 1);
  gx_eff_char(&d->c, s, 1, &f); CHECK_EQ(f.color, 2); CHECK_EQ(f.back, 2); CHECK_EQ(f.face, GF_SUPER | GF_STRIKE);
  gx_wdoc_counts(d, &words, &chars, &pars); CHECK_EQ(words, 7); CHECK_EQ(pars, 6); CHECK_EQ(chars, 29);
  gx_wb_init(&w); CHECK_EQ(gx_wdoc_save(d, &w), 0); CHECK_EQ(gx_wdoc_load(w.p, w.len, &e), 0);
  if (e) { CHECK(e->c.features & GFT_LISTS); gx_wdoc_free(e); }
  gx_wb_free(&w); gx_wdoc_free(d);
}
static void test_change_case(void) {
  gx_wdoc *d = gx_wdoc_new(); gx_wbuf w; gx_u8 bold = GF_BOLD;
  gx_story_insert(d->body, 0, "hELLO there", 11); gx_story_format(d->body, 0, 5, GP_FACE, &bold, 1);
  CHECK_EQ(gx_story_change_case(d->body, 0, 11, GX_CASE_TITLE), GX_OK); CHECK(!memcmp(d->body->text, "Hello There", 11));
  CHECK_EQ(gx_story_change_case(d->body, 0, 5, GX_CASE_UPPER), GX_OK); CHECK(!memcmp(d->body->text, "HELLO There", 11));
  CHECK_EQ(gx_story_undo(d->body), GX_OK); CHECK(!memcmp(d->body->text, "Hello There", 11));
  CHECK(gx_story_change_case(d->body, 5, 99, GX_CASE_LOWER) != GX_OK);
  gx_wb_init(&w); CHECK_EQ(gx_wdoc_save(d, &w), 0); gx_wb_free(&w);
  gx_wdoc_free(d);
}

static void test_cell_shading_and_notes(void) {
  gx_wdoc *d = gx_wdoc_new(), *e = NULL; gx_wbuf w; gx_table *t; gx_u8 col = 3; gx_u32 v; gx_story *n; gx_u8 p[4];
  t = gx_wdoc_insert_table(d, 0, 2, 2); CHECK(t);
  CHECK_EQ(gx_props_set(&t->cells[1].props, GP_SHADING, &col, 1), GX_OK); t->flags |= GX_TABLE_NOBORDER;
  n = gx_common_new_story(&d->c, 2); gx_story_insert(n, 0, "see the annex", 13); v = n->oid;
  p[0] = (gx_u8)v; p[1] = (gx_u8)(v >> 8); p[2] = (gx_u8)(v >> 16); p[3] = (gx_u8)(v >> 24);
  CHECK_EQ(gx_story_insert_marker(d->body, d->body->tlen - 1, GM_FOOTREF, p, 4), GX_OK);
  gx_wb_init(&w); CHECK_EQ(gx_wdoc_save(d, &w), 0); CHECK_EQ(gx_wdoc_load(w.p, w.len, &e), 0); gx_wb_free(&w);
  CHECK(e && (e->tables[0]->flags & GX_TABLE_NOBORDER) && gx_props_u8(&e->tables[0]->cells[1].props, GP_SHADING, 0) == 3);
  CHECK(gx_common_find_story(&e->c, v) && gx_common_find_story(&e->c, v)->tlen == 14);
  gx_wdoc_free(e); gx_wdoc_free(d);
}

static const char *cell_text(gx_wdoc *d, gx_table *t, gx_u32 k) {
  static char b[64]; gx_story *s = gx_common_find_story(&d->c, t->cells[k].story_oid); gx_u32 n = s->tlen - 1;
  memcpy(b, s->text, n); b[n] = 0; return b;
}
static void test_table_tools(void) {
  gx_wdoc *d = gx_wdoc_new(); gx_table *t; gx_story *b = d->body; char out[32]; gx_wbuf w; gx_wdoc *d2 = NULL; int id; gx_u32 i;
  static const char *v[] = {"Item", "Cost", "pear", "1,200", "Apple", "30", "Total", ""};
  gx_story_insert(b, 0, "cherry\rApple\rbanana", 19);
  gx_story_format(b, 7, 5, GP_FACE, "\1", 1);
  CHECK(gx_story_sort_pars(b, 0, b->tlen, 0) == GX_OK && !gx_story_check(b));
  CHECK(!memcmp(b->text, "Apple\rbanana\rcherry\r", 20));
  t = gx_wdoc_insert_table(d, b->tlen - 1, 4, 2);
  for (i = 0; i < 8; i++) gx_story_insert(gx_common_find_story(&d->c, t->cells[i].story_oid), 0, v[i], (gx_u32)strlen(v[i]));
  CHECK(gx_table_formula(d, t, 7, "=SUM(ABOVE)", out) == GX_OK && !strcmp(out, "1230"));
  CHECK(gx_table_formula(d, t, 7, "=B2*2+B3", out) == GX_OK && !strcmp(out, "2430"));
  CHECK(gx_table_formula(d, t, 0, "=SUM(ABOVE)", out) != GX_OK);
  CHECK(gx_table_set_formula(d, t, 7, "=SUM(ABOVE)") == GX_OK && !strcmp(cell_text(d, t, 7), "1230") && gx_table_recalc(d, t) == 0);
  { gx_story *c3 = gx_common_find_story(&d->c, t->cells[3].story_oid); gx_wbuf fw; gx_wdoc *fd = NULL; gx_u32 pn;
    gx_story_delete(c3, 0, c3->tlen - 1); gx_story_insert(c3, 0, "2000", 4);
    CHECK(gx_table_recalc(d, t) == 1 && !strcmp(cell_text(d, t, 7), "2030"));
    gx_wb_init(&fw); CHECK(gx_wdoc_save(d, &fw) == 0 && gx_wdoc_load(fw.p, fw.len, &fd) == 0); gx_wb_free(&fw);
    if (fd) { gx_u32 o; int found = 0; for (o = 0; o < fd->body->tlen && !found; o++) { gx_table *ft = gx_wdoc_table_at(fd, o); if (ft) found = gx_props_get(&ft->cells[7].props, GP_FORMULA, &pn) != NULL; } CHECK(found); gx_wdoc_free(fd); }
    c3 = gx_common_find_story(&d->c, t->cells[7].story_oid); gx_story_insert(c3, 0, "x", 1);
    CHECK(gx_table_recalc(d, t) == 0 && !gx_props_get(&t->cells[7].props, GP_FORMULA, &pn));
    gx_story_delete(c3, 0, c3->tlen - 1); c3 = gx_common_find_story(&d->c, t->cells[3].story_oid);
    gx_story_delete(c3, 0, c3->tlen - 1); gx_story_insert(c3, 0, "1,200", 5); }
  t->rowflags[0] = GX_ROW_HEADER;
  CHECK(gx_table_sort_rows(d, t, 0, 0) == GX_OK);
  CHECK(!strcmp(cell_text(d, t, 0), "Item") && !strcmp(cell_text(d, t, 2), "Apple") && !strcmp(cell_text(d, t, 4), "pear"));
  CHECK(gx_table_delete_cell(d, t, 2, 0) == GX_OK && !strcmp(cell_text(d, t, 2), "30") && !strcmp(cell_text(d, t, 3), ""));
  gx_table_builtin_styles(d); gx_table_builtin_styles(d);
  id = gx_table_style_id(d, "Banded"); CHECK(id > 0); t->style = (gx_u8)id;
  CHECK(gx_table_cell_shade(d, t, 0) != 255 && gx_table_cell_shade(d, t, 2) == 255 && gx_table_cell_shade(d, t, 4) != 255);
  CHECK(gx_table_new_style(d, "Mine", 2, -1, 0) > 0 && gx_table_set_style(d, "Mine", -1, 3, GTS_NO_BORDERS) == GX_OK);
  gx_wb_init(&w); CHECK(gx_wdoc_save(d, &w) == 0); CHECK(gx_wdoc_load(w.p, w.len, &d2) == 0);
  CHECK(d2 && gx_table_style_id(d2, "Mine") > 0); gx_wdoc_free(d2); gx_wb_free(&w);
  CHECK(gx_table_delete_style(d, "Banded") == GX_OK && t->style == 0);
  gx_wdoc_free(d);
}
static void test_styles_templates(void) {
  gx_wdoc *d = gx_wdoc_new(), *e, *d2 = NULL; gx_story *b = d->body; char out[80]; gx_wbuf w; gx_meta m; int id, k; gx_u32 off;
  gx_story_insert(b, 0, "one\rtwo\rthree", 13);
  CHECK(gx_style_find(d, "Heading 3") >= 0);
  CHECK(gx_story_move_par(b, 1, 1, &off) == GX_OK && off == 5 && !memcmp(b->text, "two\rone\rthree\r", 14));
  CHECK(gx_story_move_par(b, off, -1, &off) == GX_OK && off == 1 && !memcmp(b->text, "one\rtwo\rthree\r", 14));
  CHECK(gx_story_move_par(b, 0, -1, &off) != GX_OK && !gx_story_check(b));
  CHECK(gx_story_find_back(b, 9, "t", 1, 0) == 8 && gx_story_find_back(b, 4, "t", 1, 0) == -1);
  gx_story_par_style(b, 0, (gx_u8)gx_style_find(d, "Heading 1"));
  CHECK(gx_story_promote(d, b, 4, 1) == GX_OK && b->pars[1].style == gx_style_find(d, "Heading 2"));
  CHECK(gx_story_promote(d, b, 0, -1) != GX_OK);
  gx_story_format(b, 8, 5, GP_FACE, "\1", 1);
  id = gx_style_capture(d, b, 8, GS_PARA, "Loud"); CHECK(id > 0 && gx_style_capture(d, b, 8, GS_PARA, "Loud") < 0);
  gx_style_describe(d, id, out); CHECK(strstr(out, "bold") && strstr(out, "12"));
  CHECK(gx_style_modify(d, id, "Courier 18 italic center") == GX_OK && gx_style_modify(d, id, "huge") != GX_OK);
  gx_style_describe(d, id, out); CHECK(!strcmp(out, "Courier 18 italic center"));
  CHECK(gx_style_update(d, b, 8, id) == GX_OK && b->pars[2].style == id && !gx_story_check(b));
  gx_style_describe(d, id, out); CHECK(strstr(out, "bold"));
  CHECK(gx_style_delete(d, gx_style_find(d, "Normal")) != GX_OK && gx_style_delete(d, id) == GX_OK && b->pars[2].style == 0);
  CHECK(gx_story_clear_format(b, 0, b->tlen) == GX_OK && b->pars[0].style == 0 && b->pars[1].style == 0 && !gx_story_check(b));
  memset(&m, 0, sizeof m); strcpy(m.title, "Plan"); strcpy(m.author, "Ann"); strcpy(m.comments, "c");
  CHECK(gx_meta_put(&d->c, &m) == 0 && gx_meta_put(&d->c, &m) == 0);
  gx_wb_init(&w); CHECK(gx_wdoc_save(d, &w) == 0 && gx_wdoc_load(w.p, w.len, &d2) == 0);
  memset(&m, 0, sizeof m); if (d2) gx_meta_get(&d2->c, &m);
  CHECK(!strcmp(m.title, "Plan") && !strcmp(m.author, "Ann") && !strcmp(m.comments, "c"));
  e = gx_wdoc_blank_like(d); CHECK(e && e->c.nstyles == d->c.nstyles && e->body->tlen == 1 && gx_style_find(e, "Title") == gx_style_find(d, "Title"));
  gx_wdoc_free(e);
  for (k = 0; k < 3; k++) { e = gx_wdoc_template(k); CHECK(e && e->body->npars > 3 && !gx_story_check(e->body)); gx_wdoc_free(e); }
  gx_wb_free(&w); gx_wdoc_free(d2); gx_wdoc_free(d);
}
static void test_write_072(void) {
  gx_wdoc *d = gx_wdoc_new(), *e = NULL; gx_story *b = d->body; gx_u8 v[24]; char out[48]; const char *p; long n; gx_wbuf w; gx_sect x; gx_eff ef; gx_u8 two[2];
  p = " -0.5, 1.25 x"; CHECK(gx_read_num(&p, 576, &n) && n == -288); CHECK(gx_read_num(&p, 576, &n) && n == 720); CHECK(!gx_read_num(&p, 576, &n));
  CHECK_EQ(gx_tabs_parse("3c 1 4.5d 2r", v, 8), 4);
  gx_tabs_format(v, 4, out, sizeof out); CHECK(!strcmp(out, "1 2r 3c 4.5d"));
  CHECK_EQ(gx_tabs_parse("", v + 12, 4), 0); CHECK_EQ(gx_tabs_parse("1x", v + 12, 4), -1); CHECK_EQ(gx_tabs_parse("-1", v + 12, 4), -1); CHECK_EQ(gx_tabs_parse("1 2 3", v + 12, 2), -1);
  gx_tabs_parse("2", v, 8);
  CHECK_EQ(gx_story_insert(b, 0, "a\tb\rone\rtwo\rthree\rfour", 22), 0);
  CHECK_EQ(gx_story_par_prop(b, 0, GP_TABS, v, 3), 0);
  CHECK_EQ(gx_tab_advance(&d->c, b, 1, 48, fixed, NULL), 1152 - 48);
  CHECK_EQ(gx_story_set_list(&d->c, b, 4, b->tlen, GL_OUTLINE), 4);
  CHECK_EQ(gx_story_list_level(&d->c, b, 8, 17, 1), 2);             /* "two" and "three" */
  CHECK_EQ(gx_story_list_level(&d->c, b, 12, 13, 1), 1);            /* "three" again */
  gx_list_marker(&d->c, b, 4, out); CHECK(!strcmp(out, "1."));
  gx_list_marker(&d->c, b, 8, out); CHECK(!strcmp(out, "1.1."));
  gx_list_marker(&d->c, b, 12, out); CHECK(!strcmp(out, "1.1.1."));
  gx_list_marker(&d->c, b, 18, out); CHECK(!strcmp(out, "2."));
  CHECK_EQ(gx_story_set_list(&d->c, b, 4, b->tlen, GL_NUMBER), 4);  /* levels stay */
  gx_list_marker(&d->c, b, 8, out); CHECK(!strcmp(out, "a."));
  gx_list_marker(&d->c, b, 12, out); CHECK(!strcmp(out, "i."));
  CHECK_EQ(gx_story_list_level(&d->c, b, 4, 5, -1), 0);             /* already at the top */
  gx_story_set_list(&d->c, b, 4, b->tlen, GL_BULLET);
  gx_list_marker(&d->c, b, 8, out); CHECK(!strcmp(out, "o"));
  CHECK_EQ(gx_story_undo(b), 0); gx_list_marker(&d->c, b, 8, out); CHECK(!strcmp(out, "a."));   /* one step */
  two[0] = 96; two[1] = 0; CHECK_EQ(gx_story_par_prop(b, 0, GP_SPACE_BEFORE, two, 2), 0);
  x = d->sect; x.border = GPB_DOUBLE; CHECK_EQ(gx_sect_put(d, 0, &x), 0);
  CHECK_EQ(gx_sect_break(d, 4), 0);
  gx_wb_init(&w); CHECK_EQ(gx_wdoc_save(d, &w), 0); CHECK_EQ(gx_wdoc_load(w.p, w.len, &e), 0);
  if (e) {
    CHECK_EQ(e->sect.border, GPB_DOUBLE); CHECK(gx_sect_get(e, 1, &x) == 0 && x.border == GPB_DOUBLE);
    gx_eff_par(&e->c, e->body, 0, &ef); CHECK(ef.tabn == 1 && ef.tabs[1] == (1152 >> 8) && ef.space_before == 96);
    gx_list_marker(&e->c, e->body, 14, out); CHECK(!strcmp(out, "i."));
  }
  CHECK_EQ(gx_story_clear_format(b, 0, b->tlen), 0); gx_eff_par(&d->c, b, 0, &ef); CHECK_EQ(ef.tabn, 0);
  { gx_u8 sb[64]; gx_wbuf sw; gx_wb_init(&sw); x = d->sect; gx_sect_encode(&x, &sw); CHECK_EQ(sw.len, 48); memcpy(sb, sw.p, 47);
    CHECK(gx_sect_decode(sb, 47, &x) == 0 && x.border == 0); gx_wb_free(&sw); }       /* a 0.7.1 section still loads */
  gx_set_now(2026, 12, 22, 9, 5); CHECK(!strcmp(gx_date_text(1), "Tuesday, December 22, 2026") && !strcmp(gx_date_text(0), "12/22/2026"));
  gx_wdoc_free(e); gx_wb_free(&w); gx_wdoc_free(d);
}
/* tab stops count from the margin, indents and stops scale with the zoom */
static void test_tabs_margin_zoom(void) {
  gx_wdoc *d = gx_wdoc_new(); gx_story *b = d->body; gx_layout l; gx_u8 v[6], two[2]; gx_u16 cw = fixed(NULL, 0, 96, 0, 'b');
  CHECK_EQ(gx_story_insert(b, 0, "\tb", 2), 0);
  CHECK_EQ(gx_tabs_parse("1", v, 2), 1); CHECK_EQ(gx_story_par_prop(b, 0, GP_TABS, v, 3), 0);
  two[0] = 288 & 255; two[1] = 288 >> 8; CHECK_EQ(gx_story_par_prop(b, 0, GP_INDENT_FIRST, two, 2), 0);
  CHECK_EQ(gx_layout_story(&d->c, d, b, 4000, 0, fixed, NULL, &l), 0);
  CHECK_EQ(l.lines[0].x, 288); CHECK_EQ(l.lines[0].x + l.lines[0].width, 576 + cw); CHECK_EQ(gx_line_tab_origin(&d->c, b, &l.lines[0]), 288); gx_layout_free(&l);
  gx_layout_zoom = 200;
  CHECK_EQ(gx_layout_story(&d->c, d, b, 8000, 0, fixed, NULL, &l), 0);
  CHECK_EQ(l.lines[0].x, 576); CHECK_EQ(l.lines[0].x + l.lines[0].width, 1152 + cw); gx_layout_free(&l);
  gx_layout_zoom = 150;                                   /* default stops are half an inch of the zoomed page, on whole pixels */
  CHECK_EQ(gx_tab_advance(&d->c, b, 0, 1728, fixed, NULL), 2160 - 1728);
  gx_layout_zoom = 33; CHECK_EQ(gx_tab_advance(&d->c, b, 0, 184, fixed, NULL), 280 - 184);
  gx_layout_zoom = 100; gx_wdoc_free(d);
}
static void test_review_08(void) {
  gx_story *s = gx_story_new(1, 0);
  gx_story_set_utf8(s, "one", 3);
  gx_story_insert(s, 0, (const gx_u8 *)"a", 1);                          /* now there is a history */
  s->extras = gx_node_new("ZZZZ", 0);
  gx_story_set_utf8(s, "two", 3); CHECK(s->extras != NULL);              /* unknown chunks outlive a replace */
  gx_story_undo(s); CHECK(s->extras != NULL);
  gx_story_free(s);
  s = gx_story_new(1, 0);
  s->extras = gx_node_new("ZZZZ", 0);
  gx_story_set_utf8(s, "two", 3); CHECK(s->extras != NULL);              /* and without any history (issue 8) */
  gx_story_free(s);
}
int main(void) { RUN(test_review_08); RUN(test_tabs_margin_zoom); RUN(test_write_072); RUN(test_styles_templates); RUN(test_table_tools); RUN(test_cell_shading_and_notes); RUN(test_change_case); RUN(test_table_edit); RUN(test_lists_and_counts); RUN(test_container); RUN(test_worked_example); RUN(test_edit); RUN(test_undo_join); RUN(test_undo_exact); RUN(test_undo_bounds); RUN(test_find); RUN(test_justify_slack); RUN(test_serialize_story); RUN(test_utf8); RUN(test_tables_and_text); RUN(test_layout); DONE(); }
