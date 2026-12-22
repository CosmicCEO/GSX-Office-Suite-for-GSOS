/* Sheet editing: insert and delete rows or columns, copy, restyle. References in formulas follow the cells. */
#include "gsx_grid_int.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <ctype.h>

/* How one rewrite treats references. shift: insert/delete at `at` on sheet `target`. Otherwise: move relative refs. */
typedef struct { int shift, columns, target, own; gx_u32 at; long n, drow, dcol; const int *map; int band; long lo, hi; } Ed;   /* band: only cells whose other coordinate is in lo..hi move */
typedef Ed EdBand;   /* map: new place of each sheet, -1 = gone */

/* one end of a reference under insert/delete; -1 = deleted or pushed off. end: this is the far end of a range */
static long shifted(long x, const Ed *d, int end, long limit) {
  long at = (long)d->at;
  if (d->n < 0 && x >= at && x < at - d->n) return end ? at - 1 : -1;
  if (x >= at) x += d->n;
  if (x >= limit) return end ? limit - 1 : -1;
  return x;
}
typedef struct { long col, row; gx_u8 fl; } Ref;
static void rd_ref(gx_rbuf *r, Ref *f) { f->col = gx_rb_u16(r); f->row = gx_rb_u16(r); f->fl = gx_rb_u8(r); }
static void wr_ref(gx_wbuf *w, const Ref *f) { gx_wb_u16(w, (gx_u16)f->col); gx_wb_u16(w, (gx_u16)f->row); gx_wb_u8(w, f->fl); }

/* returns 0 if the reference (or range a..b) no longer exists */
static int adjust(const Ed *d, int sheet, Ref *a, Ref *b) {
  if (d->shift) {
    long lo, hi, limit = d->columns ? (long)GX_MAX_COLS : (long)GX_MAX_ROWS;
    if (sheet != d->target) return 1;
    if (d->band) {                                       /* a range moves only if it lies wholly in the band */
      long p = d->columns ? a->row : a->col, q = b ? (d->columns ? b->row : b->col) : p;
      if (p < d->lo || q > d->hi) return 1;
    }
    lo = d->columns ? a->col : a->row;
    if (b) {
      hi = d->columns ? b->col : b->row;
      if (d->n < 0 && lo >= (long)d->at && hi < (long)d->at - d->n) return 0;
      if (d->n < 0 && lo >= (long)d->at && lo < (long)d->at - d->n) lo = (long)d->at; else lo = shifted(lo, d, 0, limit);
      hi = shifted(hi, d, 1, limit);
      if (lo < 0 || hi < lo) return 0;
      if (d->columns) b->col = hi; else b->row = hi;
    } else { lo = shifted(lo, d, 0, limit); if (lo < 0) return 0; }
    if (d->columns) a->col = lo; else a->row = lo;
  } else {
    Ref *f = a; int i;
    for (i = 0; i < (b ? 2 : 1); i++, f = b) {
      if (!(f->fl & 1)) f->col += d->dcol;
      if (!(f->fl & 2)) f->row += d->drow;
      if (f->col < 0 || f->col >= (long)GX_MAX_COLS || f->row < 0 || f->row >= (long)GX_MAX_ROWS) return 0;
    }
  }
  return 1;
}

/* Static scratch: the default ORCA stack is 4 KB and recalculation recurses below these. */
static char name[256];
static gx_u16 neww[GX_MAX_COLS];

/* Rewrites the token stream of one formula in place (it can only stay the same size or shrink). */
static int rewrite(gx_gcell *c, const Ed *d) {
  gx_rbuf r; gx_wbuf w;
  gx_wb_init(&w); gx_rb_init(&r, c->tok, c->ntok);
  while (!gx_rb_eof(&r) && !r.err) {
    gx_u8 t = gx_rb_u8(&r); int sheet = d->own, k; gx_u32 mark = w.len; Ref a, b;
    if (t == T_SHEET) {
      int to; sheet = gx_rb_u8(&r); to = d->map ? d->map[sheet] : sheet; t = gx_rb_u8(&r);
      if (to < 0) {                                             /* the sheet it names was deleted */
        rd_ref(&r, &a); if (t == T_RANGE) rd_ref(&r, &b);
        gx_wb_u8(&w, T_ERR); gx_wb_u8(&w, GE_REF); continue;
      }
      gx_wb_u8(&w, T_SHEET); gx_wb_u8(&w, (gx_u8)to);
    }
    if (t == T_REF || t == T_RANGE) {
      rd_ref(&r, &a); if (t == T_RANGE) rd_ref(&r, &b);
      if (d->map || adjust(d, sheet, &a, t == T_RANGE ? &b : NULL)) { gx_wb_u8(&w, t); wr_ref(&w, &a); if (t == T_RANGE) wr_ref(&w, &b); }
      else { w.len = mark; gx_wb_u8(&w, T_ERR); gx_wb_u8(&w, GE_REF); }
      continue;
    }
    gx_wb_u8(&w, t);
    switch (t) {
      case T_NUM: for (k = 0; k < 8; k++) gx_wb_u8(&w, gx_rb_u8(&r)); break;
      case T_STR: gx_wb_vu(&w, gx_rb_vu(&r)); break;
      case T_BOOL: case T_ERR: gx_wb_u8(&w, gx_rb_u8(&r)); break;
      case T_FUNC: gx_wb_u16(&w, gx_rb_u16(&r)); gx_wb_u8(&w, gx_rb_u8(&r)); break;
      case T_FUNCN:
        if (gx_rb_pstr(&r, name, 200)) { gx_wb_free(&w); return GX_E_FORMAT; }
        gx_wb_pstr(&w, name); gx_wb_u8(&w, gx_rb_u8(&r)); break;
      default: break;
    }
  }
  if (r.err || w.err) { gx_wb_free(&w); return GX_E_NOMEM; }
  gx_free(c->tok); c->tok = w.p; c->ntok = w.len;    /* take ownership */
  return GX_OK;
}

void gx_grid_move_refs(gx_grid *g, gx_gcell *c, long drow, long dcol) {
  Ed d;
  (void)g;
  if (!c || c->type != GC_FORMULA) return;
  memset(&d, 0, sizeof d); d.drow = drow; d.dcol = dcol;
  rewrite(c, &d);
}

/* Deletes (to < 0) or moves a sheet, rewriting every reference that names a sheet. */
static int reorder(gx_grid *g, gx_u32 from, long to) {
  static int map[256]; Ed d; gx_u32 s, i, k; gx_sheet *sh;
  if (from >= g->nsheets || to >= (long)g->nsheets || (to < 0 && g->nsheets < 2)) return GX_E_LIMIT;
  for (s = 0; s < 256; s++) {
    k = s;
    if (s == from) { map[s] = to < 0 ? -1 : (int)to; continue; }
    if (s > from) k--;
    if (to >= 0 && k >= (gx_u32)to) k++;
    map[s] = (int)k;
  }
  memset(&d, 0, sizeof d); d.map = map;
  for (s = 0; s < g->nsheets; s++) for (i = 0; i < g->sheets[s]->ncells; i++) {
    gx_gcell *c = &g->sheets[s]->cells[i];
    if (c->type == GC_FORMULA && s != from) { d.own = (int)s; if (rewrite(c, &d)) return GX_E_NOMEM; }
    else if (c->type == GC_FORMULA && to >= 0) { d.own = (int)s; if (rewrite(c, &d)) return GX_E_NOMEM; }
  }
  sh = g->sheets[from];
  memmove(g->sheets + from, g->sheets + from + 1, (g->nsheets - from - 1) * sizeof g->sheets[0]);
  if (to < 0) { g->nsheets--; gx_sheet_free(sh); }
  else { memmove(g->sheets + to + 1, g->sheets + to, (g->nsheets - 1 - (gx_u32)to) * sizeof g->sheets[0]); g->sheets[to] = sh; }
  return gx_grid_recalc(g);
}
int gx_grid_delete_sheet(gx_grid *g, gx_u32 index) { return reorder(g, index, -1L); }
int gx_grid_move_sheet(gx_grid *g, gx_u32 from, gx_u32 to) { return reorder(g, from, (long)to); }
int gx_grid_rename_sheet(gx_grid *g, gx_u32 index, const char *name) {
  gx_u32 i; size_t n = strlen(name);
  if (index >= g->nsheets || !n || n > 31 || strpbrk(name, "!'[]:*?/\\")) return GX_E_FORMAT;
  for (i = 0; i < g->nsheets; i++) {
    const char *a = g->sheets[i]->name, *b = name;
    while (*a && toupper((unsigned char)*a) == toupper((unsigned char)*b)) a++, b++;
    if (i != index && !*a && !*b) return GX_E_FORMAT;
  }
  strcpy(g->sheets[index]->name, name);
  return GX_OK;
}

int gx_grid_shift(gx_grid *g, gx_sheet *sh, int columns, gx_u32 at, long n) {
  Ed d; gx_u32 s, i, keep = 0; long limit = columns ? (long)GX_MAX_COLS : (long)GX_MAX_ROWS;
  if (!n || at >= (gx_u32)limit || n >= limit || -n >= limit) return GX_E_LIMIT;
  memset(&d, 0, sizeof d); d.shift = 1; d.columns = columns; d.at = at; d.n = n; d.target = -1;
  for (s = 0; s < g->nsheets; s++) if (g->sheets[s] == sh) d.target = (int)s;
  if (d.target < 0) return GX_E_FORMAT;
  if (n > 0) for (i = 0; i < sh->ncells; i++) {        /* refuse rather than push data off the sheet */
    long x = columns ? (long)sh->cells[i].col : (long)sh->cells[i].row;
    if (x >= (long)at && x + n >= limit) return GX_E_LIMIT;
  }
  for (s = 0; s < g->nsheets; s++) for (i = 0; i < g->sheets[s]->ncells; i++) {
    gx_gcell *c = &g->sheets[s]->cells[i];
    if (c->type == GC_FORMULA) { d.own = (int)s; if (rewrite(c, &d)) return GX_E_NOMEM; }
  }
  for (i = 0; i < sh->ncells; i++) {                   /* positions stay sorted: the move is monotonic */
    gx_gcell c = sh->cells[i];
    long x = shifted(columns ? (long)c.col : (long)c.row, &d, 0, limit);
    if (x < 0) { gx_free(c.tok); continue; }
    if (columns) c.col = (gx_u16)x; else c.row = (gx_u32)x;
    sh->cells[keep++] = c;
  }
  sh->ncells = keep;
  if (columns) {
    memset(neww, 0, sizeof neww);
    for (i = 0; i < GX_MAX_COLS; i++) { long x = shifted((long)i, &d, 0, limit); if (x >= 0) neww[x] = sh->colw[i]; }
    memcpy(sh->colw, neww, sizeof neww);
  } else if (at < sh->nrowh) {
    if (n > 0) {
      gx_u32 nn = sh->nrowh + (gx_u32)n; gx_u16 *np = (gx_u16 *)gx_realloc(sh->rowh, nn * 2u);
      if (!np) return GX_E_NOMEM;
      sh->rowh = np; memmove(np + at + n, np + at, (sh->nrowh - at) * 2u); memset(np + at, 0, (size_t)n * 2u); sh->nrowh = nn;
    } else {
      gx_u32 cut = (gx_u32)(-n); if (cut > sh->nrowh - at) cut = sh->nrowh - at;
      memmove(sh->rowh + at, sh->rowh + at + cut, (sh->nrowh - at - cut) * 2u); sh->nrowh -= cut;
    }
  }
  for (i = 0, keep = 0; i < sh->nmerges; i++) {
    gx_merge m = sh->merges[i]; Ref a, b;
    a.row = m.r1; a.col = m.c1; a.fl = 0; b.row = m.r2; b.col = m.c2; b.fl = 0;
    if (!adjust(&d, d.target, &a, &b)) continue;
    m.r1 = (gx_u32)a.row; m.c1 = (gx_u16)a.col; m.r2 = (gx_u32)b.row; m.c2 = (gx_u16)b.col;
    sh->merges[keep++] = m;
  }
  sh->nmerges = keep;
  return gx_grid_recalc(g);
}

int gx_grid_copy_cell(gx_grid *g, gx_sheet *sh, gx_u32 sr, gx_u16 sc, gx_u32 dr, gx_u16 dc) {
  gx_gcell *from = gx_sheet_cell(sh, sr, sc), *to, copy; gx_u8 *tok = NULL;
  if (sr == dr && sc == dc) return GX_OK;
  if (!from) return gx_sheet_clear(sh, dr, dc);
  copy = *from;                                        /* touch below may move the cell array */
  if (copy.ntok) { tok = (gx_u8 *)gx_alloc(copy.ntok); if (!tok) return GX_E_NOMEM; memcpy(tok, copy.tok, (size_t)copy.ntok); }
  to = gx_sheet_touch(sh, dr, dc);
  if (!to) { gx_free(tok); return GX_E_LIMIT; }
  gx_free(to->tok);
  *to = copy; to->row = dr; to->col = dc; to->tok = tok;
  gx_grid_move_refs(g, to, (long)dr - (long)sr, (long)dc - (long)sc);
  return GX_OK;
}

int gx_grid_restyle(gx_grid *g, gx_sheet *sh, gx_u32 r1, gx_u16 c1, gx_u32 r2, gx_u16 c2, int what, gx_u32 value) {
  gx_u32 r; gx_u16 c; gx_gcell *first = gx_sheet_cell(sh, r1, c1); int on = 1;
  if (what == GX_XF_WRAP) on = !first || !(g->xfs[first->xf].valign & GX_WRAP);
  if (what == GX_XF_FACE) on = !first || (g->xfs[first->xf].face & value) != value;    /* all on, or all off */
  for (r = r1; r <= r2; r++) for (c = c1; c <= c2; c++) {
    gx_gcell *x = gx_sheet_touch(sh, r, c); gx_xf xf; int id;
    if (!x) return GX_E_LIMIT;
    xf = g->xfs[x->xf];
    if (what == GX_XF_FACE) xf.face = (gx_u8)(on ? (xf.face | value) : (xf.face & ~value));
    else if (what == GX_XF_HALIGN) xf.halign = (gx_u8)value;
    else if (what == GX_XF_FONT) xf.font = (gx_u8)value;
    else if (what == GX_XF_SIZE) xf.size8 = (gx_u16)value;
    else if (what == GX_XF_WRAP) xf.valign = (gx_u8)(on ? (xf.valign | GX_WRAP) : (xf.valign & ~GX_WRAP));
    else if (what == GX_XF_INDENT) {
      int lv = (int)((xf.valign & GX_INDENT_MASK) >> GX_INDENT_SHIFT) + (value ? 1 : -1);
      lv = lv < 0 ? 0 : lv > 7 ? 7 : lv;
      xf.valign = (gx_u8)((xf.valign & ~GX_INDENT_MASK) | (lv << GX_INDENT_SHIFT));
    } else if (what == GX_XF_FG) xf.fg = (gx_u8)value;
    else if (what == GX_XF_BG) xf.bg = (gx_u8)value;
    else if (what == GX_XF_BORDERS) xf.borders = (gx_u8)value;
    else xf.numfmt = value;
    id = gx_grid_xf_add(g, &xf);
    if (id < 0) return GX_E_NOMEM;
    x->xf = (gx_u32)id;
  }
  return GX_OK;
}

void gx_numfmt_decimals(const char *code, int delta, char *out, size_t cap) {
  size_t n, i, last = 0; int has = 0;
  if (!strcmp(code, "General")) code = "0";
  n = strlen(code);
  if (n + 3 > cap) { if (cap) out[0] = 0; return; }
  strcpy(out, code);
  for (i = 0; i < n; i++) if (out[i] == '0' || out[i] == '#') { last = i; has = 1; }
  if (!has) return;
  if (delta > 0) {
    if (memchr(out, '.', n)) { memmove(out + last + 2, out + last + 1, n - last); out[last + 1] = '0'; }
    else { memmove(out + last + 3, out + last + 1, n - last); out[last + 1] = '.'; out[last + 2] = '0'; }
  } else if (memchr(out, '.', n) && out[last] == '0') {
    size_t cut = (last && out[last - 1] == '.') ? 2 : 1;
    memmove(out + last + 1 - cut, out + last + 1, n - last);
  }
}

/* Case-blind replace in what each cell was typed as. A result that is no longer a valid formula stays as it was. */
static char was[512], now[512];
long gx_grid_replace(gx_grid *g, gx_sheet *sh, const char *what, const char *with) {
  gx_u32 i; long count = 0; size_t n = strlen(what), m = strlen(with);
  if (!n) return 0;
  for (i = 0; i < sh->ncells; i++) {
    gx_gcell *c = &sh->cells[i]; const char *p; size_t k, len = 0; int hit = 0, ep;
    gx_u32 row = c->row; gx_u16 col = c->col;
    if (c->type == GC_STR) { if (strlen(gx_grid_str(g, c->str)) >= sizeof was) continue; strcpy(was, gx_grid_str(g, c->str)); }
    else if (c->type == GC_NUM) sprintf(was, "%.15g", c->num);
    else if (c->type == GC_FORMULA) {
      gx_wbuf w; gx_wb_init(&w);
      if (gx_grid_formula_text(g, c, &w) || w.err || w.len >= sizeof was - 1) { gx_wb_free(&w); continue; }
      was[0] = '='; memcpy(was + 1, w.p, (size_t)w.len); was[w.len + 1] = 0; gx_wb_free(&w);
    } else continue;
    for (p = was; *p;) {
      for (k = 0; k < n && toupper((unsigned char)p[k]) == toupper((unsigned char)what[k]); k++) ;
      if (k == n && len + m < sizeof now - 1) { memcpy(now + len, with, m); len += m; p += n; hit = 1; }
      else if (len < sizeof now - 1) now[len++] = *p++;
      else break;
    }
    if (!hit || *p) continue;
    now[len] = 0;
    if (c->type == GC_FORMULA) { if (now[0] != '=' || !now[1] || gx_grid_set_formula(g, sh, row, col, now + 1, &ep)) continue; }
    else if (c->type == GC_STR) { if (gx_grid_set_string(g, sh, row, col, now)) continue; }
    else if (gx_grid_set_input(g, sh, row, col, now)) continue;
    count++;
    if (!len) i--;                                      /* the cell went away: the next one took its place */
  }
  return count;
}

gx_merge *gx_sheet_merge_at(const gx_sheet *sh, gx_u32 row, gx_u16 col) {
  gx_u32 i;
  for (i = 0; i < sh->nmerges; i++) {
    gx_merge *m = &sh->merges[i];
    if (row >= m->r1 && row <= m->r2 && col >= m->c1 && col <= m->c2) return m;
  }
  return NULL;
}

int gx_grid_unmerge(gx_sheet *sh, gx_u32 r1, gx_u16 c1, gx_u32 r2, gx_u16 c2) {
  gx_u32 i, keep = 0; int n = 0;
  for (i = 0; i < sh->nmerges; i++) {
    gx_merge m = sh->merges[i];
    if (r2 < m.r1 || r1 > m.r2 || c2 < m.c1 || c1 > m.c2) sh->merges[keep++] = m; else n++;
  }
  sh->nmerges = keep;
  return n;
}

static int by_place(const void *a, const void *b) {
  const gx_gcell *x = (const gx_gcell *)a, *y = (const gx_gcell *)b;
  if (x->row != y->row) return x->row < y->row ? -1 : 1;
  return x->col < y->col ? -1 : x->col > y->col;
}

int gx_grid_shift_cells(gx_grid *g, gx_sheet *sh, gx_u32 r1, gx_u16 c1, gx_u32 r2, gx_u16 c2, int down, int insert) {
  Ed d; gx_u32 s, i, keep = 0; long limit = down ? (long)GX_MAX_ROWS : (long)GX_MAX_COLS, n;
  if (r2 < r1 || c2 < c1) return GX_E_FORMAT;
  memset(&d, 0, sizeof d); d.shift = 1; d.band = 1; d.columns = !down; d.target = -1;
  d.at = down ? r1 : c1; n = down ? (long)(r2 - r1) + 1 : (long)(c2 - c1) + 1; d.n = insert ? n : -n;
  d.lo = down ? (long)c1 : (long)r1; d.hi = down ? (long)c2 : (long)r2;
  for (s = 0; s < g->nsheets; s++) if (g->sheets[s] == sh) d.target = (int)s;
  if (d.target < 0) return GX_E_FORMAT;
  for (i = 0; i < sh->nmerges; i++) {                  /* a merged block cannot be torn apart */
    const gx_merge *m = &sh->merges[i];
    long a = down ? (long)m->c1 : (long)m->r1, b = down ? (long)m->c2 : (long)m->r2, end = down ? (long)m->r2 : (long)m->c2;
    if (b >= d.lo && a <= d.hi && end >= (long)d.at && (a < d.lo || b > d.hi)) return GX_E_FORMAT;
  }
  if (insert) for (i = 0; i < sh->ncells; i++) {
    long p = down ? (long)sh->cells[i].col : (long)sh->cells[i].row, x = down ? (long)sh->cells[i].row : (long)sh->cells[i].col;
    if (p >= d.lo && p <= d.hi && x >= (long)d.at && x + n >= limit) return GX_E_LIMIT;
  }
  for (s = 0; s < g->nsheets; s++) for (i = 0; i < g->sheets[s]->ncells; i++) {
    gx_gcell *c = &g->sheets[s]->cells[i];
    if (c->type == GC_FORMULA) { d.own = (int)s; if (rewrite(c, &d)) return GX_E_NOMEM; }
  }
  for (i = 0; i < sh->ncells; i++) {
    gx_gcell c = sh->cells[i];
    long p = down ? (long)c.col : (long)c.row;
    if (p >= d.lo && p <= d.hi) {
      long x = shifted(down ? (long)c.row : (long)c.col, &d, 0, limit);
      if (x < 0) { gx_free(c.tok); continue; }
      if (down) c.row = (gx_u32)x; else c.col = (gx_u16)x;
    }
    sh->cells[keep++] = c;
  }
  sh->ncells = keep;
  if (keep) qsort(sh->cells, keep, sizeof sh->cells[0], by_place);
  for (i = 0, keep = 0; i < sh->nmerges; i++) {
    gx_merge m = sh->merges[i]; Ref a, b;
    a.row = m.r1; a.col = m.c1; a.fl = 0; b.row = m.r2; b.col = m.c2; b.fl = 0;
    if (!adjust(&d, d.target, &a, &b)) continue;
    m.r1 = (gx_u32)a.row; m.c1 = (gx_u16)a.col; m.r2 = (gx_u32)b.row; m.c2 = (gx_u16)b.col;
    sh->merges[keep++] = m;
  }
  sh->nmerges = keep;
  return gx_grid_recalc(g);
}

int gx_grid_fill_series(gx_grid *g, gx_sheet *sh, gx_u32 r1, gx_u16 c1, gx_u32 r2, gx_u16 c2, int down) {
  gx_u32 line, nlines = down ? (gx_u32)(c2 - c1) + 1 : r2 - r1 + 1, len = down ? r2 - r1 + 1 : (gx_u32)(c2 - c1) + 1, k; int done = 0;
  for (line = 0; line < nlines; line++) {
    gx_u32 r0 = down ? r1 : r1 + line; gx_u16 k0 = down ? (gx_u16)(c1 + line) : c1;
    gx_gcell *a = gx_sheet_cell(sh, r0, k0), *b; double first, step = 1; gx_u32 xf, from = 1;
    if (!a || a->type != GC_NUM) continue;
    first = a->num; xf = a->xf;
    b = len > 1 ? gx_sheet_cell(sh, down ? r0 + 1 : r0, down ? k0 : (gx_u16)(k0 + 1)) : NULL;
    if (b && b->type == GC_NUM) { step = b->num - first; from = 2; }
    for (k = from; k < len; k++) {
      gx_u32 r = down ? r0 + k : r0; gx_u16 c = down ? k0 : (gx_u16)(k0 + k); gx_gcell *x;
      if (gx_grid_set_number(g, sh, r, c, first + step * (double)k)) return GX_E_LIMIT;
      if ((x = gx_sheet_cell(sh, r, c)) != NULL) x->xf = xf;
      done = 1;
    }
  }
  return done ? gx_grid_recalc(g) : GX_E_FORMAT;
}
