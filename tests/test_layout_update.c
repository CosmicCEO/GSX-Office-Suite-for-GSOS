/* gx_layout_update must give exactly the same layout as a full gx_layout_story after every edit. */
#include "t.h"
#include "../core/gsx_doc.h"

static gx_u16 meas(void *ctx, gx_u8 font, gx_u16 size8, gx_u8 face, gx_u8 ch) { (void)ctx; (void)font; (void)size8; return (gx_u16)((ch % 7 + 3 + (face & 1)) * 8); }

static int same(const gx_layout *a, const gx_layout *b) {
  gx_u32 i;
  if (a->nlines != b->nlines || a->npar != b->npar || a->rest != b->rest) return 0;
  for (i = 0; i < a->nlines; i++) {
    const gx_line *x = &a->lines[i], *y = &b->lines[i];
    if (x->start != y->start || x->len != y->len || x->par != y->par || x->x != y->x || x->width != y->width || x->height != y->height
        || x->y != y->y || x->page != y->page || x->justify != y->justify || x->table_oid != y->table_oid
        || x->brk != y->brk || x->slack != y->slack || x->row != y->row || x->rep != y->rep) return 0;
  }
  for (i = 0; i < a->npar; i++) if (a->pary[i] != b->pary[i] || a->parline[i] != b->parline[i]) return 0;
  return 1;
}

/* is offset off inside a table block paragraph (object marker + CR)? Edits there are not supported by the editor. */
static int in_table_par(const gx_story *s, gx_u32 off) {
  gx_u32 st, i = gx_story_par_index(s, off, &st);
  return s->pars[i].len == 2 && s->text[st] == GM_OBJECT;
}
static void run(int with_table, gx_u32 seed, int steps) {
  int breaks = with_table > 1;
  gx_wdoc *d = gx_wdoc_new(); gx_story *b = d->body; gx_layout cur, full, paged, pfull; gx_pages pages; gx_u32 lo, hi, patched = 0; int it, rc;
  const char *txt = "The quick brown fox jumps over the lazy dog and keeps running far away from here\nSecond paragraph with some more words to wrap around the narrow width ok\nThird short\nFourth paragraph that is also fairly long so that it needs several lines of text\n";
  CHECK_EQ(gx_wdoc_from_text(d, txt, (gx_u32)strlen(txt)), 0);
  if (breaks) { gx_u8 on = 1; gx_sect sx;
    CHECK_EQ(gx_sect_break(d, 100), 0); gx_sect_get(d, 1, &sx); sx.columns = 2; sx.pageh = 2400; CHECK_EQ(gx_sect_put(d, 1, &sx), 0);
    d->sect.pageh = 2000; d->sect.present = 1; CHECK_EQ(gx_story_par_prop(b, b->tlen - 2, GP_PAGE_BREAK_BEFORE, &on, 1), 0); }
  if (with_table) { gx_u32 off = 0, i, st; for (i = 0; i < 2; i++) { gx_story_par_index(b, 0, &st); off += b->pars[i].len; } CHECK(gx_wdoc_insert_table(d, off, 2, 2) != NULL); }
  CHECK_EQ(gx_layout_story(&d->c, d, b, 1600, 0, meas, NULL, &cur), 0);
  CHECK_EQ(gx_paginate(d, &cur, 96, &paged, &pages), 0); gx_pages_free(&pages);
  for (it = 0; it < steps; it++) {
    gx_u32 maxc, off; long delta; int del;
    seed = seed * 1103515245u + 12345u;
    maxc = b->tlen - 1; off = (seed >> 8) % (maxc + 1);
    if (in_table_par(b, off)) continue;
    del = ((seed >> 4) & 3) == 0 && off > 0;
    if (del) {
      gx_u32 n = 1 + (seed >> 20) % 12, k, ok = 1;                    /* delete a run of up to 12 bytes before off */
      if (n > off) n = off;
      for (k = off - n; k < off + 1 && k < b->tlen; k++) if (in_table_par(b, k)) ok = 0;   /* nothing near a table */
      if (!ok || off - n + n >= b->tlen) continue;
      rc = gx_story_delete(b, off - n, n); off = off - n; delta = -(long)n;
    } else {
      gx_u8 buf[16]; gx_u32 n = 1 + (seed >> 20) % 12, k;           /* insert up to 12 bytes, some of them Returns */
      gx_u32 sd = seed;
      for (k = 0; k < n; k++) { sd = sd * 1103515245u + 12345u; buf[k] = ((sd >> 16) % 9 == 0) ? 0x0D : breaks && (sd >> 16) % 37 == 1 ? 0x0C : breaks && (sd >> 16) % 37 == 2 ? GM_COLBREAK : (gx_u8)('a' + (sd >> 12) % 26); }
      rc = gx_story_insert(b, off, buf, n); delta = (long)n;
    }
    CHECK_EQ(rc, 0);
    /* cur and paged are updated in place; both must equal a layout and pagination made from scratch */
    CHECK_EQ(gx_layout_update(&d->c, d, b, 1600, meas, NULL, &cur, off, delta, &paged, &lo, &hi), 0);
    CHECK_EQ(gx_layout_story(&d->c, d, b, 1600, 0, meas, NULL, &full), 0);
    CHECK_EQ(gx_paginate(d, &full, 96, &pfull, &pages), 0); gx_pages_free(&pages);
    if (lo > hi) { gx_layout_free(&paged); CHECK_EQ(gx_paginate(d, &cur, 96, &paged, &pages), 0); gx_pages_free(&pages); }
    else patched++;
    if (!same(&cur, &full) || !same(&paged, &pfull)) { CHECK(0); printf("  mismatch at step %d off %u delta %ld npars %u %s\n", it, off, delta, b->npars, lo > hi ? "" : "(patched)"); gx_layout_free(&full); gx_layout_free(&pfull); break; }
    CHECK(1);
    gx_layout_free(&full); gx_layout_free(&pfull);
    if (b->tlen > 900) { /* keep the document bounded: remove from the front, then restart from a full layout */
      gx_u32 st; gx_story_par_index(b, 0, &st);
      if (!in_table_par(b, 0) && b->npars > 6) { gx_story_delete(b, 0, b->pars[0].len); gx_layout_free(&cur); CHECK_EQ(gx_layout_story(&d->c, d, b, 1600, 0, meas, NULL, &cur), 0);
        gx_layout_free(&paged); CHECK_EQ(gx_paginate(d, &cur, 96, &paged, &pages), 0); gx_pages_free(&pages); }
    }
  }
  if (with_table == 1) {             /* typing in a cell: only its row can get another height */
    gx_table *t = d->tables[0]; gx_u32 i; int moved = 0;
    t->colw[0] = 700; t->colw[1] = 500;
    gx_layout_free(&cur); CHECK_EQ(gx_layout_story(&d->c, d, b, 1600, 0, meas, NULL, &cur), 0);
    for (i = 0; i < 12; i++) {
      gx_story *cs = gx_common_find_story(&d->c, t->cells[i % 4].story_oid); int r;
      if (i < 6) CHECK_EQ(gx_story_insert(cs, 0, "several more words in this cell ", 32), 0);
      else CHECK_EQ(gx_story_delete(cs, 0, 20), 0);
      r = gx_layout_row(&d->c, d, meas, NULL, &cur, t->oid, i % 4 / 2);
      CHECK(r >= 0); moved += r;
      CHECK_EQ(gx_layout_story(&d->c, d, b, 1600, 0, meas, NULL, &full), 0);
      CHECK(same(&cur, &full)); gx_layout_free(&full);
    }
    CHECK(moved > 2 && moved < 12);
    CHECK_EQ(gx_layout_row(&d->c, d, meas, NULL, &cur, t->oid, t->rows), -1);
  }
  CHECK(patched > 0);
  gx_layout_free(&cur); gx_layout_free(&paged); gx_wdoc_free(d);
}

static void test_update_plain(void) { run(0, 11u, T_STEPS_WORD); }
static void test_update_table(void) { run(1, 23u, T_STEPS_WORD); }
static void test_update_breaks(void) { run(2, 7u, T_STEPS_WORD); }

/* after undo and redo of any edit, relaying only the reported range equals a full layout */
static void run_undo(gx_u32 seed, int steps) {
  gx_wdoc *d = gx_wdoc_new(); gx_story *b = d->body; gx_layout cur, full, paged, pfull; gx_pages pages; gx_u32 lo, hi, i; int it, k, patched = 0; gx_u8 *was_text;
  const char *txt = "The quick brown fox jumps over the lazy dog and keeps running far away from here\nSecond paragraph with some more words to wrap around the narrow width ok\nThird short\nFourth paragraph that is also fairly long so that it needs several lines of text\n";
  CHECK_EQ(gx_wdoc_from_text(d, txt, (gx_u32)strlen(txt)), 0);
  b->undo_on = 0; b->undo_on = 1;
  CHECK_EQ(gx_layout_story(&d->c, d, b, 1600, 0, meas, NULL, &cur), 0);
  for (it = 0; it < steps; it++) {
    gx_u32 off, len, j, was; gx_u8 buf[16], v; int op;
    seed = seed * 1103515245u + 12345u; op = (int)((seed >> 16) % 6);
    off = (seed >> 3) % b->tlen; len = 1 + (seed >> 9) % 9; v = (gx_u8)(1 + (seed >> 11) % 3);
    for (j = 0; j < len; j++) buf[j] = (gx_u8)((seed >> j) % 5 == 0 ? '\r' : 'a' + (seed >> j) % 26);
    switch (op) {
      case 0: gx_story_insert(b, off, buf, len); break;
      case 1: gx_story_delete(b, off, len * 3); break;
      case 2: gx_story_format(b, off, len * 2, GP_FACE, &v, 1); break;
      case 3: { gx_u8 in[2] = { 200, 0 }; gx_story_par_prop(b, off, GP_INDENT_L, in, 2); } break;
      case 4: gx_story_insert(b, off, buf, len); gx_story_format(b, off, len, GP_FACE, &v, 1); gx_story_undo_join(b); break;
      default: gx_story_insert(b, off, "\r", 1); break;
    }
    if (!b->undo) continue;
    gx_layout_free(&cur); CHECK_EQ(gx_layout_story(&d->c, d, b, 1600, 0, meas, NULL, &cur), 0);
    CHECK_EQ(gx_paginate(d, &cur, 96, &paged, &pages), 0); gx_pages_free(&pages);
    for (k = 0; k < 3; k++) {                       /* undo, redo, undo */
      gx_line *before = (gx_line *)malloc(paged.nlines * sizeof(gx_line)); gx_u32 a, z;
      was = b->tlen; was_text = (gx_u8 *)malloc(was); memcpy(was_text, b->text, was); memcpy(before, paged.lines, paged.nlines * sizeof(gx_line));
      CHECK_EQ(k == 1 ? gx_story_redo(b) : gx_story_undo(b), 0);
      CHECK_EQ(gx_layout_splice(&d->c, d, b, 1600, meas, NULL, &cur, b->chg_head, b->tlen - b->chg_head - b->chg_tail, (long)b->tlen - (long)was, &paged, &lo, &hi), 0);
      CHECK_EQ(gx_layout_story(&d->c, d, b, 1600, 0, meas, NULL, &full), 0);
      if (!same(&cur, &full)) { CHECK(0); printf("  splice mismatch at step %d op %d k %d head %u tail %u\n", it, op, k, b->chg_head, b->chg_tail); }
      CHECK_EQ(gx_paginate(d, &full, 96, &pfull, &pages), 0); gx_pages_free(&pages);
      if (lo > hi) { gx_layout_free(&paged); CHECK_EQ(gx_paginate(d, &cur, 96, &paged, &pages), 0); gx_pages_free(&pages); }
      else {                                        /* the lines not named read as they did and hold nothing that changed */
        patched++; a = b->chg_head; z = b->tlen - b->chg_tail;
        for (i = 0; i < paged.nlines; i++) {
          const gx_line *n = &paged.lines[i], *o = &before[i];
          if (i >= lo && i < hi) continue;
          if (n->len != o->len || n->x != o->x || n->y != o->y || memcmp(b->text + n->start, was_text + o->start, n->len) || (n->start < z && n->start + n->len > a)) break;
        }
        CHECK_EQ(i, paged.nlines);
      }
      CHECK(same(&paged, &pfull));
      gx_layout_free(&full); gx_layout_free(&pfull); free(was_text); free(before);
    }
    gx_layout_free(&paged);
    CHECK_EQ(gx_story_redo(b), 0);
    if (b->tlen > 900) gx_story_delete(b, 0, b->pars[0].len);
  }
  CHECK(patched > steps / 4);
  gx_layout_free(&cur); gx_wdoc_free(d);
}
static void test_update_undo(void) { run_undo(31u, T_STEPS_WORD); }

/* after a new look for a range, relaying only its paragraphs equals a full layout and pagination, sections and tables
 * included; when no line moved, [lo, hi) holds every line that can read differently */
static void run_look(int with_table, gx_u32 seed, int steps) {
  gx_wdoc *d = gx_wdoc_new(); gx_story *b = d->body; gx_layout cur, full, paged, pfull; gx_pages pages; gx_u32 lo, hi; int it, patched = 0; gx_u32 i;
  const char *txt = "The quick brown fox jumps over the lazy dog and keeps running far away from here\nSecond paragraph with some more words to wrap around the narrow width ok\nThird short\nFourth paragraph that is also fairly long so that it needs several lines of text\nFifth one\n";
  gx_sect sx;
  CHECK_EQ(gx_wdoc_from_text(d, txt, (gx_u32)strlen(txt)), 0);
  CHECK_EQ(gx_sect_break(d, 100), 0); gx_sect_get(d, 1, &sx); sx.columns = 2; sx.pageh = 2400; CHECK_EQ(gx_sect_put(d, 1, &sx), 0);
  d->sect.pageh = 2000; d->sect.present = 1;
  if (with_table) CHECK(gx_wdoc_insert_table(d, 200, 2, 2) != NULL);
  CHECK_EQ(gx_layout_story(&d->c, d, b, 0, 0, meas, NULL, &cur), 0);
  CHECK_EQ(gx_paginate(d, &cur, 96, &paged, &pages), 0); gx_pages_free(&pages);
  for (it = 0; it < steps; it++) {
    gx_u32 off, len; gx_u8 v[2]; int op;
    seed = seed * 1103515245u + 12345u; op = (int)((seed >> 16) % 6);
    off = (seed >> 3) % b->tlen; len = 1 + (seed >> 9) % ((seed >> 5) % 5 ? 12 : 300); if (len > b->tlen - off) len = b->tlen - off;
    v[0] = (gx_u8)((seed >> 11) % 3); v[1] = 0;
    switch (op) {
      case 0: gx_story_format(b, off, len, GP_FACE, v, 1); break;
      case 1: gx_story_format(b, off, len, GP_COLOR, v, 1); break;
      case 2: v[0] = (gx_u8)(72 + v[0] * 24); gx_story_format(b, off, len, GP_SIZE, v, 2); break;
      case 3: len = 1; gx_story_par_prop(b, off, GP_ALIGN, v, 1); break;
      case 4: len = 1; v[0] = (gx_u8)(v[0] * 90); gx_story_par_prop(b, off, GP_INDENT_L, v, 2); break;
      default: len = 1; gx_story_par_prop(b, off, GP_SPACE_BEFORE, v, 2); break;
    }
    if (with_table && it % 5 == 0) {                /* a cell changed before: the splice takes the row heights as they are now */
      gx_table *t = d->tables[0]; gx_u32 k = (seed >> 7) % 4; gx_story *cs = gx_common_find_story(&d->c, t->cells[k].story_oid);
      if (cs->tlen < 60) gx_story_insert(cs, 0, "some words ", 11); else gx_story_delete(cs, 0, 50);
      if (gx_layout_row(&d->c, d, meas, NULL, &cur, t->oid, k / 2)) { gx_layout_free(&paged); CHECK_EQ(gx_paginate(d, &cur, 96, &paged, &pages), 0); gx_pages_free(&pages); }
    }
    CHECK_EQ(gx_layout_splice(&d->c, d, b, 0, meas, NULL, &cur, off, len, 0, &paged, &lo, &hi), 0);
    CHECK_EQ(gx_layout_story(&d->c, d, b, 0, 0, meas, NULL, &full), 0);
    CHECK_EQ(gx_paginate(d, &full, 96, &pfull, &pages), 0); gx_pages_free(&pages);
    if (lo > hi) { gx_layout_free(&paged); CHECK_EQ(gx_paginate(d, &cur, 96, &paged, &pages), 0); gx_pages_free(&pages); }
    else {
      patched++;
      for (i = 0; i < cur.nlines; i++) if ((i < lo || i >= hi) && cur.lines[i].start < off + len && cur.lines[i].start + cur.lines[i].len > off) break;
      CHECK_EQ(i, cur.nlines);
    }
    if (!same(&cur, &full) || !same(&paged, &pfull)) { CHECK(0); printf("  look mismatch at step %d op %d off %u len %u\n", it, op, (unsigned)off, (unsigned)len); it = steps; }
    CHECK(1);
    gx_layout_free(&full); gx_layout_free(&pfull);
  }
  CHECK(patched > steps / 10);
  gx_layout_free(&cur); gx_layout_free(&paged); gx_wdoc_free(d);
}
static void test_update_look(void) { run_look(0, 5u, T_STEPS_WORD / 3); run_look(1, 17u, T_STEPS_WORD / 3); }

/* Host only: with this in the device build the whole suite hangs on the IIgs, even when the test is not called.
 * The cause is not known. The layout code it covers passes the device suite. */
#ifndef __ORCAC__
static gx_u16 m08(void *c, gx_u8 f, gx_u16 s, gx_u8 fc, gx_u8 ch) { (void)c; (void)f; (void)s; (void)fc; (void)ch; return 64; }
static void test_update_drop_section(void) {       /* removing a section break changes the width below it */
  gx_wdoc *d = gx_wdoc_new(); gx_story *b = d->body; gx_layout cur, full; gx_sect sx; gx_u32 lo, hi, off; char t[700]; int i, k, n = 0;
  for (i = 0; i < 3; i++) { for (k = 0; k < 40; k++) { memcpy(t + n, "word ", 5); n += 5; } t[n++] = '\n'; }
  gx_wdoc_from_text(d, t, n);
  gx_sect_break(d, b->pars[0].len - 1); gx_sect_get(d, 1, &sx); sx.columns = 2; gx_sect_put(d, 1, &sx);
  gx_layout_story(&d->c, d, b, 0, 0, m08, NULL, &cur);
  off = b->pars[0].len - 1; gx_story_delete(b, off, 1);
  gx_layout_update(&d->c, d, b, 0, m08, NULL, &cur, off, -1, NULL, &lo, &hi);
  gx_layout_story(&d->c, d, b, 0, 0, m08, NULL, &full);
  CHECK_EQ(cur.nlines, full.nlines);
  gx_layout_free(&cur); gx_layout_free(&full); gx_wdoc_free(d);
}
#endif
/* A layout made in parts, with edits, new looks and undo between them, is at every step the front of a full layout. An
 * edit it cannot take leaves it as it was, and it is started again. */
static gx_u32 stops; static int stop_some(void) { stops = stops * 1103515245u + 12345u; return (stops >> 16) % 3 == 0; }
static int front(const gx_layout *a, const gx_layout *b) {
  gx_layout t = *b; gx_u32 y = a->rest ? a->npar < b->npar ? b->pary[a->npar] : 0 : b->yend;
  if (a->npar + a->rest != b->npar) return 0;
  t.npar = a->npar; t.rest = a->rest; t.nlines = a->rest ? b->parline[a->npar] : b->nlines;
  return a->yend == y && same(a, &t);
}
static void run_parts(int with_table, gx_u32 seed, int steps) {
  gx_wdoc *d = gx_wdoc_new(); gx_story *b = d->body; gx_layout cur, full, old, paged, pfull; gx_pages pages; int it, round, refused = 0, partial = 0, kept = 0; gx_u32 lo, hi;
  const char *txt = "The quick brown fox jumps over the lazy dog and keeps running far away from here\nSecond paragraph with some more words to wrap around the narrow width ok\nThird short\n";
  CHECK_EQ(gx_wdoc_from_text(d, txt, (gx_u32)strlen(txt)), 0);
  for (it = 0; it < 30; it++) gx_story_insert(b, b->tlen - 1, it % 3 ? "\rSeveral words that fill a line or so of it" : "\rAnother", it % 3 ? 43 : 8);
  if (with_table) { CHECK(gx_wdoc_insert_table(d, 200, 3, 2) != NULL); CHECK(gx_wdoc_insert_table(d, 700, 2, 2) != NULL); }
  b->undo_on = 1; memset(&old, 0, sizeof old);
  for (round = 0; round < steps; round++) {
    CHECK_EQ(gx_layout_start(&d->c, d, b, &cur), 0);
    for (it = 0; it < 14; it++) {
      gx_u32 off, len, was = b->tlen; gx_u8 v; int op, rc = 0; long delta = 0; gx_u32 at = 0, added = 0;
      seed = seed * 1103515245u + 12345u; op = (int)((seed >> 16) % 7); stops = seed;
      CHECK_EQ(gx_layout_more(&d->c, d, b, 0, meas, NULL, &cur, old.nlines ? &old : NULL, cur.yend + (seed >> 4) % 900, seed & 1 ? stop_some : NULL), 0);
      if (cur.rest) partial++;
      CHECK_EQ(gx_layout_story(&d->c, d, b, 0, 0, meas, NULL, &full), 0); CHECK(front(&cur, &full)); gx_layout_free(&full);
      if (!cur.nlines) continue;
      CHECK_EQ(gx_paginate(d, &cur, 96, &paged, &pages), 0); gx_pages_free(&pages);
      if (seed & 8) paged.nlines = 1 + (seed >> 7) % paged.nlines;     /* pages of the first lines only will do */
      off = (seed >> 3) % b->tlen; len = 1 + (seed >> 9) % 40; v = (gx_u8)((seed >> 11) % 4);
      if (off + len > b->tlen) len = b->tlen - off;
      switch (op) {
        case 0: rc = gx_story_insert(b, off, "\rnew", 1 + v); at = off; break;
        case 1: if (b->tlen < 600) continue; rc = gx_story_delete(b, off, len); at = off; break;
        case 2: case 3: rc = gx_story_format(b, off, len, GP_FACE, &v, 1); at = off; added = len; break;
        case 4: case 5: rc = gx_story_undo(b); at = b->chg_head; added = b->tlen - b->chg_head - b->chg_tail; break;
        default: rc = gx_story_redo(b); at = b->chg_head; added = b->tlen - b->chg_head - b->chg_tail; break;
      }
      if (!rc) {
        delta = (long)b->tlen - (long)was; if (!op) added = (gx_u32)delta;
        if (gx_layout_splice(&d->c, d, b, 0, meas, NULL, &cur, at, added, delta, &paged, &lo, &hi)) {
          gx_layout_free(&old); old = cur; refused++;                /* start again from the paragraph that changed */
          CHECK_EQ(gx_layout_cut(&d->c, d, b, &old, gx_story_par_index(b, at < b->tlen ? at : b->tlen - 1, NULL), &cur), 0);
        } else if (lo <= hi) {
          CHECK(hi <= paged.nlines); CHECK_EQ(gx_paginate(d, &cur, 96, &pfull, &pages), 0); gx_pages_free(&pages);
          pfull.nlines = paged.nlines; pfull.npar = paged.npar = 0; CHECK(same(&paged, &pfull)); gx_layout_free(&pfull); kept++;
        }
      }
      gx_layout_free(&paged);
      CHECK_EQ(gx_layout_story(&d->c, d, b, 0, 0, meas, NULL, &full), 0); if (cur.nlines) CHECK(front(&cur, &full)); gx_layout_free(&full);
    }
    CHECK_EQ(gx_layout_more(&d->c, d, b, 0, meas, NULL, &cur, NULL, (gx_u32)-1, NULL), 0); CHECK_EQ(cur.rest, 0);
    CHECK_EQ(gx_layout_story(&d->c, d, b, 0, 0, meas, NULL, &full), 0); CHECK(front(&cur, &full)); CHECK(same(&cur, &full));
    gx_layout_free(&full); gx_layout_free(&old); old = cur;
    seed += 77u;
  }
  CHECK(refused > steps / 4); CHECK(partial > steps * 3); CHECK(kept > steps * 3);
  gx_layout_free(&old); gx_wdoc_free(d);
}
static void test_update_parts(void) { run_parts(0, 3u, T_STEPS_WORD / 75); run_parts(1, 9u, T_STEPS_WORD / 75); }

/* Write looks for footnotes with memchr: it must see past 64 KB on the IIgs too. */
static void test_find_far(void) {
  gx_u32 n = 70000ul; gx_u8 *t = (gx_u8 *)gx_alloc(n);
  CHECK(t != NULL); if (!t) return;
  CHECK(memchr(t, GM_FOOTREF, (size_t)n) == NULL);
  t[n - 1] = GM_FOOTREF; CHECK(memchr(t, GM_FOOTREF, (size_t)n) == t + n - 1); CHECK(memchr(t, GM_FOOTREF, (size_t)(n - 1)) == NULL);
  t[65536ul] = GM_FOOTREF; CHECK(memchr(t + 5, GM_FOOTREF, (size_t)(n - 5)) == t + 65536ul);
  gx_free(t);
}
int main(void) {
#ifndef __ORCAC__
  RUN(test_update_drop_section);
#endif
  RUN(test_update_plain); RUN(test_update_table); RUN(test_update_breaks); RUN(test_update_undo); RUN(test_update_look); RUN(test_update_parts); RUN(test_find_far); DONE(); }
