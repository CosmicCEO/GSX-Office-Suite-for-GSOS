/* Sections (page setup, columns, headers and footers) and pagination. */
#include "gsx_doc.h"
#include <stdio.h>
#include <string.h>

#define SECT_PROP 47u

void gx_sect_encode(const gx_sect *s, gx_wbuf *w) {
  gx_wb_u16(w, s->pagew); gx_wb_u16(w, s->pageh); gx_wb_u16(w, s->mt); gx_wb_u16(w, s->mb); gx_wb_u16(w, s->ml); gx_wb_u16(w, s->mr);
  gx_wb_u8(w, s->columns); gx_wb_u16(w, s->gap); gx_wb_u32(w, s->header_oid); gx_wb_u32(w, s->footer_oid); gx_wb_u8(w, s->flags);
  gx_wb_u32(w, s->first_header); gx_wb_u32(w, s->first_footer); gx_wb_u32(w, s->even_header); gx_wb_u32(w, s->even_footer);
  gx_wb_u16(w, s->head_top); gx_wb_u16(w, s->foot_bottom); gx_wb_u8(w, s->num_format); gx_wb_u16(w, s->num_start);
  gx_wb_u8(w, s->border);
}

int gx_sect_decode(const gx_u8 *p, gx_u32 n, gx_sect *s) {
  gx_rbuf r; memset(s, 0, sizeof *s); gx_rb_init(&r, p, n);
  s->pagew = gx_rb_u16(&r); s->pageh = gx_rb_u16(&r); s->mt = gx_rb_u16(&r); s->mb = gx_rb_u16(&r); s->ml = gx_rb_u16(&r); s->mr = gx_rb_u16(&r);
  s->columns = gx_rb_u8(&r); s->gap = gx_rb_u16(&r); s->header_oid = gx_rb_u32(&r); s->footer_oid = gx_rb_u32(&r); s->flags = gx_rb_u8(&r);
  if (r.err) return GX_E_FORMAT;
  if (n >= SECT_PROP) {                                  /* absent in files from 0.6 and before */
    s->first_header = gx_rb_u32(&r); s->first_footer = gx_rb_u32(&r); s->even_header = gx_rb_u32(&r); s->even_footer = gx_rb_u32(&r);
    s->head_top = gx_rb_u16(&r); s->foot_bottom = gx_rb_u16(&r); s->num_format = gx_rb_u8(&r); s->num_start = gx_rb_u16(&r);
    if (n > SECT_PROP) s->border = gx_rb_u8(&r);          /* absent in files from 0.7.1 and before */
  }
  s->present = 1; return r.err ? GX_E_FORMAT : GX_OK;
}

static int par_sect(const gx_story *b, gx_u32 p, gx_sect *out) {
  gx_u32 n; const gx_u8 *v; const gx_props *pr = &b->pars[p].props;
  if (!pr->len) return 0;
  v = gx_props_get(pr, GP_SECT, &n);
  return p > 0 && v && !gx_sect_decode(v, n, out);
}

gx_u32 gx_sect_of_par(const gx_wdoc *d, gx_u32 par) {
  gx_u32 p, k = 0; gx_sect x; const gx_par *q = d->body->pars;
  unsigned n = (unsigned)(par < d->body->npars ? par : d->body->npars - 1);   /* runs on every edit: walk, call only for props */
  for (p = 1; n; n--, p++) if ((++q)->props.len && par_sect(d->body, p, &x)) k++;
  return k;
}
gx_u32 gx_sect_count(const gx_wdoc *d) { return gx_sect_of_par(d, d->body->npars - 1) + 1; }

static long sect_par(const gx_wdoc *d, gx_u32 index) {      /* paragraph holding section index (>0) */
  gx_u32 p, k = 0; gx_sect x;
  for (p = 1; p < d->body->npars; p++) if (par_sect(d->body, p, &x) && ++k == index) return (long)p;
  return -1;
}

int gx_sect_get(const gx_wdoc *d, gx_u32 index, gx_sect *out) {
  long p;
  if (!index) { *out = d->sect; return GX_OK; }
  p = sect_par(d, index);
  if (p < 0 || !par_sect(d->body, (gx_u32)p, out)) { *out = d->sect; return GX_E_FORMAT; }
  return GX_OK;
}

static int put_prop(gx_wdoc *d, gx_u32 par, const gx_sect *s) {
  gx_wbuf w; int rc;
  gx_wb_init(&w); gx_sect_encode(s, &w);
  rc = w.err ? w.err : gx_props_set(&d->body->pars[par].props, GP_SECT, w.p, w.len);
  gx_wb_free(&w); return rc;
}

int gx_sect_put(gx_wdoc *d, gx_u32 index, const gx_sect *s) {
  long p;
  if (!index) { d->sect = *s; d->sect.present = 1; return GX_OK; }
  p = sect_par(d, index);
  return p < 0 ? GX_E_FORMAT : put_prop(d, (gx_u32)p, s);
}

int gx_page_change(gx_wdoc *d, gx_pageundo *u, gx_u32 sect, const gx_sect *s) {
  gx_pagestep step; int rc;
  step.sect = sect; step.mark = d->body->edits; gx_sect_get(d, sect, &step.s);
  if ((rc = gx_sect_put(d, sect, s))) return rc;
  if (u->n[0] == GX_PAGE_UNDO) memmove(&u->e[0][0], &u->e[0][1], (GX_PAGE_UNDO - 1) * sizeof(gx_pagestep)), u->n[0]--;
  u->e[0][u->n[0]++] = step; u->n[1] = 0;
  return GX_OK;
}
int gx_page_undo(gx_wdoc *d, gx_pageundo *u, int redo) {
  gx_pagestep now, *top;
  if (!u->n[redo]) return 0;
  top = &u->e[redo][u->n[redo] - 1];
  if (top->mark != d->body->edits) return 0;
  now.sect = top->sect; now.mark = top->mark; gx_sect_get(d, top->sect, &now.s);
  if (gx_sect_put(d, top->sect, &top->s)) return 0;
  u->n[redo]--; u->e[!redo][u->n[!redo]++] = now;
  return 1;
}

int gx_sect_break(gx_wdoc *d, gx_u32 off) {
  gx_sect s; gx_u32 p, start; int rc; gx_u8 cr = GM_CR;
  if (off > d->body->tlen - 1) off = d->body->tlen - 1;
  p = gx_story_par_index(d->body, off, &start);
  gx_sect_get(d, gx_sect_of_par(d, p), &s);
  if ((rc = gx_story_insert(d->body, off, &cr, 1))) return rc;
  p = gx_story_par_index(d->body, off + 1, &start);
  s.header_oid = s.footer_oid = s.first_header = s.first_footer = s.even_header = s.even_footer = 0;   /* linked */
  s.num_start = 0; s.present = 1;
  return put_prop(d, p, &s);
}

gx_u16 gx_sect_colwidth(const gx_sect *s) {
  gx_u32 cols = s->columns ? s->columns : 1u, used = (gx_u32)s->ml + s->mr + (cols - 1) * (gx_u32)s->gap, w;
  w = s->pagew > used ? (s->pagew - used) / cols : 0;
  return (gx_u16)(w < 16 ? 16 : w);
}

static gx_u32 *slot(gx_sect *s, int footer, int variant) {
  if (variant == GH_FIRST) return footer ? &s->first_footer : &s->first_header;
  if (variant == GH_EVEN) return footer ? &s->even_footer : &s->even_header;
  return footer ? &s->footer_oid : &s->header_oid;
}

gx_u32 gx_sect_story(const gx_wdoc *d, gx_u32 index, int footer, int variant) {
  gx_sect s; gx_u32 oid;
  for (;; index--) {
    gx_sect_get(d, index, &s); oid = *slot(&s, footer, variant);
    if (oid || !index) return oid && gx_common_find_story(&d->c, oid) ? oid : 0;
  }
}

gx_story *gx_sect_make_story(gx_wdoc *d, gx_u32 index, int footer, int variant) {
  gx_sect s; gx_u32 *o; gx_story *t;
  gx_sect_get(d, index, &s); o = slot(&s, footer, variant);
  if (*o && (t = gx_common_find_story(&d->c, *o))) return t;
  t = gx_common_new_story(&d->c, (gx_u8)(footer ? 4 : 3)); if (!t) return NULL;
  *o = t->oid;
  return gx_sect_put(d, index, &s) ? NULL : t;
}

int gx_sect_drop_story(gx_wdoc *d, gx_u32 index, int footer, int variant) {
  gx_sect s; gx_u32 *o; gx_story *t;
  gx_sect_get(d, index, &s); o = slot(&s, footer, variant);
  if (!*o) return GX_OK;
  t = gx_common_find_story(&d->c, *o);
  if (t && t->tlen > 1) gx_story_delete(t, 0, t->tlen - 1);
  *o = 0; return gx_sect_put(d, index, &s);
}

void gx_page_label(gx_u32 n, int format, char *out) {
  static const char *const rom[13] = {"m","cm","d","cd","c","xc","l","xl","x","ix","v","iv","i"};
  static const int val[13] = {1000,900,500,400,100,90,50,40,10,9,5,4,1};
  int i, k = 0;
  if ((format == GN_LOWER || format == GN_UPPER) && n) {          /* a..z, aa..zz */
    int reps = (int)((n - 1) / 26) + 1; char c = (char)((format == GN_LOWER ? 'a' : 'A') + (n - 1) % 26);
    if (reps > 15) reps = 15;
    while (k < reps) out[k++] = c;
  } else if ((format == GN_ROMAN_LOWER || format == GN_ROMAN_UPPER) && n && n < 4000) {
    for (i = 0; i < 13; i++) while (n >= (gx_u32)val[i]) { const char *r = rom[i]; while (*r && k < 15) out[k++] = *r++; n -= (gx_u32)val[i]; }
    if (format == GN_ROMAN_UPPER) for (i = 0; i < k; i++) out[i] = (char)(out[i] - 'a' + 'A');
  } else { sprintf(out, "%lu", (unsigned long)n); return; }
  out[k] = 0;
}

void gx_pages_free(gx_pages *pg) { gx_free(pg->p); memset(pg, 0, sizeof *pg); }

int gx_page_variant(const gx_sect *s, const gx_page *pg) {
  if (pg->first && (s->flags & GSF_FIRST_DIFFERENT)) return GH_FIRST;
  if (!(pg->number & 1) && (s->flags & GSF_ODD_EVEN)) return GH_EVEN;
  return GH_MAIN;
}

static gx_u32 sc(gx_u32 v) { return gx_layout_zoom == 100 ? v : v * gx_layout_zoom / 100u; }

typedef struct { gx_sect s; gx_u32 sect, used, col, gap; gx_pages *pg; } Flow;

static int new_page(Flow *f, int first) {
  gx_page *p, *prev; gx_pages *pg = f->pg;
  if (pg->n == pg->cap) {
    gx_u32 nc = pg->cap ? pg->cap * 2 : 8; gx_page *np = (gx_page *)gx_realloc(pg->p, nc * (gx_u32)sizeof(gx_page));
    if (!np) return GX_E_NOMEM;
    pg->p = np; pg->cap = nc;
  }
  p = &pg->p[pg->n]; prev = pg->n ? p - 1 : NULL; pg->n++;
  p->y = prev ? prev->y + prev->h + f->gap : 0;
  p->w = (gx_u16)sc(f->s.pagew); p->h = (gx_u16)sc(f->s.pageh); p->sect = f->sect; p->first = (gx_u8)first;
  p->number = first && f->s.num_start ? f->s.num_start : prev ? prev->number + 1 : 1;
  f->used = 0; f->col = 0;
  return GX_OK;
}

int gx_paginate(const gx_wdoc *d, const gx_layout *g, gx_u32 gap, gx_layout *out, gx_pages *pg) {
  Flow f; gx_u32 i, n = g->nlines, lastpar = 0, prevend = 0, bodyh = 0, colw = 0, left = 0, top = 0, ncols = 1, sect = 0;
  gx_line *ln; const gx_par *par = d->body->pars; int rc, brk = 0, cached = 0;
  memset(out, 0, sizeof *out); memset(pg, 0, sizeof *pg);
  out->lines = (gx_line *)gx_alloc((n ? n : 1u) * (gx_u32)sizeof(gx_line));
  out->pary = (gx_u32 *)gx_alloc((g->npar ? g->npar : 1u) * (gx_u32)sizeof(gx_u32));
  out->parline = (gx_u32 *)gx_alloc((g->npar ? g->npar : 1u) * (gx_u32)sizeof(gx_u32));
  if (!out->lines || !out->pary || !out->parline) { gx_layout_free(out); return GX_E_NOMEM; }
  gx_move(out->lines, g->lines, n * (gx_u32)sizeof(gx_line));
  memcpy(out->parline, g->parline, g->npar * (gx_u32)sizeof(gx_u32));
  out->nlines = out->cap = n; out->npar = g->npar;
  memset(&f, 0, sizeof f); f.pg = pg; f.gap = gap; f.s = d->sect;
  if ((rc = new_page(&f, 1))) goto bad;
  for (i = 0, ln = out->lines; i < n; i++, ln++) {          /* pointer walks: an index is a 32-bit multiply */
    gx_u32 h = ln->height, y = ln->y, space = y > prevend ? y - prevend : 0;
    int newpar = !i || ln->par != lastpar;
    prevend = y + h;
    if (newpar) { par += ln->par - lastpar; lastpar = ln->par; }
    if (newpar && i && par->props.len && par_sect(d->body, lastpar, &f.s)) { f.sect++; if ((rc = new_page(&f, 1))) goto bad; brk = 0; }
    else if (brk == 2 || (newpar && f.used && par->props.len && gx_props_u8(&par->props, GP_PAGE_BREAK_BEFORE, 0))) { if ((rc = new_page(&f, 0))) goto bad; }
    if (!cached || f.sect != sect) {                        /* the section's measures, worked out once */
      cached = 1; sect = f.sect;
      bodyh = f.s.pageh > f.s.mt + f.s.mb + 16 ? sc((gx_u32)(f.s.pageh - f.s.mt - f.s.mb)) : sc(16);
      colw = (gx_u32)gx_sect_colwidth(&f.s) + f.s.gap; ncols = f.s.columns ? f.s.columns : 1u;
      left = sc(f.s.ml); top = sc(f.s.mt);
    }
    if (f.used && (brk == 1 || f.used + space + h > bodyh) && !(brk == 2)) {
      if (f.col + 1 < ncols) { f.col++; f.used = 0; }
      else if ((rc = new_page(&f, 0))) goto bad;
    }
    brk = ln->brk;
    if (!f.used) space = 0;
    ln->rep = 0;
    if (!f.used && ln->table_oid && ln->row) {                     /* the table runs on: repeat its header rows */
      const gx_table *t = gx_wdoc_find_table(d, ln->table_oid); gx_u32 r, up = 0, rep = 0;
      for (r = 0; t && r < ln->row && (t->rowflags[r] & GX_ROW_HEADER); r++) ;
      up = r;
      for (r = 0; r < up; r++) rep += out->lines[i - ln->row + r].height;
      if (rep && rep + h < bodyh) { ln->rep = (gx_u16)rep; space = rep; }
    }
    ln->x = (gx_s16)(ln->x + (gx_s32)(f.col ? sc((gx_u32)f.s.ml + f.col * colw) : left));
    ln->y = pg->p[pg->n - 1].y + top + f.used + space;
    ln->page = pg->n - 1;
    f.used += space + h;
  }
  { gx_u32 *y = out->pary; const gx_u32 *first = out->parline; for (i = 0; i < g->npar; i++, first++) *y++ = *first < n ? out->lines[*first].y : 0; }
  out->npages = pg->n;
  return GX_OK;
bad:
  gx_layout_free(out); gx_pages_free(pg); return rc;
}

/* Give a section its own copy of the header it now takes from an earlier one. */
int gx_sect_unlink(gx_wdoc *d, gx_u32 index, int footer, int variant) {
  gx_story *src, *t, *cl, tmp; gx_u32 oid = gx_sect_story(d, index, footer, variant), mine; gx_sect s;
  gx_sect_get(d, index, &s); mine = *slot(&s, footer, variant);
  if (mine) return GX_OK;
  src = oid ? gx_common_find_story(&d->c, oid) : NULL;
  if (!(t = gx_sect_make_story(d, index, footer, variant))) return GX_E_NOMEM;
  if (!src) return GX_OK;
  if (!(cl = gx_story_clone(src))) return GX_E_NOMEM;
  cl->oid = t->oid; cl->role = t->role;
  tmp = *t; *t = *cl; *cl = tmp; gx_story_free(cl);
  return GX_OK;
}
