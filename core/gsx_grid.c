#include "gsx_grid_int.h"
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>


/* ---------- model ---------- */
void gx_sheet_free(gx_sheet *sh) {
  gx_u32 i;
  if (!sh) return;
  for (i = 0; i < sh->ncells; i++) gx_free(sh->cells[i].tok);
  gx_free(sh->cells); gx_free(sh->rowh); gx_free(sh->merges); gx_free(sh->tables); gx_free(sh->dvals); gx_free(sh->cond.v); gx_free(sh->filt.v); gx_node_free_list(sh->extras); gx_free(sh);
}
gx_sheet *gx_grid_add_sheet(gx_grid *g, const char *name) {
  gx_sheet *sh, **np; gx_u32 i;
  if (g->nsheets >= 255) return NULL;
  for (i = 0; i < g->nsheets; i++) if (!strcmp(g->sheets[i]->name, name)) return NULL;
  sh = (gx_sheet *)gx_alloc(sizeof *sh); if (!sh) return NULL;
  np = (gx_sheet **)gx_realloc(g->sheets, (g->nsheets + 1) * (gx_u32)sizeof(gx_sheet *));
  if (!np) { gx_free(sh); return NULL; }
  g->sheets = np; strncpy(sh->name, name, 63); sh->oid = gx_common_new_oid(&g->c);
  g->sheets[g->nsheets++] = sh; return sh;
}
gx_grid *gx_grid_new(void) {
  gx_grid *g = (gx_grid *)gx_alloc(sizeof *g); gx_xf xf;
  if (!g) return NULL;
  gx_common_init(&g->c, GFAM_GRID);
  gx_common_add_font(&g->c, "Helvetica");
  gx_grid_sst_add(g, "");                       /* index 0 = empty string */
  gx_grid_fmt_add(g, "General");
  memset(&xf, 0, sizeof xf); xf.size8 = 80; gx_grid_xf_add(g, &xf);
  if (!gx_grid_add_sheet(g, "Sheet1")) { gx_grid_free(g); return NULL; }
  return g;
}
void gx_grid_free(gx_grid *g) {
  gx_u32 i;
  if (!g) return;
  for (i = 0; i < g->nsheets; i++) gx_sheet_free(g->sheets[i]);
  for (i = 0; i < g->nsst; i++) gx_free(g->sst[i]);
  for (i = 0; i < g->nfmts; i++) gx_free(g->fmts[i]);
  gx_free(g->names); gx_free(g->sheets); gx_free(g->sst); gx_free(g->fmts); gx_free(g->xfs); gx_common_free(&g->c); gx_free(g);
}
gx_u32 gx_grid_sst_add(gx_grid *g, const char *s) {
  gx_u32 i;
  for (i = 0; i < g->nsst; i++) if (g->sst[i][0] == s[0] && !strcmp(g->sst[i], s)) return i;
  if (g->nsst == g->capsst) {
    gx_u32 nc = g->capsst ? g->capsst * 2 : 32; char **np = (char **)gx_realloc(g->sst, nc * (gx_u32)sizeof(char *));
    if (!np) return 0; g->sst = np; g->capsst = nc;
  }
  g->sst[g->nsst] = gx_strdup(s); if (!g->sst[g->nsst]) return 0;
  return g->nsst++;
}
const char *gx_grid_str(const gx_grid *g, gx_u32 idx) { return idx < g->nsst ? g->sst[idx] : ""; }
int gx_grid_fmt_add(gx_grid *g, const char *code) {
  gx_u32 i; char **np;
  for (i = 0; i < g->nfmts; i++) if (!strcmp(g->fmts[i], code)) return (int)i;
  np = (char **)gx_realloc(g->fmts, (g->nfmts + 1) * (gx_u32)sizeof(char *)); if (!np) return -1;
  g->fmts = np; g->fmts[g->nfmts] = gx_strdup(code); if (!g->fmts[g->nfmts]) return -1;
  return (int)g->nfmts++;
}
int gx_grid_xf_add(gx_grid *g, const gx_xf *xf) {
  gx_u32 i; gx_xf *np;
  for (i = 0; i < g->nxfs; i++) if (!memcmp(&g->xfs[i], xf, sizeof *xf)) return (int)i;
  np = (gx_xf *)gx_realloc(g->xfs, (g->nxfs + 1) * (gx_u32)sizeof(gx_xf)); if (!np) return -1;
  g->xfs = np; g->xfs[g->nxfs] = *xf; return (int)g->nxfs++;
}

/* Binary search by a halving byte step: one long multiply in all, where indexing each probe calls ~UMUL4 (slow on a 65816). */
gx_u32 gx_sheet_lower(const gx_sheet *sh, gx_u32 row, gx_u16 col) {
  gx_u32 n = sh->ncells, pos = 0, step = 1, bytes; const gx_gcell *p = sh->cells;
  if (!n) return 0;
  while (step <= n / 2) step <<= 1;
  for (bytes = step * (gx_u32)sizeof(gx_gcell); step; step >>= 1, bytes >>= 1) {
    const gx_gcell *q;
    if (pos + step > n) continue;
    q = (const gx_gcell *)((const char *)p + bytes) - 1;
    if (q->row < row || (q->row == row && q->col < col)) { pos += step; p = q + 1; }
  }
  return pos;
}
static gx_u32 find_pos(const gx_sheet *sh, gx_u32 row, gx_u16 col, int *found) {
  gx_u32 lo;
  if (sh->ncells) {                                   /* loading adds cells in order: after the last one */
    const gx_gcell *z = sh->cells + (sh->ncells - 1);
    if (z->row < row || (z->row == row && z->col < col)) { *found = 0; return sh->ncells; }
  }
  lo = gx_sheet_lower(sh, row, col);
  *found = lo < sh->ncells && sh->cells[lo].row == row && sh->cells[lo].col == col;
  return lo;
}
gx_gcell *gx_sheet_cell(const gx_sheet *sh, gx_u32 row, gx_u16 col) {
  int f; gx_u32 p = find_pos(sh, row, col, &f); return f ? &sh->cells[p] : NULL;
}
gx_gcell *gx_sheet_touch(gx_sheet *sh, gx_u32 row, gx_u16 col) {
  int f; gx_u32 p;
  if (row >= GX_MAX_ROWS || col >= GX_MAX_COLS) return NULL;
  p = find_pos(sh, row, col, &f);
  if (f) return &sh->cells[p];
  if (sh->ncells >= GX_MAX_CELLS) return NULL;
  if (sh->ncells == sh->cap) {
    gx_u32 nc = sh->cap ? sh->cap * 2 : 32; gx_gcell *np = (gx_gcell *)gx_realloc(sh->cells, nc * (gx_u32)sizeof(gx_gcell));
    if (!np) return NULL; sh->cells = np; sh->cap = nc;
  }
  memmove(&sh->cells[p + 1], &sh->cells[p], (sh->ncells - p) * sizeof(gx_gcell));
  memset(&sh->cells[p], 0, sizeof(gx_gcell)); sh->cells[p].row = row; sh->cells[p].col = col; sh->ncells++;
  return &sh->cells[p];
}
int gx_sheet_clear(gx_sheet *sh, gx_u32 row, gx_u16 col) {
  int f; gx_u32 p = find_pos(sh, row, col, &f);
  if (!f) return GX_OK;
  gx_free(sh->cells[p].tok);
  memmove(&sh->cells[p], &sh->cells[p + 1], (sh->ncells - p - 1) * sizeof(gx_gcell)); sh->ncells--; return GX_OK;
}
static void reset_value(gx_gcell *c) { gx_free(c->tok); c->tok = NULL; c->ntok = 0; c->num = 0; c->str = 0; c->err = 0; c->ctype = 0; c->cnum = 0; c->cstr = 0; c->cerr = 0; }
int gx_grid_set_number(gx_grid *g, gx_sheet *sh, gx_u32 row, gx_u16 col, double v) {
  gx_gcell *c = gx_sheet_touch(sh, row, col); (void)g; if (!c) return GX_E_LIMIT;
  reset_value(c); c->type = GC_NUM; c->num = v; return GX_OK;
}
int gx_grid_set_string(gx_grid *g, gx_sheet *sh, gx_u32 row, gx_u16 col, const char *s) {
  gx_gcell *c = gx_sheet_touch(sh, row, col); if (!c) return GX_E_LIMIT;
  reset_value(c); c->type = GC_STR; c->str = gx_grid_sst_add(g, s); return GX_OK;
}
int gx_grid_set_bool(gx_grid *g, gx_sheet *sh, gx_u32 row, gx_u16 col, int v) {
  gx_gcell *c = gx_sheet_touch(sh, row, col); (void)g; if (!c) return GX_E_LIMIT;
  reset_value(c); c->type = GC_BOOL; c->num = v ? 1 : 0; return GX_OK;
}
int gx_grid_set_formula(gx_grid *g, gx_sheet *sh, gx_u32 row, gx_u16 col, const char *text, int *errpos) {
  gx_wbuf t; int rc; gx_gcell *c;
  gx_wb_init(&t);
  if ((rc = gx_formula_compile(g, text, &t, errpos))) { gx_wb_free(&t); return rc; }
  c = gx_sheet_touch(sh, row, col); if (!c) { gx_wb_free(&t); return GX_E_LIMIT; }
  reset_value(c); c->type = GC_FORMULA; c->tok = t.p; c->ntok = t.len;   /* take ownership */
  return GX_OK;
}
/* A typed amount: 12  -1,200.5  $3  ($4)  12%  1e3. Sets *fmt to the number format it asks for, or NULL. */
static int typed_number(const char *s, double *out, const char **fmt) {
  char buf[48], *end; int n = 0, neg = 0, paren = 0, money = 0, pct = 0, group = -1, commas = 0, dot = 0; double d;
  while (*s == ' ') s++;
  if (*s == '(') { paren = neg = 1; s++; } else if (*s == '-' || *s == '+') neg = *s++ == '-';
  if (*s == '$') { money = 1; s++; if (*s == '-' && !neg) { neg = 1; s++; } }
  if (!((*s >= '0' && *s <= '9') || *s == '.') || (s[0] == '0' && (s[1] == 'x' || s[1] == 'X'))) return 0;
  for (; n < (int)sizeof buf - 8; s++) {
    if (*s >= '0' && *s <= '9') { buf[n++] = *s; if (group >= 0) group++; }
    else if (*s == ',' && !dot) { if (!n || (commas ? group != 3 : n > 3)) return 0; commas = 1; group = 0; }
    else if (*s == '.' && !dot) { if (commas && group != 3) return 0; dot = 1; group = -1; buf[n++] = '.'; }
    else break;
  }
  if (commas && !dot && group != 3) return 0;
  if ((*s == 'e' || *s == 'E') && !commas && !money) while (*s && n < (int)sizeof buf - 1 && strchr("eE+-0123456789", *s)) buf[n++] = *s++;
  buf[n] = 0;
  d = strtod(buf, &end); if (end == buf || *end) return 0;
  if (*s == '%' && !money) { pct = 1; s++; }
  if (paren) { if (*s != ')') return 0; s++; }
  while (*s == ' ') s++;
  if (*s) return 0;
  if (neg) d = -d;
  *out = pct ? d / 100.0 : d;
  *fmt = pct ? "0%" : money ? (dot ? "$#,##0.00" : "$#,##0") : commas ? (dot ? "#,##0.00" : "#,##0") : NULL;
  return 1;
}
/* "h:mm[:ss][ AM|PM]" as a part of a day. *secs and *ap say what was typed. */
static int typed_time(const char *s, double *out, int *secs, int *ap) {
  int h = 0, m = 0, sc = 0, i;
  *secs = *ap = 0;
  for (i = 0; *s >= '0' && *s <= '9' && i < 2; i++) h = h * 10 + (*s++ - '0');
  if (!i || *s++ != ':') return 0;
  for (i = 0; *s >= '0' && *s <= '9' && i < 2; i++) m = m * 10 + (*s++ - '0');
  if (i != 2) return 0;
  if (*s == ':') { s++; for (i = 0; *s >= '0' && *s <= '9' && i < 2; i++) sc = sc * 10 + (*s++ - '0'); if (i != 2) return 0; *secs = 1; }
  while (*s == ' ') s++;
  if (((s[0] | 32) == 'a' || (s[0] | 32) == 'p') && (s[1] | 32) == 'm') {
    if (h < 1 || h > 12) return 0;
    h = h % 12 + ((s[0] | 32) == 'p' ? 12 : 0); *ap = 1; s += 2;
  }
  while (*s == ' ') s++;
  if (*s || h > 23 || m > 59 || sc > 59) return 0;
  *out = (h * 3600.0 + m * 60.0 + sc) / 86400.0; return 1;
}
/* A typed date, time or both. fmt receives the matching format code. */
static int typed_when(const char *s, double *out, char *fmt) {
  char d[40]; const char *colon, *t = NULL, *p; double day = 0, part = 0; int secs = 0, ap = 0, alpha = 0; size_t n;
  while (*s == ' ') s++;
  colon = strchr(s, ':');
  if (colon) { for (t = colon; t > s && t[-1] >= '0' && t[-1] <= '9'; t--) ; if (!typed_time(t, &part, &secs, &ap)) return 0; }
  n = t ? (size_t)(t - s) : strlen(s);
  while (n && s[n - 1] == ' ') n--;
  if (n >= sizeof d || (!n && !t)) return 0;
  memcpy(d, s, n); d[n] = 0;
  fmt[0] = 0;
  if (n) {
    if (!gx_date_serial(d, &day)) return 0;
    for (p = d; *p; p++) if ((*p | 32) >= 'a' && (*p | 32) <= 'z') alpha = 1;
    for (p = d + n; p > d && p[-1] >= '0' && p[-1] <= '9'; p--) ;
    strcpy(fmt, alpha ? ((d[0] >= '0' && d[0] <= '9') ? "d-mmm-yyyy" : "mmm d, yyyy")
              : (n > 4 && d[4] == '-') ? "yyyy-mm-dd" : (d + n - p) <= 2 ? "m/d/yy" : "m/d/yyyy");
  }
  if (t) { if (n) strcat(fmt, " "); strcat(fmt, "h:mm"); if (secs) strcat(fmt, ":ss"); if (ap) strcat(fmt, " AM/PM"); }
  *out = day + part; return 1;
}
/* A number the person typed with a format: give the cell that format unless it already has one. */
static int typed_value(gx_grid *g, gx_sheet *sh, gx_u32 row, gx_u16 col, double d, const char *fmt) {
  gx_gcell *c; gx_xf xf; int f, x, rc = gx_grid_set_number(g, sh, row, col, d);
  if (rc || !fmt) return rc;
  c = gx_sheet_cell(sh, row, col); xf = g->xfs[c->xf < g->nxfs ? c->xf : 0];
  if (xf.numfmt) return GX_OK;
  if ((f = gx_grid_fmt_add(g, fmt)) < 0) return GX_OK;
  xf.numfmt = (gx_u32)f;
  if ((x = gx_grid_xf_add(g, &xf)) >= 0) c->xf = (gx_u32)x;
  return GX_OK;
}
int gx_grid_set_input(gx_grid *g, gx_sheet *sh, gx_u32 row, gx_u16 col, const char *text) {
  double d; const char *fmt; char when[32];
  if (!text[0]) return gx_sheet_clear(sh, row, col);
  if (text[0] == '=' && text[1]) { int ep; return gx_grid_set_formula(g, sh, row, col, text + 1, &ep); }
  if (text[0] == '\'') return gx_grid_set_string(g, sh, row, col, text + 1);
  if (!strcmp(text, "TRUE") || !strcmp(text, "true")) return gx_grid_set_bool(g, sh, row, col, 1);
  if (!strcmp(text, "FALSE") || !strcmp(text, "false")) return gx_grid_set_bool(g, sh, row, col, 0);
  if (typed_number(text, &d, &fmt)) return typed_value(g, sh, row, col, d, fmt);
  if (typed_when(text, &d, when)) return typed_value(g, sh, row, col, d, when);
  return gx_grid_set_string(g, sh, row, col, text);
}
/* What to show in the entry line for a number: a date or time cell reads as one, so that typing it back gives the same value. */
void gx_grid_edit_number(const gx_grid *g, const gx_gcell *c, char *out, size_t cap) {
  const char *p = c->xf < g->nxfs && g->xfs[c->xf].numfmt < g->nfmts ? g->fmts[g->xfs[c->xf].numfmt] : "";
  int when = 0; long day, secs; long y; int m, d;
  for (; *p && *p != ';'; p++) {
    if (*p == '"') { while (p[1] && p[1] != '"') p++; if (p[1]) p++; }
    else if (*p == '[') { while (p[1] && *p != ']') p++; }
    else if (*p == '\\' && p[1]) p++;
    else if (*p == '#' || *p == '?') { when = 0; break; }
    else if ((*p | 32) == 'y' || (*p | 32) == 'd' || (*p | 32) == 'h') when = 1;
  }
  if (!when || !(c->num >= 0) || c->num >= 2958466.0) { snprintf(out, cap, "%.15g", c->num); return; }
  day = (long)c->num; secs = (long)((c->num - (double)day) * 86400.0 + 0.5);
  if (secs >= 86400L) { day++; secs -= 86400L; }
  out[0] = 0;
  if (day) { gx_serial_ymd(day, &y, &m, &d); snprintf(out, cap, "%d/%d/%ld", m, d, y); }
  if (secs || !day) { size_t n = strlen(out); snprintf(out + n, cap - n, secs % 60 ? "%s%ld:%02ld:%02ld" : "%s%ld:%02ld", n ? " " : "", secs / 3600, secs / 60 % 60, secs % 60); }
}
int gx_grid_reads_as_number(const char *text) {
  double d; const char *fmt; char when[32];
  return typed_number(text, &d, &fmt) || typed_when(text, &d, when);
}
static int ci_holds(const char *hay, const char *needle) {
  int i, j;
  for (i = 0; hay[i]; i++) {
    for (j = 0; needle[j] && toupper((unsigned char)hay[i + j]) == toupper((unsigned char)needle[j]); j++) ;
    if (!needle[j]) return 1;
  }
  return 0;
}
/* The number a rule's text means: 12, $1,200, 50%, a date or a time. */
int gx_grid_rule_number(const char *s, double *out) {
  const char *fmt; char when[32];
  return typed_number(s, out, &fmt) || typed_when(s, out, when);
}
static int ci_order(const char *a, const char *b) {
  for (; *a && toupper((unsigned char)*a) == toupper((unsigned char)*b); a++, b++) ;
  return toupper((unsigned char)*a) - toupper((unsigned char)*b);
}
/* What a rule sees of a cell: 0 blank, 1 a number, 2 text, 3 other. text gets what is shown. */
static int rule_cell(const gx_grid *g, const gx_sheet *sh, gx_u32 row, gx_u16 col, char *text, size_t cap, double *v) {
  const gx_gcell *x = gx_sheet_cell(sh, row, col); size_t n = 0; gx_wbuf w; int kind;
  text[0] = 0; *v = 0;
  if (!x || x->type == GC_BLANK) return 0;
  kind = x->type == GC_STR || (x->type == GC_FORMULA && x->ctype == GC_STR) ? 2 : 3;
  if (x->type == GC_NUM) *v = x->num, kind = 1;
  else if (x->type == GC_FORMULA && x->ctype == GC_NUM) *v = x->cnum, kind = 1;
  gx_wb_init(&w);
  if (!gx_grid_display(g, sh, x, &w) && !w.err) { n = w.len < cap - 1 ? (size_t)w.len : cap - 1; memcpy(text, w.p, n); }
  text[n] = 0; gx_wb_free(&w);
  return kind;
}
static int rule_match(int kind, const char *text, double v, int op, const char *a, const char *b) {
  double p, q; int low, high;
  if (op == GX_OP_NOT) {                                          /* a keeps only GX_RULE_TEXT - 1 characters */
    size_t n = strlen(text), m = strlen(a);
    if (m == GX_RULE_TEXT - 1 && n > m) n = m;
    { size_t i; if (n != m) return 1; for (i = 0; i < n && toupper((unsigned char)text[i]) == toupper((unsigned char)a[i]); ) i++; return i < n; }
  }
  if (!text[0]) return 0;
  if (op == GX_OP_CONTAINS) return ci_holds(text, a);
  if (op == GX_OP_EQ) {
    if (kind == 1 && gx_grid_rule_number(a, &p)) return v == p;
    return !ci_order(text, a);
  }
  if (gx_grid_rule_number(a, &p)) {                               /* a number compares with numbers */
    if (kind != 1) return 0;
    if (op == GX_OP_GT) return v > p;
    if (op == GX_OP_LT) return v < p;
    if (op != GX_OP_BETWEEN || !gx_grid_rule_number(b, &q)) return 0;
    return p <= q ? v >= p && v <= q : v >= q && v <= p;
  }
  if (kind != 2) return 0;                                        /* and text with text, ignoring case */
  if (op == GX_OP_GT) return ci_order(text, a) > 0;
  if (op == GX_OP_LT) return ci_order(text, a) < 0;
  if (op != GX_OP_BETWEEN || gx_grid_rule_number(b, &q)) return 0;
  low = ci_order(text, a); high = ci_order(text, b);
  return (low >= 0 && high <= 0) || (low <= 0 && high >= 0);
}
int gx_grid_test(const gx_grid *g, const gx_sheet *sh, gx_u32 row, gx_u16 col, int op, const char *a, const char *b) {
  static char text[128]; double v;
  int kind = rule_cell(g, sh, row, col, text, sizeof text, &v);
  return rule_match(kind, text, v, op, a, b);
}
void gx_grid_cond_look(const gx_grid *g, const gx_sheet *sh, gx_u32 row, gx_u16 col, int *fg, int *bg) {
  gx_u32 i;
  for (i = 0; i < sh->cond.n; i++) {
    const gx_crule *c = &sh->cond.v[i];
    if (row < c->r1 || row > c->r2 || col < c->c1 || col > c->c2 || !gx_grid_test(g, sh, row, col, c->op, c->a, c->b)) continue;
    if (c->fg) *fg = c->fg;
    if (c->bg) *bg = c->bg;
  }
}
int gx_grid_recalc(gx_grid *g) { return gx_formula_eval_all(g, NULL); }
int gx_grid_recalc_area(gx_grid *g, const gx_area *a) { return a->r1 > a->r2 ? GX_OK : gx_formula_eval_all(g, g->calc_ok ? a : NULL); }
gx_u32 gx_sheet_last(const gx_sheet *sh) { return sh->ncells ? sh->cells[sh->ncells - 1].row : 0; }
int gx_grid_recalc_look(gx_grid *g, const gx_area *a, gx_u32 last) { return gx_sheet_last(g->sheets[a->sheet]) == last ? GX_OK : gx_grid_recalc_area(g, a); }
int gx_grid_formula_text(const gx_grid *g, const gx_gcell *c, gx_wbuf *w) {
  if (c->type != GC_FORMULA) return GX_E_FORMAT;
  return gx_formula_unparse(g, c->tok, c->ntok, w);
}
int gx_grid_cell_ref(gx_wbuf *w, gx_u32 row, gx_u16 col) {
  char b[16]; char cn[4]; gx_col_name(col, cn); snprintf(b, sizeof b, "%s%u", cn, (unsigned)row + 1); gx_wb_bytes(w, b, (gx_u32)strlen(b)); return w->err;
}
int gx_grid_parse_ref(const char *s, gx_u32 *row, gx_u16 *col) {
  unsigned c = 0; int nl = 0; gx_u32 r = 0; int nd = 0;
  while ((*s >= 'A' && *s <= 'Z') || (*s >= 'a' && *s <= 'z')) { c = c * 26 + (unsigned)((*s & 0xDF) - 'A' + 1); nl++; s++; if (nl > 3) return 1; }
  while (*s >= '0' && *s <= '9') { r = r * 10 + (gx_u32)(*s - '0'); nd++; s++; if (nd > 6) return 1; }
  if (*s || !nl || !nd || !r || r > GX_MAX_ROWS || !c || c > GX_MAX_COLS) return 1;
  *row = r - 1; *col = (gx_u16)(c - 1); return 0;
}
int gx_grid_set_merge(gx_sheet *sh, gx_u32 r1, gx_u16 c1, gx_u32 r2, gx_u16 c2) {
  gx_u32 i; gx_merge *np;
  if (r1 > r2 || c1 > c2 || r2 >= GX_MAX_ROWS || c2 >= GX_MAX_COLS || (r1 == r2 && c1 == c2)) return GX_E_FORMAT;
  for (i = 0; i < sh->nmerges; i++) { const gx_merge *m = &sh->merges[i]; if (!(r2 < m->r1 || r1 > m->r2 || c2 < m->c1 || c1 > m->c2)) return GX_E_FORMAT; }
  np = (gx_merge *)gx_realloc(sh->merges, (sh->nmerges + 1) * (gx_u32)sizeof(gx_merge)); if (!np) return GX_E_NOMEM;
  sh->merges = np; sh->merges[sh->nmerges].r1 = r1; sh->merges[sh->nmerges].c1 = c1; sh->merges[sh->nmerges].r2 = r2; sh->merges[sh->nmerges].c2 = c2; sh->nmerges++;
  return GX_OK;
}

/* ---------- names and tables ---------- */
static int same_name(const char *a, const char *b) {
  for (; *a && toupper((unsigned char)*a) == toupper((unsigned char)*b); a++, b++) ;
  return !*a && !*b;
}
int gx_name_valid(const char *s) {
  size_t i, letters = 0, digits = 0;
  if (!(isalpha((unsigned char)*s) || *s == '_') || strlen(s) >= GX_NAME_LEN) return 0;
  for (i = 0; s[i]; i++) if (!(isalnum((unsigned char)s[i]) || s[i] == '_' || s[i] == '.')) return 0;
  while (isalpha((unsigned char)s[letters])) letters++;
  while (isdigit((unsigned char)s[letters + digits])) digits++;
  if (letters && letters <= 3 && digits && !s[letters + digits]) return 0;            /* looks like a cell */
  return !same_name(s, "TRUE") && !same_name(s, "FALSE");
}
gx_name *gx_grid_name(const gx_grid *g, const char *name) {
  gx_u32 i; for (i = 0; i < g->nnames; i++) if (same_name(g->names[i].name, name)) return &g->names[i];
  return NULL;
}
gx_tbl *gx_grid_table_named(const gx_grid *g, const char *name, gx_u32 *sheet) {
  gx_u32 s, i;
  for (s = 0; s < g->nsheets; s++) for (i = 0; i < g->sheets[s]->ntables; i++)
    if (same_name(g->sheets[s]->tables[i].name, name)) { if (sheet) *sheet = s; return &g->sheets[s]->tables[i]; }
  return NULL;
}
gx_tbl *gx_sheet_table_at(const gx_sheet *sh, gx_u32 row, gx_u16 col) {
  gx_u32 i;
  for (i = 0; i < sh->ntables; i++) { gx_tbl *t = &sh->tables[i]; if (row >= t->r1 && row <= t->r2 && col >= t->c1 && col <= t->c2) return t; }
  return NULL;
}
int gx_grid_define_name(gx_grid *g, const char *name, gx_u32 sheet, gx_u32 r1, gx_u16 c1, gx_u32 r2, gx_u16 c2) {
  gx_name *n = gx_grid_name(g, name), *np;
  if (!gx_name_valid(name) || sheet >= g->nsheets || r1 > r2 || c1 > c2 || r2 >= GX_MAX_ROWS || c2 >= GX_MAX_COLS) return GX_E_FORMAT;
  if (!n) {
    if (g->nnames >= 256 || gx_grid_table_named(g, name, NULL)) return GX_E_FORMAT;
    np = (gx_name *)gx_realloc(g->names, (g->nnames + 1) * (gx_u32)sizeof(gx_name)); if (!np) return GX_E_NOMEM;
    g->names = np; n = &np[g->nnames++]; memset(n, 0, sizeof *n); strcpy(n->name, name);
  }
  n->sheet = (gx_u8)sheet; n->r1 = r1; n->c1 = c1; n->r2 = r2; n->c2 = c2;
  return GX_OK;
}
void gx_grid_delete_name(gx_grid *g, gx_u32 i) {
  if (i >= g->nnames) return;
  memmove(g->names + i, g->names + i + 1, (g->nnames - i - 1) * sizeof g->names[0]); g->nnames--;
}

/* ---------- number formats ---------- */
/* n in decimal, at least min digits, written before end. Returns the first digit. */
static char *digits_of(long n, int min, char *end) {
  unsigned u;
  for (; n > 0xFFFFL; n /= 10, min--) *--end = (char)('0' + (int)(n % 10));
  for (u = (unsigned)n; u || min > 0; u /= 10, min--) *--end = (char)('0' + u % 10);
  return end;
}
/* a (not negative) times 10^dec, rounded, if that is certain without decimal text (several ms on the IIgs); else -1. Below 1e9 the product
 * and a value cut to 15 digits are each within 1e-5 of the true one, so they only disagree on fractions close to a half. */
static long quick_round(double a, int dec) {
  static const long ten[] = { 1, 10, 100, 1000, 10000, 100000L, 1000000L }; long n;
  if (dec > 6) return -1;
  if (dec) a *= ten[dec];
  if (!(a < 1e9)) return -1;
  n = (long)a; a -= n;
  if (a == 0) return n;
  if (a < 0) { n--; a += 1; }
  return a > 0.4999 && a < 0.5001 ? -1 : a > 0.5 ? n + 1 : n;
}
static void digits_round(double a, int maxdec, char *ip, size_t ipcap, char *fp, size_t fpcap, int *carry_zero) {
  char buf[64]; int exp10, i, iplen; char dg[16]; char ipb[400]; char fpb[64]; int round_idx;
  (void)ipcap; (void)fpcap; *carry_zero = 0;
  if (maxdec > 30) maxdec = 30;
  { long q = quick_round(a, maxdec);
    if (q >= 0) {
      char *e = buf + sizeof buf, *d = digits_of(q, maxdec + 1, e); i = (int)(e - d) - maxdec;
      memcpy(ip, d, (size_t)i); ip[i] = 0; memcpy(fp, d + i, (size_t)maxdec); fp[maxdec] = 0; *carry_zero = !q; return;
    } }
  if (a == 0) { strcpy(ip, "0"); memset(fp, '0', (size_t)maxdec); fp[maxdec] = 0; *carry_zero = 1; return; }     /* -0 too */
  snprintf(buf, sizeof buf, "%.14e", a);
  dg[0] = buf[0]; for (i = 0; i < 14; i++) dg[1 + i] = buf[2 + i]; dg[15] = 0;
  exp10 = atoi(strchr(buf, 'e') + 1);
  iplen = exp10 >= 0 ? exp10 + 1 : 1; if (iplen > 300) iplen = 300;
  memset(ipb, '0', (size_t)iplen); ipb[iplen] = 0; memset(fpb, '0', (size_t)maxdec); fpb[maxdec] = 0;
  for (i = 0; i < 15; i++) {
    int p = exp10 - i;
    if (p >= 0) { int idx = iplen - 1 - p; if (idx >= 0 && idx < iplen) ipb[idx] = dg[i]; }
    else { int idx = -p - 1; if (idx < maxdec) fpb[idx] = dg[i]; }
  }
  round_idx = exp10 + maxdec + 1;
  if (round_idx >= 0 && round_idx < 15 && dg[round_idx] >= '5') {
    int k = maxdec - 1, carry = 1;
    while (carry && k >= 0) { if (fpb[k] == '9') { fpb[k] = '0'; k--; } else { fpb[k]++; carry = 0; } }
    k = iplen - 1; while (carry && k >= 0) { if (ipb[k] == '9') { ipb[k] = '0'; k--; } else { ipb[k]++; carry = 0; } }
    if (carry) { memmove(ipb + 1, ipb, (size_t)iplen + 1); ipb[0] = '1'; }
  }
  strcpy(ip, ipb); strcpy(fp, fpb);
  { int allz = 1; for (i = 0; ip[i]; i++) if (ip[i] != '0') allz = 0; for (i = 0; fp[i]; i++) if (fp[i] != '0') allz = 0; *carry_zero = allz; }
}

static void general_text(double v, gx_wbuf *w) {
  char b[64];
  if (!isfinite(v)) { gx_wb_bytes(w, "#NUM!", 5); return; }
  if (v > -1e9 && v < 1e9) {
    long n = (long)v;
    if (n == v) { char *e = b + sizeof b, *d = digits_of(n < 0 ? -n : n, 1, e); if (n < 0) *--d = '-'; gx_wb_bytes(w, d, (gx_u32)(e - d)); return; }
  }
  if (v == floor(v) && fabs(v) < 1e15) snprintf(b, sizeof b, "%.0f", v); else snprintf(b, sizeof b, "%.11g", v);
  if (!strcmp(b, "-0")) strcpy(b, "0");
  gx_wb_bytes(w, b, (gx_u32)strlen(b));
}


/* ---- date/time formats: serial numbers in the Excel 1900 system (serial 1 = 1900-01-01, serial 60 = the
 * fictional 1900-02-29, serial 61 = 1900-03-01). ---- */
static int fmt_is_date(const char *s) {
  for (; *s; s++) {
    if (*s == '"') { s++; while (*s && *s != '"') s++; if (!*s) break; continue; }
    if (*s == '\\' || *s == '_' || *s == '*') { if (!s[1]) break; s++; continue; }
    if (*s == '[') { while (*s && *s != ']') s++; if (!*s) break; continue; }
    if (strchr("yYmMdDhHsS", *s)) return 1;
  }
  return 0;
}
static void civil_from_days(long z, long *y, int *m, int *d) {   /* z = days since 1970-01-01 */
  long era, doe, yoe, doy, mp;
  z += 719468L; era = (z >= 0 ? z : z - 146096L) / 146097L; doe = z - era * 146097L;
  yoe = (doe - doe / 1460 + doe / 36524L - doe / 146096L) / 365; *y = yoe + era * 400;
  doy = doe - (365 * yoe + yoe / 4 - yoe / 100); mp = (5 * doy + 2) / 153;
  *d = (int)(doy - (153 * mp + 2) / 5 + 1); *m = (int)(mp < 10 ? mp + 3 : mp - 9); if (*m <= 2) (*y)++;
}
void gx_serial_ymd(long days, long *y, int *m, int *d) {
  *y = 1900; *m = 1;
  if (days < 61) {
    if (days == 0) *d = 0; else if (days <= 31) *d = (int)days; else if (days <= 59) { *m = 2; *d = (int)(days - 31); } else { *m = 2; *d = 29; }
  } else civil_from_days(days - 25569L, y, m, d);
}
static int ci_prefix(const char *s, const char *pre) {
  while (*pre) { char a = *s, b = *pre; if (a >= 'A' && a <= 'Z') a = (char)(a + 32); if (b >= 'A' && b <= 'Z') b = (char)(b + 32); if (a != b) return 0; s++; pre++; }
  return 1;
}
static int date_text(const char *fmt, double v, gx_wbuf *w) {
  static const char *MON[12] = {"January","February","March","April","May","June","July","August","September","October","November","December"};
  static const char *DAY[7] = {"Sunday","Monday","Tuesday","Wednesday","Thursday","Friday","Saturday"};
  long days, y = 1900; long secs; int mo = 1, dd = 0, wd, hh, mi, ss, ampm = 0, last_h = 0; char b[24]; const char *p;
  if (!(v >= 0.0) || v >= 2958466.0) { gx_wb_bytes(w, "#NUM!", 5); return w->err; }
  days = (long)floor(v); secs = (long)floor((v - (double)days) * 86400.0 + 0.5);
  if (secs >= 86400L) { days++; secs -= 86400L; }
  gx_serial_ymd(days, &y, &mo, &dd);
  wd = (int)(((days - 1) % 7 + 7) % 7);
  hh = (int)(secs / 3600); mi = (int)((secs / 60) % 60); ss = (int)(secs % 60);
  for (p = fmt; *p; p++) if (ci_prefix(p, "am/pm") || ci_prefix(p, "a/p")) { ampm = 1; break; }
  for (p = fmt; *p; p++) {
    char ch = *p; int run = 1;
    if (ch == '"') { const char *q = ++p; while (*q && *q != '"') q++; gx_wb_bytes(w, p, (gx_u32)(q - p)); p = q; if (!*p) break; continue; }
    if (ch == '\\') { if (p[1]) { p++; gx_wb_u8(w, (gx_u8)*p); } continue; }
    if (ch == '_') { if (p[1]) p++; gx_wb_u8(w, ' '); continue; }
    if (ch == '*') { if (p[1]) p++; continue; }
    if (ch == '[') { while (*p && *p != ']') p++; if (!*p) break; continue; }
    if (ci_prefix(p, "am/pm")) { gx_wb_bytes(w, hh >= 12 ? "PM" : "AM", 2); p += 4; last_h = 0; continue; }
    if (ci_prefix(p, "a/p")) { gx_wb_u8(w, hh >= 12 ? 'P' : 'A'); p += 2; last_h = 0; continue; }
    if (strchr("yYmMdDhHsS", ch)) {
      char lc = (char)(ch | 32);
      while (p[run] == ch) run++;
      p += run - 1;
      switch (lc) {
        case 'y': if (run >= 3) snprintf(b, sizeof b, "%04ld", y); else snprintf(b, sizeof b, "%02ld", y % 100); gx_wb_bytes(w, b, (gx_u32)strlen(b)); last_h = 0; break;
        case 'd':
          if (run <= 2) { snprintf(b, sizeof b, run == 1 ? "%d" : "%02d", dd); gx_wb_bytes(w, b, (gx_u32)strlen(b)); }
          else { const char *n = DAY[wd]; gx_wb_bytes(w, n, (gx_u32)(run == 3 ? 3 : strlen(n))); }
          last_h = 0; break;
        case 'h': { int h = hh; if (ampm) { h %= 12; if (!h) h = 12; } snprintf(b, sizeof b, run == 1 ? "%d" : "%02d", h); gx_wb_bytes(w, b, (gx_u32)strlen(b)); last_h = 1; break; }
        case 's': snprintf(b, sizeof b, run == 1 ? "%d" : "%02d", ss); gx_wb_bytes(w, b, (gx_u32)strlen(b)); last_h = 0; break;
        default: {   /* 'm': minutes after an hour or before seconds, otherwise month */
          int minute = last_h; const char *q = p + 1;
          if (!minute) { while (*q && !strchr("yYmMdDhHsS", *q)) { if (*q == '"') { q++; while (*q && *q != '"') q++; if (!*q) break; } q++; } minute = (*q == 's' || *q == 'S'); }
          if (minute) { snprintf(b, sizeof b, run == 1 ? "%d" : "%02d", mi); gx_wb_bytes(w, b, (gx_u32)strlen(b)); }
          else if (run <= 2) { snprintf(b, sizeof b, run == 1 ? "%d" : "%02d", mo); gx_wb_bytes(w, b, (gx_u32)strlen(b)); }
          else { const char *n = MON[mo - 1]; gx_wb_bytes(w, n, (gx_u32)(run == 3 ? 3 : run == 5 ? 1 : strlen(n))); }
          last_h = 0; break; }
      }
      continue;
    }
    gx_wb_u8(w, (gx_u8)ch);
  }
  return w->err;
}

typedef struct { char pre[128], suf[128]; size_t pl, sl; int thousands, pct, int_min, dec_min, dec_max; } NumFmt;
static int number_out(const NumFmt *f, double v, int showminus, gx_wbuf *w) {
  char ip[420], fp[64], *d = ip; int zeroflag, fl; size_t il, k;
  if (f->pct) v *= 100.0;
  if (!(v < 1e9) && (!isfinite(v) || v > 1e299)) { gx_wb_bytes(w, "#NUM!", 5); return w->err; }
  digits_round(v, f->dec_max, ip, sizeof ip, fp, sizeof fp, &zeroflag);
  /* trim optional decimals */
  fl = (int)strlen(fp); while (fl > f->dec_min && fp[fl - 1] == '0') fp[--fl] = 0;
  /* integer digits */
  il = strlen(ip); while (il > 1 && *d == '0') { d++; il--; }
  if (il == 1 && *d == '0' && f->int_min == 0 && fl) il = 0;
  if (showminus && !zeroflag) gx_wb_u8(w, '-');
  gx_wb_bytes(w, f->pre, (gx_u32)f->pl);
  if ((int)il < f->int_min) { memmove(ip + f->int_min - il, d, il); memset(ip, '0', (size_t)f->int_min - il); d = ip; il = (size_t)f->int_min; }
  if (f->thousands) for (; il > 3; d += k, il -= k) { k = (il - 1) % 3 + 1; gx_wb_bytes(w, d, (gx_u32)k); gx_wb_u8(w, ','); }
  gx_wb_bytes(w, d, (gx_u32)il);
  if (fl) { gx_wb_u8(w, '.'); gx_wb_bytes(w, fp, (gx_u32)fl); }
  /* a '-' typed first in the prefix (e.g. "-0.0") would double up, keep as is */
  gx_wb_bytes(w, f->suf, (gx_u32)f->sl);
  return w->err;
}
/* Most codes hold only $ # , 0 . % and one section: read those in one pass. 0: not such a code. */
static int plain_code(const char *p, NumFmt *f) {
  int dot = 0, digit = 0;
  f->pl = f->sl = 0; f->thousands = f->pct = f->int_min = f->dec_min = f->dec_max = 0;
  if (*p == '$') { f->pre[f->pl++] = '$'; p++; }
  for (; *p; p++) switch (*p) {
    case '0': digit = 1; if (dot) { f->dec_max++; f->dec_min++; } else f->int_min++; break;
    case '#': digit = 1; if (dot) f->dec_max++; break;
    case ',': if (!digit || dot) return 0; f->thousands = 1; break;
    case '.': if (dot) return 0; dot = digit = 1; break;
    case '%': if (!digit || p[1]) return 0; f->pct = 1; f->suf[f->sl++] = '%'; break;
    default: return 0;
  }
  return digit && f->int_min < 100;
}
int gx_numfmt(const char *code, double v, gx_wbuf *w) {
  char sec[3][128]; int nsec = 0; size_t i = 0, k = 0; int inq = 0; const char *use; int neg = v < 0, showminus = 0; double v0 = v; NumFmt f;
  if (!code || !*code || !strcmp(code, "General")) { general_text(v, w); return w->err; }
  if (plain_code(code, &f)) return number_out(&f, neg ? -v : v, neg, w);
  memset(sec, 0, sizeof sec);
  for (i = 0; code[i]; i++) {
    if (code[i] == '"') inq = !inq;
    if (code[i] == ';' && !inq) { if (nsec >= 2) break; sec[nsec][k] = 0; nsec++; k = 0; continue; }
    if (k < 127) sec[nsec][k++] = code[i];
  }
  sec[nsec][k] = 0; nsec++;
  if (neg && nsec >= 2) { use = sec[1]; v = -v; }
  else if (v == 0 && nsec >= 3) use = sec[2];
  else { use = sec[0]; if (neg) { showminus = 1; v = -v; } }
  if (fmt_is_date(use)) return date_text(use, v0, w);
  {
    char *prefix = f.pre, *suffix = f.suf; size_t pl = 0, sl = 0; int seen_digit = 0, seen_dot = 0, thousands = 0, pct = 0, int_min = 0, dec_min = 0, dec_max = 0, after_digits = 0;
    const char *p;
    for (p = use; *p; p++) if (*p == '%') pct = 1;
    for (p = use; *p; p++) {
      char ch = *p;
      if (ch == '"') { const char *q = ++p; while (*q && *q != '"') q++; { size_t n = (size_t)(q - p); char *dst = after_digits ? suffix : prefix; size_t *dl = after_digits ? &sl : &pl; if (*dl + n < 120) { memcpy(dst + *dl, p, n); *dl += n; } } p = q; if (!*p) break; continue; }
      if (ch == '\\' && p[1]) { p++; ch = *p; { char *dst = after_digits ? suffix : prefix; size_t *dl = after_digits ? &sl : &pl; if (*dl < 120) dst[(*dl)++] = ch; } continue; }
      if (ch == '0' || ch == '#' || ch == '?') {
        if (after_digits) after_digits = 0, seen_digit = 1;        /* digits after literal: treat as continuing */
        seen_digit = 1;
        if (!seen_dot) { if (ch == '0') int_min++; } else { dec_max++; if (ch == '0') dec_min++; }
        continue;
      }
      if (ch == ',' && seen_digit && !seen_dot) { thousands = 1; continue; }
      if (ch == '.' && !seen_dot) { seen_dot = 1; seen_digit = 1; continue; }
      if (ch == '%') { char *dst = seen_digit ? suffix : prefix; size_t *dl = seen_digit ? &sl : &pl; if (*dl < 120) dst[(*dl)++] = '%'; if (seen_digit) after_digits = 1; continue; }
      if (ch == 'E' || ch == 'e') { general_text(neg ? -v : v, w); return w->err; }     /* scientific: not supported, falls back */
      if (ch == '_' || ch == '*') { if (p[1]) p++; if (ch == '_') { char *dst = seen_digit ? suffix : prefix; size_t *dl = seen_digit ? &sl : &pl; if (*dl < 120) dst[(*dl)++] = ' '; } continue; }
      if (ch == '@') continue;
      if (ch == '[') { while (p[1] && *p != ']') p++; continue; }    /* [Red]: the colour is the screen's job */
      { char *dst = seen_digit ? suffix : prefix; size_t *dl = seen_digit ? &sl : &pl; if (*dl < 120) dst[(*dl)++] = ch; if (seen_digit) after_digits = 1; }
    }
    if (!seen_digit) { gx_wb_bytes(w, prefix, (gx_u32)pl); gx_wb_bytes(w, suffix, (gx_u32)sl); return w->err; }
    f.pl = pl; f.sl = sl; f.thousands = thousands; f.pct = pct; f.int_min = int_min; f.dec_min = dec_min; f.dec_max = dec_max;
    return number_out(&f, v, showminus, w);
  }
}

int gx_grid_display(const gx_grid *g, const gx_sheet *sh, const gx_gcell *c, gx_wbuf *w) {
  static const char *E[] = {"#DIV/0!", "#N/A", "#NAME?", "#NULL!", "#NUM!", "#REF!", "#VALUE!"};
  gx_u8 t = c->type, er = c->err; double n = c->num; gx_u32 s = c->str; const char *fmt = "General";
  (void)sh;
  const gx_xf *x = &g->xfs[(unsigned)c->xf];                 /* 16-bit indexes: the 32-bit multiplication is slow */
  if (c->xf < g->nxfs && x->numfmt < g->nfmts) fmt = g->fmts[(unsigned)x->numfmt];
  if (t == GC_FORMULA) { t = c->ctype; er = c->cerr; n = c->cnum; s = c->cstr; }
  switch (t) {
    case GC_NUM: return gx_numfmt(fmt, n, w);
    case GC_STR: { const char *x = gx_grid_str(g, s); gx_wb_bytes(w, x, (gx_u32)strlen(x)); break; }
    case GC_BOOL: gx_wb_bytes(w, n != 0 ? "TRUE" : "FALSE", n != 0 ? 4 : 5); break;
    case GC_ERR: { const char *x = er < 7 ? E[er] : "#VALUE!"; gx_wb_bytes(w, x, (gx_u32)strlen(x)); break; }
    default: break;
  }
  return w->err;
}

/* ---------- sort ---------- */
typedef struct { gx_gcell *cells; gx_u32 n; gx_u32 orig; double kn; const char *ks; int kt; } RowSl;
static const gx_grid *sort_g; static int sort_desc;
static int row_cmp(const void *a, const void *b) {
  const RowSl *x = (const RowSl *)a, *y = (const RowSl *)b; int c;
  if (x->kt == 9 || y->kt == 9) { if (x->kt == y->kt) return x->orig < y->orig ? -1 : 1; return x->kt == 9 ? 1 : -1; }   /* blanks last */
  if (x->kt != y->kt) c = x->kt < y->kt ? -1 : 1;
  else if (x->kt == 1) { const char *p = x->ks, *q = y->ks; for (;; p++, q++) { int u = (gx_u8)*p, v = (gx_u8)*q; if (u >= 'A' && u <= 'Z') u += 32; if (v >= 'A' && v <= 'Z') v += 32; if (u != v) { c = u < v ? -1 : 1; break; } if (!u) { c = 0; break; } } }
  else c = x->kn < y->kn ? -1 : x->kn > y->kn ? 1 : 0;
  if (sort_desc) c = -c;
  if (!c) return x->orig < y->orig ? -1 : 1;
  return c;
}
int gx_grid_sort(gx_grid *g, gx_sheet *sh, gx_u32 r1, gx_u16 c1, gx_u32 r2, gx_u16 c2, gx_u16 keycol, int descending) {
  gx_u32 nrows, i, k; RowSl *rows; gx_gcell *tmp; gx_u32 ntmp = 0, last;
  if (r2 < r1 || c2 < c1 || keycol < c1 || keycol > c2) return GX_E_FORMAT;
  nrows = r2 - r1 + 1;
  rows = (RowSl *)gx_alloc(nrows * (gx_u32)sizeof(RowSl)); tmp = (gx_gcell *)gx_alloc((sh->ncells + 1) * (gx_u32)sizeof(gx_gcell));
  if (!rows || !tmp) { gx_free(rows); gx_free(tmp); return GX_E_NOMEM; }
  for (i = 0; i < nrows; i++) { rows[i].orig = i; rows[i].kt = 9; }
  /* extract block cells (moving ownership), compact the sheet */
  { gx_u32 o = 0; gx_gcell *keep = sh->cells;
    for (i = 0; i < sh->ncells; i++) {
      gx_gcell *c = &sh->cells[i];
      if (c->row >= r1 && c->row <= r2 && c->col >= c1 && c->col <= c2) tmp[ntmp++] = *c; else keep[o++] = *c;
    }
    sh->ncells = o; }
  /* group tmp by row (tmp is sorted by row, col) */
  for (i = 0; i < ntmp; i = last) {
    gx_u32 r = tmp[i].row - r1; last = i; while (last < ntmp && tmp[last].row == tmp[i].row) last++;
    rows[r].cells = &tmp[i]; rows[r].n = last - i;
    for (k = i; k < last; k++) if (tmp[k].col == keycol) {
      const gx_gcell *c = &tmp[k]; gx_u8 t = c->type; double n = c->num; gx_u32 s = c->str;
      if (t == GC_FORMULA) { t = c->ctype; n = c->cnum; s = c->cstr; }
      if (t == GC_NUM || t == GC_BOOL) { rows[r].kt = t == GC_NUM ? 0 : 2; rows[r].kn = n; }
      else if (t == GC_STR) { rows[r].kt = 1; rows[r].ks = gx_grid_str(g, s); }
    }
  }
  sort_g = g; sort_desc = descending; qsort(rows, nrows, sizeof(RowSl), row_cmp);
  for (i = 0; i < nrows; i++) {
    gx_u32 dst = r1 + i;
    for (k = 0; k < rows[i].n; k++) {
      gx_gcell *nc = gx_sheet_touch(sh, dst, rows[i].cells[k].col);
      if (!nc) { gx_free(rows); gx_free(tmp); return GX_E_LIMIT; }
      gx_free(nc->tok); *nc = rows[i].cells[k];
      if (nc->type == GC_FORMULA) gx_grid_move_refs(g, nc, (long)dst - (long)nc->row, 0);
      nc->row = dst;
    }
  }
  gx_free(rows); gx_free(tmp); return GX_OK;
}

/* ---------- CSV ---------- */
int gx_grid_import_csv(gx_grid *g, gx_sheet *sh, const char *t, gx_u32 n, char delim) {
  gx_u32 i = 0, row = 0; int rc = GX_OK;
  if (n >= 3 && !memcmp(t, "\xEF\xBB\xBF", 3)) i = 3;
  while (i < n) {
    gx_u32 col = 0; int eol = 0;
    while (!eol) {
      gx_wbuf f; int quoted = 0; gx_wb_init(&f);
      if (i < n && t[i] == '"') {
        quoted = 1; i++;
        for (;;) {
          if (i >= n) break;
          if (t[i] == '"') { if (i + 1 < n && t[i + 1] == '"') { gx_wb_u8(&f, '"'); i += 2; continue; } i++; break; }
          gx_wb_u8(&f, (gx_u8)t[i]); i++;
        }
        while (i < n && t[i] != delim && t[i] != '\n' && t[i] != '\r') { gx_wb_u8(&f, (gx_u8)t[i]); i++; }   /* tolerate junk after the closing quote */
      } else {
        while (i < n && t[i] != delim && t[i] != '\n' && t[i] != '\r') { gx_wb_u8(&f, (gx_u8)t[i]); i++; }
      }
      gx_wb_u8(&f, 0);
      if (f.err) { gx_wb_free(&f); return f.err; }
      if (f.len > 1) {
        if (col >= GX_MAX_COLS || row >= GX_MAX_ROWS) { gx_wb_free(&f); return GX_E_LIMIT; }
        { double d; const char *fmt, *s = (const char *)f.p;
          /* imported text is never evaluated as a formula */
          if (!quoted && typed_number(s, &d, &fmt) && !fmt) rc = gx_grid_set_number(g, sh, row, (gx_u16)col, d);
          else rc = gx_grid_set_string(g, sh, row, (gx_u16)col, s); }
        if (rc) { gx_wb_free(&f); return rc; }
      }
      gx_wb_free(&f);
      if (i < n && t[i] == delim) { i++; col++; if (i >= n) eol = 1; continue; }
      eol = 1;
    }
    if (i < n && t[i] == '\r') i++;
    if (i < n && t[i] == '\n') i++;
    row++;
  }
  return rc;
}
int gx_grid_export_csv(const gx_grid *g, const gx_sheet *sh, gx_wbuf *w, char delim, int values) {
  gx_u32 maxr = 0, i; gx_u16 maxc = 0; int any = 0; gx_u32 ci = 0, r, c;
  for (i = 0; i < sh->ncells; i++) { any = 1; if (sh->cells[i].row > maxr) maxr = sh->cells[i].row; if (sh->cells[i].col > maxc) maxc = sh->cells[i].col; }
  if (!any) return GX_OK;
  for (r = 0; r <= maxr; r++) {
    for (c = 0; c <= maxc; c++) {
      gx_wbuf f; const gx_gcell *cell; gx_u32 q; int need;
      gx_wb_init(&f);
      while (ci < sh->ncells && (sh->cells[ci].row < r || (sh->cells[ci].row == r && sh->cells[ci].col < c))) ci++;
      cell = (ci < sh->ncells && sh->cells[ci].row == r && sh->cells[ci].col == c) ? &sh->cells[ci] : NULL;
      if (cell) {
        if (values) {
          gx_u8 t = cell->type == GC_FORMULA ? cell->ctype : cell->type; double nn = cell->type == GC_FORMULA ? cell->cnum : cell->num;
          if (t == GC_NUM) { char b[40]; gx_fmt_double(nn, b, sizeof b); gx_wb_bytes(&f, b, (gx_u32)strlen(b)); }
          else gx_grid_display(g, sh, cell, &f);
        } else gx_grid_display(g, sh, cell, &f);
      }
      need = 0; for (q = 0; q < f.len; q++) { gx_u8 ch = f.p[q]; if (ch == (gx_u8)delim || ch == '"' || ch == '\n' || ch == '\r') need = 1; }
      if (f.len && (f.p[0] == ' ' || f.p[f.len - 1] == ' ')) need = 1;
      if (c) gx_wb_u8(w, (gx_u8)delim);
      if (need) { gx_wb_u8(w, '"'); for (q = 0; q < f.len; q++) { if (f.p[q] == '"') gx_wb_u8(w, '"'); gx_wb_u8(w, f.p[q]); } gx_wb_u8(w, '"'); }
      else gx_wb_bytes(w, f.p, f.len);
      gx_wb_free(&f);
    }
    gx_wb_u8(w, '\n');
  }
  return w->err;
}

/* ---------- save / load ---------- */
static gx_u32 grid_features(const gx_grid *g) {
  gx_u32 f = 0, s, i;
  for (s = 0; s < g->nsheets; s++) { if (g->sheets[s]->nmerges) f |= GFT_MERGED; for (i = 0; i < g->sheets[s]->ncells; i++) if (g->sheets[s]->cells[i].type == GC_FORMULA) f |= GFT_FORMULAS; }
  return f;
}
static int utf8_is_roman(const char *s) {
  const gx_u8 *p = (const gx_u8 *)s;
  while (*p) { gx_u32 cp; int u; if (*p < 0x80) { p++; continue; } u = gx_utf8_decode(p, (gx_u32)strlen((const char *)p), &cp); if (!u || gx_unicode_to_macroman(cp) < 0) return 0; p += u; }
  return 1;
}
static void put_cached(gx_wbuf *w, const gx_gcell *c) {
  gx_wb_u8(w, c->ctype);
  switch (c->ctype) { case GC_NUM: gx_wb_f64(w, c->cnum); break; case GC_STR: gx_wb_vu(w, c->cstr); break; case GC_BOOL: gx_wb_u8(w, c->cnum != 0); break; case GC_ERR: gx_wb_u8(w, c->cerr); break; default: break; }
}
/* One cell after its column: format, type, value. Used by the file format and by undo records. */
static void put_cell(gx_wbuf *w, const gx_gcell *c) {
  gx_wb_vu(w, c->xf); gx_wb_u8(w, c->type);
  switch (c->type) {
    case GC_NUM: gx_wb_f64(w, c->num); break;
    case GC_STR: gx_wb_vu(w, c->str); break;
    case GC_BOOL: gx_wb_u8(w, c->num != 0); break;
    case GC_ERR: gx_wb_u8(w, c->err); break;
    case GC_FORMULA: gx_wb_vu(w, c->ntok); gx_wb_bytes(w, c->tok, c->ntok); put_cached(w, c); break;
    default: break;
  }
}
static int addk(gx_node *g, const char *tag, gx_wbuf *w) {
  gx_node *k = gx_node_new(tag, 0); int rc;
  if (!k) { gx_wb_free(w); return GX_E_NOMEM; }
  rc = w->err ? w->err : gx_node_set(k, w->p, w->len); gx_wb_free(w);
  if (rc) { gx_node_free_list(k); return rc; }
  gx_node_add_kid(g, k); return GX_OK;
}
static void put_rules(gx_wbuf *w, const gx_rules *l) {
  gx_u32 i;
  gx_wb_vu(w, l->n);
  for (i = 0; i < l->n; i++) { const gx_crule *c = &l->v[i]; gx_wb_vu(w, c->r1); gx_wb_vu(w, c->c1); gx_wb_vu(w, c->r2); gx_wb_vu(w, c->c2); gx_wb_u8(w, c->op); gx_wb_u8(w, c->fg); gx_wb_u8(w, c->bg); gx_wb_pstr(w, c->a); gx_wb_pstr(w, c->b); }
}
/* What a sheet holds besides its name, as chunks in sg; the cells only for a file. */
static int sheet_parts(const gx_sheet *sh, gx_node *sg, int cells) {
  gx_wbuf w; gx_u32 i, k, lastcol = 0, lastrow; int rc;
  for (i = 0; i < GX_MAX_COLS; i++) if (sh->colw[i]) lastcol = i + 1;
  if (lastcol) {
    gx_wb_init(&w); { gx_wbuf runs; gx_u32 nr = 0; gx_wb_init(&runs);
      for (i = 0; i < lastcol;) { gx_u32 j = i; while (j < lastcol && sh->colw[j] == sh->colw[i]) j++; gx_wb_vu(&runs, j - i); gx_wb_u16(&runs, sh->colw[i]); nr++; i = j; }
      gx_wb_vu(&w, nr); gx_wb_bytes(&w, runs.p, runs.len); gx_wb_free(&runs); }
    if ((rc = addk(sg, "COLS", &w))) return rc;
  }
  lastrow = sh->nrowh;
  if (lastrow) {
    gx_wb_init(&w); { gx_wbuf runs; gx_u32 nr = 0; gx_wb_init(&runs);
      for (i = 0; i < lastrow;) { gx_u32 j = i; while (j < lastrow && sh->rowh[j] == sh->rowh[i]) j++; gx_wb_vu(&runs, j - i); gx_wb_u16(&runs, sh->rowh[i]); nr++; i = j; }
      gx_wb_vu(&w, nr); gx_wb_bytes(&w, runs.p, runs.len); gx_wb_free(&runs); }
    if ((rc = addk(sg, "ROWS", &w))) return rc;
  }
  if (cells) {
    gx_wb_init(&w);
    for (i = 0; i < sh->ncells;) {
      gx_u32 j = i, prev = 0; int first = 1;
      while (j < sh->ncells && sh->cells[j].row == sh->cells[i].row) j++;
      gx_wb_vu(&w, sh->cells[i].row); gx_wb_vu(&w, j - i);
      for (k = i; k < j; k++) {
        const gx_gcell *c = &sh->cells[k];
        gx_wb_vu(&w, first ? (gx_u32)c->col + 1u : (gx_u32)c->col - prev); first = 0; prev = c->col;
        put_cell(&w, c);
      }
      i = j;
    }
    if ((rc = addk(sg, "CELL", &w))) return rc;
  }
  if (sh->nmerges) {
    gx_wb_init(&w); gx_wb_vu(&w, sh->nmerges);
    for (i = 0; i < sh->nmerges; i++) { gx_wb_vu(&w, sh->merges[i].r1); gx_wb_vu(&w, sh->merges[i].c1); gx_wb_vu(&w, sh->merges[i].r2); gx_wb_vu(&w, sh->merges[i].c2); }
    if ((rc = addk(sg, "MERG", &w))) return rc;
  }
  if (sh->frozen_rows || sh->frozen_cols) {
    gx_wb_init(&w); gx_wb_vu(&w, sh->frozen_rows); gx_wb_vu(&w, sh->frozen_cols);
    if ((rc = addk(sg, "FRZN", &w))) return rc;
  }
  if (sh->ntables) {
    gx_wb_init(&w); gx_wb_vu(&w, sh->ntables);
    for (i = 0; i < sh->ntables; i++) { const gx_tbl *t = &sh->tables[i]; gx_wb_pstr(&w, t->name); gx_wb_vu(&w, t->r1); gx_wb_vu(&w, t->c1); gx_wb_vu(&w, t->r2); gx_wb_vu(&w, t->c2); gx_wb_u8(&w, t->flags); gx_wb_u8(&w, t->style); }
    if ((rc = addk(sg, "tabl", &w))) return rc;
  }
  if (sh->ndvals) {
    gx_wb_init(&w); gx_wb_vu(&w, sh->ndvals);
    for (i = 0; i < sh->ndvals; i++) { const gx_dval *v = &sh->dvals[i]; gx_wb_vu(&w, v->r1); gx_wb_vu(&w, v->c1); gx_wb_vu(&w, v->r2); gx_wb_vu(&w, v->c2); gx_wb_pstr(&w, v->rule); }
    if ((rc = addk(sg, "dval", &w))) return rc;
  }
  if (sh->cond.n) {
    gx_wb_init(&w); put_rules(&w, &sh->cond);
    if ((rc = addk(sg, "cfmt", &w))) return rc;
  }
  if (sh->filt.n) {
    gx_wb_init(&w); put_rules(&w, &sh->filt);
    if ((rc = addk(sg, "filt", &w))) return rc;
  }
  if (sh->header[0] || sh->footer[0]) {
    gx_wb_init(&w); gx_wb_pstr(&w, sh->header); gx_wb_pstr(&w, sh->footer);
    if ((rc = addk(sg, "hdft", &w))) return rc;
  }
  return GX_OK;
}
#define CALC_BITS 0xFF00UL                   /* of the file's flags: the GX_CALC_ID whose results are stored, 0 = calculate */
int gx_grid_save(const gx_grid *g, gx_wbuf *out) {
  gx_node *list = NULL, *grp = NULL; gx_wbuf w; gx_u32 i, s, k; int rc; gx_common c = g->c;
  c.flags = (c.flags & ~CALC_BITS) | (g->calc_ok ? (gx_u32)GX_CALC_ID << 8 : 0);
  if ((rc = gx_common_emit(&c, grid_features(g), &list))) goto done;
  grp = gx_node_new("GRID", GX_F_GROUP); if (!grp) { rc = GX_E_NOMEM; goto done; }
  gx_wb_init(&w); gx_wb_vu(&w, g->nsst);
  for (i = 0; i < g->nsst; i++) {
    const char *str = g->sst[i];
    if (utf8_is_roman(str)) {
      gx_wbuf m; const gx_u8 *p = (const gx_u8 *)str; gx_wb_init(&m);
      while (*p) { gx_u32 cp; int u; if (*p < 0x80) { gx_wb_u8(&m, *p++); continue; } u = gx_utf8_decode(p, (gx_u32)strlen((const char *)p), &cp); gx_wb_u8(&m, (gx_u8)gx_unicode_to_macroman(cp)); p += u; }
      gx_wb_u8(&w, 0); gx_wb_lstr(&w, m.p, m.len); gx_wb_free(&m);
    } else { gx_wb_u8(&w, 1); gx_wb_lstr(&w, str, (gx_u32)strlen(str)); }
  }
  if ((rc = addk(grp, "SSTR", &w))) goto done;
  gx_wb_init(&w); gx_wb_vu(&w, g->nfmts); for (i = 0; i < g->nfmts; i++) gx_wb_lstr(&w, g->fmts[i], (gx_u32)strlen(g->fmts[i]));
  if ((rc = addk(grp, "NFMT", &w))) goto done;
  gx_wb_init(&w); gx_wb_vu(&w, g->nxfs);
  for (i = 0; i < g->nxfs; i++) { const gx_xf *x = &g->xfs[i]; gx_wb_u8(&w, x->font); gx_wb_vu(&w, x->size8); gx_wb_u8(&w, x->face); gx_wb_u8(&w, x->fg); gx_wb_u8(&w, x->bg); gx_wb_u8(&w, x->halign); gx_wb_u8(&w, x->valign); gx_wb_vu(&w, x->numfmt); gx_wb_u8(&w, x->borders); }
  if ((rc = addk(grp, "XFMT", &w))) goto done;
  if (g->nnames) {
    gx_wb_init(&w); gx_wb_vu(&w, g->nnames);
    for (i = 0; i < g->nnames; i++) { const gx_name *m = &g->names[i]; gx_wb_pstr(&w, m->name); gx_wb_u8(&w, m->sheet); gx_wb_vu(&w, m->r1); gx_wb_vu(&w, m->c1); gx_wb_vu(&w, m->r2); gx_wb_vu(&w, m->c2); }
    if ((rc = addk(grp, "name", &w))) goto done;
  }
  for (s = 0; s < g->nsheets; s++) {
    const gx_sheet *sh = g->sheets[s]; gx_node *sg = gx_node_new("SHET", GX_F_GROUP); gx_u32 usedr = 0, usedc = 0;
    if (!sg) { rc = GX_E_NOMEM; goto done; }
    for (i = 0; i < sh->ncells; i++) { if (sh->cells[i].row + 1 > usedr) usedr = sh->cells[i].row + 1; if (sh->cells[i].col + 1u > usedc) usedc = sh->cells[i].col + 1u; }
    gx_wb_init(&w); gx_wb_u32(&w, sh->oid); gx_wb_pstr(&w, sh->name); gx_wb_vu(&w, usedr); gx_wb_vu(&w, usedc);
    if ((rc = addk(sg, "SHDR", &w))) { gx_node_free_list(sg); goto done; }
    if ((rc = sheet_parts(sh, sg, 1))) { gx_node_free_list(sg); goto done; }
    if (sh->extras) { gx_node *x = gx_node_clone_list(sh->extras); if (!x) { gx_node_free_list(sg); rc = GX_E_NOMEM; goto done; } { gx_node **pp = &sg->kids; while (*pp) pp = &(*pp)->next; *pp = x; } }
    gx_node_add_kid(grp, sg);
  }
  gx_node_append(&list, grp); grp = NULL;
  if (g->c.extras) { gx_node *x = gx_node_clone_list(g->c.extras); if (!x) { rc = GX_E_NOMEM; goto done; } gx_node_append(&list, x); }
  rc = gx_serialize(list, out);
done:
  gx_node_free_list(grp); gx_node_free_list(list); return rc;
}

static int get_rules(const gx_node *k, gx_rules *l) {
  gx_rbuf r; gx_u32 i, n; static gx_crule c;
  gx_rb_init(&r, k->data, k->len); n = gx_rb_vu(&r);
  if (r.err || n > GX_MAX_RULES) return GX_E_FORMAT;
  for (i = 0; i < n; i++) {
    gx_u32 b, d;
    memset(&c, 0, sizeof c);
    c.r1 = gx_rb_vu(&r); b = gx_rb_vu(&r); c.r2 = gx_rb_vu(&r); d = gx_rb_vu(&r);
    c.op = gx_rb_u8(&r); c.fg = gx_rb_u8(&r); c.bg = gx_rb_u8(&r);
    if (gx_rb_pstr(&r, c.a, sizeof c.a) || gx_rb_pstr(&r, c.b, sizeof c.b) || r.err || c.op > GX_OP_NOT || c.r1 > c.r2 || c.r2 >= GX_MAX_ROWS || b > d || d >= GX_MAX_COLS) return GX_E_FORMAT;
    c.c1 = (gx_u16)b; c.c2 = (gx_u16)d;
    if (gx_rules_add(l, &c)) return GX_E_NOMEM;
  }
  return GX_OK;
}
/* The value of a cell whose type is set. */
static int get_value(const gx_grid *g, gx_rbuf *rb, gx_gcell *c) {
  gx_rbuf r = *rb;
          switch (c->type) {
            case GC_BLANK: break;
            case GC_NUM: c->num = gx_rb_f64(&r); break;
            case GC_STR: c->str = gx_rb_vu(&r); if (c->str >= g->nsst) return GX_E_FORMAT; break;
            case GC_BOOL: c->num = gx_rb_u8(&r) ? 1 : 0; break;
            case GC_ERR: c->err = gx_rb_u8(&r); if (c->err > 6) return GX_E_FORMAT; break;
            case GC_FORMULA: {
              gx_u32 tl = gx_rb_vu(&r); const gx_u8 *tp = gx_rb_take(&r, tl);
              if (r.err || !tl) return GX_E_FORMAT;
              c->tok = (gx_u8 *)gx_alloc(tl); if (!c->tok) return GX_E_NOMEM; memcpy(c->tok, tp, tl); c->ntok = tl;
              c->ctype = gx_rb_u8(&r);
              switch (c->ctype) { case GC_BLANK: break; case GC_NUM: c->cnum = gx_rb_f64(&r); break; case GC_STR: c->cstr = gx_rb_vu(&r); if (c->cstr >= g->nsst) return GX_E_FORMAT; break;
                case GC_BOOL: c->cnum = gx_rb_u8(&r) ? 1 : 0; break; case GC_ERR: c->cerr = gx_rb_u8(&r); if (c->cerr > 6) return GX_E_FORMAT; break; default: return GX_E_FORMAT; }
              break; }
            default: return GX_E_FORMAT;
          }
  *rb = r;
  return r.err ? GX_E_FORMAT : GX_OK;
}
/* The chunks from k on into sh. */
static int load_parts(gx_grid *g, gx_sheet *sh, const gx_node *k) {
  gx_rbuf r; gx_u32 i, j, prevrow = 0; int rc = GX_OK;
  for (; k; k = k->next) {
    if (!memcmp(k->tag, "SHDR", 4)) continue;
    if (!memcmp(k->tag, "COLS", 4)) {
      gx_u32 nr, pos = 0; gx_rb_init(&r, k->data, k->len); nr = gx_rb_vu(&r);
      for (i = 0; i < nr && !r.err; i++) { gx_u32 cnt = gx_rb_vu(&r); gx_u16 wd = gx_rb_u16(&r); if (r.err || pos + cnt > GX_MAX_COLS) return GX_E_FORMAT; for (j = 0; j < cnt; j++) sh->colw[pos++] = wd; }
      if (r.err) return GX_E_FORMAT;
    } else if (!memcmp(k->tag, "ROWS", 4)) {
      gx_u32 nr, pos = 0; gx_rb_init(&r, k->data, k->len); nr = gx_rb_vu(&r);
      for (i = 0; i < nr && !r.err; i++) {
        gx_u32 cnt = gx_rb_vu(&r); gx_u16 hv = gx_rb_u16(&r);
        if (r.err || cnt > GX_MAX_ROWS || pos + cnt > GX_MAX_ROWS) return GX_E_FORMAT;
        { gx_u16 *np = (gx_u16 *)gx_realloc(sh->rowh, (pos + cnt) * 2u); if (!np) return GX_E_NOMEM; sh->rowh = np; }
        for (j = 0; j < cnt; j++) sh->rowh[pos++] = hv; sh->nrowh = pos;
      }
      if (r.err) return GX_E_FORMAT;
    } else if (!memcmp(k->tag, "CELL", 4)) {
      int firstrow = 1; gx_rb_init(&r, k->data, k->len);
      while (!gx_rb_eof(&r)) {
        gx_u32 row = gx_rb_vu(&r), cnt = gx_rb_vu(&r), prevcol = 0; int firstcell = 1;
        if (r.err || row >= GX_MAX_ROWS || cnt == 0 || cnt > GX_MAX_COLS) return GX_E_FORMAT;
        if (!firstrow && row <= prevrow) return GX_E_FORMAT;
        firstrow = 0; prevrow = row;
        for (i = 0; i < cnt; i++) {
          gx_u32 delta = gx_rb_vu(&r), xf = gx_rb_vu(&r), col; gx_u8 t = gx_rb_u8(&r); gx_gcell *c;
          if (r.err) return GX_E_FORMAT;
          col = firstcell ? delta - 1u : prevcol + delta;
          if ((firstcell && delta == 0) || (!firstcell && delta == 0) || col >= GX_MAX_COLS) return GX_E_FORMAT;
          firstcell = 0; prevcol = col;
          if (xf >= g->nxfs) return GX_E_FORMAT;
          c = gx_sheet_touch(sh, row, (gx_u16)col); if (!c) return GX_E_LIMIT;
          c->xf = xf; c->type = t;
          if ((rc = get_value(g, &r, c))) return rc;
          if (r.err) return GX_E_FORMAT;
        }
      }
    } else if (!memcmp(k->tag, "MERG", 4)) {
      gx_u32 nm; gx_rb_init(&r, k->data, k->len); nm = gx_rb_vu(&r);
      for (i = 0; i < nm && !r.err; i++) { gx_u32 a = gx_rb_vu(&r), b = gx_rb_vu(&r), c2 = gx_rb_vu(&r), d = gx_rb_vu(&r); if (r.err) break; if ((rc = gx_grid_set_merge(sh, a, (gx_u16)b, c2, (gx_u16)d))) return rc; }
      if (r.err) return GX_E_FORMAT;
    } else if (!memcmp(k->tag, "tabl", 4) && !sh->ntables) {
      gx_u32 nt; gx_rb_init(&r, k->data, k->len); nt = gx_rb_vu(&r);
      if (r.err || nt > 64) return GX_E_FORMAT;
      sh->tables = (gx_tbl *)gx_alloc((nt + 1) * (gx_u32)sizeof(gx_tbl)); if (!sh->tables) return GX_E_NOMEM;
      for (i = 0; i < nt; i++) {
        gx_tbl *t = &sh->tables[i]; gx_u32 b, d;
        if (gx_rb_pstr(&r, t->name, GX_NAME_LEN)) return GX_E_FORMAT;
        t->r1 = gx_rb_vu(&r); b = gx_rb_vu(&r); t->r2 = gx_rb_vu(&r); d = gx_rb_vu(&r); t->flags = gx_rb_u8(&r); t->style = gx_rb_u8(&r);
        if (r.err || t->r1 > t->r2 || t->r2 >= GX_MAX_ROWS || b > d || d >= GX_MAX_COLS) return GX_E_FORMAT;
        t->c1 = (gx_u16)b; t->c2 = (gx_u16)d; sh->ntables = i + 1;
      }
    } else if (!memcmp(k->tag, "dval", 4) && !sh->ndvals) {
      gx_u32 nv; gx_rb_init(&r, k->data, k->len); nv = gx_rb_vu(&r);
      if (r.err || nv > 256) return GX_E_FORMAT;
      sh->dvals = (gx_dval *)gx_alloc((nv + 1) * (gx_u32)sizeof(gx_dval)); if (!sh->dvals) return GX_E_NOMEM;
      for (i = 0; i < nv; i++) {
        gx_dval *v = &sh->dvals[i]; gx_u32 b, d;
        v->r1 = gx_rb_vu(&r); b = gx_rb_vu(&r); v->r2 = gx_rb_vu(&r); d = gx_rb_vu(&r);
        if (gx_rb_pstr(&r, v->rule, sizeof v->rule) || r.err || v->r1 > v->r2 || v->r2 >= GX_MAX_ROWS || b > d || d >= GX_MAX_COLS) return GX_E_FORMAT;
        v->c1 = (gx_u16)b; v->c2 = (gx_u16)d; sh->ndvals = i + 1;
      }
    } else if (!memcmp(k->tag, "cfmt", 4) && !sh->cond.n) {
      if ((rc = get_rules(k, &sh->cond))) return rc;
    } else if (!memcmp(k->tag, "filt", 4) && !sh->filt.n) {
      if ((rc = get_rules(k, &sh->filt))) return rc;
    } else if (!memcmp(k->tag, "hdft", 4)) {
      gx_rb_init(&r, k->data, k->len);
      if (gx_rb_pstr(&r, sh->header, sizeof sh->header) || gx_rb_pstr(&r, sh->footer, sizeof sh->footer)) return GX_E_FORMAT;
    } else if (!memcmp(k->tag, "FRZN", 4)) {
      gx_rb_init(&r, k->data, k->len); sh->frozen_rows = gx_rb_vu(&r); sh->frozen_cols = gx_rb_vu(&r); if (r.err) return GX_E_FORMAT;
    } else if (gx_tag_critical(k->tag)) return GX_E_CRITICAL;
    else { gx_node *x = gx_node_clone(k); if (!x) return GX_E_NOMEM; gx_node_append(&sh->extras, x); }
  }
  return GX_OK;
}
static int load_sheet(gx_grid *g, const gx_node *sg) {
  const gx_node *k; gx_sheet *sh = NULL; gx_rbuf r; int havehdr = 0; char name[64];
  for (k = sg->kids; k; k = k->next) {
    if (!memcmp(k->tag, "SHDR", 4) && !havehdr) {
      gx_u32 oid; gx_rb_init(&r, k->data, k->len); oid = gx_rb_u32(&r);
      if (gx_rb_pstr(&r, name, sizeof name)) return GX_E_FORMAT;
      gx_rb_vu(&r); gx_rb_vu(&r); if (r.err) return GX_E_FORMAT;
      sh = gx_grid_add_sheet(g, name); if (!sh) return GX_E_FORMAT;
      sh->oid = oid; gx_common_oid_floor(&g->c, oid); havehdr = 1;
    }
  }
  return sh ? load_parts(g, sh, sg->kids) : GX_E_FORMAT;
}

int gx_grid_load(const void *data, gx_u32 len, gx_grid **out) {
  gx_node *list = NULL, *n; gx_grid *g; int rc, seen_head = 0, seen_grid = 0; gx_u32 i;
  *out = NULL;
  if ((rc = gx_parse(data, len, &list))) return rc;
  g = (gx_grid *)gx_alloc(sizeof *g); if (!g) { gx_node_free_list(list); return GX_E_NOMEM; }
  gx_common_init(&g->c, GFAM_GRID);
  for (n = list; n; n = n->next) {
    int consumed = 0;
    if (!seen_head && memcmp(n->tag, "HEAD", 4)) { rc = GX_E_FORMAT; goto bad; }
    if ((rc = gx_common_take(&g->c, n, &consumed))) goto bad;
    if (!memcmp(n->tag, "HEAD", 4)) { seen_head = 1; if (g->c.fam != GFAM_GRID) { rc = GX_E_FAMILY; goto bad; } if ((rc = gx_load_check_head(&g->c))) goto bad;
      g->calc_ok = (g->c.flags & CALC_BITS) == (gx_u32)GX_CALC_ID << 8; }
    if (consumed) continue;
    if (!memcmp(n->tag, "GRID", 4) && (n->flags & GX_F_GROUP) && !seen_grid) {
      const gx_node *k; seen_grid = 1;
      for (k = n->kids; k; k = k->next) {
        gx_rbuf r;
        if (!memcmp(k->tag, "SSTR", 4)) {
          gx_u32 cnt; gx_rb_init(&r, k->data, k->len); cnt = gx_rb_vu(&r);
          if (cnt > 0x400000u) { rc = GX_E_LIMIT; goto bad; }
          for (i = 0; i < g->nsst; i++) gx_free(g->sst[i]); g->nsst = 0;
          for (i = 0; i < cnt; i++) {
            gx_u8 enc = gx_rb_u8(&r); gx_u32 sl = gx_rb_vu(&r); const gx_u8 *sp = gx_rb_take(&r, sl); gx_wbuf u;
            if (r.err) { rc = GX_E_FORMAT; goto bad; }
            if (g->nsst == g->capsst) { gx_u32 nc = g->capsst ? g->capsst * 2 : 32; char **np = (char **)gx_realloc(g->sst, nc * (gx_u32)sizeof(char *)); if (!np) { rc = GX_E_NOMEM; goto bad; } g->sst = np; g->capsst = nc; }
            gx_wb_init(&u);
            if (enc == 0) { gx_u32 q; for (q = 0; q < sl; q++) { gx_u8 o[4]; int ul = gx_utf8_encode(gx_macroman_to_unicode(sp[q]), o); gx_wb_bytes(&u, o, (gx_u32)ul); } }
            else if (enc == 1) gx_wb_bytes(&u, sp, sl);
            else { gx_wb_free(&u); rc = GX_E_FORMAT; goto bad; }
            gx_wb_u8(&u, 0); if (u.err) { rc = u.err; gx_wb_free(&u); goto bad; }
            g->sst[g->nsst++] = (char *)u.p;      /* ownership moves to the table */
          }
          if (!gx_rb_eof(&r)) { rc = GX_E_FORMAT; goto bad; }
        } else if (!memcmp(k->tag, "NFMT", 4)) {
          gx_u32 cnt; gx_rb_init(&r, k->data, k->len); cnt = gx_rb_vu(&r);
          if (cnt > 4096) { rc = GX_E_LIMIT; goto bad; }
          for (i = 0; i < g->nfmts; i++) gx_free(g->fmts[i]); g->nfmts = 0; gx_free(g->fmts); g->fmts = NULL;
          g->fmts = (char **)gx_alloc((cnt + 1) * (gx_u32)sizeof(char *)); if (!g->fmts) { rc = GX_E_NOMEM; goto bad; }
          for (i = 0; i < cnt; i++) { gx_u32 sl = gx_rb_vu(&r); const gx_u8 *sp = gx_rb_take(&r, sl); char *s; if (r.err) { rc = GX_E_FORMAT; goto bad; }
            s = (char *)gx_alloc(sl + 1); if (!s) { rc = GX_E_NOMEM; goto bad; } memcpy(s, sp, sl); g->fmts[g->nfmts++] = s; }
          if (!gx_rb_eof(&r)) { rc = GX_E_FORMAT; goto bad; }
        } else if (!memcmp(k->tag, "XFMT", 4)) {
          gx_u32 cnt; gx_rb_init(&r, k->data, k->len); cnt = gx_rb_vu(&r);
          if (cnt > 65536) { rc = GX_E_LIMIT; goto bad; }
          gx_free(g->xfs); g->xfs = (gx_xf *)gx_alloc((cnt + 1) * (gx_u32)sizeof(gx_xf)); g->nxfs = 0; if (!g->xfs) { rc = GX_E_NOMEM; goto bad; }
          for (i = 0; i < cnt; i++) { gx_xf *x = &g->xfs[g->nxfs++]; x->font = gx_rb_u8(&r); x->size8 = (gx_u16)gx_rb_vu(&r); x->face = gx_rb_u8(&r); x->fg = gx_rb_u8(&r); x->bg = gx_rb_u8(&r); x->halign = gx_rb_u8(&r); x->valign = gx_rb_u8(&r); x->numfmt = gx_rb_vu(&r); x->borders = gx_rb_u8(&r); }
          if (r.err || !gx_rb_eof(&r)) { rc = GX_E_FORMAT; goto bad; }
        } else if (!memcmp(k->tag, "SHET", 4) && (k->flags & GX_F_GROUP)) {
          /* sheets are loaded after the tables above; SHET follows them in files we write, but accept any order via a second pass */
        } else if (gx_tag_critical(k->tag)) { rc = GX_E_CRITICAL; goto bad; }
      }
      /* the constructor created Sheet1: drop it, then load sheets */
      if (g->nsheets) { gx_sheet_free(g->sheets[0]); gx_free(g->sheets); g->sheets = NULL; g->nsheets = 0; }
      if (!g->nsst) { rc = GX_E_FORMAT; goto bad; }
      if (!g->nfmts || !g->nxfs) { rc = GX_E_FORMAT; goto bad; }
      for (i = 0; i < g->nxfs; i++) if (g->xfs[i].numfmt >= g->nfmts) { rc = GX_E_FORMAT; goto bad; }
      for (k = n->kids; k; k = k->next) if (!memcmp(k->tag, "SHET", 4) && (k->flags & GX_F_GROUP)) { if ((rc = load_sheet(g, k))) goto bad; }
      for (k = n->kids; k; k = k->next) if (!memcmp(k->tag, "name", 4)) {       /* after the sheets they point into */
        gx_rbuf r; gx_u32 cnt; gx_rb_init(&r, k->data, k->len); cnt = gx_rb_vu(&r);
        if (r.err || cnt > 256) { rc = GX_E_FORMAT; goto bad; }
        for (i = 0; i < cnt; i++) {
          char nm[GX_NAME_LEN]; gx_u32 s, a, b, c2, d;
          if (gx_rb_pstr(&r, nm, sizeof nm)) { rc = GX_E_FORMAT; goto bad; }
          s = gx_rb_u8(&r); a = gx_rb_vu(&r); b = gx_rb_vu(&r); c2 = gx_rb_vu(&r); d = gx_rb_vu(&r);
          if (r.err || b >= GX_MAX_COLS || d >= GX_MAX_COLS || gx_grid_define_name(g, nm, s, a, (gx_u16)b, c2, (gx_u16)d)) { rc = GX_E_FORMAT; goto bad; }
        }
      }
    } else if (!gx_tag_critical(n->tag) || !memcmp(n->tag, "IMAG", 4)) {
      gx_node *x = gx_node_clone(n); if (!x) { rc = GX_E_NOMEM; goto bad; } gx_node_append(&g->c.extras, x);
    } else { rc = GX_E_CRITICAL; goto bad; }
  }
  if (!seen_head || !seen_grid || !g->nsheets) { rc = GX_E_FORMAT; goto bad; }
  gx_node_free_list(list); *out = g; return GX_OK;
bad:
  gx_node_free_list(list); gx_grid_free(g); return rc;
}

/* ---------- undo of a block of cells ----------
 * 'c', u8 sheet, u8 whole, vu r1 c1 r2 c2, vu length and then for a typed value the widths of the columns, u16 each, else (whole)
 * all that the sheet holds besides cells, as a small file; vu count, the cells there: vu row, vu col, then as in the file. */
static int area_ok(const gx_grid *g, const gx_area *a) { return a->sheet < g->nsheets && a->r1 <= a->r2 && a->r2 < GX_MAX_ROWS && a->c1 <= a->c2 && a->c2 < GX_MAX_COLS; }
int gx_cells_snap(const gx_grid *g, const gx_area *a, int whole, gx_wbuf *w) {
  const gx_sheet *sh; gx_u32 i, first, end, n = 0; gx_node *sg; gx_wbuf part; int rc = GX_OK;
  if (!area_ok(g, a)) return GX_E_FORMAT;
  sh = g->sheets[a->sheet];
  gx_wb_u8(w, 'c'); gx_wb_u8(w, (gx_u8)a->sheet); gx_wb_u8(w, whole != 0);
  gx_wb_vu(w, a->r1); gx_wb_vu(w, a->c1); gx_wb_vu(w, a->r2); gx_wb_vu(w, a->c2);
  gx_wb_init(&part);
  if (!whole) for (i = a->c1; i <= a->c2; i++) gx_wb_u16(&part, sh->colw[i]);
  else {
    sg = gx_node_new("SHET", GX_F_GROUP); if (!sg) return GX_E_NOMEM;
    if (!(rc = sheet_parts(sh, sg, 0))) rc = gx_serialize(sg, &part);
    gx_node_free_list(sg);
  }
  gx_wb_lstr(w, part.p, part.len); if (!rc) rc = part.err;
  gx_wb_free(&part); if (rc) return rc;
  first = gx_sheet_lower(sh, a->r1, a->c1); end = gx_sheet_lower(sh, a->r2, (gx_u16)(a->c2 + 1));
  for (i = first; i < end; i++) if (sh->cells[i].col >= a->c1 && sh->cells[i].col <= a->c2) n++;
  gx_wb_vu(w, n);
  for (i = first; i < end; i++) {
    const gx_gcell *c = &sh->cells[i];
    if (c->col >= a->c1 && c->col <= a->c2) { gx_wb_vu(w, c->row); gx_wb_vu(w, c->col); put_cell(w, c); }
  }
  return w->err;
}
static int rec_head(gx_rbuf *r, gx_area *a, int *whole, const gx_u8 **part, gx_u32 *npart) {
  if (gx_rb_u8(r) != 'c') return GX_E_FORMAT;
  a->sheet = gx_rb_u8(r); *whole = gx_rb_u8(r);
  a->r1 = gx_rb_vu(r); a->c1 = (gx_u16)gx_rb_vu(r); a->r2 = gx_rb_vu(r); a->c2 = (gx_u16)gx_rb_vu(r);
  *npart = gx_rb_vu(r); *part = gx_rb_take(r, *npart);
  return r->err ? GX_E_FORMAT : GX_OK;
}
gx_u32 gx_cells_head(const gx_u8 *rec, gx_u32 n, gx_area *a) {
  gx_rbuf r; const gx_u8 *part; gx_u32 npart; int whole;
  gx_rb_init(&r, rec, n);
  return rec_head(&r, a, &whole, &part, &npart) ? 0 : r.pos;
}
static int cell_order(const gx_gcell *a, const gx_gcell *b) { return a->row != b->row ? (a->row < b->row ? -1 : 1) : a->col != b->col ? (a->col < b->col ? -1 : 1) : 0; }
static int same_content(const gx_gcell *a, const gx_gcell *b) {
  if (a->type != b->type) return 0;
  switch (a->type) {
    case GC_NUM: case GC_BOOL: return a->num == b->num;
    case GC_STR: return a->str == b->str;
    case GC_ERR: return a->err == b->err;
    case GC_FORMULA: return a->ntok == b->ntok && !memcmp(a->tok, b->tok, (size_t)a->ntok);
    default: return 1;
  }
}
static void widen(gx_area *d, gx_u32 row, gx_u16 c1, gx_u16 c2) {
  if (row < d->r1) d->r1 = row;
  if (row > d->r2) d->r2 = row;
  if (c1 < d->c1) d->c1 = c1;
  if (c2 > d->c2) d->c2 = c2;
}
/* The cells of the rows of a are lo..hi - 1, keep of them outside a. How many cells the sheet has with n in place of the others. */
static gx_u32 place_of(const gx_sheet *sh, const gx_area *a, gx_u32 n, gx_u32 *lo, gx_u32 *hi, gx_u32 *keep) {
  gx_u32 i;
  *lo = gx_sheet_lower(sh, a->r1, 0); *hi = gx_sheet_lower(sh, a->r2 + 1, 0);
  for (i = *lo, *keep = 0; i < *hi; i++) if (sh->cells[i].col < a->c1 || sh->cells[i].col > a->c2) ++*keep;
  return sh->ncells - (*hi - *lo) + *keep + n;
}
int gx_cells_swap(gx_grid *g, const gx_u8 *rec, gx_u32 len, gx_wbuf *inverse, gx_area *done) { return gx_cells_swap_after(g, rec, len, inverse, done, NULL, NULL); }
int gx_cells_swap_after(gx_grid *g, const gx_u8 *rec, gx_u32 len, gx_wbuf *inverse, gx_area *done, int (*first)(gx_grid *, void *), void *arg) {
  gx_rbuf r; gx_area a; gx_sheet *sh, *part = NULL; gx_node *list = NULL; gx_gcell *v = NULL; const gx_u8 *widths;
  gx_u32 i, k, q, n = 0, nw, got = 0, lo, hi, keep, total, last; int whole, rc = GX_E_FORMAT;
  gx_rb_init(&r, rec, len);
  if (rec_head(&r, &a, &whole, &widths, &nw)) return GX_E_FORMAT;
  n = gx_rb_vu(&r); if (r.err || n > GX_MAX_CELLS) return GX_E_FORMAT;
  if (!area_ok(g, &a)) return GX_E_FORMAT;
  if (inverse && (rc = gx_cells_snap(g, &a, whole, inverse))) return rc;
  /* read all of the record first: nothing changes if that fails */
  sh = g->sheets[a.sheet];
  v = (gx_gcell *)gx_alloc((n + 1) * (gx_u32)sizeof(gx_gcell)); if (!v) return GX_E_NOMEM;
  for (; got < n; got++) {
    gx_gcell *c = &v[got];
    c->row = gx_rb_vu(&r); c->col = (gx_u16)gx_rb_vu(&r); c->xf = gx_rb_vu(&r); c->type = gx_rb_u8(&r);
    if (r.err || c->xf >= g->nxfs || c->row < a.r1 || c->row > a.r2 || c->col < a.c1 || c->col > a.c2 || (got && cell_order(c - 1, c) >= 0)) { rc = GX_E_FORMAT; goto bad; }
    if ((rc = get_value(g, &r, c))) { gx_free(c->tok); goto bad; }
  }
  if (whole) {
    part = (gx_sheet *)gx_alloc((gx_u32)sizeof *part); if (!part) { rc = GX_E_NOMEM; goto bad; }
    if ((rc = gx_parse(widths, nw, &list))) goto bad;
    if ((rc = load_parts(g, part, list->kids))) goto bad;
    gx_node_free_list(list); list = NULL;
  } else if (nw != (gx_u32)(a.c2 - a.c1 + 1) * 2) { rc = GX_E_FORMAT; goto bad; }
  total = first ? sh->ncells + n : place_of(sh, &a, n, &lo, &hi, &keep);     /* first: at most */
  if (total > sh->cap) {
    gx_gcell *np = total > GX_MAX_CELLS ? NULL : (gx_gcell *)gx_realloc(sh->cells, total * (gx_u32)sizeof(gx_gcell));
    if (!np) { rc = GX_E_NOMEM; goto bad; }
    sh->cells = np; sh->cap = total;
  }
  if (first) { if ((rc = first(g, arg))) goto bad; total = place_of(sh, &a, n, &lo, &hi, &keep); }
  /* from here on nothing can fail */
  done->sheet = a.sheet; done->r1 = GX_MAX_ROWS; done->r2 = 0; done->c1 = GX_MAX_COLS; done->c2 = 0;
  last = gx_sheet_last(sh);
  for (i = k = lo, q = 0; i < hi; i++) {                     /* drop what is there now, noting which values that changes */
    gx_gcell *c = &sh->cells[i];
    if (c->col < a.c1 || c->col > a.c2) { if (k != i) sh->cells[k] = *c; k++; continue; }
    for (; q < n && cell_order(&v[q], c) < 0; q++) if (v[q].type != GC_BLANK) widen(done, v[q].row, v[q].col, v[q].col);
    if (q < n && !cell_order(&v[q], c)) {
      if (!same_content(c, &v[q])) widen(done, c->row, c->col, c->col);
      else { v[q].ctype = c->ctype; v[q].cnum = c->cnum; v[q].cstr = c->cstr; v[q].cerr = c->cerr; }   /* the newer result */
      q++;
    } else if (c->type != GC_BLANK) widen(done, c->row, c->col, c->col);
    gx_free(c->tok);
  }
  for (; q < n; q++) if (v[q].type != GC_BLANK) widen(done, v[q].row, v[q].col, v[q].col);
  if (hi != lo + keep + n) memmove(&sh->cells[lo + keep + n], &sh->cells[hi], (size_t)(sh->ncells - hi) * sizeof(gx_gcell));
  sh->ncells = total;
  for (i = lo + keep + n, k = lo + keep, q = n; q; ) {       /* merge from the end, in place */
    i--;
    if (k > lo && cell_order(&sh->cells[k - 1], &v[q - 1]) > 0) { k--; sh->cells[i] = sh->cells[k]; }
    else { q--; sh->cells[i] = v[q]; }
  }
  if (part) {
    gx_u32 rows = sh->nrowh > part->nrowh ? sh->nrowh : part->nrowh;
    for (i = 0; i < rows; i++)                               /* SUBTOTAL skips hidden rows */
      if (((i < sh->nrowh ? sh->rowh[i] : 0) ^ (i < part->nrowh ? part->rowh[i] : 0)) & GX_HIDDEN) widen(done, i, 0, GX_MAX_COLS - 1);
#define SWAP(type, f) { type t_ = sh->f; sh->f = part->f; part->f = t_; }
    for (i = 0; i < GX_MAX_COLS; i++) sh->colw[i] = part->colw[i];
    SWAP(gx_u16 *, rowh) sh->nrowh = part->nrowh;
    SWAP(gx_merge *, merges) sh->nmerges = part->nmerges;
    sh->frozen_rows = part->frozen_rows; sh->frozen_cols = part->frozen_cols;
    SWAP(gx_tbl *, tables) sh->ntables = part->ntables;
    SWAP(gx_dval *, dvals) sh->ndvals = part->ndvals;
    SWAP(gx_rules, cond) SWAP(gx_rules, filt)
#undef SWAP
    memcpy(sh->header, part->header, sizeof sh->header); memcpy(sh->footer, part->footer, sizeof sh->footer);
    gx_sheet_free(part);
  } else for (i = 0; i <= (gx_u32)(a.c2 - a.c1); i++) sh->colw[a.c1 + i] = (gx_u16)(widths[i * 2] | ((gx_u16)widths[i * 2 + 1] << 8));
  if (gx_sheet_last(sh) != last) *done = a;                  /* as in gx_grid_recalc_look */
  gx_free(v); return GX_OK;
bad:
  while (got) { got--; gx_free(v[got].tok); }
  gx_free(v); gx_node_free_list(list); if (part) gx_sheet_free(part);
  return rc;
}
