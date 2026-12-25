#ifndef GSX_GRID_INT_H
#define GSX_GRID_INT_H
#include "gsx_grid.h"
int  gx_fmt_double(double v, char *out, size_t cap);        /* shortest round-tripping decimal, <= 17 digits */
int  gx_formula_compile(gx_grid *g, const char *text, gx_wbuf *tok, int *errpos);
int  gx_formula_unparse(const gx_grid *g, const gx_u8 *tok, gx_u32 n, gx_wbuf *w);
int  gx_formula_eval_all(gx_grid *g, const gx_area *changed);   /* changed NULL: every formula */
int  gx_formula_eval_moved(gx_grid *g, const gx_area *changed); /* the same after cells moved and references followed them */
gx_u32 gx_sheet_lower(const gx_sheet *sh, gx_u32 row, gx_u16 col);   /* first cell at or after row, col */
void gx_col_name(gx_u16 col, char out[4]);

/* evaluator internals shared by gsx_formula.c and gsx_func.c */
/* tokens */
enum { T_NUM = 1, T_STR = 2, T_REF = 3, T_RANGE = 4, T_FUNC = 5, T_FUNCN = 6, T_SHEET = 7, T_BOOL = 8, T_MISSING = 9, T_ERR = 10, T_NAME = 11,
       T_ADD = 0x10, T_SUB, T_MUL, T_DIV, T_POW, T_CAT, T_EQ, T_NE, T_LT, T_LE, T_GT, T_GE, T_NEG, T_PCT, T_POS };

enum { V_BLANK, V_NUM, V_STR, V_BOOL, V_ERR, V_RANGE };
typedef struct { gx_u8 t; double n; const char *s; gx_u8 err; gx_u8 sheet; gx_u32 r1, r2; gx_u16 c1, c2; } gx_val;
struct gx_rowix { gx_gcell **row, *end; unsigned n; };
typedef struct { gx_grid *g; char **arena; gx_u32 narena, caparena; int depth; gx_u32 row; gx_u16 col; gx_u8 sheet;
  gx_val *st[18];                        /* one value stack per recursion level, kept */
  struct gx_rowix *ix;                   /* per sheet: where each row starts, made when first needed */
  const gx_area *changed; gx_u8 hit, dyn, moved;   /* hit: this formula reads something changed. dyn: reads cannot be known from the formulas. moved: see gx_formula_eval_moved */
} gx_ectx;   /* row/col/sheet: the cell being calculated */

gx_val v_num(double n); gx_val v_err(gx_u8 e); gx_val v_bool(int b); gx_val v_blank(void); gx_val v_str(gx_ectx *e, const char *s);
gx_val cell_value(gx_ectx *e, gx_u32 sheet, gx_u32 row, gx_u16 col);
gx_val to_scalar(gx_ectx *e, gx_val v);
int to_num(gx_ectx *e, gx_val v, double *out, gx_u8 *err);
const char *to_str(gx_ectx *e, gx_val v, char *buf, size_t cap, gx_u8 *err);
const char *utf8_adv(const char *s, int n);
int ci_cmp(const char *a, const char *b);
gx_val gx_func_more(gx_ectx *e, gx_u16 id, gx_val *a, int n);
gx_val gx_func_b(gx_ectx *e, gx_u16 id, gx_val *a, int n);              /* function set B */
gx_val compare(gx_ectx *e, int op, gx_val a, gx_val b);
int rank(gx_val v);
int gx_name_range(const gx_grid *g, const char *name, gx_val *out);     /* a defined name or a table's data; 0 if unknown */
int gx_formula_uses(const gx_u8 *tok, gx_u32 n, gx_u16 id1, gx_u16 id2); /* does it call either function */
int gx_criteria(gx_ectx *e, gx_val v, gx_val crit);                     /* "5", ">=10", "ap*" */
int gx_date_serial(const char *s, double *out);                         /* typed date; 0 if not one */
gx_val gx_func_c(gx_ectx *e, gx_u16 id, gx_val *a, int n);              /* function set C */
typedef struct { double *v; gx_u32 n, cap; } gx_nums;
gx_u8 gx_gather(gx_ectx *e, gx_val *a, int n, gx_nums *out);            /* numbers of the arguments; error code */
int gx_wild(const char *pattern, const char *s);                        /* whole-string wildcard match, no case */
void gx_serial_ymd(long days, long *y, int *m, int *d);                 /* 1900 date system */
#define GX_MAX_CELLS 1000000u
/* gx_cells_swap, with first called when nothing but it can fail any more, before the first change. inverse may be NULL. */
int gx_cells_swap_after(gx_grid *g, const gx_u8 *rec, gx_u32 len, gx_wbuf *inverse, gx_area *done, int (*first)(gx_grid *, void *), void *arg);
/* a number inside a formula's tokens, read in place */
#ifdef __ORCAC__
#define U16(p) (*(const gx_u16 *)(p))
#else
#define U16(p) ((gx_u16)((p)[0] | ((gx_u16)(p)[1] << 8)))
#endif
#endif
