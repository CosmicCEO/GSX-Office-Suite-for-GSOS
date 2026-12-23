/* Rewriting cell references when cells move, and adding highlight rules: the parts of sheet editing that gsx_grid.c calls. */
#include "gsx_ref.h"
#include <string.h>

/* one end of a reference under insert/delete; -1 = deleted or pushed off. end: this is the far end of a range */
long shifted(long x, const Ed *d, int end, long limit) {
  long at = (long)d->at;
  if (d->n < 0 && x >= at && x < at - d->n) return end ? at - 1 : -1;
  if (x >= at) x += d->n;
  if (x >= limit) return end ? limit - 1 : -1;
  return x;
}
static void rd_ref(gx_rbuf *r, Ref *f) { f->col = gx_rb_u16(r); f->row = gx_rb_u16(r); f->fl = gx_rb_u8(r); }
static void wr_ref(gx_wbuf *w, const Ref *f) { gx_wb_u16(w, (gx_u16)f->col); gx_wb_u16(w, (gx_u16)f->row); gx_wb_u8(w, f->fl); }

/* returns 0 if the reference (or range a..b) no longer exists */
int adjust(const Ed *d, int sheet, Ref *a, Ref *b) {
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

/* Rewrites the token stream of one formula in place (it can only stay the same size or shrink). */
int rewrite(gx_gcell *c, const Ed *d) {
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
      if (d->map || d->was || adjust(d, sheet, &a, t == T_RANGE ? &b : NULL)) { gx_wb_u8(&w, t); wr_ref(&w, &a); if (t == T_RANGE) wr_ref(&w, &b); }
      else { w.len = mark; gx_wb_u8(&w, T_ERR); gx_wb_u8(&w, GE_REF); }
      continue;
    }
    gx_wb_u8(&w, t);
    switch (t) {
      case T_NUM: for (k = 0; k < 8; k++) gx_wb_u8(&w, gx_rb_u8(&r)); break;
      case T_STR: gx_wb_vu(&w, gx_rb_vu(&r)); break;
      case T_NAME: if (gx_rb_pstr(&r, name, 200)) { gx_wb_free(&w); return GX_E_FORMAT; } gx_wb_pstr(&w, d->was && !ci_cmp(name, d->was) ? d->now : name); break;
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

int gx_rules_add(gx_rules *l, const gx_crule *rule) {
  gx_crule *np, copy = *rule;                            /* rule may point into the list being grown */
  if (l->n >= GX_MAX_RULES) return GX_E_LIMIT;
  np = (gx_crule *)gx_realloc(l->v, (l->n + 1) * (gx_u32)sizeof(gx_crule)); if (!np) return GX_E_NOMEM;
  l->v = np; l->v[l->n++] = copy;
  return GX_OK;
}
