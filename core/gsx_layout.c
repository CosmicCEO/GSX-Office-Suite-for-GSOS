#include "gsx_doc.h"
#include <stdio.h>
#include <string.h>

#define PAD_X 24u
#define PAD_Y 16u
#define TAB_STOP 288u
#define MAX_TABLE_DEPTH 4

typedef struct { int has_font, has_size, has_face, has_caps, has_spacing; gx_u8 font, face, caps; signed char spacing; gx_u16 size; } gx_ovr;

static void apply_props(const gx_props *p, gx_eff *e, gx_ovr *o) {
  const gx_u8 *q = p->p, *end, *v; gx_u8 id; gx_u32 n;
  if (!p->len) return;
  end = q + p->len;
  while ((v = gx_props_next(&q, end, &id, &n)) != NULL) {
    if (n < 1) continue;
    switch (id) {
      case GP_FONT: e->font = v[0]; if (o) { o->has_font = 1; o->font = v[0]; } break;
      case GP_SIZE: if (n >= 2) { e->size8 = (gx_u16)(v[0] | (v[1] << 8)); if (o) { o->has_size = 1; o->size = e->size8; } } break;
      case GP_FACE: e->face = v[0]; if (o) { o->has_face = 1; o->face = v[0]; } break;
      case GP_COLOR: e->color = v[0]; break;
      case GP_BG: e->back = v[0]; break;
      case GP_CAPS: e->caps = v[0]; if (o) { o->has_caps = 1; o->caps = v[0]; } break;
      case GP_SPACING: e->spacing = (signed char)v[0]; if (o) { o->has_spacing = 1; o->spacing = (signed char)v[0]; } break;
      case GP_TABS: if (!o && n >= 3) { e->tabs = v; e->tabn = (gx_u16)(n / 3); } break;
      case GP_ALIGN: if (!o) e->align = v[0]; break;
      case GP_LIST: if (!o && n >= 2) { e->list = v[0]; e->level = v[1] > 8 ? 8 : v[1]; } break;
      case GP_INDENT_L: if (!o && n >= 2) e->indent_l = (gx_s16)(v[0] | (v[1] << 8)); break;
      case GP_INDENT_R: if (!o && n >= 2) e->indent_r = (gx_s16)(v[0] | (v[1] << 8)); break;
      case GP_INDENT_FIRST: if (!o && n >= 2) e->indent_first = (gx_s16)(v[0] | (v[1] << 8)); break;
      case GP_SPACE_BEFORE: if (!o && n >= 2) e->space_before = (gx_u16)(v[0] | (v[1] << 8)); break;
      case GP_SPACE_AFTER: if (!o && n >= 2) e->space_after = (gx_u16)(v[0] | (v[1] << 8)); break;
      case GP_LINE_SPACING: if (!o && n >= 2) e->line_pct = (gx_u16)(v[0] | (v[1] << 8)); break;
    }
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
  memset(e, 0, sizeof *e); e->size8 = 96; e->line_pct = 100; e->color = e->back = 255;
}
/* own: the props of the paragraph itself, on top of its style */
static void eff_par_own(const gx_props *own, gx_eff *e) {
  apply_props(own, e, NULL);
  if (e->list) e->indent_l = (gx_s16)(e->indent_l + GX_LIST_INDENT * (e->level + 1));   /* room for the marker */
}
void gx_eff_par(const gx_common *c, const gx_story *s, gx_u32 off, gx_eff *e) {
  gx_u32 st; const gx_par *p = &s->pars[gx_story_par_index(s, off, &st)];
  eff_default(e); apply_style_chain(c, p->style, e, NULL); eff_par_own(&p->props, e);
}
/* The styles met during one layout, worked out: a chain takes 4 ms and most paragraphs share a few. */
#define KEPT_STYLES 8
static struct { gx_u8 id, used; gx_eff e; } kept[KEPT_STYLES];
static void eff_par_kept(const gx_common *c, const gx_par *p, gx_eff *e) {
  int i = p->style % KEPT_STYLES;
  if (!kept[i].used || kept[i].id != p->style) {
    eff_default(&kept[i].e); apply_style_chain(c, p->style, &kept[i].e, NULL); kept[i].id = p->style; kept[i].used = 1;
  }
  *e = kept[i].e; eff_par_own(&p->props, e);
}
static void run_ovr(const gx_common *c, const gx_run *r, gx_ovr *o) {
  gx_eff tmp; memset(o, 0, sizeof *o);
  if (!r->style && !r->props.len) return;
  eff_default(&tmp);
  if (r->style) apply_style_chain(c, r->style, &tmp, o);
  apply_props(&r->props, &tmp, o);
}
void gx_eff_char(const gx_common *c, const gx_story *s, gx_u32 off, gx_eff *e) {
  gx_u32 rs, r = gx_story_run_index(s, off, &rs); gx_ovr o;
  gx_eff_par(c, s, off, e); run_ovr(c, &s->runs[r], &o);
  if (o.has_font) e->font = o.font;
  if (o.has_size) e->size8 = o.size;
  if (o.has_face) e->face = o.face;
  if (o.has_caps) e->caps = o.caps;
  if (o.has_spacing) e->spacing = o.spacing;
  { gx_u32 n; const gx_u8 *v;
    if ((v = gx_props_get(&s->runs[r].props, GP_COLOR, &n)) && n >= 1) e->color = v[0];
    if ((v = gx_props_get(&s->runs[r].props, GP_BG, &n)) && n >= 1) e->back = v[0]; }
}

void gx_layout_free(gx_layout *l) { gx_free(l->lines); gx_free(l->pary); gx_free(l->parline); memset(l, 0, sizeof *l); }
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

gx_u16 gx_layout_zoom = 100;

void gx_glyph_caps(gx_u8 caps, gx_u8 *ch, gx_u16 *size8) {
  if (!caps || *ch < 'a' || *ch > 'z') return;
  *ch = (gx_u8)(*ch - 32);
  if (caps == 2) *size8 = (gx_u16)(*size8 * 3u / 4u);
}
static gx_u16 plain_advance(const gx_common *c, const gx_story *s, gx_u32 k, gx_measure_fn m, void *ctx) {
  gx_eff e; gx_u8 ch = s->text[k]; gx_u16 size, w;
  if (ch < 32) return 0;
  gx_eff_char(c, s, k, &e); size = e.size8; gx_glyph_caps(e.caps, &ch, &size);
  w = m(ctx, e.font, size, e.face, ch);
  return (gx_u16)((int)w + e.spacing > 0 ? (int)w + e.spacing : 0);
}
/* v eighth-points at the current zoom */
#define zoomed(v) (gx_layout_zoom == 100 ? (gx_s32)(v) : (gx_s32)(v) * (gx_s32)gx_layout_zoom / 100)
/* stops fall on whole pixels, so the layout and the drawing agree at every zoom */
#define stop_at(pos) ((gx_u32)zoomed(pos) & ~7UL)
static gx_u16 default_tab(gx_u32 xnow) {
  gx_u32 n = xnow / (gx_u32)zoomed(TAB_STOP) + 1, t = stop_at(n * TAB_STOP);
  if (t <= xnow) t = stop_at((n + 1) * TAB_STOP);
  return (gx_u16)(t - xnow);
}
/* where a line's text starts, from the margin: the tab stops count from the margin, not from here */
#define INDENT_OF(e, first) ((gx_s32)(e)->indent_l + ((first) ? (gx_s32)(e)->indent_first : 0))
#define line_indent(e, first) (INDENT_OF(e, first) > 0 ? (gx_u32)zoomed(INDENT_OF(e, first)) : 0UL)
gx_u32 gx_line_tab_origin(const gx_common *c, const gx_story *s, const gx_line *ln) {
  gx_eff e; gx_eff_par(c, s, ln->start, &e);
  return line_indent(&e, !ln->start || s->text[ln->start - 1] == GM_CR) & ~7UL;
}
gx_u16 gx_tab_advance(const gx_common *c, const gx_story *s, gx_u32 k, gx_u32 xnow, gx_measure_fn m, void *ctx) {
  gx_eff e; gx_u16 i;
  gx_eff_par(c, s, k, &e);
  for (i = 0; i < e.tabn; i++) {
    gx_u32 pos = (gx_u32)e.tabs[i * 3] | ((gx_u32)e.tabs[i * 3 + 1] << 8), seg = 0, j; gx_u8 kind = e.tabs[i * 3 + 2];
    pos = stop_at(pos);
    if (pos <= xnow) continue;
    if (kind != GTAB_LEFT) {                    /* the text up to the next tab sits against the stop */
      for (j = k + 1; j < s->tlen && s->text[j] != 0x09 && s->text[j] != GM_CR && s->text[j] != 0x0B; j++) {
        if (kind == GTAB_DECIMAL && s->text[j] == '.') break;
        seg += plain_advance(c, s, j, m, ctx);
      }
      if (kind == GTAB_CENTER) seg = seg / 2 & ~7UL;
    }
    return (gx_u16)(pos > xnow + seg ? pos - xnow - seg : 0);
  }
  return default_tab(xnow);
}
/* ---- date fields ---- */
static char dateText[GX_NDATEFMT][32];
void gx_set_now(int y, int m, int d, int h, int mi) {
  static const char *const mon[12] = { "January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December" };
  static const char *const day[7] = { "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday" };
  static const int off[12] = { 0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4 };
  int yy, wd, h12 = h % 12 ? h % 12 : 12; const char *ap = h < 12 ? "AM" : "PM";
  if (m < 1 || m > 12) m = 1;
  yy = y - (m < 3);
  wd = (yy + yy / 4 - yy / 100 + yy / 400 + off[m - 1] + d) % 7;
  sprintf(dateText[0], "%d/%d/%d", m, d, y);
  sprintf(dateText[1], "%s, %s %d, %d", day[wd], mon[m - 1], d, y);
  sprintf(dateText[2], "%d %s %d", d, mon[m - 1], y);
  sprintf(dateText[3], "%s %d, %d", mon[m - 1], d, y);
  sprintf(dateText[4], "%d-%.3s-%02d", d, mon[m - 1], y % 100);
  sprintf(dateText[5], "%s %d", mon[m - 1], y);
  sprintf(dateText[6], "%d/%d/%d %d:%02d %s", m, d, y, h12, mi, ap);
  sprintf(dateText[7], "%d:%02d %s", h12, mi, ap);
}
const char *gx_date_text(int fmt) { return dateText[fmt >= 0 && fmt < GX_NDATEFMT ? fmt : 0]; }
const char *gx_date_field(const gx_story *s, gx_u32 off) {
  const gx_mark *m;
  if (off >= s->tlen || s->text[off] != GM_FIELD) return NULL;
  m = &s->marks[gx_story_marker_index(s, off)];
  return m->len >= 2 && m->data[0] == GFD_DATE ? gx_date_text(m->data[1]) : NULL;
}

static gx_u16 adv(LCtx *L, const gx_eff *pe, const gx_ovr *o, gx_u8 ch, gx_u32 xnow) {
  gx_u8 font = pe->font, face = pe->face; gx_u16 size = pe->size8;
  if (o->has_font) { font = o->font; }
  if (o->has_size) { size = o->size; }
  if (o->has_face) { face = o->face; }
  if (ch == 0x09) return default_tab(xnow);
  if (ch == GM_SOFTHYPHEN || ch == GM_OBJECT || ch == 0x0B || ch == 0x0C || ch == GM_COLBREAK || ch == GM_CR) return 0;
  if (ch == GM_FOREIGN) ch = '?';
  if (ch == GM_FIELD) ch = '#';
  if (ch == GM_FOOTREF) { ch = '8'; face |= GF_SUPER; }          /* drawn as the note's number */
  { gx_u8 caps = o->has_caps ? o->caps : pe->caps; int sp = o->has_spacing ? o->spacing : pe->spacing, w;
    gx_glyph_caps(caps, &ch, &size);
    w = (int)L->m(L->ctx, font, size, face, ch) + sp;
    return (gx_u16)(w > 0 ? w : 0); }
}

#ifndef GX_LAYOUT_SLOW                 /* tests/test_layout_same.c compiles a copy with only the loop for any character */
#define GX_LAYOUT_SLOW 0
#endif
/* Widths of the looks met during one layout, so that plain text is not measured by a call for each character. An entry
 * is the advance, plus W_BREAK for a byte a line can end after; W_ASK and up: a control byte, or not measured yet. */
#define W_LOOKS 4                      /* PLAN: 300 widths measured in a layout; 1,377 with 2 looks, 300 with 8 */
#define W_BREAK 0x4000u
#define W_ASK 0x8000u
typedef struct { gx_u16 size; gx_u8 font, face, caps, used; signed char spacing; } gx_look;
static gx_u16 wide[W_LOOKS][256];
static gx_look look[W_LOOKS]; static int lookNext = 0;
static void forget_looks(void) {                                    /* fonts, styles and zoom may change between layouts */
  int i;
  for (i = 0; i < W_LOOKS; i++) look[i].used = 0;
  for (i = 0; i < KEPT_STYLES; i++) kept[i].used = 0;
}
static gx_u16 *widths_of(const gx_eff *pe, const gx_ovr *o) {
  gx_look k; int i;
  k.size = o->has_size ? o->size : pe->size8; k.font = o->has_font ? o->font : pe->font; k.face = o->has_face ? o->face : pe->face;
  k.caps = o->has_caps ? o->caps : pe->caps; k.spacing = o->has_spacing ? o->spacing : pe->spacing; k.used = 1;
  for (i = 0; i < W_LOOKS; i++)
    if (look[i].used && look[i].size == k.size && look[i].font == k.font && look[i].face == k.face && look[i].caps == k.caps && look[i].spacing == k.spacing) return wide[i];
  i = lookNext; lookNext = (lookNext + 1) % W_LOOKS;
  look[i] = k; memset(wide[i], 255, sizeof wide[i]);
  return wide[i];
}

/* A line being filled: width so far, width without trailing spaces, both at the last place to break. */
typedef struct { unsigned w, lw, wbrk, lwbrk, nbrk; int over; } gx_fit;
/* Takes bytes of one look from t while they are plain text and fit in avail (under 32768); returns how many. nbrk: how
 * many up to the last place to break, 0 if none. over: the next byte does not fit. A line takes its first byte always. */
static unsigned take_plain(const gx_u8 *t, unsigned n, const gx_u16 *wt, unsigned avail, int first, gx_fit *f) {
  unsigned x = f->w, left = n, cw, clean = n;      /* clean: bytes left after the last space; text since then widens lw */
  f->nbrk = 0; f->over = 0;
  for (; left; left--) {
    cw = wt[*t++];
    if (cw >= W_BREAK) {
      if (cw >= W_ASK || x >= W_ASK) break;
      cw -= W_BREAK;
      if (t[-1] == ' ') { if (left != clean) f->lw = x; x += cw; }        /* spaces may pass the edge */
      else {
        if (x + cw > avail && !(first && left == n)) { f->over = 1; break; }
        x += cw; f->lw = x;
      }
      clean = left - 1; f->nbrk = n - clean; f->wbrk = x; f->lwbrk = f->lw;
      continue;
    }
    x += cw;
    if (x > avail && !(first && left == n)) { x -= cw; f->over = 1; break; }
  }
  if (left != clean) f->lw = x;
  f->w = x;
  return n - left;
}

static gx_u32 story_height(const gx_common *c, const gx_wdoc *d, const gx_story *s, gx_u16 width, gx_measure_fn m, void *ctx, int depth);
/* the advance of the byte at k: a date field is as wide as its date */
static gx_u16 adv_at(LCtx *L, const gx_eff *pe, const gx_ovr *o, gx_u32 k, gx_u32 xnow) {
  const char *t = L->s->text[k] == GM_FIELD ? gx_date_field(L->s, k) : NULL; gx_u16 w = 0;
  if (!t) return adv(L, pe, o, L->s->text[k], xnow);
  while (*t) w = (gx_u16)(w + adv(L, pe, o, (gx_u8)*t++, xnow));
  return w;
}
static gx_u16 row_height(const gx_common *c, const gx_wdoc *d, const gx_table *t, gx_u32 r, gx_measure_fn m, void *ctx, int depth) {
  gx_u32 h = t->rowh[r], cidx; const gx_cell *ce = &t->cells[r * t->cols];
  for (cidx = 0; cidx < t->cols; cidx++, ce++) {
    gx_story *cs; gx_u32 w = 0, k, ch;
    if (ce->flags & 1) continue;                                     /* covered by a merge */
    for (k = 0; k < (ce->colspan ? ce->colspan : 1u) && cidx + k < t->cols; k++) w += t->colw[cidx + k];
    cs = gx_common_find_story(c, ce->story_oid); if (!cs) continue;
    w = w > 2 * PAD_X + 16 ? w - 2 * PAD_X : 16;
    if (gx_layout_zoom != 100) w = w * gx_layout_zoom / 100u;
    ch = story_height(c, d, cs, (gx_u16)w, m, ctx, depth + 1) + 2 * PAD_Y;
    if (ce->rowspan > 1) ch = ch / ce->rowspan;
    if (ch > h) h = ch;
  }
  return (gx_u16)(h > 65535 ? 65535 : h);
}
static int table_rows(const gx_common *c, const gx_wdoc *d, const gx_table *t, gx_measure_fn m, void *ctx, gx_u16 *rowh, int depth) {
  gx_u32 r;
  for (r = 0; r < t->rows; r++) rowh[r] = row_height(c, d, t, r, m, ctx, depth);
  return GX_OK;
}
/* The lines of table oid in l, one a row, or NULL if it is not there with this many rows. *at: where the last search ended. */
static const gx_line *rows_in(const gx_layout *l, gx_u32 oid, gx_u32 rows, gx_u32 *at) {
  const gx_line *ln; gx_u32 i, n; int pass;
  for (pass = 0; pass < 2; pass++) {                                 /* tables mostly come in the order of the last search */
    i = pass ? 0 : *at; n = pass ? *at : l->nlines;
    for (ln = l->lines + i; i < n; i++, ln++) if (ln->table_oid == oid) {
      *at = i;
      if (ln->row || i + rows > l->nlines || ln[rows - 1].table_oid != oid || (i + rows < l->nlines && ln[rows].table_oid == oid)) return NULL;
      return ln;
    }
  }
  return NULL;
}
int gx_table_row_heights(const gx_common *c, const gx_wdoc *d, const gx_table *t, gx_measure_fn m, void *ctx, gx_u16 *rowh) {
  forget_looks();
  return table_rows(c, d, t, m, ctx, rowh, 0);
}

/* Lay out paragraphs p0..p1-1, appending lines to out, starting at vertical position y_start. pary/parline (may be NULL)
 * receive, for each laid-out paragraph, its starting y and the index of its first line in out. *yend is the y after the last.
 * out may be NULL with no page_h: only *yend is wanted, and then it leaves out the space after the last line.
 * With did not NULL it can end early, when y reaches until or stop() says so; *did: the paragraphs laid out.
 * was (may be NULL): a layout made since any cell last changed; the heights of table rows are taken from it. */
static int layout_range(const gx_common *c, const gx_wdoc *d, const gx_story *s, gx_u16 width, gx_u16 page_h, gx_measure_fn m, void *ctx, gx_layout *out, int depth, const gx_layout *was,
                        gx_u32 p0, gx_u32 p1, gx_u32 y_start, gx_u32 *pary, gx_u32 *parline, gx_u32 *yend, gx_u32 until, int (*stop)(void), gx_u32 *did) {
  LCtx L; gx_ovr ovr1; gx_eff eff1; gx_u32 p, pos = 0, y = y_start, page = 0, mi = 0, mpos = 0, lastlh = 0, lastmax = 0, rc = GX_OK, first_on_page = (p0 == 0); gx_u32 r; int autow = 0;
  gx_u32 run = 0, rs = 0, r0, r1, end, wasat = 0, bottom = 0; const gx_par *par; const gx_eff *pe; const gx_run *cr; const gx_ovr *co;      /* run and its start are carried from paragraph to paragraph */
  if (!depth) forget_looks();
  L.c = c; L.d = d; L.s = s; L.m = m; L.ctx = ctx; L.depth = depth;
  /* only the runs and paragraphs in [p0, p1) are resolved: ovr[0] is run r0, pareff[0] paragraph p0 */
  for (par = s->pars, p = 0; p < p0; p++, par++) pos += par->len;
  for (end = pos; p < p1; p++, par++) end += par->len;
  while (run + 1 < s->nruns && pos >= rs + s->runs[run].len) rs += s->runs[run++].len;
  r0 = r1 = run;
  { gx_u32 at = rs; while (r1 + 1 < s->nruns && end > at + s->runs[r1].len) at += s->runs[r1++].len; }
  L.ovr = &ovr1; L.pareff = &eff1;                                /* a table cell mostly has one of each: no heap for those */
  if (r1 != r0) L.ovr = (gx_ovr *)gx_alloc((r1 - r0 + 1) * (gx_u32)sizeof(gx_ovr));
  if (p1 - p0 > 1) L.pareff = (gx_eff *)gx_alloc((p1 - p0) * (gx_u32)sizeof(gx_eff));
  if (!L.ovr || !L.pareff) { rc = GX_E_NOMEM; goto done; }
  cr = s->runs + r0; co = L.ovr;
  { gx_ovr *o = L.ovr; const gx_run *q = cr; for (r = r0; r <= r1; r++, q++, o++) run_ovr(c, q, o); }
  { gx_eff *e = L.pareff; for (par = s->pars + p0, p = p0; p < p1; p++, par++, e++) eff_par_kept(c, par, e); }
  pe = L.pareff; par = s->pars + p0;
  if (!width && d) { gx_sect sx; gx_sect_get(d, p0 ? gx_sect_of_par(d, p0 - 1) : 0, &sx); width = (gx_u16)((gx_u32)gx_sect_colwidth(&sx) * gx_layout_zoom / 100u); autow = 1; }
  for (p = p0; p < p1 && !rc; p++, par++, pe++) {
    if (did && p > p0 && (y >= until || (stop && stop()))) break;
    if (pary) pary[p - p0] = y;
    if (parline) parline[p - p0] = out->nlines;
    lastmax = 0;
    gx_u32 pstart = pos, pend = pos + par->len, i = pos; int firstline = 1;
    if (autow && p) { gx_u32 n; const gx_u8 *v = gx_props_get(&par->props, GP_SECT, &n); gx_sect sx;
      if (v && !gx_sect_decode(v, n, &sx)) width = (gx_u16)((gx_u32)gx_sect_colwidth(&sx) * gx_layout_zoom / 100u); }
    /* locate run containing pstart */
    while (run + 1 < s->nruns && pstart >= rs + cr->len) { rs += cr->len; run++; cr++; co++; }
    /* table block paragraph? */
    if (d && par->len == 2 && s->text[pstart] == GM_OBJECT && s->text[pstart + 1] == GM_CR) {
      gx_rbuf rb; gx_u32 oid; const gx_table *t;
      { const gx_u8 *q = s->text + mpos; for (; mpos < pstart; mpos++, q++) if (*q <= GM_FIELD && gx_is_marker(*q)) mi++; }     /* markers before this one, counted on from the last table */
      gx_rb_init(&rb, s->marks[mi].data, s->marks[mi].len); oid = gx_rb_u32(&rb); t = gx_wdoc_find_table(d, oid);
      if (t && depth < MAX_TABLE_DEPTH) {
        gx_u16 *rh = (gx_u16 *)gx_alloc(t->rows * 2u); gx_u32 tw = 0, k; gx_line ln; const gx_line *old;
        if (!rh) { rc = GX_E_NOMEM; break; }
        if (was && (old = rows_in(was, oid, t->rows, &wasat)) != NULL) for (k = 0; k < t->rows; k++) rh[k] = old[k].height;
        else table_rows(c, d, t, m, ctx, rh, depth);
        for (k = 0; k < t->cols; k++) tw += t->colw[k];
        for (k = 0; k < t->rows && !rc; k++) {                     /* one line per row, so pages can break between rows */
          if (page_h && y + rh[k] > page_h && !first_on_page) { page++; y = 0; first_on_page = 1; }
          memset(&ln, 0, sizeof ln); ln.start = pstart; ln.len = 2; ln.par = p; ln.x = 0; ln.width = (gx_u16)(tw > 65535 ? 65535 : tw); ln.height = rh[k];
          ln.y = y; ln.page = page; ln.table_oid = oid; ln.row = (gx_u16)k;
          if (out) rc = add_line(out, &ln);
          y += rh[k]; first_on_page = 0; bottom = y;
        }
        gx_free(rh);
        if (rc) break;
        pos = pend; continue;
      }
      pos = pend; continue;
    }
    if (!first_on_page || y > 0) y += pe->space_before;
    while (i < pend) {
      gx_u32 lstart = i, w = 0, lastbrk = 0, wbrk = 0, k, lend, maxsize = 0, lw = 0, pagebreak = 0, lwbrk = 0, maxbrk = 0;
      gx_s32 avail; gx_u32 xoff, org; gx_line ln; gx_u32 rr = run, rrs = rs;
      xoff = line_indent(pe, firstline); org = xoff & ~7UL;
      avail = (gx_s32)width - (gx_s32)xoff - (pe->indent_r > 0 ? zoomed(pe->indent_r) : 0);
      if (avail < 16) avail = 16;
      lend = pend;
      const gx_run *rp = cr; const gx_ovr *ov = co; gx_u32 rend = rrs + rp->len;   /* walk pointers: indexing is a 32-bit multiply per character */
      gx_u16 *wt = NULL;                                          /* the widths of run rr */
      /* one pass: w is the width so far, lw without trailing spaces, maxsize the tallest; *brk are those at the last break point */
      for (k = lstart; k < pend; k++) {
        gx_u8 ch; gx_u16 cw, sz; int end;
        while (k >= rend && rr + 1 < s->nruns) { rrs = rend; rr++; rp++; ov++; rend += rp->len; wt = NULL; }
        sz = ov->has_size ? ov->size : pe->size8;
        if (!GX_LAYOUT_SLOW && avail < 0x8000L && w < 0x8000UL) {
          gx_fit f; gx_u32 room = pend - k; unsigned got;
          if (rr + 1 < s->nruns && rend - k < room) room = rend - k;
          if (!wt) wt = widths_of(pe, ov);
          f.w = (unsigned)w; f.lw = (unsigned)lw;
          got = take_plain(s->text + k, room > 0x7FFFUL ? 0x7FFFu : (unsigned)room, wt, (unsigned)avail, k == lstart, &f);
          if (got) {
            if (sz > maxsize) maxsize = sz;
            if (f.nbrk) { lastbrk = k + f.nbrk; wbrk = f.wbrk; lwbrk = f.lwbrk; maxbrk = maxsize; }
            w = f.w; lw = f.lw; k += got;
          }
          if (f.over) {
            if (lastbrk > lstart) { lend = lastbrk; w = wbrk; lw = lwbrk; maxsize = maxbrk; } else lend = k;
            break;
          }
          if (got == room) { k--; continue; }
          ch = s->text[k];
          if (ch >= 32 && wt[ch] >= W_ASK) {                 /* measure it, then go on */
            cw = adv(&L, pe, ov, ch, 0);
            if (cw < W_BREAK) { wt[ch] = ch == ' ' || ch == '-' ? cw + W_BREAK : cw; k--; continue; }
          }
        }
        ch = s->text[k];
        cw = ch == 0x09 && pe->tabn ? gx_tab_advance(c, s, k, org + w, m, ctx) : adv_at(&L, pe, ov, k, org + w);
        end = ch == GM_CR || ch == 0x0B || ch == GM_COLBREAK || ch == 0x0C;
        if (!end && (gx_s32)(w + cw) > avail && k > lstart && ch != ' ') {
          if (lastbrk > lstart) { lend = lastbrk; w = wbrk; lw = lwbrk; maxsize = maxbrk; } else lend = k;
          break;
        }
        if (sz > maxsize) maxsize = sz;
        if (end) { lend = k + 1; pagebreak = ch == 0x0C; break; }
        w += cw;
        if (ch != ' ') lw = w;
        if (ch == ' ' || ch == '-' || ch == GM_SOFTHYPHEN) { lastbrk = k + 1; wbrk = w; lwbrk = lw; maxbrk = maxsize; }
      }
      if (!maxsize) maxsize = pe->size8;
      {
        gx_u32 lh = lastlh;
        if (maxsize != lastmax) { lh = (maxsize * 12u / 10u) * pe->line_pct / 100u * gx_layout_zoom / 100u; if (!lh) lh = 1; lastlh = lh; lastmax = maxsize; }
        if (page_h && y + lh > page_h && !first_on_page) { page++; y = 0; first_on_page = 1; }
        memset(&ln, 0, sizeof ln); ln.start = lstart; ln.len = lend - lstart; ln.par = p; ln.height = (gx_u16)lh;
        ln.width = (gx_u16)(lw > 65535 ? 65535 : lw); ln.y = y; ln.page = page;
        switch (pe->align) {
          case GA_CENTER: ln.x = (gx_s16)(xoff + ((gx_u32)avail > lw ? ((gx_u32)avail - lw) / 2 : 0)); break;
          case GA_RIGHT: ln.x = (gx_s16)(xoff + ((gx_u32)avail > lw ? ((gx_u32)avail - lw) : 0)); break;
          default: ln.x = (gx_s16)xoff;
        }
        ln.justify = (gx_u8)(pe->align == GA_JUSTIFY && lend < pend && !(lend > lstart && (s->text[lend - 1] == 0x0B || s->text[lend - 1] == 0x0C || s->text[lend - 1] == GM_COLBREAK)));
        if (ln.justify && (gx_u32)avail > lw) ln.slack = (gx_u16)((gx_u32)avail - lw);
        { gx_u8 end1 = s->text[lend - 1]; ln.brk = (gx_u8)(end1 == 0x0C ? 2 : end1 == GM_COLBREAK ? 1 : 0); }
        if (out && (rc = add_line(out, &ln))) break;
        y += lh; first_on_page = 0; bottom = y;
        if (pagebreak && page_h) { page++; y = 0; first_on_page = 1; }
      }
      i = lend; firstline = 0;
      while (run + 1 < s->nruns && i >= rs + cr->len && i < pend) { rs += cr->len; run++; cr++; co++; }
    }
    y += pe->space_after; pos = pend;
  }
  if (did) *did = p - p0;
  if (out) out->npages = page + 1;
  if (yend) *yend = out ? y : bottom;
done:
  if (L.ovr != &ovr1) gx_free(L.ovr);
  if (L.pareff != &eff1) gx_free(L.pareff);
  return (int)rc;
}

/* pary and parline have room for a multiple of 64 paragraphs, so that a Return seldom has to move them */
#define PARS_ROOM(n) (((gx_u32)(n) + 64u) & ~63UL)
static int layout_impl(const gx_common *c, const gx_wdoc *d, const gx_story *s, gx_u16 width, gx_u16 page_h, gx_measure_fn m, void *ctx, gx_layout *out, int depth) {
  int rc;
  memset(out, 0, sizeof *out);
  out->pary = (gx_u32 *)gx_alloc(PARS_ROOM(s->npars) * (gx_u32)sizeof(gx_u32));
  out->parline = (gx_u32 *)gx_alloc(PARS_ROOM(s->npars) * (gx_u32)sizeof(gx_u32));
  if (!out->pary || !out->parline) { gx_layout_free(out); return GX_E_NOMEM; }
  out->npar = s->npars;
  out->nsect = d && s == d->body ? gx_sect_count(d) : 0;
  rc = layout_range(c, d, s, width, page_h, m, ctx, out, depth, NULL, 0, s->npars, 0, out->pary, out->parline, &out->yend, 0, NULL, NULL);
  if (rc) gx_layout_free(out);
  return rc;
}
int gx_layout_story(const gx_common *c, const gx_wdoc *d, const gx_story *s, gx_u16 width, gx_u16 page_h, gx_measure_fn m, void *ctx, gx_layout *out) {
  return layout_impl(c, d, s, width, page_h, m, ctx, out, 0);
}
static gx_u32 story_height(const gx_common *c, const gx_wdoc *d, const gx_story *s, gx_u16 width, gx_measure_fn m, void *ctx, int depth) {
  gx_u32 h;
  return layout_range(c, d, s, width, 0, m, ctx, NULL, depth, NULL, 0, s->npars, 0, NULL, NULL, &h, 0, NULL, NULL) ? 0 : h;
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

static int grow(void **p, gx_u32 n, gx_u32 size) { void *np = gx_realloc(*p, n * size); if (np) *p = np; return np != NULL; }
int gx_layout_start(const gx_common *c, const gx_wdoc *d, const gx_story *s, gx_layout *out) {
  (void)c; memset(out, 0, sizeof *out);
  out->pary = (gx_u32 *)gx_alloc(PARS_ROOM(s->npars) * (gx_u32)sizeof(gx_u32));
  out->parline = (gx_u32 *)gx_alloc(PARS_ROOM(s->npars) * (gx_u32)sizeof(gx_u32));
  if (!out->pary || !out->parline) { gx_layout_free(out); return GX_E_NOMEM; }
  out->rest = s->npars; out->npages = 1;
  out->nsect = d && s == d->body ? gx_sect_count(d) : 0;
  return GX_OK;
}
/* A layout with the first par paragraphs of `from`, which has at least that many, and the rest still to do. */
int gx_layout_cut(const gx_common *c, const gx_wdoc *d, const gx_story *s, const gx_layout *from, gx_u32 par, gx_layout *out) {
  int rc = gx_layout_start(c, d, s, out); gx_u32 n;
  if (rc) return rc;
  if (par > from->npar) par = from->npar;
  if (par >= s->npars) par = s->npars - 1;
  if (!par) return GX_OK;
  n = par < from->npar ? from->parline[par] : from->nlines;
  if (n && !grow((void **)&out->lines, n + 32, (gx_u32)sizeof(gx_line))) { gx_layout_free(out); return GX_E_NOMEM; }
  out->nlines = n; out->cap = n ? n + 32 : 0;
  if (n) memcpy(out->lines, from->lines, n * (gx_u32)sizeof(gx_line));
  memcpy(out->pary, from->pary, par * (gx_u32)sizeof(gx_u32)); memcpy(out->parline, from->parline, par * (gx_u32)sizeof(gx_u32));
  out->yend = par < from->npar ? from->pary[par] : from->yend;
  out->npar = par; out->rest = s->npars - par;
  return GX_OK;
}
#define PART 16u                       /* paragraphs whose looks are worked out at a time */
int gx_layout_more(const gx_common *c, const gx_wdoc *d, const gx_story *s, gx_u16 width, gx_measure_fn m, void *ctx,
                   gx_layout *l, const gx_layout *was, gx_u32 until, int (*stop)(void)) {
  gx_u32 n, did, lines; int rc;
  while (l->rest && l->yend < until) {
    n = l->rest < PART ? l->rest : PART; lines = l->nlines;
    rc = layout_range(c, d, s, width, 0, m, ctx, l, 0, was, l->npar, l->npar + n, l->yend, l->pary + l->npar, l->parline + l->npar, &l->yend, until, stop, &did);
    if (rc) { l->nlines = lines; return rc; }
    l->npar += did; l->rest -= did;
    if (did < n || (stop && stop())) break;
  }
  return GX_OK;
}

static int update_full(const gx_common *c, const gx_wdoc *d, const gx_story *s, gx_u16 width, gx_measure_fn m, void *ctx, gx_layout *l) {
  gx_layout n; int rc = gx_layout_story(c, d, s, width, 0, m, ctx, &n);
  if (!rc) { gx_layout_free(l); *l = n; }
  return rc;
}

static int update_range(const gx_common *c, const gx_wdoc *d, const gx_story *s, gx_u16 width, gx_measure_fn m, void *ctx,
                        gx_layout *l, gx_u32 eoff, gx_u32 added, long delta, gx_layout *paged, gx_u32 *lo, gx_u32 *hi) {
  gx_u32 np = s->npars, pf, pl, last, k, h, tl, ntail = 0, nmid, mpar, i, nl; long dpar, dy = 0, next_old = -1;
  gx_layout mid; gx_u32 *mpary, *mparline, yend = 0; int rc, has_tail, same;
  if (paged) { *lo = 1; *hi = 0; }
  if (l->rest) {                            /* paragraphs from np on are not laid out: the edit must leave them alone */
    if (s->npars <= l->rest || !l->nlines || !s->tlen || (d && s == d->body && gx_sect_count(d) != l->nsect)) return GX_E_FORMAT;
    np = s->npars - l->rest;
  }
  if (!l->pary || !l->parline || l->npar == 0 || l->nlines == 0 || np == 0 || s->tlen == 0)
    return update_full(c, d, s, width, m, ctx, l);
  dpar = (long)np - (long)l->npar;
  /* A section break that came or went changes the width of paragraphs after the edit. Plain typing cannot do that. */
  if (d && s == d->body && (delta != 1 || dpar) && gx_sect_count(d) != l->nsect) return update_full(c, d, s, width, m, ctx, l);
  if (eoff > s->tlen - 1) eoff = s->tlen - 1;
  last = eoff + added; if (last > s->tlen - 1) last = s->tlen - 1;
  pf = gx_story_par_index(s, eoff, NULL); pl = gx_story_par_index(s, last, NULL);
  if (l->rest && pl >= np) {
    if (delta || dpar) return GX_E_FORMAT;
    if (pf >= np) { if (paged) *lo = *hi = 0; return GX_OK; }        /* only a new look, and all of it further on */
    pl = np - 1;
  }
  if (pf >= l->npar || pf > pl) return l->rest ? GX_E_FORMAT : update_full(c, d, s, width, m, ctx, l);
  has_tail = (pl + 1 < np);
  if (has_tail) { next_old = (long)(pl + 1) - dpar; if (next_old <= (long)pf || next_old >= (long)l->npar) return l->rest ? GX_E_FORMAT : update_full(c, d, s, width, m, ctx, l); }
  mpar = pl - pf + 1;
  memset(&mid, 0, sizeof mid);
  mpary = (gx_u32 *)gx_alloc(mpar * (gx_u32)sizeof(gx_u32)); mparline = (gx_u32 *)gx_alloc(mpar * (gx_u32)sizeof(gx_u32));
  if (!mpary || !mparline) { rc = GX_E_NOMEM; goto done; }
  rc = layout_range(c, d, s, width, 0, m, ctx, &mid, 0, l, pf, pl + 1, l->pary[pf], mpary, mparline, &yend, 0, NULL, NULL);
  if (rc) goto done;
  h = l->parline[pf]; nmid = mid.nlines; tl = l->nlines;
  if (has_tail) { tl = l->parline[next_old]; ntail = l->nlines - tl; dy = (long)yend - (long)l->pary[next_old]; }
  nl = h + nmid + ntail;
  /* did anything move? if not, the pages stay as they are */
  same = paged && !dpar && !dy && nmid == tl - h && paged->nlines >= h + nmid && paged->nlines <= l->nlines;
  for (i = 0; same && i < nmid; i++) {
    const gx_line *a = &l->lines[h + i], *b = &mid.lines[i];
    same = a->y == b->y && a->height == b->height && a->brk == b->brk && !a->table_oid && !b->table_oid;
  }
  for (k = 0; same && k < mpar; k++) same = l->pary[pf + k] == mpary[k] && l->parline[pf + k] == h + mparline[k];
  /* all memory before the first change */
  rc = GX_E_NOMEM;
  if (nl > l->cap) { gx_u32 cap = nl + 32; if (!grow((void **)&l->lines, cap, (gx_u32)sizeof(gx_line))) goto done; l->cap = cap; }
  if (PARS_ROOM(np + l->rest) > PARS_ROOM(l->npar + l->rest) && (!grow((void **)&l->pary, PARS_ROOM(np + l->rest), (gx_u32)sizeof(gx_u32)) || !grow((void **)&l->parline, PARS_ROOM(np + l->rest), (gx_u32)sizeof(gx_u32)))) goto done;
  rc = GX_OK;
  if (same) {
    gx_line *q = paged->lines + h; const gx_line *a = l->lines + h, *b = mid.lines;
    for (i = 0; i < nmid; i++, q++, a++, b++) {
      gx_u32 expect = a->start > eoff ? (gx_u32)((long)a->start + delta) : a->start;
      if ((b->start <= eoff + added + 1 && eoff <= b->start + b->len + 1) || b->start != expect || b->len != a->len || b->x != a->x || b->width != a->width) {
        if (*lo > *hi) *lo = h + i;
        *hi = h + i + 1;
      }
      q->x = (gx_s16)(q->x - a->x + b->x);              /* keep the page's offset */
      q->start = b->start; q->len = b->len; q->width = b->width; q->slack = b->slack; q->justify = b->justify;
    }
    { unsigned n; for (n = (unsigned)(paged->nlines - h - nmid); n; n--, q++) q->start += (gx_u32)delta; }   /* adding wraps to subtracting */
    if (*lo > *hi) *lo = *hi = h;
  }
  if (ntail && h + nmid != tl) gx_move(l->lines + h + nmid, l->lines + tl, ntail * (gx_u32)sizeof(gx_line));
  if (nmid) memcpy(l->lines + h, mid.lines, nmid * (gx_u32)sizeof(gx_line));
  if (ntail && (delta || dpar || dy)) {
    gx_line *q = l->lines + h + nmid; unsigned n = (unsigned)ntail;
    if (dpar || dy) for (; n; n--, q++) { q->start += (gx_u32)delta; q->par += (gx_u32)dpar; q->y += (gx_u32)dy; }
    else for (; n; n--, q++) q->start += (gx_u32)delta;
  }
  l->nlines = nl;
  if (has_tail) {
    gx_u32 n = np - pl - 1, shift = h + nmid - tl;         /* shift wraps when lines went; the sum does not */
    if (dpar) { gx_move(l->pary + pl + 1, l->pary + next_old, n * (gx_u32)sizeof(gx_u32)); gx_move(l->parline + pl + 1, l->parline + next_old, n * (gx_u32)sizeof(gx_u32)); }
    if (dy || shift) { gx_u32 *y = l->pary + pl + 1, *line = l->parline + pl + 1; for (k = 0; k < n; k++) { *y++ += (gx_u32)dy; *line++ += shift; } }
  }
  for (k = 0; k < mpar; k++) { l->pary[pf + k] = mpary[k]; l->parline[pf + k] = h + mparline[k]; }
  l->npar = np; l->npages = 1;
  if (has_tail) l->yend += (gx_u32)dy; else l->yend = yend;
done:
  gx_free(mpary); gx_free(mparline); gx_layout_free(&mid);
  return rc;
}

int gx_layout_update(const gx_common *c, const gx_wdoc *d, const gx_story *s, gx_u16 width, gx_measure_fn m, void *ctx,
                     gx_layout *l, gx_u32 eoff, long delta, gx_layout *paged, gx_u32 *lo, gx_u32 *hi) {
  return update_range(c, d, s, width, m, ctx, l, eoff, delta > 0 ? (gx_u32)delta : 0, delta, paged, lo, hi);
}
int gx_layout_splice(const gx_common *c, const gx_wdoc *d, const gx_story *s, gx_u16 width, gx_measure_fn m, void *ctx,
                     gx_layout *l, gx_u32 eoff, gx_u32 added, long delta, gx_layout *paged, gx_u32 *lo, gx_u32 *hi) {
  return update_range(c, d, s, width, m, ctx, l, eoff, added, delta, paged, lo, hi);
}
int gx_layout_row(const gx_common *c, const gx_wdoc *d, gx_measure_fn m, void *ctx, gx_layout *l, gx_u32 oid, gx_u32 row) {
  const gx_table *t = gx_wdoc_find_table(d, oid); gx_line *ln = l->lines; gx_u32 i, p, dy; gx_u16 h;
  for (i = 0; i < l->nlines && !(ln->table_oid == oid && ln->row == row); i++) ln++;
  if (!t || row >= t->rows || i == l->nlines) return -1;
  forget_looks();
  h = row_height(c, d, t, row, m, ctx, 0);
  if (h == ln->height) return 0;
  dy = (gx_u32)h - ln->height;                      /* wraps when the row shrinks; the sums do not */
  ln->height = h; p = ln->par;
  for (i++, ln++; i < l->nlines; i++, ln++) ln->y += dy;
  for (p++; p < l->npar; p++) l->pary[p] += dy;
  l->yend += dy;
  return 1;
}
