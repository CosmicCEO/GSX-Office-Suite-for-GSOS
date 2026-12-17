#ifndef GSX_GRID_INT_H
#define GSX_GRID_INT_H
#include "gsx_grid.h"
int  gx_fmt_double(double v, char *out, size_t cap);        /* shortest round-tripping decimal, <= 17 digits */
int  gx_formula_compile(gx_grid *g, const char *text, gx_wbuf *tok, int *errpos);
int  gx_formula_unparse(const gx_grid *g, const gx_u8 *tok, gx_u32 n, gx_wbuf *w);
int  gx_formula_eval_all(gx_grid *g);
void gx_col_name(gx_u16 col, char out[4]);
#endif
