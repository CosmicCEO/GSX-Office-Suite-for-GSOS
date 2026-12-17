#include "gsx_doc.h"
#include <string.h>

#define PAD_X 24u
#define PAD_Y 16u
#define TAB_STOP 288u
#define MAX_TABLE_DEPTH 4

typedef struct { int has_font, has_size, has_face; gx_u8 font, face; gx_u16 size; } gx_ovr;

static void apply_props(const gx_props *p, gx_eff *e, gx_ovr *o) {
  gx_u32 n; const gx_u8 *v;
  if ((v = gx_props_get(p, GP_FONT, &n)) && n >= 1) { e->font = v[0]; if (o) { o->has_font = 1; o->font = v[0]; } }
  if ((v = gx_props_get(p, GP_SIZE, &n)) && n >= 2) { e->size8 = (gx_u16)(v[0] | (v[1] << 8)); if (o) { o->has_size = 1; o->size = e->size8; } }
  if ((v = gx_props_get(p, GP_FACE, &n)) && n >= 1) { e->face = v[0]; if (o) { o->has_face = 1; o->face = v[0]; } }
  if (!o) {
    if ((v = gx_props_get(p, GP_ALIGN, &n)) && n >= 1) e->align = v[0];
    if ((v = gx_props_get(p, GP_INDENT_L, &n)) && n >= 2) e->indent_l = (gx_s16)(v[0] | (v[1] << 8));
    if ((v = gx_props_get(p, GP_INDENT_R, &n)) && n >= 2) e->indent_r = (gx_s16)(v[0] | (v[1] << 8));
    if ((v = gx_props_get(p, GP_INDENT_FIRST, &n)) && n >= 2) e->indent_first = (gx_s16)(v[0] | (v[1] << 8));
    if ((v = gx_props_get(p, GP_SPACE_BEFORE, &n)) && n >= 2) e->space_before = (gx_u16)(v[0] | (v[1] << 8));
    if ((v = gx_props_get(p, GP_SPACE_AFTER, &n)) && n >= 2) e->space_after = (gx_u16)(v[0] | (v[1] << 8));
    if ((v = gx_props_get(p, GP_LINE_SPACING, &n)) && n >= 2) e->line_pct = (gx_u16)(v[0] | (v[1] << 8));
  }
}
static void apply_style_chain(const gx_common *c, gx_u8 id, gx_eff *e, gx_ovr *o) {
  gx_u8 chain[8]; int n = 0, i; gx_u8 cur = id;
  while (cur != 255 && n < 8) {
    gx_style *st = gx_common_style(c, cur); if (!st) break;
    chain[n++] = cur; cur = st->based;
    for (i = 0; i < n - 1; i++) if (chain[i] == cur) { cur = 255; break; }
  }
  for (i = n - 1; i >= 0; i--) apply_props(&gx_common_style(c, chain[i])->props, e, o);
}
static void eff_default(gx_eff *e) {
  memset(e, 0, sizeof *e); e->size8 = 96; e->line_pct = 100;
}
void gx_eff_par(const gx_common *c, const gx_story *s, gx_u32 off, gx_eff *e) {
  gx_u32 st, p = gx_story_par_index(s, off, &st);
  eff_default(e); apply_style_chain(c, s->pars[p].style, e, NULL); apply_props(&s->pars[p].props, e, NULL);
  /* direct paragraph props were applied through the non-override path, so alignment etc. are included */
}
static void run_ovr(const gx_common *c, const gx_run *r, gx_ovr *o) {
  gx_eff tmp; memset(o, 0, sizeof *o); eff_default(&tmp);
  if (r->style) apply_style_chain(c, r->style, &tmp, o);
  apply_props(&r->props, &tmp, o);
}
void gx_eff_char(const gx_common *c, const gx_story *s, gx_u32 off, gx_eff *e) {
  gx_u32 rs, r = gx_story_run_index(s, off, &rs); gx_ovr o;
  gx_eff_par(c, s, off, e); run_ovr(c, &s->runs[r], &o);
  if (o.has_font) e->font = o.font;
  if (o.has_size) e->size8 = o.size;
  if (o.has_face) e->face = o.face;
}

void gx_layout_free(gx_layout *l) { gx_free(l->lines); l->lines = NULL; l->nlines = l->cap = l->npages = 0; }
static int add_line(gx_layout *l, const gx_line *ln) {
  if (l->nlines == l->cap) {
    gx_u32 nc = l->cap ? l->cap * 2 : 32; gx_line *np = (gx_line *)gx_realloc(l->lines, nc * (gx_u32)sizeof(gx_line));
    if (!np) { return GX_E_NOMEM; }
    l->lines = np; l->cap = nc;
  }
  l->lines[l->nlines++] = *ln; return GX_OK;
}

typedef struct {
  const gx_common *c; const gx_wdoc *d; const gx_story *s; gx_measure_fn m; void *ctx;
  gx_ovr *ovr; gx_eff *pareff; int depth;
} LCtx;

static gx_u16 adv(LCtx *L, const gx_eff *pe, const gx_ovr *o, gx_u8 ch, gx_u32 xnow) {
  gx_u8 font = pe->font, face = pe->face; gx_u16 size = pe->size8;
  if (o->has_font) { font = o->font; }
  if (o->has_size) { size = o->size; }
  if (o->has_face) { face = o->face; }
  if (ch == 0x09) { gx_u32 nx = ((xnow / TAB_STOP) + 1) * TAB_STOP; return (gx_u16)(nx - xnow); }
  if (ch == GM_SOFTHYPHEN || ch == GM_OBJECT || ch == GM_FOOTREF || ch == 0x0B || ch == 0x0C || ch == GM_CR) return 0;
  if (ch == GM_FOREIGN) ch = '?';
  if (ch == GM_FIELD) ch = '#';
  return L->m(L->ctx, font, size, face, ch);
}

static gx_u32 story_height(const gx_common *c, const gx_wdoc *d, const gx_story *s, gx_u16 width, gx_measure_fn m, void *ctx, int depth);
static int table_rows(const gx_common *c, const gx_wdoc *d, const gx_table *t, gx_measure_fn m, void *ctx, gx_u16 *rowh, int depth) {
  gx_u32 r, cidx;
  for (r = 0; r < t->rows; r++) {
    gx_u32 h = t->rowh[r];
    for (cidx = 0; cidx < t->cols; cidx++) {
      const gx_cell *ce = &t->cells[r * t->cols + cidx]; gx_story *cs; gx_u32 w = 0, k, ch;
      if (ce->flags & 1) continue;                                   /* covered by a merge */
      for (k = 0; k < (ce->colspan ? ce->colspan : 1u) && cidx + k < t->cols; k++) w += t->colw[cidx + k];
      cs = gx_common_find_story(c, ce->story_oid); if (!cs) continue;
      w = w > 2 * PAD_X + 16 ? w - 2 * PAD_X : 16;
      ch = story_height(c, d, cs, (gx_u16)w, m, ctx, depth + 1) + 2 * PAD_Y;
      if (ce->rowspan > 1) ch = ch / ce->rowspan;
      if (ch > h) h = ch;
    }
    rowh[r] = (gx_u16)(h > 65535 ? 65535 : h);
  }
  return GX_OK;
}
int gx_table_row_heights(const gx_common *c, const gx_wdoc *d, const gx_table *t, gx_measure_fn m, void *ctx, gx_u16 *rowh) {
  return table_rows(c, d, t, m, ctx, rowh, 0);
}

static int layout_impl(const gx_common *c, const gx_wdoc *d, const gx_story *s, gx_u16 width, gx_u16 page_h, gx_measure_fn m, void *ctx, gx_layout *out, int depth) {
  LCtx L; gx_u32 p, pos = 0, y = 0, page = 0, mi = 0, rc = GX_OK, first_on_page = 1; gx_u32 r;
  memset(out, 0, sizeof *out);
  L.c = c; L.d = d; L.s = s; L.m = m; L.ctx = ctx; L.depth = depth;
  L.ovr = (gx_ovr *)gx_alloc(s->nruns * (gx_u32)sizeof(gx_ovr)); L.pareff = (gx_eff *)gx_alloc(s->npars * (gx_u32)sizeof(gx_eff));
  if (!L.ovr || !L.pareff) { gx_free(L.ovr); gx_free(L.pareff); return GX_E_NOMEM; }
  for (r = 0; r < s->nruns; r++) run_ovr(c, &s->runs[r], &L.ovr[r]);
  { gx_u32 q, pp = 0; for (q = 0; q < s->npars; q++) { gx_eff_par(c, s, pp, &L.pareff[q]); pp += s->pars[q].len; } }
  for (p = 0; p < s->npars && !rc; p++) {
    gx_u32 pstart = pos, pend = pos + s->pars[p].len, i = pos, ri; gx_u32 rs = 0, run = 0;
    const gx_eff *pe = &L.pareff[p]; int firstline = 1;
    gx_u32 nmark_before = mi;
    /* locate run containing pstart */
    { gx_u32 acc = 0; for (run = 0; run < s->nruns; run++) { if (pstart < acc + s->runs[run].len) { rs = acc; break; } acc += s->runs[run].len; } }
    /* table block paragraph? */
    if (d && s->pars[p].len == 2 && s->text[pstart] == GM_OBJECT && s->text[pstart + 1] == GM_CR) {
      gx_rbuf rb; gx_u32 oid; const gx_table *t; gx_rb_init(&rb, s->marks[mi].data, s->marks[mi].len); oid = gx_rb_u32(&rb); t = gx_wdoc_find_table(d, oid);
      mi++;
      if (t && depth < MAX_TABLE_DEPTH) {
        gx_u16 *rh = (gx_u16 *)gx_alloc(t->rows * 2u); gx_u32 th = 0, tw = 0, k; gx_line ln;
        if (!rh) { rc = GX_E_NOMEM; break; }
        table_rows(c, d, t, m, ctx, rh, depth);
        for (k = 0; k < t->rows; k++) th += rh[k];
        for (k = 0; k < t->cols; k++) tw += t->colw[k];
        gx_free(rh);
        if (page_h && y + th > page_h && !first_on_page) { page++; y = 0; first_on_page = 1; }
        memset(&ln, 0, sizeof ln); ln.start = pstart; ln.len = 2; ln.par = p; ln.x = 0; ln.width = (gx_u16)(tw > 65535 ? 65535 : tw); ln.height = (gx_u16)(th > 65535 ? 65535 : th);
        ln.y = y; ln.page = page; ln.table_oid = oid;
        if ((rc = add_line(out, &ln))) break;
        y += th; first_on_page = 0; pos = pend; continue;
      }
      pos = pend; continue;
    }
    for (ri = pstart; ri < pend; ri++) if (gx_is_marker(s->text[ri])) mi++;
    (void)nmark_before;
    if (!first_on_page || y > 0) y += pe->space_before;
    while (i < pend) {
      gx_u32 lstart = i, w = 0, lastbrk = 0, wbrk = 0, k, lend, maxsize = 0, lw = 0, forced = 0, pagebreak = 0;
      gx_s32 avail; gx_u32 xoff; gx_line ln; gx_u32 rr = run, rrs = rs;
      xoff = pe->indent_l + (firstline ? (gx_s32)pe->indent_first : 0) > 0 ? (gx_u32)(pe->indent_l + (firstline ? pe->indent_first : 0)) : 0;
      avail = (gx_s32)width - (gx_s32)xoff - (gx_s32)(pe->indent_r > 0 ? pe->indent_r : 0);
      if (avail < 16) avail = 16;
      lend = pend;
      for (k = lstart; k < pend; k++) {
        gx_u8 ch = s->text[k]; gx_u16 cw;
        while (rr + 1 < s->nruns && k >= rrs + s->runs[rr].len) { rrs += s->runs[rr].len; rr++; }
        cw = adv(&L, pe, &L.ovr[rr], ch, w);
        if (ch == GM_CR) { lend = k + 1; forced = 1; break; }
        if (ch == 0x0B) { lend = k + 1; forced = 1; break; }
        if (ch == 0x0C) { lend = k + 1; forced = 1; pagebreak = 1; break; }
        if ((gx_s32)(w + cw) > avail && k > lstart && ch != ' ') {
          if (lastbrk > lstart) { lend = lastbrk; w = wbrk; } else lend = k;
          break;
        }
        w += cw;
        if (ch == ' ' || ch == '-' || ch == GM_SOFTHYPHEN) { lastbrk = k + 1; wbrk = w; }
      }
      (void)forced;
      /* content width without trailing spaces and the paragraph end */
      lw = 0; maxsize = 0;
      { gx_u32 q, tw = 0, rq = run, rqs = rs, widthsofar = 0; gx_u32 last_nonspace_w = 0;
        for (q = lstart; q < lend; q++) {
          gx_u8 ch = s->text[q]; gx_u16 cw; gx_u16 sz;
          while (rq + 1 < s->nruns && q >= rqs + s->runs[rq].len) { rqs += s->runs[rq].len; rq++; }
          cw = adv(&L, pe, &L.ovr[rq], ch, widthsofar);
          sz = L.ovr[rq].has_size ? L.ovr[rq].size : pe->size8;
          if (sz > maxsize) maxsize = sz;
          widthsofar += cw;
          if (ch != ' ' && ch != GM_CR && ch != 0x0B && ch != 0x0C) last_nonspace_w = widthsofar;
          (void)tw;
        }
        lw = last_nonspace_w;
      }
      if (!maxsize) maxsize = pe->size8;
      {
        gx_u32 lh = (maxsize * 12u / 10u) * pe->line_pct / 100u; if (!lh) lh = 1;
        if (page_h && y + lh > page_h && !first_on_page) { page++; y = 0; first_on_page = 1; }
        memset(&ln, 0, sizeof ln); ln.start = lstart; ln.len = lend - lstart; ln.par = p; ln.height = (gx_u16)lh;
        ln.width = (gx_u16)(lw > 65535 ? 65535 : lw); ln.y = y; ln.page = page;
        switch (pe->align) {
          case GA_CENTER: ln.x = (gx_s16)(xoff + ((gx_u32)avail > lw ? ((gx_u32)avail - lw) / 2 : 0)); break;
          case GA_RIGHT: ln.x = (gx_s16)(xoff + ((gx_u32)avail > lw ? ((gx_u32)avail - lw) : 0)); break;
          default: ln.x = (gx_s16)xoff;
        }
        ln.justify = (gx_u8)(pe->align == GA_JUSTIFY && lend < pend && !(lend > lstart && (s->text[lend - 1] == 0x0B || s->text[lend - 1] == 0x0C)));
        if ((rc = add_line(out, &ln))) break;
        y += lh; first_on_page = 0;
        if (pagebreak && page_h) { page++; y = 0; first_on_page = 1; }
      }
      i = lend; firstline = 0;
      while (run + 1 < s->nruns && i >= rs + s->runs[run].len && i < pend) { rs += s->runs[run].len; run++; }
    }
    y += pe->space_after; pos = pend;
  }
  out->npages = page + 1;
  gx_free(L.ovr); gx_free(L.pareff);
  if (rc) gx_layout_free(out);
  return (int)rc;
}
int gx_layout_story(const gx_common *c, const gx_wdoc *d, const gx_story *s, gx_u16 width, gx_u16 page_h, gx_measure_fn m, void *ctx, gx_layout *out) {
  return layout_impl(c, d, s, width, page_h, m, ctx, out, 0);
}
static gx_u32 story_height(const gx_common *c, const gx_wdoc *d, const gx_story *s, gx_u16 width, gx_measure_fn m, void *ctx, int depth) {
  gx_layout l; gx_u32 h = 0, i;
  if (layout_impl(c, d, s, width, 0, m, ctx, &l, depth)) return 0;
  for (i = 0; i < l.nlines; i++) { gx_u32 e = (gx_u32)l.lines[i].y + l.lines[i].height; if (e > h) h = e; }
  gx_layout_free(&l); return h;
}
gx_u32 gx_layout_story_height(const gx_common *c, const gx_wdoc *d, const gx_story *s, gx_u16 width, gx_measure_fn m, void *ctx) {
  return story_height(c, d, s, width, m, ctx, 0);
}
int gx_layout_doc(const gx_wdoc *d, gx_measure_fn m, void *ctx, gx_layout *out) {
  gx_u16 w = 4000, h = 0;
  if (d->sect.present) {
    w = (d->sect.pagew > d->sect.ml + d->sect.mr + 16) ? (gx_u16)(d->sect.pagew - d->sect.ml - d->sect.mr) : 16;
    h = (d->sect.pageh > d->sect.mt + d->sect.mb + 16) ? (gx_u16)(d->sect.pageh - d->sect.mt - d->sect.mb) : 16;
  }
  return layout_impl(&d->c, d, d->body, w, h, m, ctx, out, 0);
}
