#ifndef T_H
#define T_H
/* On-device variant of tests/t.h: no long long, no %lld (16-bit-int toolchain). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static int t_fail = 0, t_count = 0;
#define CHECK(c) do { t_count++; if (!(c)) { t_fail++; printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)
#define CHECK_EQ(a, b) do { long a_ = (long)(a), b_ = (long)(b); t_count++; if (a_ != b_) { t_fail++; printf("  FAIL %s:%d: %s == %s (%ld vs %ld)\n", __FILE__, __LINE__, #a, #b, a_, b_); } } while (0)
#define RUN(f) do { printf("%s\n", #f); f(); } while (0)
#define DONE() do { printf("%d checks, %d failed\n", t_count, t_fail); return t_fail ? 1 : 0; } while (0)
#endif
