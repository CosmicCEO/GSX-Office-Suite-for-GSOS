/* gx_wb_f64 / gx_rb_f64 must match the IEEE bytes exactly and round-trip. The on-device build cannot byte-copy a
 * double (ORCA/C holds it in extended form), so the code encodes arithmetically; this checks it against memcpy. */
#include "t.h"
#include "../core/gsx_base.h"
#include <math.h>
#include <stdint.h>

static void one(double v) {
  gx_wbuf w; gx_rbuf r; unsigned char ref[8]; double back; int same;
  gx_wb_init(&w); gx_wb_f64(&w, v); memcpy(ref, &v, 8);
  same = w.len == 8 && memcmp(w.p, ref, 8) == 0;
  if (v == 0.0 && w.len == 8) same = (memcmp(w.p, "\0\0\0\0\0\0\0\0", 8) == 0);     /* -0 is written as +0 */
  CHECK(same);
  gx_rb_init(&r, w.p, w.len); back = gx_rb_f64(&r);
  CHECK(back == v || (v != v));
  gx_wb_free(&w);
}
static void test_known(void) {
  gx_wbuf w; static const unsigned char one8[8] = {0, 0, 0, 0, 0, 0, 0xF0, 0x3F};
  double s[] = {0.0, 1.0, -1.0, 0.5, 7.0, 1.01, 10000000000.0, 1e300, -1e-300, 4.9406564584124654e-324, 2.2250738585072014e-308,
                1.7976931348623157e308, 3.141592653589793, 0.1, 123456789.123456789};
  size_t i;
  gx_wb_init(&w); gx_wb_f64(&w, 1.0); CHECK(w.len == 8 && memcmp(w.p, one8, 8) == 0); gx_wb_free(&w);
  for (i = 0; i < sizeof s / sizeof s[0]; i++) one(s[i]);
  one(HUGE_VAL); one(-HUGE_VAL);
  { gx_wbuf n; gx_rbuf r; gx_wb_init(&n); gx_wb_f64(&n, nan("")); gx_rb_init(&r, n.p, n.len); CHECK(n.len == 8 && gx_rb_f64(&r) == 0.0); gx_wb_free(&n); }
}
static void test_random(void) {
  uint64_t x = 88172645463325252ull; int i;
  for (i = 0; i < 200000; i++) {
    uint64_t u; double v;
    x ^= x << 13; x ^= x >> 7; x ^= x << 17; u = x;
    memcpy(&v, &u, 8);
    if (v != v || isinf(v)) continue;
    one(v);
  }
  for (i = 0; i < 100000; i++) one((double)(i - 50000) / 7.0);
}
int main(void) { RUN(test_known); RUN(test_random); DONE(); }
