/* Function set B (release 0.4): lookup, date and time, financial, information. Ids are stored in files: append only. */
#include "gsx_grid_int.h"
#include <math.h>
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

/* "2025-01-31" or "1/31/2025" (two-digit years: 00-29 are 20xx).
 * shortcut: no month names; add them when typed dates need them. */
static gx_val date_value(const char *s) {
  long p[3], y, m, d; int i, digits[3]; char sep = 0; gx_val v; long days, yy; int mm, dd;
  while (*s == ' ') s++;
  for (i = 0; i < 3; i++) {
    p[i] = 0; digits[i] = 0;
    while (*s >= '0' && *s <= '9' && digits[i] < 5) { p[i] = p[i] * 10 + (*s++ - '0'); digits[i]++; }
    if (!digits[i]) return v_err(GE_VALUE);
    if (i < 2) { if ((*s != '-' && *s != '/') || (sep && *s != sep)) return v_err(GE_VALUE); sep = *s++; }
  }
  while (*s == ' ') s++;
  if (*s) return v_err(GE_VALUE);
  if (digits[0] == 4) { y = p[0]; m = p[1]; d = p[2]; }
  else { m = p[0]; d = p[1]; y = p[2]; if (digits[2] <= 2) y += y < 30 ? 2000 : 1900; }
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
        if (er) { gx_free(h.v); return v_err(er); }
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
      if (er || d == -1) { gx_free(v.v); return v_err(er ? er : GE_DIV0); }
      g = npv_at(d, v.v, v.n) / (1 + d); gx_free(v.v); return finite(g);
    }
    case 111: {                                                                    /* IRR */
      gx_nums v; gx_u32 k; int pos = 0, neg = 0; gx_val out;
      d = 0.1; OPT(1, d); memset(&v, 0, sizeof v); er = gx_gather(e, a, 1, &v);
      if (er) { gx_free(v.v); return v_err(er); }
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
