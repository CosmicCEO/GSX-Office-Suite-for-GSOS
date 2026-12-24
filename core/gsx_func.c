/* Function set A (release 0.3). Ids are stored in files: append only, never reuse. Behaviour follows Excel. */
#include "gsx_grid_int.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef gx_nums Nums;

/* A range or a single value seen as a rows x cols block. Whole-column ranges are clipped to the used rows. */
typedef struct { gx_u32 rows, cols; } Dim;
static Dim dim(gx_ectx *e, gx_val v) {
  Dim d; d.rows = 1; d.cols = 1;
  if (v.t == V_RANGE && v.sheet < e->g->nsheets) {
    gx_sheet *sh = e->g->sheets[v.sheet]; gx_u32 i, last = v.r1;
    for (i = 0; i < sh->ncells; i++) if (sh->cells[i].row > last) last = sh->cells[i].row;
    if (last > v.r2) last = v.r2;
    d.rows = last - v.r1 + 1; d.cols = (gx_u32)(v.c2 - v.c1) + 1;
  }
  return d;
}
static gx_val at(gx_ectx *e, gx_val v, gx_u32 r, gx_u32 c) { return v.t == V_RANGE ? cell_value(e, v.sheet, v.r1 + r, (gx_u16)(v.c1 + c)) : v; }

static int push(Nums *a, double d) {
  if (a->n == a->cap) {
    gx_u32 nc = a->cap ? a->cap * 2 : 16; double *np = (double *)gx_realloc(a->v, nc * (gx_u32)sizeof(double));
    if (!np) return 0;
    a->v = np; a->cap = nc;
  }
  a->v[a->n++] = d; return 1;
}
/* Numbers of the arguments: ranges contribute numeric cells only, direct values are converted.
 * Returns 0, or 1 + the error value (#DIV/0! is error value 0). */
gx_u8 gx_gather(gx_ectx *e, gx_val *a, int n, Nums *out) {
  int i; gx_u32 r, c; gx_u8 er = 0; double d;
  for (i = 0; i < n; i++) {
    if (a[i].t == V_RANGE) {
      Dim m = dim(e, a[i]);
      for (r = 0; r < m.rows; r++) for (c = 0; c < m.cols; c++) {
        gx_val v = at(e, a[i], r, c);
        if (v.t == V_ERR) return (gx_u8)(v.err + 1);
        if (v.t == V_NUM && !push(out, v.n)) return GE_VALUE + 1;
      }
    } else { if (!to_num(e, a[i], &d, &er)) return (gx_u8)(er + 1); if (!push(out, d)) return GE_VALUE + 1; }
  }
  return 0;
}
static int by_value(const void *x, const void *y) { double a = *(const double *)x, b = *(const double *)y; return a < b ? -1 : a > b ? 1 : 0; }

static char up(char c) { return (char)(c >= 'a' && c <= 'z' ? c - 32 : c); }
/* Case-insensitive wildcard match: * any run, ? one byte, ~ escapes. prefix: the pattern need not reach the end. */
static int wild(const char *p, const char *s, int prefix, int depth) {
  for (; *p; p++, s++) {
    if (*p == '*') {
      if (depth > 16) return 0;
      for (;; s++) { if (wild(p + 1, s, prefix, depth + 1)) return 1; if (!*s) return 0; }
    }
    if (*p == '~' && p[1]) p++; else if (*p == '?') { if (!*s) return 0; continue; }
    if (!*s || up(*p) != up(*s)) return 0;
  }
  return prefix || !*s;
}
int gx_wild(const char *p, const char *s) { return wild(p, s, 0, 0); }
static int number(const char *s, double *d) {
  char *end;
  while (*s == ' ') s++;
  if (!*s) return 0;
  *d = strtod(s, &end);
  while (*end == ' ') end++;
  return !*end;
}
/* Excel criteria: 5, ">=10", "<>pear", "ap*". */
static int matches(gx_ectx *e, gx_val v, gx_val crit) {
  const char *s; int op = T_EQ, cmp; double want, have;
  if (v.t == V_ERR) return 0;
  crit = to_scalar(e, crit);
  if (crit.t == V_ERR) return 0;
  if (crit.t == V_NUM) return (v.t == V_NUM && v.n == crit.n);
  if (crit.t == V_BOOL) return (v.t == V_BOOL && v.n == crit.n);
  if (crit.t == V_BLANK) return v.t == V_BLANK;
  s = crit.s;
  if (s[0] == '<' && s[1] == '>') { op = T_NE; s += 2; }
  else if (s[0] == '<' && s[1] == '=') { op = T_LE; s += 2; }
  else if (s[0] == '>' && s[1] == '=') { op = T_GE; s += 2; }
  else if (s[0] == '<') { op = T_LT; s++; }
  else if (s[0] == '>') { op = T_GT; s++; }
  else if (s[0] == '=') s++;
  if (number(s, &want)) {
    if (v.t != V_NUM) return op == T_NE;
    have = v.n; cmp = have < want ? -1 : have > want ? 1 : 0;
  } else if (op == T_EQ || op == T_NE) {
    int hit = !*s ? (v.t == V_BLANK || (v.t == V_STR && !*v.s)) : (v.t == V_STR && wild(s, v.s, 0, 0));
    return op == T_EQ ? hit : !hit;
  } else {
    if (v.t != V_STR) return 0;
    cmp = ci_cmp(v.s, s);
  }
  switch (op) { case T_EQ: return cmp == 0; case T_NE: return cmp != 0; case T_LT: return cmp < 0; case T_LE: return cmp <= 0; case T_GT: return cmp > 0; }
  return cmp >= 0;
}
int gx_criteria(gx_ectx *e, gx_val v, gx_val crit) { return matches(e, v, crit); }
/* SUMIF(S), COUNTIF(S), AVERAGEIF: pairs of (range, criterion), and the range to add up (V_BLANK to only count). */
static gx_val if_family(gx_ectx *e, gx_val *pairs, int npairs, gx_val sum, int mode /* 0 sum, 1 count, 2 average */) {
  Dim m, mk; gx_u32 r, c, hits = 0; int k; double total = 0;
  for (k = 0; k < npairs; k++) if (pairs[2 * k].t != V_RANGE) return v_err(GE_VALUE);
  m = dim(e, pairs[0]);
  if (mode != 1 && sum.t == V_RANGE && (sum.r2 - sum.r1 < pairs[0].r2 - pairs[0].r1 || sum.c2 - sum.c1 < pairs[0].c2 - pairs[0].c1)) e->dyn = 1;   /* reads past the sum range */
  for (r = 0; r < m.rows; r++) for (c = 0; c < m.cols; c++) {
    for (k = 0; k < npairs; k++) {
      mk = dim(e, pairs[2 * k]);
      if (!matches(e, (r < mk.rows && c < mk.cols) ? at(e, pairs[2 * k], r, c) : v_blank(), pairs[2 * k + 1])) break;
    }
    if (k < npairs) continue;
    if (mode == 1) hits++;
    else {
      gx_val v = at(e, sum, r, c);
      if (v.t == V_ERR) return v;
      if (v.t == V_NUM) { total += v.n; hits++; }
    }
  }
  if (mode == 0) return v_num(total);
  if (mode == 1) return v_num(hits);
  return hits ? v_num(total / hits) : v_err(GE_DIV0);
}
/* Byte offset to character position and back (strings are UTF-8). */
static gx_val text_of(gx_ectx *e, const char *s, size_t len) {
  gx_val r; char *t = (char *)gx_alloc((gx_u32)len + 1);
  if (!t) return v_err(GE_VALUE);
  memcpy(t, s, len); t[len] = 0; r = v_str(e, t); gx_free(t); return r;
}
/* a small count or position argument, clamped so that the conversion to long is defined */
static long whole(double d) { if (d > 1000000.0) return 1000000L; if (d < -1000000.0) return -1000000L; return (long)d; }
/* round to `digits` places: mode 0 toward zero, 1 away from zero */
static double round_dir(double x, long digits, int away) {
  double f, y; char b[40];
  if (digits > 300) return x;
  if (digits < -300) digits = -300;
  f = pow(10.0, (double)digits); y = x * f;
  if (!isfinite(y)) return x;
  if (fabs(y) < 1e15) { sprintf(b, "%.15g", y); y = strtod(b, NULL); }
  if (away) y = y >= 0 ? ceil(y) : floor(y); else y = y >= 0 ? floor(y) : ceil(y);
  return y / f;
}

#define NUM(i, x) if (!to_num(e, a[i], &x, &er)) return v_err(er)
#define STR(i, s, buf) s = to_str(e, a[i], buf, sizeof buf, &er); if (!s) return v_err(er)

gx_val gx_func_more(gx_ectx *e, gx_u16 id, gx_val *a, int n) {
  double d = 0, d2 = 0, r; gx_u8 er = 0; char b1[64], b2[64], b3[64]; const char *s1, *s2, *s3; int i;
  switch (id) {
    case 40: return if_family(e, a, 1, n > 2 ? a[2] : a[0], 0);                          /* SUMIF */
    case 41: if (!(n & 1)) return v_err(GE_VALUE); return if_family(e, a + 1, (n - 1) / 2, a[0], 0);   /* SUMIFS */
    case 42: {                                                                            /* SUMPRODUCT */
      Dim m = dim(e, a[0]), mk; gx_u32 row, col; double total = 0, p;
      for (i = 1; i < n; i++) { mk = dim(e, a[i]); if (mk.cols != m.cols) return v_err(GE_VALUE); if (mk.rows != m.rows) e->dyn = 1; if (mk.rows > m.rows) m.rows = mk.rows; }
      for (row = 0; row < m.rows; row++) for (col = 0; col < m.cols; col++) {
        p = 1;
        for (i = 0; i < n; i++) { gx_val v = at(e, a[i], row, col); if (v.t == V_ERR) return v; p *= v.t == V_NUM ? v.n : 0; }
        total += p;
      }
      return v_num(total);
    }
    case 43: case 44:                                                                     /* CEILING, FLOOR */
      NUM(0, d); d2 = d < 0 ? -1 : 1; if (n > 1) { NUM(1, d2); }
      if (d2 == 0) return id == 43 ? v_num(0) : v_err(GE_DIV0);
      if (d > 0 && d2 < 0) return v_err(GE_NUM);
      r = d / d2; r = id == 43 ? ceil(r - 1e-12) : floor(r + 1e-12); return v_num(r * d2);
    case 45: case 46: case 47:                                                            /* ROUNDUP, ROUNDDOWN, TRUNC */
      NUM(0, d); if (n > 1) { NUM(1, d2); } return v_num(round_dir(d, whole(d2), id == 45));
    case 48: NUM(0, d); d = exp(d); return isfinite(d) ? v_num(d) : v_err(GE_NUM);       /* EXP */
    case 49: NUM(0, d); return d > 0 ? v_num(log(d)) : v_err(GE_NUM);                     /* LN */
    case 50:                                                                              /* LOG */
      NUM(0, d); d2 = 10; if (n > 1) { NUM(1, d2); }
      if (d <= 0 || d2 <= 0) return v_err(GE_NUM);
      if (d2 == 1) return v_err(GE_DIV0);
      r = log(d) / log(d2); if (fabs(r - floor(r + 0.5)) < 1e-12) r = floor(r + 0.5); return v_num(r);
    case 51: NUM(0, d); return d > 0 ? v_num(log10(d)) : v_err(GE_NUM);                   /* LOG10 */
    case 52: return v_num((double)rand() / ((double)RAND_MAX + 1.0));                     /* RAND */
    case 53: NUM(0, d); NUM(1, d2); d = ceil(d); d2 = floor(d2); if (d > d2) return v_err(GE_NUM);
      return v_num(d + floor((double)rand() / ((double)RAND_MAX + 1.0) * (d2 - d + 1)));  /* RANDBETWEEN */
    case 54: case 55:                                                                     /* EVEN, ODD */
      NUM(0, d); r = fabs(d);
      r = id == 54 ? 2 * ceil(r / 2) : 2 * ceil((r - 1) / 2) + 1; if (id == 55 && r < 1) r = 1;
      return v_num(d < 0 ? -r : r);
    case 56: return v_bool(1);
    case 57: return v_bool(0);
    case 58:                                                                              /* IFS */
      if (n & 1) return v_err(GE_NA);
      for (i = 0; i < n; i += 2) { gx_val c = to_scalar(e, a[i]); if (c.t == V_ERR) return c; NUM(i, d); if (d != 0) return a[i + 1]; }
      return v_err(GE_NA);
    case 59: { int res = 0; for (i = 0; i < n; i++) { gx_val c = to_scalar(e, a[i]); if (c.t == V_ERR) return c; NUM(i, d); res ^= (d != 0); } return v_bool(res); }  /* XOR */
    case 60: return if_family(e, a, 1, v_blank(), 1);                                     /* COUNTIF */
    case 151: if (!(n & 1)) return v_err(GE_VALUE); return if_family(e, a + 1, (n - 1) / 2, a[0], 2);   /* AVERAGEIFS */
    case 61: if (n & 1) return v_err(GE_VALUE); return if_family(e, a, n / 2, v_blank(), 1);   /* COUNTIFS */
    case 62: {                                                                            /* COUNTBLANK */
      gx_u32 row, col, blank = 0;
      if (a[0].t != V_RANGE) return v_err(GE_VALUE);
      for (row = a[0].r1; row <= a[0].r2; row++) for (col = a[0].c1; col <= a[0].c2; col++) {
        gx_val v = cell_value(e, a[0].sheet, row, (gx_u16)col); if (v.t == V_BLANK || (v.t == V_STR && !*v.s)) blank++; }
      return v_num(blank);
    }
    case 63: return if_family(e, a, 1, n > 2 ? a[2] : a[0], 2);                           /* AVERAGEIF */
    case 64: case 65: case 66: case 67: case 68: case 69: case 70: {                      /* MEDIAN MODE LARGE SMALL RANK STDEV VAR */
      Nums s; gx_u32 k, j, best = 0, run = 0; gx_val out;
      memset(&s, 0, sizeof s);
      if (id == 66 || id == 67) { NUM(1, d); er = gx_gather(e, a, 1, &s); }
      else if (id == 68) { NUM(0, d); d2 = 0; if (n > 2) { NUM(2, d2); } er = gx_gather(e, a + 1, 1, &s); }
      else er = gx_gather(e, a, n, &s);
      if (er) { gx_free(s.v); return v_err((gx_u8)(er - 1)); }
      out = v_err(GE_NUM);
      if (id == 68) {
        k = 1; j = 0;
        for (i = 0; i < (int)s.n; i++) { if (s.v[i] == d) j = 1; else if (d2 != 0 ? s.v[i] < d : s.v[i] > d) k++; }
        out = j ? v_num(k) : v_err(GE_NA);
      } else if (id == 69 || id == 70) {
        if (s.n < 2) out = v_err(GE_DIV0);
        else {
          double mean = 0, ss = 0;
          for (k = 0; k < s.n; k++) mean += s.v[k];
          mean /= s.n;
          for (k = 0; k < s.n; k++) ss += (s.v[k] - mean) * (s.v[k] - mean);
          ss /= s.n - 1; out = v_num(id == 69 ? sqrt(ss) : ss);
        }
      } else if (id == 65) {                                 /* first of the most frequent values */
        out = v_err(GE_NA);
        for (k = 0; k < s.n; k++) {
          for (j = k, run = 0; j < s.n; j++) if (s.v[j] == s.v[k]) run++;
          if (run > 1 && run > best) { best = run; out = v_num(s.v[k]); }
        }
      } else if (s.n) {
        qsort(s.v, (size_t)s.n, sizeof(double), by_value);
        if (id == 64) out = v_num((s.v[(s.n - 1) / 2] + s.v[s.n / 2]) / 2);
        else { r = ceil(d); if (r >= 1 && r <= s.n) { k = (gx_u32)r; out = v_num(id == 66 ? s.v[s.n - k] : s.v[k - 1]); } }
      }
      gx_free(s.v); return out;
    }
    case 71: case 72: {                                                                   /* FIND, SEARCH */
      const char *p; long start = 1, pos = 1;
      STR(0, s1, b1); STR(1, s2, b2);
      if (n > 2) { NUM(2, d); start = whole(d); }
      if (start < 1) return v_err(GE_VALUE);
      for (p = s2; pos < start && *p; pos++) p = utf8_adv(p, 1);
      if (pos < start) return v_err(GE_VALUE);
      for (;; pos++) {
        if (id == 71 ? !strncmp(p, s1, strlen(s1)) : wild(s1, p, 1, 0)) return v_num(pos);
        if (!*p) return v_err(GE_VALUE);
        p = utf8_adv(p, 1);
      }
    }
    case 73: {                                                                            /* SUBSTITUTE */
      gx_wbuf w; long which = 0, seen = 0; size_t m; gx_val out;
      STR(0, s1, b1); STR(1, s2, b2); STR(2, s3, b3);
      if (n > 3) { NUM(3, d); which = whole(d); if (which < 1) return v_err(GE_VALUE); }
      m = strlen(s2);
      if (!m) return v_str(e, s1);
      gx_wb_init(&w);
      while (*s1) {
        if (!strncmp(s1, s2, m) && (++seen == which || !which)) { gx_wb_bytes(&w, s3, (gx_u32)strlen(s3)); s1 += m; }
        else if (!strncmp(s1, s2, m)) { gx_wb_bytes(&w, s1, (gx_u32)m); s1 += m; }
        else { gx_wb_u8(&w, (gx_u8)*s1); s1++; }
        if (w.len > 32767) { gx_wb_free(&w); return v_err(GE_VALUE); }
      }
      gx_wb_u8(&w, 0); out = w.err ? v_err(GE_VALUE) : v_str(e, (const char *)w.p); gx_wb_free(&w); return out;
    }
    case 74: {                                                                            /* REPLACE */
      gx_wbuf w; const char *p, *q; gx_val out;
      STR(0, s1, b1); NUM(1, d); NUM(2, d2); STR(3, s2, b2);
      if (d < 1 || d2 < 0) return v_err(GE_VALUE);
      p = utf8_adv(s1, (int)whole(d > 30000 ? 30000 : d) - 1); q = utf8_adv(p, (int)whole(d2 > 30000 ? 30000 : d2));
      gx_wb_init(&w); gx_wb_bytes(&w, s1, (gx_u32)(p - s1)); gx_wb_bytes(&w, s2, (gx_u32)strlen(s2)); gx_wb_bytes(&w, q, (gx_u32)strlen(q)); gx_wb_u8(&w, 0);
      out = w.err ? v_err(GE_VALUE) : v_str(e, (const char *)w.p); gx_wb_free(&w); return out;
    }
    case 75: {                                                                            /* TEXT */
      gx_wbuf w; gx_val out; NUM(0, d); STR(1, s1, b1);
      gx_wb_init(&w); gx_numfmt(s1, d, &w); out = text_of(e, w.len ? (const char *)w.p : "", (size_t)w.len); gx_wb_free(&w); return out;
    }
    case 76: NUM(0, d); return v_num(d);                                                  /* VALUE */
    case 77: {                                                                            /* REPT */
      gx_wbuf w; long k, times; gx_val out; size_t m;
      STR(0, s1, b1); NUM(1, d); times = whole(d); m = strlen(s1);
      if (times < 0 || (m && (double)times * m > 32767)) return v_err(GE_VALUE);
      gx_wb_init(&w); for (k = 0; m && k < times; k++) gx_wb_bytes(&w, s1, (gx_u32)m); gx_wb_u8(&w, 0);
      out = w.err ? v_err(GE_VALUE) : v_str(e, (const char *)w.p); gx_wb_free(&w); return out;
    }
    case 78: STR(0, s1, b1); STR(1, s2, b2); return v_bool(!strcmp(s1, s2));              /* EXACT */
    case 79: {                                                                            /* PROPER */
      gx_val out; char *p; int inword = 0;
      STR(0, s1, b1); out = v_str(e, s1);
      if (out.t == V_STR) for (p = (char *)out.s; *p; p++) {
        int letter = (*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z');
        if (letter) { if (!inword) *p = up(*p); else if (*p <= 'Z') *p = (char)(*p + 32); }
        inword = letter;
      }
      return out;
    }
    case 80: {                                                                            /* CHAR: Mac Roman code */
      gx_u32 u; NUM(0, d); if (d < 1 || d >= 256) return v_err(GE_VALUE);
      u = gx_macroman_to_unicode((gx_u8)(int)d);
      if (u < 0x80) { b1[0] = (char)u; return text_of(e, b1, 1); }
      if (u < 0x800) { b1[0] = (char)(0xC0 | (u >> 6)); b1[1] = (char)(0x80 | (u & 63)); return text_of(e, b1, 2); }
      b1[0] = (char)(0xE0 | (u >> 12)); b1[1] = (char)(0x80 | ((u >> 6) & 63)); b1[2] = (char)(0x80 | (u & 63)); return text_of(e, b1, 3);
    }
    case 81: {                                                                            /* CODE */
      gx_u32 u; int m; STR(0, s1, b1);
      u = (gx_u8)s1[0];
      if (!u) return v_err(GE_VALUE);
      if (u >= 0xE0) u = ((u & 15) << 12) | (((gx_u32)(gx_u8)s1[1] & 63) << 6) | ((gx_u8)s1[2] & 63);
      else if (u >= 0xC0) u = ((u & 31) << 6) | ((gx_u8)s1[1] & 63);
      m = gx_unicode_to_macroman(u); return m < 0 ? v_num('?') : v_num(m);
    }
    case 82: { gx_val v = to_scalar(e, a[0]); if (v.t == V_ERR || v.t == V_STR) return v; return v_str(e, ""); }   /* T */
  }
  return gx_func_b(e, id, a, n);
}
