/* gsxconv: GSX <-> "gsxt" line format, used by the host bridge.
 *   gsxconv import in.gsxt out.gsx     gsxconv export in.gsx out.gsxt     gsxconv info in.gsx
 * gsxt: UTF-8 lines, TAB-separated fields, escapes \\ \t \n \r in fields. See docs/gsxt.md.
 * Everything that is lost is reported on stderr as "LOSS: <category>: <detail>". */
#include "../core/gsx_deck.h"
#include "../core/gsx_grid.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

static int g_loss_chars = 0;
static void loss(const char *cat, const char *detail) { fprintf(stderr, "LOSS: %s: %s\n", cat, detail); }

/* ---------- file helpers ---------- */
static int slurp(const char *p, gx_u8 **buf, gx_u32 *n) {
  FILE *f = fopen(p, "rb"); long sz; if (!f) return GX_E_IO;
  fseek(f, 0, SEEK_END); sz = ftell(f); fseek(f, 0, SEEK_SET);
  if (sz < 0 || sz > 64 * 1024 * 1024) { fclose(f); return GX_E_LIMIT; }
  *buf = (gx_u8 *)malloc((size_t)sz + 1); if (!*buf) { fclose(f); return GX_E_NOMEM; }
  *n = (gx_u32)fread(*buf, 1, (size_t)sz, f); (*buf)[*n] = 0; fclose(f); return GX_OK;
}
static int spit(const char *p, const void *d, gx_u32 n) { FILE *f = fopen(p, "wb"); if (!f) return GX_E_IO; if (n && fwrite(d, 1, n, f) != n) { fclose(f); return GX_E_IO; } return fclose(f) ? GX_E_IO : GX_OK; }

/* ---------- field escaping ---------- */
static void esc(gx_wbuf *w, const char *s, gx_u32 n) {
  gx_u32 i;
  for (i = 0; i < n; i++) {
    char c = s[i];
    if (c == '\\') gx_wb_bytes(w, "\\\\", 2); else if (c == '\t') gx_wb_bytes(w, "\\t", 2); else if (c == '\n') gx_wb_bytes(w, "\\n", 2); else if (c == '\r') gx_wb_bytes(w, "\\r", 2); else gx_wb_u8(w, (gx_u8)c);
  }
}
static char *unesc(const char *s, size_t n) {
  char *o = (char *)malloc(n + 1); size_t i, k = 0; if (!o) return NULL;
  for (i = 0; i < n; i++) {
    if (s[i] == '\\' && i + 1 < n) { i++; o[k++] = s[i] == 't' ? '\t' : s[i] == 'n' ? '\n' : s[i] == 'r' ? '\r' : s[i]; } else o[k++] = s[i];
  }
  o[k] = 0; return o;
}
/* split one line into unescaped fields; returns count */
#define MAXF 8
static int fields(char *line, char *out[MAXF]) {
  int n = 0; char *p = line;
  while (n < MAXF) {
    char *t = strchr(p, '\t'); size_t len = t ? (size_t)(t - p) : strlen(p);
    out[n] = unesc(p, len); if (!out[n]) return -1; n++;
    if (!t) break; p = t + 1;
  }
  return n;
}
static void free_fields(char *f[MAXF], int n) { int i; for (i = 0; i < n; i++) free(f[i]); }

/* ---------- marked text (faces) -> story ---------- */
#define TG_B 2
#define TG_I 3
#define TG_U 4
/* convert marked UTF-8 to Mac OS Roman + face ranges, insert into story at off; returns bytes inserted */
static int put_marked(gx_story *s, gx_u32 off, const char *u, gx_u32 *inserted) {
  gx_u32 n = (gx_u32)strlen(u), i = 0, k = 0; gx_u8 *buf = (gx_u8 *)malloc(n + 1); gx_u8 *fc = (gx_u8 *)malloc(n + 1); gx_u8 face = 0; int rc = 0;
  if (!buf || !fc) { free(buf); free(fc); return GX_E_NOMEM; }
  while (i < n) {
    gx_u8 c = (gx_u8)u[i];
    if (c == TG_B) { face ^= GF_BOLD; i++; continue; }
    if (c == TG_I) { face ^= GF_ITALIC; i++; continue; }
    if (c == TG_U) { face ^= GF_UNDERLINE; i++; continue; }
    if (c < 0x80) { if (c == '\t' || c == 0x0B || c >= 0x20) { buf[k] = c; fc[k++] = face; } i++; continue; }
    { gx_u32 cp; int used = gx_utf8_decode((const gx_u8 *)u + i, n - i, &cp), m; if (!used) { i++; g_loss_chars++; continue; } i += (gx_u32)used; m = gx_unicode_to_macroman(cp); if (m < 0) { m = '?'; g_loss_chars++; } buf[k] = (gx_u8)m; fc[k++] = face; }
  }
  if (k && (rc = gx_story_insert(s, off, buf, k))) goto done;
  for (i = 0; i < k;) {
    gx_u32 j = i; while (j < k && fc[j] == fc[i]) j++;
    if (fc[i]) { gx_u8 v = fc[i]; if ((rc = gx_story_format(s, off + i, j - i, GP_FACE, &v, 1))) goto done; }
    i = j;
  }
  *inserted = k;
done: free(buf); free(fc); return rc;
}
/* story range -> marked UTF-8 */
static void get_marked(const gx_story *s, gx_u32 from, gx_u32 to, gx_wbuf *w) {
  gx_u32 i; gx_u8 face = 0;
  for (i = from; i < to; i++) {
    gx_u8 b = s->text[i], want = 0; gx_u32 rs;
    if (b == GM_CR) break;
    if (b < 0x20 && b != 0x09 && b != 0x0B) continue;
    { gx_u32 ri = gx_story_run_index(s, i, &rs); if (ri < s->nruns) want = gx_props_u8(&s->runs[ri].props, GP_FACE, 0); }
    if ((want ^ face) & GF_BOLD) gx_wb_u8(w, TG_B);
    if ((want ^ face) & GF_ITALIC) gx_wb_u8(w, TG_I);
    if ((want ^ face) & GF_UNDERLINE) gx_wb_u8(w, TG_U);
    face = (gx_u8)(want & 7);
    { gx_u8 o[4]; int m = gx_utf8_encode(gx_macroman_to_unicode(b), o); esc(w, (const char *)o, (gx_u32)m); }
  }
  if (face & GF_BOLD) gx_wb_u8(w, TG_B);
  if (face & GF_ITALIC) gx_wb_u8(w, TG_I);
  if (face & GF_UNDERLINE) gx_wb_u8(w, TG_U);
}

/* ---------- lines ---------- */
typedef struct { char *p; char **line; size_t n; } Lines;
static int split_lines(gx_u8 *buf, gx_u32 n, Lines *L) {
  gx_u32 i = 0; size_t cap = 64; L->line = (char **)malloc(cap * sizeof(char *)); L->n = 0; L->p = (char *)buf; if (!L->line) return GX_E_NOMEM;
  while (i < n) {
    gx_u32 s = i; while (i < n && buf[i] != '\n') i++;
    if (i < n) buf[i++] = 0; else buf[n] = 0;
    if (L->n == cap) { cap *= 2; L->line = (char **)realloc(L->line, cap * sizeof(char *)); if (!L->line) return GX_E_NOMEM; }
    { gx_u32 e = i ? i - 1 : 0; if (e > s && buf[e - 1] == '\r') buf[e - 1] = 0; }
    L->line[L->n++] = (char *)buf + s;
  }
  return GX_OK;
}
static int style_id(const gx_common *c, const char *name) { gx_u32 i; for (i = 0; i < c->nstyles; i++) if (c->styles[i].kind == GS_PARA && !strcmp(c->styles[i].name, name)) return c->styles[i].id; return -1; }

/* ---------- word ---------- */
static int import_word(Lines *L, gx_wbuf *out) {
  gx_wdoc *d = gx_wdoc_new(); size_t li; int rc = 0;
  if (!d) return GX_E_NOMEM;
  for (li = 2; li < L->n && !rc; li++) {
    char *f[MAXF]; int nf = fields(L->line[li], f);
    if (nf < 0) { rc = GX_E_NOMEM; break; }
    if (!strcmp(f[0], "P") && nf >= 4) {
      gx_story *b = d->body; gx_u32 off = b->tlen - 1, ins = 0; int sid = style_id(&d->c, f[1]);
      if (f[1][0] && sid < 0) loss("style", f[1]);
      if ((rc = put_marked(b, off, f[3], &ins))) { free_fields(f, nf); break; }
      { gx_u8 cr = GM_CR; if ((rc = gx_story_insert(b, off + ins, &cr, 1))) { free_fields(f, nf); break; } }
      if (sid >= 0) gx_story_par_style(b, off, (gx_u8)sid);
      if (f[2][0]) { gx_u8 a = (gx_u8)atoi(f[2]); if (a <= GA_JUSTIFY) gx_story_par_prop(b, off, GP_ALIGN, &a, 1); }
    } else if (!strcmp(f[0], "T") && nf >= 3) {
      gx_u32 rows = (gx_u32)atoi(f[1]), cols = (gx_u32)atoi(f[2]), i; gx_table *t;
      if (!rows || !cols || rows > 500 || cols > 32) { rc = GX_E_LIMIT; free_fields(f, nf); break; }
      t = gx_wdoc_insert_table(d, d->body->tlen - 1, rows, cols); if (!t) { rc = GX_E_NOMEM; free_fields(f, nf); break; }
      for (i = 0; i < rows * cols && !rc; i++) {
        char *cf[MAXF]; int cn;
        if (li + 1 >= L->n) { rc = GX_E_FORMAT; break; }
        cn = fields(L->line[++li], cf); if (cn < 0) { rc = GX_E_NOMEM; break; }
        if (!strcmp(cf[0], "C") && cn >= 2) { gx_story *cs = gx_common_find_story(&d->c, t->cells[i].story_oid); gx_u32 ins; if (cs) rc = put_marked(cs, 0, cf[1], &ins); } else rc = GX_E_FORMAT;
        free_fields(cf, cn);
      }
    } else if (f[0][0]) loss("unknown-line", f[0]);
    free_fields(f, nf);
  }
  if (!rc) rc = gx_wdoc_save(d, out);
  gx_wdoc_free(d); return rc;
}
/* formatting that gsxt cannot carry yet: say so rather than drop it silently */
static void word_unkept(const gx_wdoc *d) {
  static const char *what[7] = { "strikethrough/superscript/subscript", "text colour", "highlight", "font", "font size", "bullets/numbering", "page break" };
  unsigned seen = 0; gx_u32 i, k;
  for (i = 0; i < d->c.nstories; i++) {
    const gx_story *s = d->c.stories[i];
    for (k = 0; k < s->nruns; k++) {
      const gx_props *p = &s->runs[k].props;
      if (gx_props_u8(p, GP_FACE, 0) & (GF_STRIKE | GF_SUPER | GF_SUB)) seen |= 1;
      if (gx_props_get(p, GP_COLOR, NULL)) seen |= 2;
      if (gx_props_get(p, GP_BG, NULL)) seen |= 4;
      if (gx_props_get(p, GP_FONT, NULL)) seen |= 8;
      if (gx_props_get(p, GP_SIZE, NULL)) seen |= 16;
    }
    for (k = 0; k < s->npars; k++) if (gx_props_get(&s->pars[k].props, GP_LIST, NULL)) seen |= 32;
    if (s->tlen && memchr(s->text, 0x0C, s->tlen)) seen |= 64;
  }
  for (k = 0; k < 7; k++) if (seen & (1u << k)) loss(what[k], "dropped");
  for (i = 0; i < d->c.nstories; i++) for (k = 0; k < d->c.stories[i]->npars; k++) {
    const gx_props *p = &d->c.stories[i]->pars[k].props;
    if (gx_props_get(p, GP_BORDER, NULL) || gx_props_get(p, GP_SHADING, NULL)) { loss("paragraph border/shading", "dropped"); i = d->c.nstories - 1; break; }
  }
  for (i = 0; i < d->ntables; i++) {
    const gx_table *t = d->tables[i];
    int styled = (t->flags & GX_TABLE_NOBORDER) != 0;
    for (k = 0; k < t->rows * t->cols; k++) if (gx_props_get(&t->cells[k].props, GP_SHADING, NULL)) styled = 1;
    if (styled) { loss("table border/shading", "dropped"); break; }
  }
}
static void grid_unkept(const gx_grid *g) {
  gx_u32 i;
  for (i = 0; i < g->nxfs; i++) if (g->xfs[i].font || g->xfs[i].size8 != 80) { loss("cell font/size", "dropped"); break; }
  for (i = 0; i < g->nxfs; i++) {
    const gx_xf *x = &g->xfs[i];
    const gx_xf *x0 = &g->xfs[0];
    if (x->face != x0->face || x->halign != x0->halign || x->valign != x0->valign || x->fg != x0->fg || x->bg != x0->bg) { loss("cell style/alignment/colour/wrap", "dropped"); break; }
  }
  for (i = 0; i < g->nsheets; i++) if (g->sheets[i]->frozen_rows || g->sheets[i]->frozen_cols) { loss("frozen panes", "dropped"); break; }
  for (i = 0; i < g->nsheets; i++) {                       /* rows a filter hid are carried; heights and hand-hidden rows are not */
    const gx_sheet *sh = g->sheets[i]; gx_u32 r;
    for (r = 0; r < sh->nrowh && (!sh->rowh[r] || (sh->rowh[r] & GX_FILTERED)); r++) ;
    if (r < sh->nrowh) { loss("row heights and hidden rows", "dropped"); break; }
  }
}
static int export_word(const gx_wdoc *d, gx_wbuf *w) {
  const gx_story *b = d->body; gx_u32 pi, start = 0;
  gx_wb_bytes(w, "GSXT\t1\nfamily\tword\n", 19);
  for (pi = 0; pi < b->npars; pi++) {
    const gx_par *p = &b->pars[pi]; gx_u32 end = start + p->len, k;
    if (pi + 1 == b->npars && p->len == 1) break;   /* mandatory empty final paragraph */ const gx_u8 *av; gx_u32 al; int obj = -1;
    for (k = start; k < end; k++) if (b->text[k] == GM_OBJECT) { const gx_mark *m = &b->marks[gx_story_marker_index(b, k)]; if (m->len >= 4) obj = (int)(m->data[0] | (m->data[1] << 8) | (m->data[2] << 16) | ((gx_u32)m->data[3] << 24)); break; }
    if (obj >= 0) {
      const gx_table *t = gx_wdoc_find_table(d, (gx_u32)obj); gx_u32 r, c;
      if (t) {
        char nb[32]; sprintf(nb, "T\t%u\t%u\n", t->rows, t->cols); gx_wb_bytes(w, nb, (gx_u32)strlen(nb));
        for (r = 0; r < t->rows; r++) for (c = 0; c < t->cols; c++) {
          const gx_story *cs = gx_common_find_story(&d->c, t->cells[r * t->cols + c].story_oid);
          gx_wb_bytes(w, "C\t", 2); if (cs) get_marked(cs, 0, cs->tlen, w); gx_wb_u8(w, '\n');
          if (t->cells[r * t->cols + c].colspan > 1 || t->cells[r * t->cols + c].rowspan > 1) loss("table", "merged cells flattened");
        }
        start = end; continue;
      }
    }
    { const gx_style *st = p->style == 255 ? NULL : gx_common_style(&d->c, p->style); const char *nm = st ? st->name : "";
      gx_wb_bytes(w, "P\t", 2); esc(w, nm, (gx_u32)strlen(nm)); gx_wb_u8(w, '\t');
      av = gx_props_get(&p->props, GP_ALIGN, &al); if (av && al == 1) { char a[2]; a[0] = (char)('0' + av[0]); a[1] = 0; gx_wb_bytes(w, a, 1); }
      gx_wb_u8(w, '\t'); get_marked(b, start, end, w); gx_wb_u8(w, '\n'); }
    for (k = start; k < end; k++) { gx_u8 m = b->text[k]; if (m == GM_FOOTREF) { loss("footnote", "reference dropped"); } else if (m == GM_FIELD) loss("field", "dropped"); else if (m == GM_FOREIGN) loss("foreign-char", "kept as nothing"); }
    start = end;
  }
  return w->err;
}

/* ---------- grid ---------- */
static const char *ERRN[] = {"#DIV/0!", "#N/A", "#NAME?", "#NULL!", "#NUM!", "#REF!", "#VALUE!"};
static void numtxt(gx_wbuf *w, double v) { char b[40]; sprintf(b, "%.15g", v); if (strtod(b, NULL) != v) sprintf(b, "%.17g", v); gx_wb_bytes(w, b, (gx_u32)strlen(b)); }
static int risky_text(const char *s) {
  char *e; if (!*s) return 0;
  if (strchr("='+-.0123456789", s[0])) return 1;
  if (!strcasecmp(s, "TRUE") || !strcasecmp(s, "FALSE")) return 1;
  (void)e; return 0;
}
/* highlight rules and column filters: colours travel as $0RGB hex, not palette places */
static gx_u8 rule_color(gx_grid *g, const char *s) {
  int i;
  if (!s[0]) return 0;
  gx_common_add_color(&g->c, 0x000);                          /* entry 0 means "none" */
  i = gx_common_add_color(&g->c, (gx_u16)strtoul(s, NULL, 16));
  return i < 0 ? 0 : (gx_u8)i;
}
static int rule_range(char *s, gx_crule *c) {
  char *colon = strchr(s, ':');
  if (!colon) return 0;
  *colon = 0;
  return !gx_grid_parse_ref(s, &c->r1, &c->c1) && !gx_grid_parse_ref(colon + 1, &c->r2, &c->c2) && c->r1 <= c->r2 && c->c1 <= c->c2;
}
static int rule_line(gx_grid *g, gx_sheet *sh, char **f, int nf, gx_crule *area) {
  gx_crule c; memset(&c, 0, sizeof c);
  if (!strcmp(f[0], "R") && nf >= 7) {
    if (!rule_range(f[1], &c)) return 0;
    c.op = (gx_u8)atoi(f[2]); c.fg = rule_color(g, f[3]); c.bg = rule_color(g, f[4]);
    snprintf(c.a, sizeof c.a, "%s", f[5]); snprintf(c.b, sizeof c.b, "%s", f[6]);
    return c.op <= GX_OP_CONTAINS && !gx_rules_add(&sh->cond, &c);
  }
  if (!strcmp(f[0], "L") && nf >= 3) { *area = c; if (!rule_range(f[1], area)) return 0; area->fg = (gx_u8)!atoi(f[2]); return 1; }
  if (!strcmp(f[0], "Q") && nf >= 5) {
    c = *area; c.c1 = c.c2 = (gx_u16)atoi(f[1]); c.op = (gx_u8)atoi(f[2]); c.bg = atoi(f[3]) ? GX_FILT_OR : 0;
    snprintf(c.a, sizeof c.a, "%s", f[4]); snprintf(c.b, sizeof c.b, "%s", nf >= 6 ? f[5] : "");
    return c.r2 && c.op <= GX_OP_NOT && atoi(f[1]) >= 0 && atoi(f[1]) < GX_MAX_COLS && !gx_rules_add(&sh->filt, &c);
  }
  return 0;
}
static int import_grid(Lines *L, gx_wbuf *out) {
  gx_grid *g = gx_grid_new(); gx_sheet *sh; size_t li; int rc = 0, nsheet = 0;
  if (!g) return GX_E_NOMEM;
  sh = g->sheets[0];
  gx_crule area;
  memset(&area, 0, sizeof area);
  for (li = 2; li < L->n && !rc; li++) {
    char *f[MAXF]; int nf = fields(L->line[li], f); gx_u32 r; gx_u16 c;
    if (nf < 0) { rc = GX_E_NOMEM; break; }
    if (!strcmp(f[0], "S") && nf >= 2) {
      if (nsheet++ == 0) { strncpy(sh->name, f[1], 63); sh->name[63] = 0; } else { sh = gx_grid_add_sheet(g, f[1]); if (!sh) rc = GX_E_NOMEM; }
    } else if (!strcmp(f[0], "V") && nf >= 3 && !gx_grid_parse_ref(f[1], &r, &c)) {
      if (f[2][0] == '=') { int ep; if (gx_grid_set_formula(g, sh, r, c, f[2] + 1, &ep)) { char m[200]; snprintf(m, sizeof m, "%s!%s %s", sh->name, f[1], f[2]); loss("formula-unparsed", m); gx_grid_set_string(g, sh, r, c, f[2]); if (nf >= 4 && f[3][0] && f[3][1] == ':') { if (f[3][0] == 'n') gx_grid_set_number(g, sh, r, c, atof(f[3] + 2)); } } }
      else rc = gx_grid_set_input(g, sh, r, c, f[2]);
    } else if (!strcmp(f[0], "F") && nf >= 3 && !gx_grid_parse_ref(f[1], &r, &c)) {
      gx_gcell *cell = gx_sheet_touch(sh, r, c);
      if (cell) { gx_xf xf; int fi = gx_grid_fmt_add(g, f[2]); xf = g->xfs[0]; xf.numfmt = (gx_u32)fi; { int xi = gx_grid_xf_add(g, &xf); if (xi >= 0) cell->xf = (gx_u32)xi; } }
    } else if (!strcmp(f[0], "M") && nf >= 2) {
      char *colon = strchr(f[1], ':'); gx_u32 r2; gx_u16 c2;
      if (colon) { *colon = 0; if (!gx_grid_parse_ref(f[1], &r, &c) && !gx_grid_parse_ref(colon + 1, &r2, &c2)) gx_grid_set_merge(sh, r, c, r2, c2); }
    } else if (!strcmp(f[0], "W") && nf >= 3) {
      gx_u32 col = (gx_u32)atoi(f[1]); if (col < GX_MAX_COLS) sh->colw[col] = (gx_u16)atoi(f[2]);
    } else if (!strcmp(f[0], "R") || !strcmp(f[0], "L") || !strcmp(f[0], "Q")) {
      if (!rule_line(g, sh, f, nf, &area)) loss("rule", f[0]);
    } else if (!strcmp(f[0], "K") || !strcmp(f[0], "H")) {
      ;                                                    /* worked out again from the conditions below */
    } else if (f[0][0]) loss("unknown-line", f[0]);
    free_fields(f, nf);
  }
  if (!rc) rc = gx_grid_recalc(g);
  { gx_u32 s; for (s = 0; !rc && s < g->nsheets; s++) rc = gx_grid_apply_filters(g, g->sheets[s]); }
  if (!rc) rc = gx_grid_recalc(g);                          /* SUBTOTAL, with the rows now hidden */
  if (!rc) rc = gx_grid_save(g, out);
  gx_grid_free(g); return rc;
}
static void put(gx_wbuf *w, const char *s) { gx_wb_bytes(w, s, (gx_u32)strlen(s)); }
static void put_area(gx_wbuf *w, const gx_crule *c) { gx_grid_cell_ref(w, c->r1, c->c1); gx_wb_u8(w, ':'); gx_grid_cell_ref(w, c->r2, c->c2); }
/* the two values of a condition as typed, then what they mean as numbers (empty: text) */
static void put_values(gx_wbuf *w, const gx_crule *c) {
  double v;
  put(w, "\t"); esc(w, c->a, (gx_u32)strlen(c->a)); put(w, "\t"); esc(w, c->b, (gx_u32)strlen(c->b)); put(w, "\t");
  if (gx_grid_rule_number(c->a, &v)) numtxt(w, v);
  put(w, "\t");
  if (gx_grid_rule_number(c->b, &v)) numtxt(w, v);
}
static void put_color(const gx_grid *g, gx_wbuf *w, gx_u8 i) {
  char b[8];
  put(w, "\t");
  if (i && i < g->c.npalette) { sprintf(b, "%03X", (unsigned)g->c.palette[i]); put(w, b); }
}
static size_t shown_text(const gx_grid *g, const gx_sheet *sh, gx_u32 r, gx_u16 c, char *out, size_t cap) {
  const gx_gcell *x = gx_sheet_cell(sh, r, c); gx_wbuf t; size_t n = 0;
  gx_wb_init(&t);
  if (x && x->type != GC_BLANK && !gx_grid_display(g, sh, x, &t) && !t.err) { n = t.len < cap - 1 ? t.len : cap - 1; memcpy(out, t.p, n); }
  out[n] = 0; gx_wb_free(&t);
  return n;
}
/* Conditions, plus what a spreadsheet file needs and only the core can work out: the values each filtered column lets through. */
static void export_rules(const gx_grid *g, const gx_sheet *sh, gx_wbuf *w) {
  gx_u32 i, j, k, r; char b[32];
  for (i = 0; i < sh->cond.n; i++) {
    const gx_crule *c = &sh->cond.v[i];
    put(w, "R\t"); put_area(w, c); sprintf(b, "\t%u", c->op); put(w, b); put_color(g, w, c->fg); put_color(g, w, c->bg); put_values(w, c); put(w, "\n");
  }
  if (!sh->filt.n) return;
  { gx_crule a = sh->filt.v[0]; a.c1 = 255; a.c2 = 0;          /* the columns of the list as far as the conditions say */
    for (i = 0; i < sh->filt.n; i++) { if (sh->filt.v[i].c1 < a.c1) a.c1 = sh->filt.v[i].c1; if (sh->filt.v[i].c2 > a.c2) a.c2 = sh->filt.v[i].c2; }
    for (; a.c1; a.c1--) if (!gx_sheet_cell(sh, a.r1, (gx_u16)(a.c1 - 1))) break;     /* and the headings beside them */
    while (a.c2 + 1 < GX_MAX_COLS && gx_sheet_cell(sh, a.r1, (gx_u16)(a.c2 + 1))) a.c2++;
    if (a.fg) loss("column-filter", "a list without headings: a spreadsheet takes its first row as the heading");
    put(w, "L\t"); put_area(w, &a); put(w, a.fg ? "\t0\n" : "\t1\n"); }
  for (i = 0; i < sh->filt.n; i++) {
    const gx_crule *c = &sh->filt.v[i];
    sprintf(b, "Q\t%u\t%u\t%u", c->c1, c->op, c->bg & GX_FILT_OR); put(w, b); put_values(w, c); put(w, "\n");
  }
  for (i = 0; i < sh->filt.n; i = j) {                         /* one column at a time */
    static char text[128], seen[512][64]; gx_u32 n = 0; int blank = 0; const gx_crule *c = &sh->filt.v[i];
    for (j = i + 1; j < sh->filt.n && sh->filt.v[j].c1 == c->c1; j++) ;
    sprintf(b, "K\t%u", c->c1);
    for (r = c->r1 + (c->fg ? 0u : 1u); r <= c->r2; r++) {
      int pass = 1, group = 1;
      for (k = i; k < j; k++) {
        const gx_crule *f = &sh->filt.v[k]; int m = gx_grid_test(g, sh, r, f->c1, f->op, f->a, f->b);
        if (k > i && (f->bg & GX_FILT_OR)) group |= m; else { pass = pass && group; group = m; }
      }
      if (!(pass && group)) continue;
      if (!shown_text(g, sh, r, c->c1, text, sizeof seen[0])) { blank = 1; continue; }
      for (k = 0; k < n && strcasecmp(seen[k], text); k++) ;
      if (k == n && n < 512) strcpy(seen[n++], text);
      else if (k == n) { loss("column-filter", "more than 512 different values"); break; }
    }
    put(w, b); put(w, blank ? "\t1" : "\t0");
    for (k = 0; k < n; k++) { put(w, "\t"); esc(w, seen[k], (gx_u32)strlen(seen[k])); }
    put(w, "\n");
  }
  for (r = 0; r < sh->nrowh; r++) if (sh->rowh[r] & GX_FILTERED) { sprintf(b, "H\t%lu\n", (unsigned long)r + 1); put(w, b); }
}
static int export_grid(gx_grid *g, gx_wbuf *w) {
  gx_u32 si, i; gx_grid_recalc(g);
  gx_wb_bytes(w, "GSXT\t1\nfamily\tgrid\n", 19);
  for (si = 0; si < g->nsheets; si++) {
    const gx_sheet *sh = g->sheets[si]; gx_u32 m;
    gx_wb_bytes(w, "S\t", 2); esc(w, sh->name, (gx_u32)strlen(sh->name)); gx_wb_u8(w, '\n');
    for (i = 0; i < GX_MAX_COLS; i++) if (sh->colw[i]) { char b[48]; sprintf(b, "W\t%u\t%u\n", i, sh->colw[i]); gx_wb_bytes(w, b, (gx_u32)strlen(b)); }
    for (i = 0; i < sh->ncells; i++) {
      const gx_gcell *c = &sh->cells[i]; gx_wbuf ref; gx_wb_init(&ref); gx_grid_cell_ref(&ref, c->row, c->col);
      if (c->type != GC_BLANK) {
        gx_wb_bytes(w, "V\t", 2); gx_wb_bytes(w, ref.p, ref.len); gx_wb_u8(w, '\t');
        switch (c->type) {
          case GC_NUM: numtxt(w, c->num); break;
          case GC_BOOL: gx_wb_bytes(w, c->num != 0 ? "TRUE" : "FALSE", c->num != 0 ? 4 : 5); break;
          case GC_STR: { const char *s = gx_grid_str(g, c->str); if (risky_text(s)) gx_wb_u8(w, '\''); esc(w, s, (gx_u32)strlen(s)); break; }
          case GC_ERR: { const char *e = c->err < 7 ? ERRN[c->err] : "#VALUE!"; esc(w, e, (gx_u32)strlen(e)); break; }
          case GC_FORMULA: {
            gx_wbuf ft; gx_wb_init(&ft); gx_grid_formula_text(g, c, &ft); gx_wb_u8(w, '='); esc(w, (const char *)ft.p, ft.len); gx_wb_free(&ft);
            gx_wb_bytes(w, "\t", 1);
            if (c->ctype == GC_NUM) { gx_wb_bytes(w, "n:", 2); numtxt(w, c->cnum); }
            else if (c->ctype == GC_BOOL) gx_wb_bytes(w, c->cnum != 0 ? "b:TRUE" : "b:FALSE", c->cnum != 0 ? 6 : 7);
            else if (c->ctype == GC_ERR) { const char *e = c->cerr < 7 ? ERRN[c->cerr] : "#VALUE!"; gx_wb_bytes(w, "e:", 2); esc(w, e, (gx_u32)strlen(e)); }
            else if (c->ctype == GC_STR) { const char *s = gx_grid_str(g, c->cstr); gx_wb_bytes(w, "s:", 2); esc(w, s, (gx_u32)strlen(s)); }
            break; }
          default: break;
        }
        gx_wb_u8(w, '\n');
      }
      if (c->xf && c->xf < g->nxfs && g->xfs[c->xf].numfmt) { const char *fc = g->fmts[g->xfs[c->xf].numfmt]; gx_wb_bytes(w, "F\t", 2); gx_wb_bytes(w, ref.p, ref.len); gx_wb_u8(w, '\t'); esc(w, fc, (gx_u32)strlen(fc)); gx_wb_u8(w, '\n'); }
      gx_wb_free(&ref);
    }
    for (m = 0; m < sh->nmerges; m++) { gx_wbuf a, b2; gx_wb_init(&a); gx_wb_init(&b2); gx_grid_cell_ref(&a, sh->merges[m].r1, sh->merges[m].c1); gx_grid_cell_ref(&b2, sh->merges[m].r2, sh->merges[m].c2); gx_wb_bytes(w, "M\t", 2); gx_wb_bytes(w, a.p, a.len); gx_wb_u8(w, ':'); gx_wb_bytes(w, b2.p, b2.len); gx_wb_u8(w, '\n'); gx_wb_free(&a); gx_wb_free(&b2); }
    export_rules(g, sh, w);
  }
  return w->err;
}

/* ---------- deck ---------- */
static gx_box *role_box(gx_slide *s, gx_u8 role) { gx_u32 i; for (i = 0; i < s->nboxes; i++) if (s->boxes[i].role == role) return &s->boxes[i]; return NULL; }
static int set_plain(gx_deck *d, gx_box *b, const char *u) { gx_story *st = b ? gx_deck_box_story(d, b) : NULL; return st ? gx_story_set_utf8(st, u, (gx_u32)strlen(u)) : 0; }
static int import_deck(Lines *L, gx_wbuf *out) {
  gx_deck *d = gx_deck_new(); size_t li; int rc = 0; gx_slide *cur = NULL;
  if (!d) return GX_E_NOMEM;
  for (li = 2; li < L->n && !rc; li++) {
    char *f[MAXF]; int nf = fields(L->line[li], f);
    if (nf < 0) { rc = GX_E_NOMEM; break; }
    if (!strcmp(f[0], "SLIDE") && nf >= 2) {
      int lay = atoi(f[1]); gx_u32 oid; if (lay < 0 || (gx_u32)lay >= d->nlayouts) lay = 1;
      gx_deck_defaults(d);                       /* the slides before it have their text now */
      rc = gx_deck_add_slide(d, d->layouts[lay].oid, d->nslides, &oid); cur = rc ? NULL : &d->slides[d->nslides - 1];
      if (cur && nf >= 3 && atoi(f[2])) { gx_trans t; memset(&t, 0, sizeof t); t.kind = (gx_u8)atoi(f[2]); t.duration_ms = nf >= 4 ? (gx_u16)atoi(f[3]) : 500; t.dir = nf >= 5 ? (gx_u8)atoi(f[4]) : 0; if (gx_deck_set_transition(d, cur, &t)) loss("transition", f[2]); }
    } else if (cur && (!strcmp(f[0], "TITLE") || !strcmp(f[0], "BODY") || !strcmp(f[0], "SUB")) && nf >= 2) {
      gx_u8 role = f[0][0] == 'T' ? GR_TITLE : f[0][0] == 'B' ? GR_BODY : GR_SUBTITLE; gx_box *b = role_box(cur, role);
      if (!b) loss("placeholder", f[0]); else rc = set_plain(d, b, f[1]);
    } else if (cur && !strcmp(f[0], "NOTES") && nf >= 2) { gx_story *n = gx_deck_notes(d, cur, 1); if (n) rc = gx_story_set_utf8(n, f[1], (gx_u32)strlen(f[1])); }
    else if (f[0][0]) loss("unknown-line", f[0]);
    free_fields(f, nf);
  }
  if (!rc) rc = gx_deck_save(d, out);
  gx_deck_free(d); return rc;
}
static void story_line(const gx_deck *d, const gx_box *b, const char *tag, gx_wbuf *w) {
  gx_story *st = b ? gx_deck_box_story(d, b) : NULL; gx_wbuf t; if (!st) return;
  gx_wb_init(&t); gx_story_to_utf8(st, &t); if (t.len && t.p[t.len - 1] == '\n') t.len--;
  gx_wb_bytes(w, tag, (gx_u32)strlen(tag)); gx_wb_u8(w, '\t'); esc(w, (const char *)t.p, t.len); gx_wb_u8(w, '\n'); gx_wb_free(&t);
}
static int export_deck(gx_deck *d, gx_wbuf *w) {
  gx_u32 i, j; gx_wb_bytes(w, "GSXT\t1\nfamily\tdeck\n", 19);
  if (d->nmasters && d->masters[0].nboxes) loss("deck-master", "footer and slide numbers not exported");
  if (d->nmasters && d->masters[0].bg < d->c.npalette && d->c.palette[d->masters[0].bg] == 0) loss("deck-master", "dark background not exported");
  for (i = 0; i < d->nslides; i++) {
    gx_slide *s = &d->slides[i]; char b[80]; int lay = 1; gx_u32 k; gx_story *n;
    for (k = 0; k < d->nlayouts; k++) if (d->layouts[k].oid == s->layout_oid) lay = (int)k;
    sprintf(b, "SLIDE\t%d\t%u\t%u\t%u\n", lay, s->tran.kind, s->tran.duration_ms, s->tran.dir); gx_wb_bytes(w, b, (gx_u32)strlen(b));
    story_line(d, role_box(s, GR_TITLE), "TITLE", w); story_line(d, role_box(s, GR_SUBTITLE), "SUB", w); story_line(d, role_box(s, GR_BODY), "BODY", w);
    n = gx_deck_notes(d, s, 0);
    if (n) { gx_wbuf t; gx_wb_init(&t); gx_story_to_utf8(n, &t); if (t.len && t.p[t.len - 1] == '\n') t.len--; gx_wb_bytes(w, "NOTES\t", 6); esc(w, (const char *)t.p, t.len); gx_wb_u8(w, '\n'); gx_wb_free(&t); }
    for (j = 0; j < s->nboxes; j++) if (s->boxes[j].kind == GB_TABLE) loss("deck-table", "slide table not exported"); else if (s->boxes[j].role == 0) loss("deck-box", "free-form box not exported");
  }
  return w->err;
}

int main(int argc, char **argv) {
  gx_u8 *buf; gx_u32 n; int rc, fam = 0; gx_wbuf w;
  if (argc < 3) { fprintf(stderr, "usage: gsxconv import in.gsxt out.gsx | export in.gsx out.gsxt | info in.gsx\n"); return 2; }
  if ((rc = slurp(argv[2], &buf, &n))) { fprintf(stderr, "ERROR: read %d\n", rc); return 1; }
  gx_wb_init(&w);
  if (!strcmp(argv[1], "import") && argc == 4) {
    Lines L; char *fam_f[MAXF]; int nf;
    if (split_lines(buf, n, &L) || L.n < 2 || strncmp(L.line[0], "GSXT\t1", 6)) { fprintf(stderr, "ERROR: not a gsxt v1 file\n"); return 1; }
    fam_f[0] = fam_f[1] = NULL;
    nf = fields(L.line[1], fam_f);
    if (nf < 2 || strcmp(fam_f[0], "family")) { fprintf(stderr, "ERROR: missing family line\n"); return 1; }
    if (!strcmp(fam_f[1], "word")) rc = import_word(&L, &w); else if (!strcmp(fam_f[1], "grid")) rc = import_grid(&L, &w); else if (!strcmp(fam_f[1], "deck")) rc = import_deck(&L, &w); else rc = GX_E_FAMILY;
    free_fields(fam_f, nf); free(L.line);
    if (g_loss_chars) { char m[64]; sprintf(m, "%d characters not in Mac OS Roman became '?'", g_loss_chars); loss("charset", m); }
    if (!rc) rc = spit(argv[3], w.p, w.len);
  } else if (!strcmp(argv[1], "export") && argc == 4) {
    if ((rc = gx_wdoc_peek_family(buf, n, &fam))) goto err;
    if (fam == GFAM_WORD) { gx_wdoc *d; if (!(rc = gx_wdoc_load(buf, n, &d))) { word_unkept(d); rc = export_word(d, &w); gx_wdoc_free(d); } }
    else if (fam == GFAM_GRID) { gx_grid *g; if (!(rc = gx_grid_load(buf, n, &g))) { grid_unkept(g); rc = export_grid(g, &w); gx_grid_free(g); } }
    else if (fam == GFAM_DECK) { gx_deck *d; if (!(rc = gx_deck_load(buf, n, &d))) { rc = export_deck(d, &w); gx_deck_free(d); } }
    else rc = GX_E_FAMILY;
    if (!rc) rc = spit(argv[3], w.p, w.len);
  } else if (!strcmp(argv[1], "info") && argc == 3) {
    if ((rc = gx_wdoc_peek_family(buf, n, &fam))) goto err;
    if (fam == GFAM_WORD) { gx_wdoc *d; if (!(rc = gx_wdoc_load(buf, n, &d))) { printf("family: word\nparagraphs: %u\ntables: %u\n", d->body->npars, d->ntables); gx_wdoc_free(d); } }
    else if (fam == GFAM_GRID) { gx_grid *g; if (!(rc = gx_grid_load(buf, n, &g))) { printf("family: grid\nsheets: %u\n", g->nsheets); gx_grid_free(g); } }
    else if (fam == GFAM_DECK) { gx_deck *d; if (!(rc = gx_deck_load(buf, n, &d))) { printf("family: deck\nslides: %u\n", d->nslides); gx_deck_free(d); } }
    else rc = GX_E_FAMILY;
  } else { fprintf(stderr, "bad arguments\n"); return 2; }
err:
  gx_wb_free(&w); free(buf);
  if (rc) { fprintf(stderr, "ERROR: code %d\n", rc); return 1; }
  return 0;
}
