/* Function set B (release 0.4): lookup, date and time, financial, information. Ids are stored in files: append only. */
#include "gsx_grid_int.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define LAST_SERIAL 2958465L       /* 9999-12-31 */
#define NUM(i, x) if (!to_num(e, a[i], &x, &er)) return v_err(er)
#define OPT(i, x) if (n > i) { NUM(i, x); }

/* ---- dates: whole days in the 1900 system ---- */
static long days_from_civil(long y, int m, int d) {          /* days since 1970-01-01 */
  long era, yoe, doy, doe;
  y -= m <= 2;
  era = (y >= 0 ? y : y - 399) / 400; yoe = y - era * 400;
  doy = (153L * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097L + doe - 719468L;
}
/* serial of the first of a month; month may be any integer */
static long month_start(long y, long m) {
  long s;
  y += (m - 1) / 12; m = (m - 1) % 12 + 1;
  if (m < 1) { m += 12; y--; }
  s = days_from_civil(y, (int)m, 1) + 25569L;
  return s < 61 ? s - 1 : s;                                  /* Excel's 29 February 1900 */
}
static gx_val serial(long s) { return (s < 0 || s > LAST_SERIAL) ? v_err(GE_NUM) : v_num((double)s); }
static gx_val date_of(long y, long m, long d) {
  if (y >= 0 && y < 1900) y += 1900;
  if (y < 1900 || y > 9999 || m < -120000L || m > 120000L || d < -4000000L || d > 4000000L) return v_err(GE_NUM);
  return serial(month_start(y, m) + d - 1);
}
/* serial argument as whole days and seconds of the day */
static int when(double v, long *days, long *secs) {
  if (!(v >= 0) || v >= LAST_SERIAL + 1.0) return 0;
  *days = (long)floor(v); *secs = (long)floor((v - *days) * 86400.0 + 0.5);
  if (*secs >= 86400L) { (*days)++; *secs -= 86400L; }
  return *days <= LAST_SERIAL;
}
static int weekday0(long days) { return (int)(((days - 1) % 7 + 7) % 7); }       /* 0 = Sunday */
static int is_workday(long days) { int w = weekday0(days); return w != 0 && w != 6; }

static gx_val date_value(const char *s);
int gx_date_serial(const char *s, double *out) { gx_val v = date_value(s); if (v.t != V_NUM) return 0; *out = v.n; return 1; }
/* Three-letter or full English month name at *s; 0 if none. */
static int month_name(const char **s) {
  static const char *M[12] = {"january","february","march","april","may","june","july","august","september","october","november","december"};
  int i; const char *p = *s; size_t n = 0, k;
  while ((p[n] | 32) >= 'a' && (p[n] | 32) <= 'z') n++;
  for (i = 0; n >= 3 && i < 12; i++) {
    if (n != 3 && n != strlen(M[i])) continue;
    for (k = 0; k < n && (p[k] | 32) == M[i][k]; k++) ;
    if (k == n) { *s = p + n; return i + 1; }
  }
  return 0;
}
/* "2025-01-31", "1/31/2025", "31-Jan-2025" or "Jan 31, 2025" (two-digit years: 00-29 are 20xx). */
static gx_val date_value(const char *s) {
  long p[3], y, m, d; int i, digits[3]; char sep = 0; gx_val v; long days, yy; int mm, dd;
  while (*s == ' ') s++;
  if ((mm = month_name(&s)) != 0) {                    /* Jan 31, 2025 */
    while (*s == ' ') s++;
    for (d = 0, i = 0; *s >= '0' && *s <= '9' && i < 2; i++) d = d * 10 + (*s++ - '0');
    if (!i || (*s != ',' && *s != ' ')) return v_err(GE_VALUE);
    s++; while (*s == ' ') s++;
    for (y = 0, i = 0; *s >= '0' && *s <= '9' && i < 5; i++) y = y * 10 + (*s++ - '0');
    if (i != 4) return v_err(GE_VALUE);
    m = mm; while (*s == ' ') s++;
    if (*s) return v_err(GE_VALUE);
  } else {
    for (i = 0; i < 3; i++) {
      p[i] = 0; digits[i] = 0;
      if (i == 1 && sep == '-' && (mm = month_name(&s)) != 0) { p[1] = mm; digits[1] = 3; }
      else while (*s >= '0' && *s <= '9' && digits[i] < 5) { p[i] = p[i] * 10 + (*s++ - '0'); digits[i]++; }
      if (!digits[i]) return v_err(GE_VALUE);
      if (i < 2) { if ((*s != '-' && *s != '/') || (sep && *s != sep)) return v_err(GE_VALUE); sep = *s++; }
    }
    while (*s == ' ') s++;
    if (*s) return v_err(GE_VALUE);
    if (digits[1] == 3 && digits[0] <= 2) { d = p[0]; m = p[1]; y = p[2]; }
    else if (digits[0] == 4) { y = p[0]; m = p[1]; d = p[2]; }
    else { m = p[0]; d = p[1]; y = p[2]; }
    if (digits[0] != 4 && digits[2] <= 2) y += y < 30 ? 2000 : 1900;
  }
  if (y < 1900 || y > 9999 || m < 1 || m > 12 || d < 1 || d > 31) return v_err(GE_VALUE);
  v = date_of(y, m, d);
  if (v.t != V_NUM) return v;
  days = (long)v.n; gx_serial_ymd(days, &yy, &mm, &dd);
  return (mm == m && dd == d) ? v : v_err(GE_VALUE);          /* 30 February */
}

/* ---- money: pv*g + pmt*(1+r*type)*(g-1)/r + fv = 0 with g = (1+r)^n ---- */
static double grow(double r, double n, double type, double *annuity) {
  double g = pow(1 + r, n);
  *annuity = r == 0 ? n : (1 + r * type) * (g - 1) / r;
  return g;
}
static gx_val finite(double x) { return isfinite(x) ? v_num(x) : v_err(GE_NUM); }
/* value of the unpaid balance at rate r: zero at the answer of RATE */
static double balance(double r, double n, double pmt, double pv, double fv, double type) {
  double an, g = grow(r, n, type, &an);
  return pv * g + pmt * an + fv;
}
static double npv_at(double r, const double *v, gx_u32 n) {
  double total = 0, f = 1; gx_u32 i;
  for (i = 0; i < n; i++) { total += v[i] / f; f *= 1 + r; }
  return total;
}
/* secant search for f(r) = 0 */
static gx_val solve(double guess, const double *flows, gx_u32 count, double n, double pmt, double pv, double fv, double type) {
  double r0 = guess, r1 = guess + 0.01, f0, f1, r; int i;
  f0 = flows ? npv_at(r0, flows, count) : balance(r0, n, pmt, pv, fv, type);
  for (i = 0; i < 100; i++) {
    f1 = flows ? npv_at(r1, flows, count) : balance(r1, n, pmt, pv, fv, type);
    if (!isfinite(f1) || f1 == f0) break;
    r = r1 - f1 * (r1 - r0) / (f1 - f0);
    if (r <= -1) r = (r1 - 1) / 2;
    r0 = r1; f0 = f1; r1 = r;
    if (fabs(r1 - r0) < 1e-10) return finite(r1);
  }
  return v_err(GE_NUM);
}

/* ---- lookups ---- */
static gx_val cell_ref(gx_val range, gx_u32 r1, gx_u16 c1, gx_u32 r2, gx_u16 c2) {
  range.r1 = r1; range.c1 = c1; range.r2 = r2; range.c2 = c2; return range;
}
static int is_true(gx_val v) { return v.t == V_BOOL && v.n != 0; }

gx_val gx_func_b(gx_ectx *e, gx_u16 id, gx_val *a, int n) {
  double d = 0, d2 = 0, d3 = 0, d4 = 0, d5 = 0, g, an; gx_u8 er = 0; char buf[64]; const char *s;
  long days = 0, secs = 0, y; int m, dd;
  switch (id) {
    case 83: {                                                                    /* HLOOKUP */
      gx_val key = to_scalar(e, a[0]), rng = a[1], cv; int approx = 1, found = 0; gx_u16 c, best = 0;
      if (key.t == V_ERR) return key;
      if (rng.t != V_RANGE) return v_err(GE_VALUE);
      NUM(2, d); if (d < 1 || d > rng.r2 - rng.r1 + 1) return v_err(GE_REF);
      if (n > 3) { NUM(3, d2); approx = d2 != 0; }
      for (c = rng.c1; c <= rng.c2; c++) {
        cv = cell_value(e, rng.sheet, rng.r1, c);
        if (cv.t == V_BLANK || cv.t == V_ERR) continue;
        if (is_true(compare(e, T_EQ, cv, key))) { best = c; found = 1; break; }
        if (approx && rank(cv) == rank(key)) { if (is_true(compare(e, T_LE, cv, key))) { best = c; found = 1; } else break; }
      }
      return found ? cell_value(e, rng.sheet, rng.r1 + (gx_u32)d - 1, best) : v_err(GE_NA);
    }
    case 84: {                                                                    /* INDEX: the result is a reference */
      gx_val rng = a[0]; gx_u32 rows, cols;
      if (rng.t != V_RANGE) return v_err(GE_VALUE);
      rows = rng.r2 - rng.r1 + 1; cols = (gx_u32)(rng.c2 - rng.c1) + 1;
      NUM(1, d); OPT(2, d2);
      if (n < 3 && rows == 1) { d2 = d; d = 1; }
      if (n < 3 && cols == 1) d2 = 1;
      if (d < 0 || d2 < 0) return v_err(GE_VALUE);
      if (d >= rows + 1.0 || d2 >= cols + 1.0) return v_err(GE_REF);
      return cell_ref(rng, d >= 1 ? rng.r1 + (gx_u32)d - 1 : rng.r1, (gx_u16)(d2 >= 1 ? rng.c1 + (int)d2 - 1 : rng.c1),
                      d >= 1 ? rng.r1 + (gx_u32)d - 1 : rng.r2, (gx_u16)(d2 >= 1 ? rng.c1 + (int)d2 - 1 : rng.c2));
    }
    case 85: {                                                                    /* MATCH */
      gx_val key = to_scalar(e, a[0]), rng = a[1], cv; gx_u32 count, k, best = 0; int across;
      if (key.t == V_ERR) return key;
      if (rng.t != V_RANGE || (rng.r1 != rng.r2 && rng.c1 != rng.c2)) return v_err(GE_NA);
      d = 1; OPT(2, d);
      across = rng.r1 == rng.r2;
      count = across ? (gx_u32)(rng.c2 - rng.c1) + 1 : rng.r2 - rng.r1 + 1;
      for (k = 0; k < count; k++) {
        cv = cell_value(e, rng.sheet, across ? rng.r1 : rng.r1 + k, (gx_u16)(across ? rng.c1 + k : rng.c1));
        if (cv.t == V_BLANK || cv.t == V_ERR) continue;
        if (d == 0) {
          if (key.t == V_STR ? (cv.t == V_STR && gx_wild(key.s, cv.s)) : is_true(compare(e, T_EQ, cv, key))) return v_num((double)(k + 1));
        } else if (rank(cv) == rank(key)) {
          if (is_true(compare(e, d > 0 ? T_LE : T_GE, cv, key))) best = k + 1; else break;
        }
      }
      return best ? v_num((double)best) : v_err(GE_NA);
    }
    case 86: NUM(0, d); if (d < 1 || d >= n) return v_err(GE_VALUE); return a[(int)d];          /* CHOOSE */
    case 87: case 88:                                                              /* ROW, COLUMN */
      if (n && a[0].t != V_RANGE) return v_err(GE_VALUE);
      return v_num((double)(id == 87 ? (n ? a[0].r1 : e->row) + 1 : (gx_u32)(n ? a[0].c1 : e->col) + 1));
    case 89: case 90:                                                              /* ROWS, COLUMNS */
      if (a[0].t != V_RANGE) return v_num(1);
      return v_num((double)(id == 89 ? a[0].r2 - a[0].r1 + 1 : (gx_u32)(a[0].c2 - a[0].c1) + 1));

    case 91: NUM(0, d); NUM(1, d2); NUM(2, d3);                                    /* DATE */
      if (fabs(d) > 1e7 || fabs(d2) > 1e7 || fabs(d3) > 1e7) return v_err(GE_NUM);
      return date_of((long)floor(d), (long)floor(d2), (long)floor(d3));
    case 92: case 93: {                                                            /* TODAY, NOW */
      time_t t = time(NULL); struct tm *tm = localtime(&t); gx_val v;
      if (!tm) return v_err(GE_VALUE);
      v = date_of(tm->tm_year + 1900L, tm->tm_mon + 1L, (long)tm->tm_mday);
      if (id == 93 && v.t == V_NUM) v.n += (tm->tm_hour * 3600L + tm->tm_min * 60L + tm->tm_sec) / 86400.0;
      return v;
    }
    case 94: case 95: case 96:                                                     /* YEAR, MONTH, DAY */
      NUM(0, d); if (!when(d, &days, &secs)) return v_err(GE_NUM);
      gx_serial_ymd(days, &y, &m, &dd);
      return v_num((double)(id == 94 ? y : id == 95 ? m : dd));
    case 97: case 98: case 99:                                                     /* HOUR, MINUTE, SECOND */
      NUM(0, d); if (!when(d, &days, &secs)) return v_err(GE_NUM);
      return v_num((double)(id == 97 ? secs / 3600 : id == 98 ? (secs / 60) % 60 : secs % 60));
    case 100:                                                                      /* WEEKDAY */
      NUM(0, d); d2 = 1; OPT(1, d2); if (!when(d, &days, &secs)) return v_err(GE_NUM);
      m = weekday0(days);
      if (d2 == 1) return v_num(m + 1);
      if (d2 == 2) return v_num((m + 6) % 7 + 1);
      if (d2 == 3) return v_num((m + 6) % 7);
      if (d2 >= 11 && d2 <= 17) return v_num((m + 7 - ((int)d2 - 10) % 7) % 7 + 1);
      return v_err(GE_NUM);
    case 101: s = to_str(e, a[0], buf, sizeof buf, &er); if (!s) return v_err(er); return date_value(s);      /* DATEVALUE */
    case 102: NUM(0, d); NUM(1, d2); NUM(2, d3);                                   /* TIME */
      d = floor(d) * 3600 + floor(d2) * 60 + floor(d3);
      if (d < 0) return v_err(GE_NUM);
      return finite(fmod(d, 86400.0) / 86400.0);
    case 103: case 104: {                                                          /* EDATE, EOMONTH */
      long first, len;
      NUM(0, d); NUM(1, d2); if (!when(d, &days, &secs) || fabs(d2) > 120000.0) return v_err(GE_NUM);
      gx_serial_ymd(days, &y, &m, &dd);
      first = month_start(y, m + (long)d2); len = month_start(y, m + (long)d2 + 1) - first;
      if (id == 104) return serial(first + len - 1);
      return serial(first + (dd < len ? dd : len) - 1);
    }
    case 105: NUM(0, d); NUM(1, d2); return finite(floor(d) - floor(d2));          /* DAYS */
    case 106: {                                                                    /* NETWORKDAYS */
      long from, to, k, total, sign = 1; gx_nums h; gx_u32 j, q;
      NUM(0, d); NUM(1, d2);
      if (!when(d, &from, &secs) || !when(d2, &to, &secs)) return v_err(GE_NUM);
      if (from > to) { k = from; from = to; to = k; sign = -1; }
      total = (to - from + 1) / 7 * 5;
      for (k = from + (to - from + 1) / 7 * 7; k <= to; k++) total += is_workday(k);
      if (n > 2) {
        memset(&h, 0, sizeof h); er = gx_gather(e, a + 2, 1, &h);
        if (er) { gx_free(h.v); return v_err((gx_u8)(er - 1)); }
        for (j = 0; j < h.n; j++) {
          k = (h.v[j] >= 0 && h.v[j] <= LAST_SERIAL) ? (long)h.v[j] : -1;
          for (q = 0; q < j; q++) if ((long)h.v[q] == k) break;                 /* each holiday once */
          if (q == j && k >= from && k <= to && is_workday(k)) total--;
        }
        gx_free(h.v);
      }
      return v_num((double)(total * sign));
    }

    case 107: case 108: case 109:                                                  /* PMT, PV, FV (rate, nper, x, y, type) */
      NUM(0, d); NUM(1, d2); NUM(2, d3); OPT(3, d4); OPT(4, d5);
      g = grow(d, d2, d5 != 0, &an);
      if (id == 107) return an == 0 ? v_err(GE_NUM) : finite(-(d3 * g + d4) / an);
      if (id == 108) return g == 0 ? v_err(GE_NUM) : finite(-(d4 + d3 * an) / g);
      return finite(-(d4 * g + d3 * an));
    case 110: {                                                                    /* NPV */
      gx_nums v; NUM(0, d); memset(&v, 0, sizeof v); er = gx_gather(e, a + 1, n - 1, &v);
      if (er || d == -1) { gx_free(v.v); return v_err(er ? (gx_u8)(er - 1) : GE_DIV0); }
      g = npv_at(d, v.v, v.n) / (1 + d); gx_free(v.v); return finite(g);
    }
    case 111: {                                                                    /* IRR */
      gx_nums v; gx_u32 k; int pos = 0, neg = 0; gx_val out;
      d = 0.1; OPT(1, d); memset(&v, 0, sizeof v); er = gx_gather(e, a, 1, &v);
      if (er) { gx_free(v.v); return v_err((gx_u8)(er - 1)); }
      for (k = 0; k < v.n; k++) { if (v.v[k] > 0) pos = 1; if (v.v[k] < 0) neg = 1; }
      out = (pos && neg) ? solve(d, v.v, v.n, 0, 0, 0, 0, 0) : v_err(GE_NUM);
      gx_free(v.v); return out;
    }
    case 112:                                                                      /* RATE(nper, pmt, pv, fv, type, guess) */
      NUM(0, d); NUM(1, d2); NUM(2, d3); OPT(3, d4); OPT(4, d5); g = 0.1; OPT(5, g);
      return solve(g, NULL, 0, d, d2, d3, d4, d5 != 0);
    case 113:                                                                      /* NPER(rate, pmt, pv, fv, type) */
      NUM(0, d); NUM(1, d2); NUM(2, d3); OPT(3, d4); OPT(4, d5);
      if (d == 0) return d2 == 0 ? v_err(GE_NUM) : finite(-(d3 + d4) / d2);
      an = d2 * (1 + d * (d5 != 0)) / d; g = (an - d4) / (an + d3);
      if (!(g > 0) || d <= -1) return v_err(GE_NUM);
      return finite(log(g) / log(1 + d));
    case 114: NUM(0, d); NUM(1, d2); NUM(2, d3); return d3 == 0 ? v_err(GE_DIV0) : finite((d - d2) / d3);     /* SLN */

    case 115: case 116: case 117: case 118: case 120: {                            /* ISTEXT ISERROR ISNA ISLOGICAL TYPE */
      gx_val v = to_scalar(e, a[0]);
      if (id == 115) return v_bool(v.t == V_STR);
      if (id == 116) return v_bool(v.t == V_ERR);
      if (id == 117) return v_bool(v.t == V_ERR && v.err == GE_NA);
      if (id == 118) return v_bool(v.t == V_BOOL);
      return v_num(v.t == V_STR ? 2 : v.t == V_BOOL ? 4 : v.t == V_ERR ? 16 : 1);
    }
    case 119: return v_err(GE_NA);
  }
  return v_err(GE_NAME);
}
/* ---- function set C (release 0.7) ------------------------------------------------------------ */
#define IS_RANGE(i) do { if (a[i].t != V_RANGE) return v_err(GE_VALUE); } while (0)
static gx_u32 rows_of(gx_val r) { return r.t == V_RANGE ? r.r2 - r.r1 + 1 : 1; }
static gx_u32 cols_of(gx_val r) { return r.t == V_RANGE ? (gx_u32)(r.c2 - r.c1) + 1 : 1; }
/* the k-th cell of a range, row by row */
static gx_val nth(gx_ectx *e, gx_val r, gx_u32 k) {
  if (r.t != V_RANGE) return r;
  return cell_value(e, r.sheet, r.r1 + k / cols_of(r), (gx_u16)(r.c1 + k % cols_of(r)));
}
static int by_size(const void *x, const void *y) { double p = *(const double *)x, q = *(const double *)y; return p < q ? -1 : p > q ? 1 : 0; }
/* the value at fraction k of the sorted numbers, between neighbours; excl: Excel's .EXC form */
static gx_val percentile(gx_nums *s, double k, int excl) {
  double pos; gx_u32 i;
  if (!s->n || k < 0 || k > 1) return v_err(GE_NUM);
  qsort(s->v, (size_t)s->n, sizeof(double), by_size);
  pos = excl ? k * (s->n + 1) - 1 : k * (s->n - 1);
  if (pos < 0 || pos > s->n - 1) return v_err(GE_NUM);
  i = (gx_u32)floor(pos);
  return finite(i + 1 < s->n ? s->v[i] + (pos - i) * (s->v[i + 1] - s->v[i]) : s->v[i]);
}
/* SUBTOTAL and AGGREGATE: one statistic of the gathered numbers */
static gx_val statistic(int fn, gx_nums *s, gx_u32 nonblank, double k) {
  double sum = 0, prod = 1, mean, ss = 0, lo = 0, hi = 0; gx_u32 i, j, best = 1, run; gx_val out;
  for (i = 0; i < s->n; i++) { double x = s->v[i]; sum += x; prod *= x; if (!i || x < lo) lo = x; if (!i || x > hi) hi = x; }
  switch (fn) {
    case 1: return s->n ? v_num(sum / s->n) : v_err(GE_DIV0);
    case 2: return v_num((double)s->n);
    case 3: return v_num((double)nonblank);
    case 4: return v_num(hi);
    case 5: return v_num(lo);
    case 6: return finite(s->n ? prod : 0);
    case 9: return finite(sum);
    case 7: case 8: case 10: case 11: {
      int pop = fn == 8 || fn == 11;
      if (s->n < (pop ? 1u : 2u)) return v_err(GE_DIV0);
      mean = sum / s->n;
      for (i = 0; i < s->n; i++) ss += (s->v[i] - mean) * (s->v[i] - mean);
      ss /= s->n - !pop;
      return finite(fn == 7 || fn == 8 ? sqrt(ss) : ss);
    }
    case 12: return percentile(s, 0.5, 0);
    case 13:
      out = v_err(GE_NA);
      for (i = 0; i < s->n; i++) {
        for (j = i, run = 0; j < s->n; j++) if (s->v[j] == s->v[i]) run++;
        if (run > best) { best = run; out = v_num(s->v[i]); }
      }
      return out;
    case 14: case 15:
      if (!(k >= 1) || k > s->n) return v_err(GE_NUM);
      qsort(s->v, (size_t)s->n, sizeof(double), by_size);
      i = (gx_u32)ceil(k);
      return v_num(fn == 14 ? s->v[s->n - i] : s->v[i - 1]);
    case 16: return percentile(s, k, 0);
    case 17: return k < 0 || k >= 5 ? v_err(GE_NUM) : percentile(s, floor(k) / 4, 0);
    case 18: return percentile(s, k, 1);
    case 19: return k < 1 || k >= 4 ? v_err(GE_NUM) : percentile(s, floor(k) / 4, 1);
  }
  return v_err(GE_VALUE);
}
/* The cells of the ranges. hide: row-height flags to leave out; skip_err: leave out errors. Subtotals inside are not counted twice. */
static gx_u8 collect(gx_ectx *e, gx_val *a, int n, int hide, int skip_err, gx_nums *out, gx_u32 *nonblank) {
  int i; gx_u32 k;
  for (i = 0; i < n; i++) {
    const gx_sheet *sh; gx_val v; gx_u8 er;
    if (a[i].t != V_RANGE || a[i].sheet >= e->g->nsheets) return GE_VALUE + 1;
    sh = e->g->sheets[a[i].sheet];
    for (k = 0; k < sh->ncells; k++) {
      const gx_gcell *c = &sh->cells[k];
      if (c->row < a[i].r1 || c->row > a[i].r2 || c->col < a[i].c1 || c->col > a[i].c2) continue;
      if (hide && c->row < sh->nrowh && (sh->rowh[c->row] & (gx_u16)hide)) continue;
      if (c->type == GC_FORMULA && gx_formula_uses(c->tok, c->ntok, 135, 136)) continue;
      v = cell_value(e, a[i].sheet, c->row, c->col);
      if (v.t == V_BLANK) continue;
      if (v.t == V_ERR) { if (skip_err) continue; if (!nonblank) return (gx_u8)(v.err + 1); }
      if (nonblank) (*nonblank)++;
      if (v.t == V_NUM && (er = gx_gather(e, &v, 1, out))) return er;
    }
  }
  return 0;
}
/* Pairs where both are numbers, for the line-fitting functions. */
typedef struct { double n, mx, my, sxx, syy, sxy; } Fit;
static gx_u8 fit(gx_ectx *e, gx_val y, gx_val x, Fit *f) {
  gx_u32 k, count; int pass;
  memset(f, 0, sizeof *f);
  if (y.t != V_RANGE || x.t != V_RANGE) return GE_VALUE + 1;
  count = rows_of(y) * cols_of(y);
  if (count != rows_of(x) * cols_of(x)) return GE_NA + 1;
  for (pass = 0; pass < 2; pass++) {
    for (k = 0; k < count; k++) {
      gx_val p = nth(e, x, k), q = nth(e, y, k);
      if (p.t == V_ERR) return (gx_u8)(p.err + 1);
      if (q.t == V_ERR) return (gx_u8)(q.err + 1);
      if (p.t != V_NUM || q.t != V_NUM) continue;
      if (!pass) { f->n++; f->mx += p.n; f->my += q.n; }
      else { f->sxx += (p.n - f->mx) * (p.n - f->mx); f->syy += (q.n - f->my) * (q.n - f->my); f->sxy += (p.n - f->mx) * (q.n - f->my); }
    }
    if (!pass) { if (f->n < 2) return GE_DIV0 + 1; f->mx /= f->n; f->my /= f->n; }
  }
  return 0;
}
static double whole_part(double d) { return d < 0 ? ceil(d) : floor(d); }
static double gcd2(double p, double q) { while (q >= 1) { double t = fmod(p, q); p = q; q = t; } return p; }
/* "A1", "$B$2:C3", "Sheet2!A1", "'My sheet'!A1" or a name */
static int ref_of(gx_ectx *e, const char *s, gx_val *out) {
  char part[96]; const char *bang = strrchr(s, '!'); char *colon, *p, *q; gx_u32 r1, r2, i, sheet = out->sheet; gx_u16 c1, c2; size_t n;
  if (bang) {
    n = (size_t)(bang - s);
    if (n >= 2 && s[0] == '\'' && bang[-1] == '\'') { s++; n -= 2; }
    if (n >= sizeof part) return 0;
    memcpy(part, s, n); part[n] = 0;
    for (i = 0; i < e->g->nsheets && ci_cmp(e->g->sheets[i]->name, part); i++) ;
    if (i == e->g->nsheets) return 0;
    sheet = i; s = bang + 1;
  } else if (gx_name_range(e->g, s, out)) return 1;
  if (strlen(s) >= sizeof part) return 0;
  for (p = part; *s; s++) if (*s != '$') *p++ = *s;
  *p = 0;
  colon = strchr(part, ':'); if (colon) *colon = 0;
  q = colon ? colon + 1 : part;
  if (gx_grid_parse_ref(part, &r1, &c1) || gx_grid_parse_ref(q, &r2, &c2)) return 0;
  memset(out, 0, sizeof *out); out->t = V_RANGE; out->sheet = (gx_u8)sheet;
  out->r1 = r1 < r2 ? r1 : r2; out->r2 = r1 < r2 ? r2 : r1; out->c1 = c1 < c2 ? c1 : c2; out->c2 = c1 < c2 ? c2 : c1;
  return 1;
}
static gx_val text_result(gx_ectx *e, gx_wbuf *w) {
  gx_val v;
  if (w->len > 32767) { gx_wb_free(w); return v_err(GE_VALUE); }
  gx_wb_u8(w, 0); v = w->err ? v_err(GE_VALUE) : v_str(e, (const char *)w->p); gx_wb_free(w); return v;
}
static void wb_text(gx_wbuf *w, const char *s) { gx_wb_bytes(w, s, (gx_u32)strlen(s)); }

/* XIRR and XNPV: values and their dates */
static double xnpv_at(double r, const double *v, const double *d, gx_u32 n) {
  double total = 0; gx_u32 i;
  for (i = 0; i < n; i++) total += v[i] / pow(1 + r, (d[i] - d[0]) / 365.0);
  return total;
}

gx_val gx_func_c(gx_ectx *e, gx_u16 id, gx_val *a, int n) {
  double d = 0, d2 = 0, d3 = 0, d4 = 0, d5 = 0; gx_u8 er = 0; char b1[64], b2[64]; const char *s1, *s2; int i; gx_u32 k, count; gx_wbuf w; gx_nums s;
  memset(&s, 0, sizeof s);
  switch (id) {
    case 121: {                                                                    /* AVERAGEA: text in a range is 0 */
      double sum = 0; gx_u32 num = 0;
      for (i = 0; i < n; i++) {
        if (a[i].t != V_RANGE) { NUM(i, d); sum += d; num++; continue; }
        count = rows_of(a[i]) * cols_of(a[i]);
        for (k = 0; k < count; k++) {
          gx_val v = nth(e, a[i], k);
          if (v.t == V_ERR) return v;
          if (v.t == V_BLANK) continue;
          if (v.t == V_NUM || v.t == V_BOOL) sum += v.n;
          num++;
        }
      }
      return num ? finite(sum / num) : v_err(GE_DIV0);
    }
    case 122: case 123: {                                                          /* MAXIFS, MINIFS */
      double best = 0; int any = 0;
      if (!(n & 1)) return v_err(GE_VALUE);
      for (i = 0; i < n; i += i ? 2 : 1) { IS_RANGE(i); if (rows_of(a[i]) != rows_of(a[0]) || cols_of(a[i]) != cols_of(a[0])) return v_err(GE_VALUE); }
      count = rows_of(a[0]) * cols_of(a[0]);
      for (k = 0; k < count; k++) {
        gx_val v;
        for (i = 1; i < n && gx_criteria(e, nth(e, a[i], k), a[i + 1]); i += 2) ;
        if (i < n) continue;
        v = nth(e, a[0], k);
        if (v.t == V_ERR) return v;
        if (v.t == V_NUM && (!any || (id == 122 ? v.n > best : v.n < best))) { best = v.n; any = 1; }
      }
      return v_num(best);
    }
    case 124: case 125: {                                                          /* PERCENTILE, QUARTILE */
      gx_val out;
      NUM(1, d); er = gx_gather(e, a, 1, &s);
      if (er) { gx_free(s.v); return v_err((gx_u8)(er - 1)); }
      out = id == 124 ? percentile(&s, d, 0) : statistic(17, &s, 0, d);
      gx_free(s.v); return out;
    }
    case 126: case 127: case 128: case 129: {                                      /* CORREL, SLOPE, INTERCEPT, FORECAST */
      Fit f;
      if (id == 129) NUM(0, d);
      er = fit(e, a[id == 129], a[(id == 129) + 1], &f);
      if (er) return v_err((gx_u8)(er - 1));
      if (id == 126) return f.sxx == 0 || f.syy == 0 ? v_err(GE_DIV0) : finite(f.sxy / sqrt(f.sxx * f.syy));
      if (f.sxx == 0) return v_err(GE_DIV0);
      d2 = f.sxy / f.sxx;
      if (id == 127) return finite(d2);
      d3 = f.my - d2 * f.mx;
      return finite(id == 128 ? d3 : d3 + d2 * d);
    }
    case 130: case 133: case 134: {                                                /* SUMSQ, GCD, LCM */
      er = gx_gather(e, a, n, &s);
      d = id == 134 ? 1 : 0;
      for (k = 0; !er && k < s.n; k++) {
        d2 = s.v[k];
        if (id == 130) { d += d2 * d2; continue; }
        d2 = floor(d2);
        if (d2 < 0 || d2 >= 9e15) er = GE_NUM + 1;
        else if (id == 133) d = gcd2(d2, d);
        else d = d2 == 0 || d == 0 ? 0 : d / gcd2(d, d2) * d2;
      }
      gx_free(s.v);
      return er ? v_err((gx_u8)(er - 1)) : finite(d);
    }
    case 131:                                                                      /* FACT */
      NUM(0, d); if (d < 0 || d >= 171) return v_err(GE_NUM);
      for (d2 = 1, i = 2; i <= (int)d; i++) d2 *= i;
      return finite(d2);
    case 132:                                                                      /* COMBIN */
      NUM(0, d); NUM(1, d2); d = floor(d); d2 = floor(d2);
      if (d2 < 0 || d < d2 || d > 1e9) return v_err(GE_NUM);
      if (d2 > d - d2) d2 = d - d2;
      if (d2 > 2000) return v_err(GE_NUM);
      for (d3 = 1, i = 1; i <= (int)d2 && isfinite(d3); i++) d3 = d3 * (d - d2 + i) / i;
      return finite(floor(d3 + 0.5));
    case 135: case 136: {                                                          /* SUBTOTAL, AGGREGATE */
      gx_u32 nonblank = 0; int fn, hide, skip = 0, first = 1; gx_val out; double opt = 0;
      NUM(0, d); fn = d >= 1 && d < 200 ? (int)d : 0;
      if (id == 135) { hide = fn > 100 ? GX_HIDDEN : GX_FILTERED; if (fn > 100) fn -= 100; if (fn < 1 || fn > 11) return v_err(GE_VALUE); }
      else {
        NUM(1, opt); if (fn < 1 || fn > 19 || opt < 0 || opt >= 8) return v_err(GE_VALUE);
        hide = ((int)opt & 1) ? GX_HIDDEN : 0; skip = (int)opt & 2; first = 2;
        if (fn >= 14) { NUM(n - 1, d2); n--; }
        if (n <= first) return v_err(GE_VALUE);
      }
      er = collect(e, a + first, n - first, hide, skip, &s, fn == 3 ? &nonblank : NULL);
      out = er ? v_err((gx_u8)(er - 1)) : statistic(fn, &s, nonblank, d2);
      gx_free(s.v); return out;
    }
    case 151: return gx_func_more(e, 151, a, n);                                  /* AVERAGEIFS */
    case 152: { gx_val c = to_scalar(e, a[0]); return c.t == V_ERR && c.err == GE_NA ? a[1] : c; }   /* IFNA */
    case 153: {                                                                    /* SWITCH(x, value, result, ..., [default]) */
      gx_val x = to_scalar(e, a[0]);
      if (x.t == V_ERR) return x;
      for (i = 1; i + 1 < n; i += 2) {
        gx_val v = to_scalar(e, a[i]);
        if (v.t == V_ERR) return v;
        if (is_true(compare(e, T_EQ, x, v))) return a[i + 1];
      }
      return !(n & 1) ? a[n - 1] : v_err(GE_NA);
    }
    case 154: case 155:                                                            /* ISEVEN, ISODD */
      NUM(0, d); return v_bool((fmod(floor(fabs(d)), 2.0) == 0) == (id == 154));
    case 156:                                                                      /* MROUND */
      NUM(0, d); NUM(1, d2);
      if (d2 == 0) return v_num(0);
      if ((d < 0) != (d2 < 0) && d != 0) return v_err(GE_NUM);
      return finite(floor(d / d2 + 0.5) * d2);
    case 157:                                                                      /* QUOTIENT */
      NUM(0, d); NUM(1, d2); return d2 == 0 ? v_err(GE_DIV0) : finite(whole_part(d / d2));
    case 158: case 159: {                                                          /* STDEVP, VARP */
      gx_val out;
      er = gx_gather(e, a, n, &s);
      out = er ? v_err((gx_u8)(er - 1)) : statistic(id == 158 ? 8 : 11, &s, 0, 0);
      gx_free(s.v); return out;
    }
    case 160: {                                                                    /* WORKDAY(start, days, holidays) */
      long day, secs, left, step; gx_u32 j;
      NUM(0, d); NUM(1, d2);
      if (!when(d, &day, &secs) || d2 > 100000.0 || d2 < -100000.0) return v_err(GE_NUM);
      left = (long)d2; step = left < 0 ? -1 : 1; left *= step;
      if (n > 2) { er = gx_gather(e, a + 2, 1, &s); if (er) { gx_free(s.v); return v_err((gx_u8)(er - 1)); } }
      while (left) {
        day += step;
        if (day < 0 || day > LAST_SERIAL) { gx_free(s.v); return v_err(GE_NUM); }
        if (!is_workday(day)) continue;
        for (j = 0; j < s.n && (long)s.v[j] != day; j++) ;
        if (j == s.n) left--;
      }
      gx_free(s.v); return v_num((double)day);
    }
    case 137: {                                                                    /* TEXTJOIN(delimiter, ignore_empty, ...) */
      int any = 0;
      s1 = to_str(e, a[0], b1, sizeof b1, &er); if (!s1) return v_err(er);
      NUM(1, d); gx_wb_init(&w);
      for (i = 2; i < n; i++) {
        count = rows_of(a[i]) * cols_of(a[i]);
        for (k = 0; k < count && w.len <= 32767; k++) {
          s2 = to_str(e, nth(e, a[i], k), b2, sizeof b2, &er); if (!s2) { gx_wb_free(&w); return v_err(er); }
          if (d != 0 && !*s2) continue;
          if (any++) wb_text(&w, s1);
          wb_text(&w, s2);
        }
      }
      return text_result(e, &w);
    }
    case 138:                                                                      /* CLEAN */
      s1 = to_str(e, a[0], b1, sizeof b1, &er); if (!s1) return v_err(er);
      gx_wb_init(&w); for (; *s1; s1++) if ((gx_u8)*s1 >= 32) gx_wb_u8(&w, (gx_u8)*s1);
      return text_result(e, &w);
    case 139: return gx_func_more(e, 81, a, n);                                    /* UNICODE: the Mac Roman code, as CODE */
    case 140: {                                                                    /* VALUETOTEXT */
      static const char *const ERRS[] = {"#DIV/0!", "#N/A", "#NAME?", "#NULL!", "#NUM!", "#REF!", "#VALUE!"};
      gx_val v = to_scalar(e, a[0]); OPT(1, d);
      gx_wb_init(&w);
      if (v.t == V_ERR) wb_text(&w, ERRS[v.err < 7 ? v.err : 6]);
      else { s1 = to_str(e, v, b1, sizeof b1, &er); if (d == 1 && v.t == V_STR) gx_wb_u8(&w, '"'); wb_text(&w, s1 ? s1 : ""); if (d == 1 && v.t == V_STR) gx_wb_u8(&w, '"'); }
      return text_result(e, &w);
    }
    case 141: {                              /* XLOOKUP(key, look, return, if_not_found, match_mode, search_mode) */
      gx_val key = to_scalar(e, a[0]), look = a[1], ret = a[2], v; long hit = -1, near = -1; int down;
      if (key.t == V_ERR) return key;
      IS_RANGE(1); IS_RANGE(2);
      if (n > 4) { OPT(4, d); }
      d2 = 1; if (n > 5) { OPT(5, d2); }
      if (rows_of(look) != 1 && cols_of(look) != 1) return v_err(GE_VALUE);
      down = cols_of(look) == 1;
      count = rows_of(look) * cols_of(look);
      if ((down ? rows_of(ret) : cols_of(ret)) != count) return v_err(GE_VALUE);
      for (k = 0; k < count && hit < 0; k++) {
        gx_u32 at = d2 == -1 ? count - 1 - k : k;
        v = nth(e, look, at);
        if (v.t == V_ERR || v.t == V_BLANK) continue;
        if (d == 2 && key.t == V_STR ? v.t == V_STR && gx_wild(key.s, v.s) : is_true(compare(e, T_EQ, v, key))) hit = (long)at;
        else if ((d == 1 || d == -1) && rank(v) == rank(key) && is_true(compare(e, d > 0 ? T_GT : T_LT, v, key)) &&
                 (near < 0 || is_true(compare(e, d > 0 ? T_LT : T_GT, v, nth(e, look, (gx_u32)near))))) near = (long)at;
      }
      if (hit < 0) hit = near;
      if (hit < 0) return n > 3 && a[3].t != V_BLANK ? a[3] : v_err(GE_NA);
      return down ? cell_ref(ret, ret.r1 + (gx_u32)hit, ret.c1, ret.r1 + (gx_u32)hit, ret.c2)
                  : cell_ref(ret, ret.r1, (gx_u16)(ret.c1 + hit), ret.r2, (gx_u16)(ret.c1 + hit));
    }
    case 142: {                                                                    /* OFFSET(ref, rows, cols, height, width) */
      gx_val r = a[0]; double top, left;
      IS_RANGE(0); NUM(1, d); NUM(2, d2);
      d3 = rows_of(r); d4 = cols_of(r);
      if (n > 3 && a[3].t != V_BLANK) NUM(3, d3);
      if (n > 4 && a[4].t != V_BLANK) NUM(4, d4);
      top = r.r1 + whole_part(d); left = r.c1 + whole_part(d2); d3 = whole_part(d3); d4 = whole_part(d4);
      if (d3 < 1 || d4 < 1 || top < 0 || left < 0 || top + d3 > GX_MAX_ROWS || left + d4 > GX_MAX_COLS) return v_err(GE_REF);
      return cell_ref(r, (gx_u32)top, (gx_u16)left, (gx_u32)(top + d3 - 1), (gx_u16)(left + d4 - 1));
    }
    case 143: {                                                                    /* INDIRECT: A1 style only */
      gx_val out;
      s1 = to_str(e, a[0], b1, sizeof b1, &er); if (!s1) return v_err(er);
      OPT(1, d); if (n > 1 && d == 0) return v_err(GE_REF);
      memset(&out, 0, sizeof out);
      out.sheet = e->sheet;
      return ref_of(e, s1, &out) ? out : v_err(GE_REF);
    }
    case 144: {          /* TRANSPOSE without spilling: a block of cells holding the same formula shows the block turned */
      const gx_sheet *sh; const gx_gcell *me, *o; gx_u32 dr, dc;
      IS_RANGE(0);
      sh = e->g->sheets[e->sheet]; me = gx_sheet_cell(sh, e->row, e->col);
      if (!me || me->type != GC_FORMULA) return nth(e, a[0], 0);
#define SAME(rr, cc) ((o = gx_sheet_cell(sh, (rr), (gx_u16)(cc))) != NULL && o->type == GC_FORMULA && o->ntok == me->ntok && !memcmp(o->tok, me->tok, (size_t)me->ntok))
      for (dr = 0; dr < e->row && SAME(e->row - dr - 1, e->col); dr++) ;
      for (dc = 0; dc < e->col && SAME(e->row, e->col - dc - 1); dc++) ;
#undef SAME
      /* copies side by side or stacked beyond the size of one block start the next */
      dc %= rows_of(a[0]); dr %= cols_of(a[0]);
      return cell_value(e, a[0].sheet, a[0].r1 + dc, (gx_u16)(a[0].c1 + dr));
    }
    case 145: {                                                                    /* ADDRESS(row, col, abs, a1, sheet) */
      char col[4]; int abs_ = 1, a1 = 1; long r, c;
      NUM(0, d); NUM(1, d2); if (n > 2 && a[2].t != V_BLANK) { NUM(2, d3); abs_ = (int)d3; }
      if (n > 3 && a[3].t != V_BLANK) { NUM(3, d4); a1 = d4 != 0; }
      if (d < 1 || d > GX_MAX_ROWS || d2 < 1 || d2 > GX_MAX_COLS || abs_ < 1 || abs_ > 4) return v_err(GE_VALUE);
      r = (long)d; c = (long)d2; gx_wb_init(&w);
      if (n > 4) { s1 = to_str(e, a[4], b1, sizeof b1, &er); if (!s1) return v_err(er);
        if (strchr(s1, ' ')) { gx_wb_u8(&w, '\''); wb_text(&w, s1); gx_wb_u8(&w, '\''); } else wb_text(&w, s1); gx_wb_u8(&w, '!'); }
      if (a1) { gx_col_name((gx_u16)(c - 1), col); sprintf(b2, "%s%s%s%ld", abs_ == 1 || abs_ == 3 ? "$" : "", col, abs_ == 1 || abs_ == 2 ? "$" : "", r); }
      else sprintf(b2, "R%s%ld%sC%s%ld%s", abs_ > 2 ? "[" : "", r, abs_ > 2 ? "]" : "", abs_ == 2 || abs_ == 4 ? "[" : "", c, abs_ == 2 || abs_ == 4 ? "]" : "");
      wb_text(&w, b2); return text_result(e, &w);
    }
    case 146: {                                                                    /* DB(cost, salvage, life, period, month) */
      double rate, total = 0, dep = 0;
      NUM(0, d); NUM(1, d2); NUM(2, d3); NUM(3, d4); d5 = 12; OPT(4, d5); d5 = floor(d5);
      if (d < 0 || d2 < 0 || d3 <= 0 || d4 < 1 || d5 < 1 || d5 > 12 || d4 > d3 + (d5 < 12) || d3 > 1000) return v_err(GE_NUM);
      if (d == 0) return v_num(0);
      rate = floor((1 - pow(d2 / d, 1 / d3)) * 1000 + 0.5) / 1000;
      for (i = 1; i <= (int)d4; i++) {
        dep = i == 1 ? d * rate * d5 / 12 : i > (int)d3 ? (d - total) * rate * (12 - d5) / 12 : (d - total) * rate;
        total += dep;
      }
      return finite(dep);
    }
    case 147: {                                                                    /* DDB(cost, salvage, life, period, factor) */
      double book, dep = 0;
      NUM(0, d); NUM(1, d2); NUM(2, d3); NUM(3, d4); d5 = 2; OPT(4, d5);
      if (d < 0 || d2 < 0 || d3 <= 0 || d4 < 1 || d4 > d3 || d5 <= 0 || d3 > 1000) return v_err(GE_NUM);
      for (book = d, i = 1; i <= (int)ceil(d4); i++) {
        dep = book * d5 / d3; if (dep > book - d2) dep = book - d2; if (dep < 0) dep = 0;
        book -= dep;
      }
      return finite(dep);
    }
    case 148: NUM(0, d); NUM(1, d2); NUM(2, d3); NUM(3, d4);                       /* SYD */
      if (d3 <= 0 || d4 < 1 || d4 > d3) return v_err(GE_NUM);
      return finite((d - d2) * (d3 - d4 + 1) * 2 / (d3 * (d3 + 1)));
    case 149: case 150: {                                                          /* XNPV(rate, values, dates), XIRR(values, dates, guess) */
      gx_nums t; int v0 = id == 149; gx_val out; double r0, r1, f0, f1, r;
      memset(&t, 0, sizeof t);
      d = 0.1; if (id == 149) { NUM(0, d); } else { OPT(2, d); }
      er = gx_gather(e, a + v0, 1, &s); if (!er) er = gx_gather(e, a + v0 + 1, 1, &t);
      if (er || !s.n || s.n != t.n || d <= -1) out = v_err(er ? (gx_u8)(er - 1) : GE_NUM);
      else if (id == 149) out = finite(xnpv_at(d, s.v, t.v, s.n));
      else {
        out = v_err(GE_NUM); r0 = d; r1 = d + 0.01; f0 = xnpv_at(r0, s.v, t.v, s.n);
        for (i = 0; i < 100; i++) {
          f1 = xnpv_at(r1, s.v, t.v, s.n);
          if (!isfinite(f1) || f1 == f0) break;
          r = r1 - f1 * (r1 - r0) / (f1 - f0); if (r <= -1) r = (r1 - 1) / 2;
          r0 = r1; f0 = f1; r1 = r;
          if (fabs(r1 - r0) < 1e-10) { out = finite(r1); break; }
        }
      }
      gx_free(s.v); gx_free(t.v); return out;
    }
  }
  return v_err(GE_NAME);
}
