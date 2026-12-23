#ifndef GSX_REF_H
#define GSX_REF_H
/* Reference rewriting, shared by gsx_ref.c and gsx_edit.c. It is apart from gsx_edit.c because GSX-Write needs only this:
 * linking all of gsx_edit.c gives ORCA's linker too many symbols (docs/lessons-gsx.md, L-060). */
#include "gsx_grid_int.h"

/* How one rewrite treats references. shift: insert/delete at `at` on sheet `target`. Otherwise: move relative refs. */
typedef struct { int shift, columns, target, own; gx_u32 at; long n, drow, dcol; const int *map; int band; long lo, hi; const char *was, *now; } Ed;   /* band: only cells whose other coordinate is in lo..hi move */
typedef Ed EdBand;   /* map: new place of each sheet, -1 = gone */

typedef struct { long col, row; gx_u8 fl; } Ref;
#define shifted gx_ref_shifted
#define adjust gx_ref_adjust
#define rewrite gx_ref_rewrite
long shifted(long x, const Ed *d, int end, long limit);
int adjust(const Ed *d, int sheet, Ref *a, Ref *b);
int rewrite(gx_gcell *c, const Ed *d);
#endif
