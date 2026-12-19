/* gx_layout_update must give exactly the same layout as a full gx_layout_story after every edit. */
#include "t.h"
#include "../core/gsx_doc.h"

static gx_u16 meas(void *ctx, gx_u8 font, gx_u16 size8, gx_u8 face, gx_u8 ch) { (void)ctx; (void)font; (void)size8; return (gx_u16)((ch % 7 + 3 + (face & 1)) * 8); }

static int same(const gx_layout *a, const gx_layout *b) {
  gx_u32 i;
  if (a->nlines != b->nlines || a->npar != b->npar) return 0;
  for (i = 0; i < a->nlines; i++) {
    const gx_line *x = &a->lines[i], *y = &b->lines[i];
    if (x->start != y->start || x->len != y->len || x->par != y->par || x->x != y->x || x->width != y->width || x->height != y->height
        || x->y != y->y || x->page != y->page || x->justify != y->justify || x->table_oid != y->table_oid) return 0;
  }
  for (i = 0; i < a->npar; i++) if (a->pary[i] != b->pary[i] || a->parline[i] != b->parline[i]) return 0;
  return 1;
}

/* is offset off inside a table block paragraph (object marker + CR)? Edits there are not supported by the editor. */
static int in_table_par(const gx_story *s, gx_u32 off) {
  gx_u32 st, i = gx_story_par_index(s, off, &st);
  return s->pars[i].len == 2 && s->text[st] == GM_OBJECT;
}
static void run(int with_table, unsigned seed, int steps) {
  gx_wdoc *d = gx_wdoc_new(); gx_story *b = d->body; gx_layout cur, nxt, full; int it, rc;
  const char *txt = "The quick brown fox jumps over the lazy dog and keeps running far away from here\nSecond paragraph with some more words to wrap around the narrow width ok\nThird short\nFourth paragraph that is also fairly long so that it needs several lines of text\n";
  CHECK_EQ(gx_wdoc_from_text(d, txt, (gx_u32)strlen(txt)), 0);
  if (with_table) { gx_u32 off = 0, i, st; for (i = 0; i < 2; i++) { gx_story_par_index(b, 0, &st); off += b->pars[i].len; } CHECK(gx_wdoc_insert_table(d, off, 2, 2) != NULL); }
  memset(&cur, 0, sizeof cur);
  CHECK_EQ(gx_layout_story(&d->c, d, b, 1600, 0, meas, NULL, &cur), 0);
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
      unsigned sd = seed;
      for (k = 0; k < n; k++) { sd = sd * 1103515245u + 12345u; buf[k] = ((sd >> 16) % 9 == 0) ? 0x0D : (gx_u8)('a' + (sd >> 12) % 26); }
      rc = gx_story_insert(b, off, buf, n); delta = (long)n;
    }
    CHECK_EQ(rc, 0);
    memset(&nxt, 0, sizeof nxt); memset(&full, 0, sizeof full);
    CHECK_EQ(gx_layout_update(&d->c, d, b, 1600, meas, NULL, &cur, off, delta, &nxt), 0);
    CHECK_EQ(gx_layout_story(&d->c, d, b, 1600, 0, meas, NULL, &full), 0);
    if (!same(&nxt, &full)) { CHECK(0); printf("  mismatch at step %d off %u delta %ld npars %u\n", it, off, delta, b->npars); gx_layout_free(&full); gx_layout_free(&nxt); break; }
    CHECK(1);
    gx_layout_free(&full); gx_layout_free(&cur); cur = nxt;
    if (b->tlen > 900) { /* keep the document bounded: remove from the front, then restart from a full layout */
      gx_u32 st; gx_story_par_index(b, 0, &st);
      if (!in_table_par(b, 0) && b->npars > 6) { gx_story_delete(b, 0, b->pars[0].len); gx_layout_free(&cur); CHECK_EQ(gx_layout_story(&d->c, d, b, 1600, 0, meas, NULL, &cur), 0); }
    }
  }
  gx_layout_free(&cur); gx_wdoc_free(d);
}

static void test_update_plain(void) { run(0, 11u, T_STEPS_WORD); }
static void test_update_table(void) { run(1, 23u, T_STEPS_WORD); }

int main(void) { RUN(test_update_plain); RUN(test_update_table); DONE(); }
