#ifndef T_H
#define T_H
/* On-device variant of tests/t.h: no long long, no %lld (16-bit-int toolchain). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
/* memmem is a GNU extension; ORCA's string.h has no such function. Same behaviour, device-safe. */
static const void *t_memmem(const void *h, size_t hl, const void *n, size_t nl) {
  const unsigned char *p = (const unsigned char *)h; size_t i;
  if (nl == 0) return h;
  if (hl < nl) return NULL;
  for (i = 0; i + nl <= hl; i++) if (p[i] == ((const unsigned char *)n)[0] && memcmp(p + i, n, nl) == 0) return p + i;
  return NULL;
}
#define memmem t_memmem
static int t_fail = 0, t_count = 0;
#define CHECK(c) do { t_count++; if (!(c)) { t_fail++; printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)
#define CHECK_EQ(a, b) do { long a_ = (long)(a), b_ = (long)(b); t_count++; if (a_ != b_) { t_fail++; printf("  FAIL %s:%d: %s == %s (%ld vs %ld)\n", __FILE__, __LINE__, #a, #b, a_, b_); } } while (0)
#define RUN(f) do { printf("%s\n", #f); f(); } while (0)
#define DONE() do { printf("%d checks, %d failed\n", t_count, t_fail); return t_fail ? 1 : 0; } while (0)
/* progress markers, printed as they happen so the last line shown says where a hang is */
#define T_STEP(n) do { printf("  step %d\n", (int)(n)); } while (0)
#define T_OP(i, op, off, n) do { printf("  i=%u op=%d off=%lu n=%lu\n", (unsigned)(i), (int)(op), (unsigned long)(off), (unsigned long)(n)); } while (0)
/* shorter randomized loops: every step re-checks invariants, which is slow on the real CPU */
#define T_STEPS_WORD 300
#define T_STEPS_GRID 400
#define T_STEPS_DECK 600
#endif
