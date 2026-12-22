/* Sheet editing: insert and delete rows or columns, copy, restyle. References in formulas follow the cells. */
#include "gsx_grid_int.h"
#include <string.h>

/* How one rewrite treats references. shift: insert/delete at `at` on sheet `target`. Otherwise: move relative refs. */
typedef struct { int shift, columns, target, own; gx_u32 at; long n, drow, dcol; } Ed;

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
    if (t == T_SHEET) { sheet = gx_rb_u8(&r); gx_wb_u8(&w, T_SHEET); gx_wb_u8(&w, (gx_u8)sheet); t = gx_rb_u8(&r); }
    if (t == T_REF || t == T_RANGE) {
      rd_ref(&r, &a); if (t == T_RANGE) rd_ref(&r, &b);
      if (adjust(d, sheet, &a, t == T_RANGE ? &b : NULL)) { gx_wb_u8(&w, t); wr_ref(&w, &a); if (t == T_RANGE) wr_ref(&w, &b); }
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
  if (what == GX_XF_FACE) on = !first || (g->xfs[first->xf].face & value) != value;    /* all on, or all off */
  for (r = r1; r <= r2; r++) for (c = c1; c <= c2; c++) {
    gx_gcell *x = gx_sheet_touch(sh, r, c); gx_xf xf; int id;
    if (!x) return GX_E_LIMIT;
    xf = g->xfs[x->xf];
    if (what == GX_XF_FACE) xf.face = (gx_u8)(on ? (xf.face | value) : (xf.face & ~value));
    else if (what == GX_XF_HALIGN) xf.halign = (gx_u8)value;
    else if (what == GX_XF_FONT) xf.font = (gx_u8)value;
    else if (what == GX_XF_SIZE) xf.size8 = (gx_u16)value;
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
