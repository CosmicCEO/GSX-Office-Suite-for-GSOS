/* GSX Deck table boxes: sizes, styles, cells, rows and columns, merge and split. */
#include "gsx_deck.h"
#include <string.h>

const char *const gx_dt_style_names[] = { "No Style", "Light", "Medium", "Dark", "Accent" };

static void count(const gx_story *s, int *rows, int *cols) {
  gx_u32 i; int c = 1, mc = 1, r = 0;
  for (i = 0; i < s->tlen; i++) {
    if (s->text[i] == 9) c++;
    else if (s->text[i] == GM_CR) { r++; if (c > mc) mc = c; c = 1; }
  }
  *rows = r < 1 ? 1 : r > GX_DT_ROWS ? GX_DT_ROWS : r;
  *cols = mc > GX_DT_COLS ? GX_DT_COLS : mc;
}
static void plain_cell(gx_dcell *c) { c->fill = 255; c->borders = 15; c->halign = 0; c->valign = 0; c->margin = 2; c->cs = 1; c->rs = 1; }

int gx_dtab_get(const gx_deck *d, const gx_box *b, gx_dtab *t) {
  gx_story *s = gx_deck_box_story(d, b); gx_u32 n; const gx_u8 *v; int r, c, rows, cols;
  if (!s || b->kind != GB_TABLE) return GX_E_FORMAT;
  memset(t, 0, sizeof *t);
  count(s, &rows, &cols); t->rows = (gx_u8)rows; t->cols = (gx_u8)cols;
  for (c = 0; c < GX_DT_COLS; c++) t->colw[c] = 1000;
  for (r = 0; r < GX_DT_ROWS; r++) for (c = 0; c < GX_DT_COLS; c++) plain_cell(&t->c[r][c]);
  v = gx_props_get(&b->p, BX_TABLE, &n);
  if (v && n >= 4) {
    gx_rbuf rb; int r0, c0;
    gx_rb_init(&rb, v, n); r0 = gx_rb_u8(&rb); c0 = gx_rb_u8(&rb); t->style = gx_rb_u8(&rb); t->opts = gx_rb_u8(&rb);
    for (c = 0; c < c0; c++) { gx_u16 x = gx_rb_u16(&rb); if (c < GX_DT_COLS && x) t->colw[c] = x; }
    for (r = 0; r < r0; r++) { gx_u16 x = gx_rb_u16(&rb); if (r < GX_DT_ROWS) t->rowh[r] = x; }
    for (r = 0; r < r0; r++) for (c = 0; c < c0; c++) {
      const gx_u8 *p = gx_rb_take(&rb, 7);
      if (rb.err) return GX_OK;
      if (r < GX_DT_ROWS && c < GX_DT_COLS) memcpy(&t->c[r][c], p, 7);
    }
  }
  return GX_OK;
}
int gx_dtab_put(gx_box *b, const gx_dtab *t) {
  gx_wbuf w; int r, c, rc;
  gx_wb_init(&w);
  gx_wb_u8(&w, t->rows); gx_wb_u8(&w, t->cols); gx_wb_u8(&w, t->style); gx_wb_u8(&w, t->opts);
  for (c = 0; c < t->cols; c++) gx_wb_u16(&w, t->colw[c]);
  for (r = 0; r < t->rows; r++) gx_wb_u16(&w, t->rowh[r]);
  for (r = 0; r < t->rows; r++) for (c = 0; c < t->cols; c++) gx_wb_bytes(&w, &t->c[r][c], 7);
  rc = w.err ? w.err : gx_props_set(&b->p, BX_TABLE, w.p, w.len);
  gx_wb_free(&w);
  return rc;
}
static gx_u32 row_start(const gx_story *s, int r) {
  gx_u32 i; for (i = 0; i < s->tlen && r > 0; i++) if (s->text[i] == GM_CR) r--;
  return i;
}
void gx_dtab_text(const gx_story *s, int r, int c, gx_u32 *start, gx_u32 *end) {
  gx_u32 i = row_start(s, r);
  while (c > 0 && i < s->tlen && s->text[i] != GM_CR) { if (s->text[i] == 9) c--; i++; }
  *start = i;
  while (i < s->tlen && s->text[i] != 9 && s->text[i] != GM_CR) i++;
  *end = i;
}
void gx_dtab_cell_at(const gx_story *s, gx_u32 off, int *r, int *c) {
  gx_u32 i; *r = 0; *c = 0;
  for (i = 0; i < off && i < s->tlen; i++) { if (s->text[i] == 9) (*c)++; else if (s->text[i] == GM_CR) { (*r)++; *c = 0; } }
}
/* every row gets the same number of cells */
static int square(gx_story *s, int rows, int cols) {
  int r; gx_u8 tab = 9;
  for (r = 0; r < rows; r++) {
    gx_u32 i = row_start(s, r); int have = 1;
    while (i < s->tlen && s->text[i] != GM_CR) { if (s->text[i] == 9) have++; i++; }
    for (; have < cols; have++) if (gx_story_insert(s, i, &tab, 1)) return GX_E_NOMEM;
  }
  return GX_OK;
}
/* the merged cell that shows at (r, c) */
static void anchor_of(const gx_dtab *t, int *r, int *c) {
  int i, j;
  if (t->c[*r][*c].cs) return;
  for (i = *r; i >= 0; i--) for (j = *c; j >= 0; j--) {
    const gx_dcell *x = &t->c[i][j];
    if (x->cs && i + x->rs > *r && j + x->cs > *c) { *r = i; *c = j; return; }
  }
}
static int open_table(gx_deck *d, gx_box *b, gx_dtab *t, gx_story **s) {
  int rc = gx_dtab_get(d, b, t);
  if (rc) return rc;
  *s = gx_deck_box_story(d, b);
  return square(*s, t->rows, t->cols);
}
static gx_dtab tab;                                   /* too big for the stack */

int gx_dtab_insert_row(gx_deck *d, gx_box *b, int at) {
  gx_story *s; gx_u8 row[GX_DT_COLS + 1]; int rc, c, r, n = 0;
  if ((rc = open_table(d, b, &tab, &s))) return rc;
  if (tab.rows >= GX_DT_ROWS || at < 0 || at > tab.rows) return GX_E_LIMIT;
  if (at == tab.rows) row[n++] = GM_CR;
  for (c = 1; c < tab.cols; c++) row[n++] = 9;
  if (at < tab.rows) row[n++] = GM_CR;
  if ((rc = gx_story_insert(s, at == tab.rows ? s->tlen - 1 : row_start(s, at), row, (gx_u32)n))) return rc;
  memmove(&tab.c[at + 1], &tab.c[at], (size_t)(tab.rows - at) * sizeof tab.c[0]);
  memmove(&tab.rowh[at + 1], &tab.rowh[at], (size_t)(tab.rows - at) * 2);
  tab.rows++;
  tab.rowh[at] = 0;
  for (c = 0; c < tab.cols; c++) { plain_cell(&tab.c[at][c]); if (at > 0) { tab.c[at][c] = tab.c[at - 1][c]; tab.c[at][c].rs = 1; tab.c[at][c].cs = 1; } }
  /* inside a tall merged cell: it grows and the new cells under it are covered */
  for (r = 0; r < at; r++) for (c = 0; c < tab.cols; c++) {
    gx_dcell *x = &tab.c[r][c];
    if (x->cs && r + x->rs > at) { int j; x->rs++; for (j = c; j < c + x->cs && j < tab.cols; j++) tab.c[at][j].cs = 0; }
  }
  return gx_dtab_put(b, &tab);
}
int gx_dtab_delete_row(gx_deck *d, gx_box *b, int at) {
  gx_story *s; int rc, c, r; gx_u32 a, e;
  if ((rc = open_table(d, b, &tab, &s))) return rc;
  if (tab.rows < 2 || at < 0 || at >= tab.rows) return GX_E_LIMIT;
  for (r = 0; r <= at; r++) for (c = 0; c < tab.cols; c++) {
    gx_dcell *x = &tab.c[r][c];
    if (!x->cs || r + x->rs <= at) continue;
    if (r < at) x->rs--;
    else if (x->rs > 1) { tab.c[at + 1][c] = *x; tab.c[at + 1][c].rs--; }
  }
  a = row_start(s, at); e = row_start(s, at + 1);
  if (at == tab.rows - 1) { a--; e--; }                       /* the last row: its CR before goes, the final one stays */
  if ((rc = gx_story_delete(s, a, e - a))) return rc;
  memmove(&tab.c[at], &tab.c[at + 1], (size_t)(tab.rows - at - 1) * sizeof tab.c[0]);
  memmove(&tab.rowh[at], &tab.rowh[at + 1], (size_t)(tab.rows - at - 1) * 2);
  tab.rows--;
  return gx_dtab_put(b, &tab);
}
int gx_dtab_insert_col(gx_deck *d, gx_box *b, int at) {
  gx_story *s; int rc, r, c; gx_u8 t = 9; gx_u32 a, e;
  if ((rc = open_table(d, b, &tab, &s))) return rc;
  if (tab.cols >= GX_DT_COLS || at < 0 || at > tab.cols) return GX_E_LIMIT;
  for (r = tab.rows - 1; r >= 0; r--) {
    gx_dtab_text(s, r, at < tab.cols ? at : tab.cols - 1, &a, &e);
    if ((rc = gx_story_insert(s, at < tab.cols ? a : e, &t, 1))) return rc;
  }
  for (r = 0; r < tab.rows; r++) {
    memmove(&tab.c[r][at + 1], &tab.c[r][at], (size_t)(tab.cols - at) * sizeof(gx_dcell));
    plain_cell(&tab.c[r][at]);
    if (at > 0) { tab.c[r][at] = tab.c[r][at - 1]; tab.c[r][at].cs = 1; tab.c[r][at].rs = 1; }
  }
  memmove(&tab.colw[at + 1], &tab.colw[at], (size_t)(tab.cols - at) * 2);
  tab.colw[at] = tab.colw[at > 0 ? at - 1 : 1];
  tab.cols++;
  for (r = 0; r < tab.rows; r++) for (c = 0; c < at; c++) {
    gx_dcell *x = &tab.c[r][c];
    if (x->cs && c + x->cs > at) { int i; x->cs++; for (i = r; i < r + x->rs && i < tab.rows; i++) tab.c[i][at].cs = 0; }
  }
  return gx_dtab_put(b, &tab);
}
int gx_dtab_delete_col(gx_deck *d, gx_box *b, int at) {
  gx_story *s; int rc, r, c; gx_u32 a, e;
  if ((rc = open_table(d, b, &tab, &s))) return rc;
  if (tab.cols < 2 || at < 0 || at >= tab.cols) return GX_E_LIMIT;
  for (r = 0; r < tab.rows; r++) for (c = 0; c <= at; c++) {
    gx_dcell *x = &tab.c[r][c];
    if (!x->cs || c + x->cs <= at) continue;
    if (c < at) x->cs--;
    else if (x->cs > 1) { tab.c[r][at + 1] = *x; tab.c[r][at + 1].cs--; }
  }
  for (r = tab.rows - 1; r >= 0; r--) {
    gx_dtab_text(s, r, at, &a, &e);
    if (at < tab.cols - 1) e++; else a--;
    if ((rc = gx_story_delete(s, a, e - a))) return rc;
  }
  for (r = 0; r < tab.rows; r++) memmove(&tab.c[r][at], &tab.c[r][at + 1], (size_t)(tab.cols - at - 1) * sizeof(gx_dcell));
  memmove(&tab.colw[at], &tab.colw[at + 1], (size_t)(tab.cols - at - 1) * 2);
  tab.cols--;
  return gx_dtab_put(b, &tab);
}
int gx_dtab_merge(gx_deck *d, gx_box *b, int r0, int c0, int r1, int c1) {
  gx_story *s; int rc, r, c, grew = 1; gx_u32 a, e, a0, e0; static gx_u8 buf[200];
  if ((rc = open_table(d, b, &tab, &s))) return rc;
  if (r0 > r1) { r = r0; r0 = r1; r1 = r; }
  if (c0 > c1) { c = c0; c0 = c1; c1 = c; }
  if (r0 < 0 || c0 < 0 || r1 >= tab.rows || c1 >= tab.cols) return GX_E_FORMAT;
  while (grew) {                                            /* take in whole merged cells */
    grew = 0;
    for (r = 0; r < tab.rows; r++) for (c = 0; c < tab.cols; c++) {
      const gx_dcell *x = &tab.c[r][c]; int rr = r + x->rs - 1, cc = c + x->cs - 1;
      if (!x->cs || r > r1 || rr < r0 || c > c1 || cc < c0) continue;
      if (r < r0) { r0 = r; grew = 1; }
      if (c < c0) { c0 = c; grew = 1; }
      if (rr > r1) { r1 = rr; grew = 1; }
      if (cc > c1) { c1 = cc; grew = 1; }
    }
  }
  if (r0 == r1 && c0 == c1) return GX_E_FORMAT;
  for (r = r1; r >= r0; r--) for (c = c1; c >= c0; c--) {
    gx_u32 n;
    if (r == r0 && c == c0) continue;
    gx_dtab_text(s, r, c, &a, &e);
    if (e == a) continue;
    n = e - a < sizeof buf - 1 ? e - a : sizeof buf - 1;
    buf[0] = ' '; memcpy(buf + 1, s->text + a, n);
    if ((rc = gx_story_delete(s, a, e - a))) return rc;
    gx_dtab_text(s, r0, c0, &a0, &e0);
    if (e0 == a0) rc = gx_story_insert(s, e0, buf + 1, n); else rc = gx_story_insert(s, e0, buf, n + 1);
    if (rc) return rc;
  }
  for (r = r0; r <= r1; r++) for (c = c0; c <= c1; c++) { tab.c[r][c].cs = 0; tab.c[r][c].rs = 1; }
  tab.c[r0][c0].cs = (gx_u8)(c1 - c0 + 1); tab.c[r0][c0].rs = (gx_u8)(r1 - r0 + 1);
  return gx_dtab_put(b, &tab);
}
int gx_dtab_split(gx_deck *d, gx_box *b, int r, int c, int rows) {
  gx_story *s; int rc, i;
  if ((rc = open_table(d, b, &tab, &s))) return rc;
  if (r < 0 || c < 0 || r >= tab.rows || c >= tab.cols) return GX_E_FORMAT;
  anchor_of(&tab, &r, &c);
  { gx_dcell *x = &tab.c[r][c];
    if (!rows && x->cs > 1) {                                 /* a merged cell comes apart first */
      for (i = r; i < r + x->rs; i++) tab.c[i][c + 1].cs = 0;
      tab.c[r][c + 1] = *x; tab.c[r][c + 1].cs = (gx_u8)(x->cs - 1); x->cs = 1;
      return gx_dtab_put(b, &tab);
    }
    if (rows && x->rs > 1) {
      tab.c[r + 1][c] = *x; tab.c[r + 1][c].rs = (gx_u8)(x->rs - 1); x->rs = 1;
      return gx_dtab_put(b, &tab);
    }
  }
  /* a new column (row) through the table; every other cell stretches over it */
  if (rows) rc = gx_dtab_insert_row(d, b, r + tab.c[r][c].rs);
  else rc = gx_dtab_insert_col(d, b, c + tab.c[r][c].cs);
  if (rc) return rc;
  if ((rc = gx_dtab_get(d, b, &tab))) return rc;
  if (rows) {
    for (i = 0; i < tab.cols; ) {
      int ar = r, ac = i; anchor_of(&tab, &ar, &ac);
      if (ac != c) { gx_dcell *x = &tab.c[ar][ac]; int j; x->rs++; for (j = ac; j < ac + x->cs; j++) tab.c[r + 1][j].cs = 0; i = ac + x->cs; }
      else i = ac + tab.c[ar][ac].cs;
    }
    for (i = 0; i < tab.cols; i++) if (i >= c && i < c + tab.c[r][c].cs) { tab.c[r + 1][i].cs = 0; }
    tab.c[r + 1][c] = tab.c[r][c];
  } else {
    for (i = 0; i < tab.rows; ) {
      int ar = i, ac = c; anchor_of(&tab, &ar, &ac);
      if (ar != r) { gx_dcell *x = &tab.c[ar][ac]; int j; x->cs++; for (j = ar; j < ar + x->rs; j++) tab.c[j][c + 1].cs = 0; i = ar + x->rs; }
      else i = ar + tab.c[ar][ac].rs;
    }
    tab.c[r][c + 1] = tab.c[r][c];
    tab.colw[c] = (gx_u16)(tab.colw[c] / 2 + 1); tab.colw[c + 1] = tab.colw[c];
  }
  return gx_dtab_put(b, &tab);
}
void gx_dtab_distribute(gx_dtab *t, int rows, gx_u16 box_h) {
  int i;
  if (rows) for (i = 0; i < t->rows; i++) t->rowh[i] = (gx_u16)(box_h / t->rows);
  else for (i = 0; i < t->cols; i++) t->colw[i] = 1000;
}
void gx_dtab_look(const gx_dtab *t, int r, int c, gx_u8 *fill, int *bold) {
  /* header, band and body fills: palette places, 255 none */
  static const gx_u8 look[GX_DT_NSTYLES][3] = { { 255, 255, 255 }, { 255, 1, 255 }, { 2, 6, 255 }, { 0, 3, 255 }, { 3, 5, 7 } };
  const gx_u8 *k = look[t->style < GX_DT_NSTYLES ? t->style : 0];
  int head = (t->opts & GTO_HEADER) && r == 0, total = (t->opts & GTO_TOTAL) && r == t->rows - 1;
  int br = r - ((t->opts & GTO_HEADER) ? 1 : 0);
  *bold = head || total || ((t->opts & GTO_FIRSTCOL) && c == 0) || ((t->opts & GTO_LASTCOL) && c == t->cols - 1);
  *fill = k[2];
  if (((t->opts & GTO_BANDROWS) && !head && !(br & 1)) || ((t->opts & GTO_BANDCOLS) && !head && !(c & 1))) *fill = k[1] == 1 ? 7 : k[1];
  if (head) *fill = k[0];
  if (t->c[r][c].fill != 255) *fill = t->c[r][c].fill;
}
