#include "gsx_grid_int.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { const char *name; gx_u16 id; int minargs, maxargs; } FuncDef;
static const FuncDef FUNCS[] = {
  {"SUM",1,1,-1},{"AVERAGE",2,1,-1},{"MIN",3,1,-1},{"MAX",4,1,-1},{"COUNT",5,1,-1},{"COUNTA",6,1,-1},{"IF",7,2,3},{"AND",8,1,-1},
  {"OR",9,1,-1},{"NOT",10,1,1},{"ROUND",11,2,2},{"ABS",12,1,1},{"INT",13,1,1},{"MOD",14,2,2},{"SQRT",15,1,1},{"POWER",16,2,2},
  {"LEN",17,1,1},{"UPPER",18,1,1},{"LOWER",19,1,1},{"LEFT",20,1,2},{"RIGHT",21,1,2},{"MID",22,3,3},{"CONCAT",23,1,-1},
  {"CONCATENATE",23,1,-1},{"TRIM",24,1,1},{"SIGN",25,1,1},{"PRODUCT",26,1,-1},{"ISNUMBER",27,1,1},{"ISBLANK",28,1,1},
  {"IFERROR",29,2,2},{"VLOOKUP",30,3,4},{"PI",32,0,0},
  {"SUMIF",40,2,3},{"SUMIFS",41,3,-1},{"SUMPRODUCT",42,1,-1},{"CEILING",43,1,2},{"FLOOR",44,1,2},{"ROUNDUP",45,2,2},{"ROUNDDOWN",46,2,2},{"TRUNC",47,1,2},
  {"EXP",48,1,1},{"LN",49,1,1},{"LOG",50,1,2},{"LOG10",51,1,1},{"RAND",52,0,0},{"RANDBETWEEN",53,2,2},{"EVEN",54,1,1},{"ODD",55,1,1},{"TRUE",56,0,0},{"FALSE",57,0,0},
  {"IFS",58,2,-1},{"XOR",59,1,-1},{"COUNTIF",60,2,2},{"COUNTIFS",61,2,-1},{"COUNTBLANK",62,1,1},{"AVERAGEIF",63,2,3},{"MEDIAN",64,1,-1},{"MODE",65,1,-1},
  {"LARGE",66,2,2},{"SMALL",67,2,2},{"RANK",68,2,3},{"STDEV",69,1,-1},{"VAR",70,1,-1},{"FIND",71,2,3},{"SEARCH",72,2,3},{"SUBSTITUTE",73,3,4},{"REPLACE",74,4,4},
  {"TEXT",75,2,2},{"VALUE",76,1,1},{"REPT",77,2,2},{"EXACT",78,2,2},{"PROPER",79,1,1},{"CHAR",80,1,1},{"CODE",81,1,1},{"T",82,1,1},
  {"HLOOKUP",83,3,4},{"INDEX",84,2,3},{"MATCH",85,2,3},{"CHOOSE",86,2,-1},{"ROW",87,0,1},{"COLUMN",88,0,1},{"ROWS",89,1,1},{"COLUMNS",90,1,1},
  {"DATE",91,3,3},{"TODAY",92,0,0},{"NOW",93,0,0},{"YEAR",94,1,1},{"MONTH",95,1,1},{"DAY",96,1,1},{"HOUR",97,1,1},{"MINUTE",98,1,1},{"SECOND",99,1,1},{"WEEKDAY",100,1,2},
  {"DATEVALUE",101,1,1},{"TIME",102,3,3},{"EDATE",103,2,2},{"EOMONTH",104,2,2},{"DAYS",105,2,2},{"NETWORKDAYS",106,2,3},
  {"PMT",107,3,5},{"PV",108,3,5},{"FV",109,3,5},{"NPV",110,2,-1},{"IRR",111,1,2},{"RATE",112,3,6},{"NPER",113,3,5},{"SLN",114,3,3},
  {"ISTEXT",115,1,1},{"ISERROR",116,1,1},{"ISNA",117,1,1},{"ISLOGICAL",118,1,1},{"NA",119,0,0},{"TYPE",120,1,1},
  {"AVERAGEA",121,1,-1},{"MAXIFS",122,3,-1},{"MINIFS",123,3,-1},{"PERCENTILE",124,2,2},{"QUARTILE",125,2,2},{"CORREL",126,2,2},{"SLOPE",127,2,2},{"INTERCEPT",128,2,2},{"FORECAST",129,3,3},
  {"SUMSQ",130,1,-1},{"FACT",131,1,1},{"COMBIN",132,2,2},{"GCD",133,1,-1},{"LCM",134,1,-1},{"SUBTOTAL",135,2,-1},{"AGGREGATE",136,3,-1},
  {"TEXTJOIN",137,3,-1},{"CLEAN",138,1,1},{"UNICODE",139,1,1},{"VALUETOTEXT",140,1,2},
  {"XLOOKUP",141,3,6},{"OFFSET",142,3,5},{"INDIRECT",143,1,2},{"TRANSPOSE",144,1,1},{"ADDRESS",145,2,5},
  {"DB",146,4,5},{"DDB",147,4,5},{"SYD",148,4,4},{"XNPV",149,3,3},{"XIRR",150,2,3},
  {"AVERAGEIFS",151,3,-1},{"IFNA",152,2,2},{"SWITCH",153,3,-1},{"ISEVEN",154,1,1},{"ISODD",155,1,1},{"MROUND",156,2,2},{"QUOTIENT",157,2,2},
  {"STDEVP",158,1,-1},{"VARP",159,1,-1},{"WORKDAY",160,2,3}
};
#define NFUNCS (sizeof FUNCS / sizeof FUNCS[0])
static const FuncDef *func_by_name(const char *n) { size_t i; for (i = 0; i < NFUNCS; i++) if (!strcmp(FUNCS[i].name, n)) return &FUNCS[i]; return NULL; }
/* The function library by category: every function above is in exactly one (checked by the tests). */
static const char *const CATS[GX_NCATS] = {
  "DB,DDB,FV,IRR,NPER,NPV,PMT,PV,RATE,SLN,SYD,XIRR,XNPV",
  "AND,FALSE,IF,IFERROR,IFNA,IFS,NOT,OR,SWITCH,TRUE,XOR",
  "CHAR,CLEAN,CODE,CONCAT,CONCATENATE,EXACT,FIND,LEFT,LEN,LOWER,MID,PROPER,REPLACE,REPT,RIGHT,SEARCH,SUBSTITUTE,T,TEXT,TEXTJOIN,TRIM,UNICODE,UPPER,VALUE,VALUETOTEXT",
  "DATE,DATEVALUE,DAY,DAYS,EDATE,EOMONTH,HOUR,MINUTE,MONTH,NETWORKDAYS,NOW,SECOND,TIME,TODAY,WEEKDAY,WORKDAY,YEAR",
  "ADDRESS,CHOOSE,COLUMN,COLUMNS,HLOOKUP,INDEX,INDIRECT,MATCH,OFFSET,ROW,ROWS,TRANSPOSE,VLOOKUP,XLOOKUP",
  "ABS,AGGREGATE,CEILING,COMBIN,EVEN,EXP,FACT,FLOOR,GCD,INT,LCM,LN,LOG,LOG10,MOD,MROUND,ODD,PI,POWER,PRODUCT,QUOTIENT,RAND,RANDBETWEEN,ROUND,ROUNDDOWN,ROUNDUP,SIGN,SQRT,SUBTOTAL,SUM,SUMIF,SUMIFS,SUMPRODUCT,SUMSQ,TRUNC",
  "AVERAGE,AVERAGEA,AVERAGEIF,AVERAGEIFS,CORREL,COUNT,COUNTA,COUNTBLANK,COUNTIF,COUNTIFS,FORECAST,INTERCEPT,ISBLANK,ISERROR,ISEVEN,ISLOGICAL,ISNA,ISNUMBER,ISODD,ISTEXT,LARGE,MAX,MAXIFS,MEDIAN,MIN,MINIFS,MODE,NA,PERCENTILE,QUARTILE,RANK,SLOPE,SMALL,STDEV,STDEVP,TYPE,VAR,VARP"
};
const char *gx_func_category(int c) { return c >= 0 && c < GX_NCATS ? CATS[c] : ""; }
int gx_func_known(const char *name) { return func_by_name(name) != NULL; }
int gx_func_count(void) { return (int)NFUNCS; }
/* The fewest arguments of each function, by id: a damaged file can hold a call with fewer than the function reads. */
#define MAX_ID 160
static int least_args(gx_u16 id) {
  static gx_u8 least[MAX_ID + 1]; size_t i;
  if (!least[1]) for (i = 0; i < NFUNCS; i++) least[FUNCS[i].id] = (gx_u8)FUNCS[i].minargs;
  return id <= MAX_ID ? least[id] : 0;
}
static const FuncDef *func_by_id(gx_u16 id) { size_t i; for (i = 0; i < NFUNCS; i++) if (FUNCS[i].id == id) return &FUNCS[i]; return NULL; }

int gx_fmt_double(double v, char *out, size_t cap) {
  int n = snprintf(out, cap, "%.15g", v); double back;
  back = strtod(out, NULL);
  if (back != v) n = snprintf(out, cap, "%.17g", v);
  return n;
}
void gx_col_name(gx_u16 col, char out[4]) {
  if (col < 26) { out[0] = (char)('A' + col); out[1] = 0; }
  else { out[0] = (char)('A' + col / 26 - 1); out[1] = (char)('A' + col % 26); out[2] = 0; }
}

/* ================= compile ================= */
typedef struct { const char *s; size_t i; gx_grid *g; gx_wbuf *o; int err; size_t errpos; int depth; } P;
#define MAX_NEST 16      /* brackets, calls and signs inside each other: each level uses IIgs stack */
static void fail(P *p) { if (!p->err) { p->err = 1; p->errpos = p->i; } }
static void skipws(P *p) { while (p->s[p->i] == ' ' || p->s[p->i] == '\t') p->i++; }
static void e_ref(gx_wbuf *o, gx_u16 col, gx_u32 row, gx_u8 fl) { gx_wb_u16(o, col); gx_wb_u16(o, (gx_u16)row); gx_wb_u8(o, fl); }

static int parse_cellref(P *p, gx_u16 *col, gx_u32 *row, gx_u8 *fl, size_t *save) {
  size_t i = p->i; const char *s = p->s; unsigned c = 0; int nl = 0; gx_u32 r = 0; int nd = 0;
  *fl = 0; *save = i;
  if (s[i] == '$') { *fl |= 1; i++; }
  while ((s[i] >= 'A' && s[i] <= 'Z') || (s[i] >= 'a' && s[i] <= 'z')) { c = c * 26 + (unsigned)((s[i] & 0xDF) - 'A' + 1); nl++; i++; if (nl > 3) return 0; }
  if (!nl) return 0;
  if (s[i] == '$') { *fl |= 2; i++; }
  while (s[i] >= '0' && s[i] <= '9') { r = r * 10 + (gx_u32)(s[i] - '0'); nd++; i++; if (nd > 6) return 0; }
  if (!nd || !r || r > GX_MAX_ROWS || !c || c > GX_MAX_COLS) return 0;
  if ((s[i] >= 'A' && s[i] <= 'Z') || (s[i] >= 'a' && s[i] <= 'z') || (s[i] >= '0' && s[i] <= '9') || s[i] == '_' || s[i] == '(') return 0;
  *col = (gx_u16)(c - 1); *row = r - 1; p->i = i; return 1;
}
static void expr(P *p);
static int name_char(char c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '.'; }

/* apart from call(), so the name buffer is not on the stack while the arguments are parsed */
static void emit_call(P *p, size_t st, size_t end, int argc) {
  char up[80]; size_t q, n = end - st; const FuncDef *fd;
  if (n > 79) n = 79;
  for (q = 0; q < n; q++) { char c = p->s[st + q]; up[q] = (char)((c >= 'a' && c <= 'z') ? c - 32 : c); }
  up[n] = 0;
  fd = func_by_name(up);
  if (fd) { if (argc < fd->minargs || (fd->maxargs >= 0 && argc > fd->maxargs)) { fail(p); return; } gx_wb_u8(p->o, T_FUNC); gx_wb_u16(p->o, fd->id); gx_wb_u8(p->o, (gx_u8)argc); }
  else { gx_wb_u8(p->o, T_FUNCN); gx_wb_pstr(p->o, up); gx_wb_u8(p->o, (gx_u8)argc); }
}

static void call(P *p, size_t end) {      /* p->i is at the name, end at its bracket */
  const char *s = p->s; size_t st = p->i; int argc = 0;
  p->i = end + 1; skipws(p);
  if (s[p->i] == ')') p->i++;
  else for (;;) {
    skipws(p);
    if (s[p->i] == ',' || s[p->i] == ')') gx_wb_u8(p->o, T_MISSING); else expr(p);
    argc++; skipws(p);
    if (p->err) return;
    if (s[p->i] == ',') { p->i++; continue; }
    if (s[p->i] == ')') { p->i++; break; }
    fail(p); return;
  }
  emit_call(p, st, end, argc);
}

static void reference(P *p);
static void primary(P *p) {
  const char *s = p->s; skipws(p);
  if (p->err) return;
  if (s[p->i] == '(') { p->i++; expr(p); skipws(p); if (s[p->i] != ')') { fail(p); return; } p->i++; return; }
  if ((s[p->i] >= '0' && s[p->i] <= '9') || s[p->i] == '.') {
    char *end; double v = strtod(s + p->i, &end);
    if (end == s + p->i) { fail(p); return; }
    p->i = (size_t)(end - s); gx_wb_u8(p->o, T_NUM); gx_wb_f64(p->o, v); return;
  }
  if (s[p->i] == '"') {
    gx_wbuf b; size_t j = p->i + 1; gx_u32 idx; gx_wb_init(&b);
    for (;;) {
      if (!s[j]) { gx_wb_free(&b); fail(p); return; }
      if (s[j] == '"') { if (s[j + 1] == '"') { gx_wb_u8(&b, '"'); j += 2; continue; } break; }
      gx_wb_u8(&b, (gx_u8)s[j]); j++;
    }
    gx_wb_u8(&b, 0); idx = gx_grid_sst_add(p->g, (const char *)b.p); gx_wb_free(&b);
    p->i = j + 1; gx_wb_u8(p->o, T_STR); gx_wb_vu(p->o, idx); return;
  }
  if (s[p->i] == '#') {   /* error literal */
    static const char *E[] = {"#DIV/0!", "#N/A", "#NAME?", "#NULL!", "#NUM!", "#REF!", "#VALUE!"}; int k;
    for (k = 0; k < 7; k++) if (!strncmp(s + p->i, E[k], strlen(E[k]))) { p->i += strlen(E[k]); gx_wb_u8(p->o, T_ERR); gx_wb_u8(p->o, (gx_u8)k); return; }
    fail(p); return;
  }
  { size_t j = p->i; while (name_char(s[j])) j++;
    if (j > p->i && s[j] == '(') { call(p, j); return; } }
  reference(p);
}

/* identifier or sheet-qualified reference */
static void reference(P *p) {
  const char *s = p->s;
  {
    size_t st = p->i, j = st; char name[80]; int sheet = -1; gx_u16 c1, c2; gx_u32 r1, r2; gx_u8 f1, f2; size_t sv;
    if (s[j] == '\'') {
      size_t k = 0; j++;
      while (s[j] && !(s[j] == '\'' && s[j + 1] != '\'')) { if (s[j] == '\'') j++; if (k < 63) name[k++] = s[j]; j++; }
      if (s[j] != '\'' || s[j + 1] != '!') { fail(p); return; }
      name[k] = 0; j += 2; p->i = j;
      { gx_u32 q; for (q = 0; q < p->g->nsheets; q++) if (!strcmp(p->g->sheets[q]->name, name)) sheet = (int)q; }
      if (sheet < 0) { p->i = st; fail(p); return; }
    } else {
      size_t k = 0;
      while ((s[j] >= 'A' && s[j] <= 'Z') || (s[j] >= 'a' && s[j] <= 'z') || (s[j] >= '0' && s[j] <= '9') || s[j] == '_' || s[j] == '.') { if (k < 79) name[k++] = s[j]; j++; }
      name[k] = 0;
      if (!k && s[j] != '$') { fail(p); return; }
      if (s[j] == '!') {
        gx_u32 q; for (q = 0; q < p->g->nsheets; q++) if (!strcmp(p->g->sheets[q]->name, name)) sheet = (int)q;
        if (sheet < 0) { fail(p); return; }
        p->i = j + 1;
      } else {
        char up[80]; size_t q;
        for (q = 0; name[q]; q++) up[q] = (char)((name[q] >= 'a' && name[q] <= 'z') ? name[q] - 32 : name[q]); up[q] = 0;
        if (!strcmp(up, "TRUE") || !strcmp(up, "FALSE")) { p->i = j; gx_wb_u8(p->o, T_BOOL); gx_wb_u8(p->o, up[0] == 'T'); return; }
        if (s[j] != '$' && gx_name_valid(name)) { p->i = j; gx_wb_u8(p->o, T_NAME); gx_wb_pstr(p->o, name); return; }      /* not defined: #NAME? */
      }
    }
    if (!parse_cellref(p, &c1, &r1, &f1, &sv)) { p->i = st; fail(p); return; }
    if (sheet >= 0) { gx_wb_u8(p->o, T_SHEET); gx_wb_u8(p->o, (gx_u8)sheet); }
    if (s[p->i] == ':') {
      p->i++;
      if (!parse_cellref(p, &c2, &r2, &f2, &sv)) { fail(p); return; }
      gx_wb_u8(p->o, T_RANGE); e_ref(p->o, c1, r1, f1); e_ref(p->o, c2, r2, f2); return;
    }
    gx_wb_u8(p->o, T_REF); e_ref(p->o, c1, r1, f1);
  }
}
static void unary(P *p) {          /* every way of nesting passes through here */
  skipws(p);
  if (p->depth > MAX_NEST) { fail(p); return; }
  p->depth++;
  if (p->s[p->i] == '-') { p->i++; unary(p); gx_wb_u8(p->o, T_NEG); }
  else if (p->s[p->i] == '+') { p->i++; unary(p); gx_wb_u8(p->o, T_POS); }
  else primary(p);
  p->depth--;
}
static void pct(P *p) { unary(p); for (;;) { skipws(p); if (p->s[p->i] == '%' && !p->err) { p->i++; gx_wb_u8(p->o, T_PCT); } else break; } }
static void powr(P *p) { pct(p); for (;;) { skipws(p); if (p->s[p->i] == '^' && !p->err) { p->i++; pct(p); gx_wb_u8(p->o, T_POW); } else break; } }
static void mulr(P *p) {
  powr(p);
  for (;;) { skipws(p); { char c = p->s[p->i]; if (p->err || (c != '*' && c != '/')) break; p->i++; powr(p); gx_wb_u8(p->o, c == '*' ? T_MUL : T_DIV); } }
}
static void addr(P *p) {
  mulr(p);
  for (;;) { skipws(p); { char c = p->s[p->i]; if (p->err || (c != '+' && c != '-')) break; p->i++; mulr(p); gx_wb_u8(p->o, c == '+' ? T_ADD : T_SUB); } }
}
static void catr(P *p) {
  addr(p);
  for (;;) { skipws(p); if (p->err || p->s[p->i] != '&') break; p->i++; addr(p); gx_wb_u8(p->o, T_CAT); }
}
static void expr(P *p) {
  catr(p);
  for (;;) {
    int op = 0; skipws(p); if (p->err) return;
    if (p->s[p->i] == '=') { op = T_EQ; p->i++; }
    else if (p->s[p->i] == '<') { if (p->s[p->i + 1] == '>') { op = T_NE; p->i += 2; } else if (p->s[p->i + 1] == '=') { op = T_LE; p->i += 2; } else { op = T_LT; p->i++; } }
    else if (p->s[p->i] == '>') { if (p->s[p->i + 1] == '=') { op = T_GE; p->i += 2; } else { op = T_GT; p->i++; } }
    else break;
    catr(p); gx_wb_u8(p->o, (gx_u8)op);
  }
}
int gx_formula_compile(gx_grid *g, const char *text, gx_wbuf *tok, int *errpos) {
  P p; p.s = text; p.i = 0; p.g = g; p.o = tok; p.err = 0; p.errpos = 0; p.depth = 0;
  expr(&p); skipws(&p);
  if (!p.err && text[p.i]) fail(&p);
  if (tok->err) return tok->err;
  if (p.err) { if (errpos) *errpos = (int)p.errpos; return GX_E_FORMAT; }
  return GX_OK;
}

/* ================= unparse ================= */
typedef struct { char *t; int prec; } U;
static int op_prec(int op) { switch (op) { case T_EQ: case T_NE: case T_LT: case T_LE: case T_GT: case T_GE: return 1; case T_CAT: return 2;
  case T_ADD: case T_SUB: return 3; case T_MUL: case T_DIV: return 4; case T_POW: return 5; } return 10; }
static const char *op_text(int op) { switch (op) { case T_ADD: return "+"; case T_SUB: return "-"; case T_MUL: return "*"; case T_DIV: return "/"; case T_POW: return "^";
  case T_CAT: return "&"; case T_EQ: return "="; case T_NE: return "<>"; case T_LT: return "<"; case T_LE: return "<="; case T_GT: return ">"; case T_GE: return ">="; } return "?"; }
static char *sdup2(const char *a, const char *b, const char *c) {
  size_t n = strlen(a) + strlen(b) + strlen(c) + 1; char *r = (char *)gx_alloc((gx_u32)n); if (r) { strcpy(r, a); strcat(r, b); strcat(r, c); } return r;
}
static void ref_text(gx_rbuf *r, char *out) {
  gx_u16 col = gx_rb_u16(r), row = gx_rb_u16(r); gx_u8 fl = gx_rb_u8(r); char cn[4]; gx_col_name(col, cn);
  sprintf(out, "%s%s%s%u", (fl & 1) ? "$" : "", cn, (fl & 2) ? "$" : "", (unsigned)row + 1);
}
int gx_formula_unparse(const gx_grid *g, const gx_u8 *tok, gx_u32 n, gx_wbuf *w) {
  U st[128]; int sp = 0, i, rc = GX_OK; gx_rbuf r; gx_rb_init(&r, tok, n);
  while (!gx_rb_eof(&r) && !r.err) {
    gx_u8 t = gx_rb_u8(&r); char buf[96]; int sheet = -1; char *sheetpfx = NULL;
    if (t == T_SHEET) { sheet = gx_rb_u8(&r); t = gx_rb_u8(&r); if ((gx_u32)sheet >= g->nsheets) { rc = GX_E_FORMAT; break; }
      { const char *nm = g->sheets[sheet]->name; int plain = 1; const char *q; for (q = nm; *q; q++) if (!((*q >= 'A' && *q <= 'Z') || (*q >= 'a' && *q <= 'z') || (*q >= '0' && *q <= '9') || *q == '_')) plain = 0;
        if (plain) sheetpfx = sdup2(nm, "!", ""); else { char tmp[140]; size_t k = 0; const char *z; tmp[k++] = '\''; for (z = nm; *z && k < 130; z++) { if (*z == '\'') tmp[k++] = '\''; tmp[k++] = *z; } tmp[k++] = '\''; tmp[k++] = '!'; tmp[k] = 0; sheetpfx = sdup2(tmp, "", ""); } } }
    if (sp >= 120) { rc = GX_E_LIMIT; break; }
    switch (t) {
      case T_NUM: { char b[40]; gx_fmt_double(gx_rb_f64(&r), b, sizeof b); st[sp].t = gx_strdup(b); st[sp++].prec = 10; break; }
      case T_STR: { gx_u32 idx = gx_rb_vu(&r); const char *s = gx_grid_str(g, idx); gx_wbuf b; const char *q; gx_wb_init(&b); gx_wb_u8(&b, '"');
        for (q = s; *q; q++) { if (*q == '"') gx_wb_u8(&b, '"'); gx_wb_u8(&b, (gx_u8)*q); } gx_wb_u8(&b, '"'); gx_wb_u8(&b, 0); st[sp].t = gx_strdup((const char *)b.p); gx_wb_free(&b); st[sp++].prec = 10; break; }
      case T_BOOL: st[sp].t = gx_strdup(gx_rb_u8(&r) ? "TRUE" : "FALSE"); st[sp++].prec = 10; break;
      case T_MISSING: st[sp].t = gx_strdup(""); st[sp++].prec = 10; break;
      case T_NAME: if (gx_rb_pstr(&r, buf, 80)) { rc = GX_E_FORMAT; goto out; } st[sp].t = gx_strdup(buf); st[sp++].prec = 10; break;
      case T_ERR: { static const char *E[] = {"#DIV/0!", "#N/A", "#NAME?", "#NULL!", "#NUM!", "#REF!", "#VALUE!"}; gx_u8 k = gx_rb_u8(&r); st[sp].t = gx_strdup(k < 7 ? E[k] : "#VALUE!"); st[sp++].prec = 10; break; }
      case T_REF: ref_text(&r, buf); st[sp].t = sheetpfx ? sdup2(sheetpfx, buf, "") : gx_strdup(buf); st[sp++].prec = 10; break;
      case T_RANGE: { char b2[96]; ref_text(&r, buf); ref_text(&r, b2); { char *m = sdup2(buf, ":", b2); st[sp].t = sheetpfx ? sdup2(sheetpfx, m, "") : m; if (sheetpfx) gx_free(m); } st[sp++].prec = 10; break; }
      case T_FUNC: case T_FUNCN: {
        const FuncDef *fd = NULL; char nm[256]; int argc, k; size_t len = 0; char *res;
        if (t == T_FUNC) { fd = func_by_id(gx_rb_u16(&r)); if (!fd) { rc = GX_E_FORMAT; goto out; } strcpy(nm, fd->name); } else { if (gx_rb_pstr(&r, nm, 200)) { rc = GX_E_FORMAT; goto out; } }
        argc = gx_rb_u8(&r); if (r.err || argc > sp) { rc = GX_E_FORMAT; goto out; }
        len = strlen(nm) + 3; for (k = sp - argc; k < sp; k++) len += strlen(st[k].t) + 1;
        res = (char *)gx_alloc((gx_u32)len); if (!res) { rc = GX_E_NOMEM; goto out; }
        strcpy(res, nm); strcat(res, "(");
        for (k = sp - argc; k < sp; k++) { if (k > sp - argc) strcat(res, ","); strcat(res, st[k].t); gx_free(st[k].t); }
        strcat(res, ")"); sp -= argc; st[sp].t = res; st[sp++].prec = 10; break; }
      case T_NEG: case T_POS: case T_PCT: {
        char *c; int need; if (sp < 1) { rc = GX_E_FORMAT; goto out; }
        need = (t == T_PCT) ? 6 : 7;
        c = st[sp - 1].t;
        if (st[sp - 1].prec < need) { char *x = sdup2("(", c, ")"); gx_free(c); c = x; }
        { char *x = (t == T_PCT) ? sdup2(c, "%", "") : sdup2(t == T_NEG ? "-" : "+", c, ""); gx_free(c); st[sp - 1].t = x; st[sp - 1].prec = (t == T_PCT) ? 6 : 7; }
        break; }
      default:
        if (t >= T_ADD && t <= T_GE) {
          int p = op_prec(t); char *a, *b2, *res; if (sp < 2) { rc = GX_E_FORMAT; goto out; }
          a = st[sp - 2].t; b2 = st[sp - 1].t;
          if (st[sp - 2].prec < p) { char *x = sdup2("(", a, ")"); gx_free(a); a = x; }
          if (st[sp - 1].prec <= p) { char *x = sdup2("(", b2, ")"); gx_free(b2); b2 = x; }
          res = sdup2(a, op_text(t), b2); gx_free(a); gx_free(b2); sp--; st[sp - 1].t = res; st[sp - 1].prec = p;
        } else { rc = GX_E_FORMAT; goto out; }
    }
    if (sheetpfx) gx_free(sheetpfx);
    if (rc) break;
  }
out:
  if (r.err) rc = GX_E_FORMAT;
  if (!rc && sp == 1) gx_wb_bytes(w, st[0].t, (gx_u32)strlen(st[0].t));
  else if (!rc) rc = GX_E_FORMAT;
  for (i = 0; i < sp; i++) gx_free(st[i].t);
  (void)i; return rc ? rc : w->err;
}

/* ================= evaluate ================= */
gx_val v_num(double n) { gx_val v; memset(&v, 0, sizeof v); v.t = V_NUM; v.n = n; return v; }
gx_val v_err(gx_u8 e) { gx_val v; memset(&v, 0, sizeof v); v.t = V_ERR; v.err = e; return v; }
gx_val v_bool(int b) { gx_val v; memset(&v, 0, sizeof v); v.t = V_BOOL; v.n = b ? 1 : 0; return v; }
gx_val v_blank(void) { gx_val v; memset(&v, 0, sizeof v); return v; }
gx_val v_str(gx_ectx *e, const char *s) {
  gx_val v; char *d; memset(&v, 0, sizeof v); v.t = V_STR;
  d = gx_strdup(s); if (!d) return v_err(GE_VALUE);
  if (e->narena == e->caparena) { gx_u32 nc = e->caparena ? e->caparena * 2 : 16; char **np = (char **)gx_realloc(e->arena, nc * (gx_u32)sizeof(char *)); if (!np) { gx_free(d); return v_err(GE_VALUE); } e->arena = np; e->caparena = nc; }
  e->arena[e->narena++] = d; v.s = d; return v;
}
/* The first cell at or after the start of a row, and the sheet's end. Cells do not move while formulas are calculated, so
 * one pointer per row is made once: a binary search per reference costs long multiplies on a 65816.
 * shortcut: rows from ROWIX_MAX on, and all rows if memory is short, are searched. */
#define ROWIX_MAX 1024
static gx_gcell *row_start(gx_ectx *e, gx_u32 sheet, gx_u32 row, gx_gcell **end) {
  const gx_sheet *sh = e->g->sheets[sheet]; struct gx_rowix *x;
  if (!e->ix) e->ix = (struct gx_rowix *)gx_alloc(e->g->nsheets * (gx_u32)sizeof *e->ix);
  x = e->ix ? e->ix + (unsigned)sheet : NULL;
  if (x && !x->row) {
    gx_gcell *c = sh->cells; gx_u32 i = sh->ncells, last; unsigned r = 0;
    x->end = c + i;
    last = i ? (x->end - 1)->row : 0;
    x->n = last < ROWIX_MAX ? (unsigned)last + 1 : ROWIX_MAX;
    x->row = (gx_gcell **)gx_alloc(x->n * (gx_u32)sizeof *x->row);
    if (x->row) for (; r < x->n; r++) { while (i && c->row < r) { c++; i--; } x->row[r] = c; }
  }
  if (x && x->row) {
    *end = x->end;
    if (row < x->n) return x->row[(unsigned)row];
  } else *end = sh->cells + sh->ncells;
  return sh->cells + gx_sheet_lower(sh, row, 0);
}
static gx_gcell *cell_at(gx_ectx *e, gx_u32 sheet, gx_u32 row, gx_u16 col) {
  gx_gcell *end, *c = row_start(e, sheet, row, &end);
  for (; c < end && c->row == row; c++) if (c->col >= col) return c->col == col ? c : NULL;
  return NULL;
}

static gx_val eval_cell(gx_ectx *e, gx_u32 sheet, gx_u32 row, gx_u16 col);
gx_val cell_value(gx_ectx *e, gx_u32 sheet, gx_u32 row, gx_u16 col) { return eval_cell(e, sheet, row, col); }

static gx_val run_tokens(gx_ectx *e, gx_u32 sheet, const gx_u8 *tok, gx_u32 n);

static gx_val eval_cell(gx_ectx *e, gx_u32 sheet, gx_u32 row, gx_u16 col) {
  gx_gcell *c; gx_val v;
  if (sheet >= e->g->nsheets) return v_err(GE_REF);
  c = cell_at(e, sheet, row, col);
  if (!c) return v_blank();
  switch (c->type) {
    case GC_NUM: return v_num(c->num);
    case GC_BOOL: return v_bool(c->num != 0);
    case GC_STR: { gx_val s; memset(&s, 0, sizeof s); s.t = V_STR; s.s = gx_grid_str(e->g, c->str); return s; }
    case GC_ERR: return v_err(c->err);
    case GC_FORMULA:
      if (c->vis == 1 || c->vis == 3) { e->dyn = 1; return v_err(GE_VALUE); }   /* circular reference */
      if (c->vis == 0) {
        gx_u8 type0 = c->ctype, err0 = c->cerr; gx_u32 str0 = c->cstr; double num0 = c->cnum;
        c->vis = 1;
        if (e->depth > 16) v = v_err(GE_VALUE);
        else { gx_u32 pr = e->row; gx_u16 pc = e->col; gx_u8 ps = e->sheet; e->row = row; e->col = col; e->sheet = (gx_u8)sheet; e->depth++; v = run_tokens(e, sheet, c->tok, c->ntok); e->depth--; e->row = pr; e->col = pc; e->sheet = ps; }
        v = to_scalar(e, v);                                /* a reference returned by INDEX or CHOOSE */
        switch (v.t) {
          case V_NUM: c->ctype = GC_NUM; c->cnum = v.n; break;
          case V_BOOL: c->ctype = GC_BOOL; c->cnum = v.n; break;
          case V_STR: c->ctype = GC_STR; c->cstr = gx_grid_sst_add(e->g, v.s); break;
          case V_ERR: c->ctype = GC_ERR; c->cerr = v.err; break;
          default: c->ctype = GC_BLANK; break;
        }
        c->vis = 2;
        if (c->ctype != type0 || ((type0 == GC_NUM || type0 == GC_BOOL) && memcmp(&c->cnum, &num0, sizeof num0))
            || (type0 == GC_STR && c->cstr != str0) || (type0 == GC_ERR && c->cerr != err0)) c->vis = 4;
      }
      switch (c->ctype) {
        case GC_NUM: return v_num(c->cnum);
        case GC_BOOL: return v_bool(c->cnum != 0);
        case GC_STR: { gx_val s; memset(&s, 0, sizeof s); s.t = V_STR; s.s = gx_grid_str(e->g, c->cstr); return s; }
        case GC_ERR: return v_err(c->cerr);
        default: return v_blank();
      }
  }
  return v_blank();
}

gx_val to_scalar(gx_ectx *e, gx_val v) {      /* single-cell ranges collapse; others -> #VALUE! */
  if (v.t != V_RANGE) return v;
  if (v.r1 == v.r2 && v.c1 == v.c2) return cell_value(e, v.sheet, v.r1, v.c1);
  return v_err(GE_VALUE);
}
int to_num(gx_ectx *e, gx_val v, double *out, gx_u8 *err) {
  v = to_scalar(e, v);
  switch (v.t) {
    case V_NUM: case V_BOOL: *out = v.n; return 1;
    case V_BLANK: *out = 0; return 1;
    case V_ERR: *err = v.err; return 0;
    case V_STR: { char *end; const char *s = v.s; double d; while (*s == ' ') s++; if (!*s) { *err = GE_VALUE; return 0; }
      d = strtod(s, &end); while (*end == ' ') end++; if (*end || end == s) { *err = GE_VALUE; return 0; } *out = d; return 1; }
  }
  *err = GE_VALUE; return 0;
}
const char *to_str(gx_ectx *e, gx_val v, char *buf, size_t cap, gx_u8 *err) {
  v = to_scalar(e, v);
  switch (v.t) {
    case V_STR: return v.s;
    case V_NUM: gx_fmt_double(v.n, buf, cap); return buf;
    case V_BOOL: return v.n != 0 ? "TRUE" : "FALSE";
    case V_BLANK: return "";
    case V_ERR: *err = v.err; return NULL;
  }
  *err = GE_VALUE; return NULL;
}
static int utf8_len(const char *s) { int n = 0; for (; *s; s++) if (((gx_u8)*s & 0xC0) != 0x80) n++; return n; }
const char *utf8_adv(const char *s, int n) { while (n > 0 && *s) { s++; while (((gx_u8)*s & 0xC0) == 0x80) s++; n--; } return s; }
int ci_cmp(const char *a, const char *b) {
  for (;; a++, b++) { int x = (gx_u8)*a, y = (gx_u8)*b; if (x >= 'A' && x <= 'Z') x += 32; if (y >= 'A' && y <= 'Z') y += 32; if (x != y) return x < y ? -1 : 1; if (!x) return 0; }
}

int rank(gx_val v) { return v.t == V_NUM ? 0 : v.t == V_STR ? 1 : v.t == V_BOOL ? 2 : 0; }
gx_val compare(gx_ectx *e, int op, gx_val a, gx_val b) {
  int c;
  a = to_scalar(e, a); b = to_scalar(e, b);
  if (a.t == V_ERR) return a; if (b.t == V_ERR) return b;
  if (a.t == V_BLANK) { if (b.t == V_STR) a = v_str(e, ""); else if (b.t == V_BOOL) { a.t = V_BOOL; a.n = 0; } else a = v_num(0); }
  if (b.t == V_BLANK) { if (a.t == V_STR) b = v_str(e, ""); else if (a.t == V_BOOL) { b.t = V_BOOL; b.n = 0; } else b = v_num(0); }
  if (a.t == V_ERR) return a;
  if (rank(a) != rank(b)) c = rank(a) < rank(b) ? -1 : 1;
  else if (a.t == V_STR) c = ci_cmp(a.s, b.s);
  else c = a.n < b.n ? -1 : a.n > b.n ? 1 : 0;
  switch (op) { case T_EQ: return v_bool(c == 0); case T_NE: return v_bool(c != 0); case T_LT: return v_bool(c < 0); case T_LE: return v_bool(c <= 0); case T_GT: return v_bool(c > 0); default: return v_bool(c >= 0); }
}

typedef struct { double v; gx_u32 count, counta; gx_u8 err; int haserr; gx_u16 id; } Agg;     /* v: what function id gathers */
static void agg_num(Agg *a, double d) {
  switch (a->id) {
    case 3: if (!a->count || d < a->v) a->v = d; break;
    case 4: if (!a->count || d > a->v) a->v = d; break;
    case 5: case 6: break;
    case 26: a->v *= d; break;
    default: a->v += d;
  }
  a->count++;
}
static void agg_arg(gx_ectx *e, Agg *a, gx_val v) {
  if (v.t == V_RANGE) {
    gx_gcell *c, *end;
    if (v.sheet >= e->g->nsheets) { a->haserr = 1; a->err = GE_REF; return; }
    for (c = row_start(e, v.sheet, v.r1, &end); c < end && c->row <= v.r2; c++) {
      gx_val cv;
      if (c->col < v.c1 || c->col > v.c2) continue;
      cv = eval_cell(e, v.sheet, c->row, c->col);
      if (cv.t == V_ERR) { if (!a->haserr) { a->haserr = 1; a->err = cv.err; } continue; }
      if (cv.t != V_BLANK) a->counta++;
      if (cv.t == V_NUM) agg_num(a, cv.n);
    }
    return;
  }
  if (v.t == V_ERR) { if (!a->haserr) { a->haserr = 1; a->err = v.err; } return; }
  if (v.t != V_BLANK) a->counta++;
  if (v.t == V_NUM || v.t == V_BOOL) agg_num(a, v.n);
  else if (v.t == V_STR) { double d; gx_u8 er = 0; if (to_num(e, v, &d, &er)) agg_num(a, d); else if (!a->haserr) { a->haserr = 1; a->err = GE_VALUE; } }
}
static double round_half_away(double x, int digits) {
  double f = pow(10.0, (double)digits), y = x * f;
  char b[40];
  if (fabs(y) < 1e15) { sprintf(b, "%.15g", y); y = strtod(b, NULL); }   /* Excel-like: round on 15 significant digits */
  y = (y >= 0) ? floor(y + 0.5) : -floor(-y + 0.5);
  return y / f;
}

static gx_val call_func(gx_ectx *e, gx_u16 id, gx_val *a, int n) {
  double d, d2; gx_u8 er = 0; char b1[64], b2[64]; const char *s1, *s2;
  if (id == 52 || id == 53 || id == 92 || id == 93 || (id >= 142 && id <= 144)) e->dyn = 1;   /* RAND, TODAY, NOW, OFFSET, INDIRECT, TRANSPOSE */
  switch (id) {
    case 1: case 2: case 3: case 4: case 5: case 6: case 26: {
      Agg ag; int i; memset(&ag, 0, sizeof ag); ag.id = id; ag.v = id == 26;
      for (i = 0; i < n; i++) agg_arg(e, &ag, a[i]);
      if (ag.haserr && id != 5 && id != 6) return v_err(ag.err);
      switch (id) {
        case 1: return v_num(ag.v);
        case 2: return ag.count ? v_num(ag.v / ag.count) : v_err(GE_DIV0);
        case 3: case 4: case 26: return v_num(ag.count ? ag.v : 0);
        case 5: return v_num(ag.count);
        default: return v_num(ag.counta);
      }
    }
    case 7: { gx_val c = to_scalar(e, a[0]); if (c.t == V_ERR) return c; if (!to_num(e, c, &d, &er)) return v_err(er);
      if (d != 0) return a[1]; if (n > 2) return a[2]; return v_bool(0); }
    case 8: case 9: { int i, res = (id == 8); for (i = 0; i < n; i++) { gx_val c = to_scalar(e, a[i]); if (c.t == V_ERR) return c; if (!to_num(e, c, &d, &er)) return v_err(er); if (id == 8) res = res && d != 0; else res = res || d != 0; } return v_bool(res); }
    case 10: if (!to_num(e, a[0], &d, &er)) return v_err(er); return v_bool(d == 0);
    case 11: if (!to_num(e, a[0], &d, &er) || !to_num(e, a[1], &d2, &er)) return v_err(er); if (d2 > 300) return v_num(d); return v_num(round_half_away(d, d2 < -300 ? -300 : (int)d2));
    case 12: if (!to_num(e, a[0], &d, &er)) return v_err(er); return v_num(fabs(d));
    case 13: if (!to_num(e, a[0], &d, &er)) return v_err(er); return v_num(floor(d));
    case 14: if (!to_num(e, a[0], &d, &er) || !to_num(e, a[1], &d2, &er)) return v_err(er); if (d2 == 0) return v_err(GE_DIV0); return v_num(d - d2 * floor(d / d2));
    case 15: if (!to_num(e, a[0], &d, &er)) return v_err(er); if (d < 0) return v_err(GE_NUM); return v_num(sqrt(d));
    case 16: if (!to_num(e, a[0], &d, &er) || !to_num(e, a[1], &d2, &er)) return v_err(er); d = pow(d, d2); return isfinite(d) ? v_num(d) : v_err(GE_NUM);
    case 17: s1 = to_str(e, a[0], b1, sizeof b1, &er); if (!s1) return v_err(er); return v_num(utf8_len(s1));
    case 18: case 19: { gx_val r; char *p; s1 = to_str(e, a[0], b1, sizeof b1, &er); if (!s1) return v_err(er);
      r = v_str(e, s1); if (r.t == V_STR) for (p = (char *)r.s; *p; p++) { if (id == 18 && *p >= 'a' && *p <= 'z') *p -= 32; if (id == 19 && *p >= 'A' && *p <= 'Z') *p += 32; } return r; }
    case 20: case 21: { int cnt = 1, len; const char *st; gx_val r; char *tmp;
      s1 = to_str(e, a[0], b1, sizeof b1, &er); if (!s1) return v_err(er);
      if (n > 1) { if (!to_num(e, a[1], &d, &er)) return v_err(er); if (d < 0) return v_err(GE_VALUE); cnt = d > 32767 ? 32767 : (int)d; }
      len = utf8_len(s1); if (cnt > len) cnt = len;
      if (id == 20) { st = utf8_adv(s1, cnt); tmp = (char *)gx_alloc((gx_u32)(st - s1) + 1); if (!tmp) return v_err(GE_VALUE); memcpy(tmp, s1, (size_t)(st - s1)); }
      else { st = utf8_adv(s1, len - cnt); tmp = gx_strdup(st); if (!tmp) return v_err(GE_VALUE); }
      r = v_str(e, tmp); gx_free(tmp); return r; }
    case 22: { int start, cnt, len; const char *st, *en; char *tmp; gx_val r;
      s1 = to_str(e, a[0], b1, sizeof b1, &er); if (!s1) return v_err(er);
      if (!to_num(e, a[1], &d, &er) || !to_num(e, a[2], &d2, &er)) return v_err(er);
      if (d < 1 || d2 < 0) return v_err(GE_VALUE);
      start = d > 32767 ? 32767 : (int)d - 1; cnt = d2 > 32767 ? 32767 : (int)d2; len = utf8_len(s1); if (start > len) start = len; if (start + cnt > len) cnt = len - start;
      st = utf8_adv(s1, start); en = utf8_adv(st, cnt); tmp = (char *)gx_alloc((gx_u32)(en - st) + 1); if (!tmp) return v_err(GE_VALUE);
      memcpy(tmp, st, (size_t)(en - st)); r = v_str(e, tmp); gx_free(tmp); return r; }
    case 23: { gx_wbuf w; int i; gx_val r; gx_wb_init(&w);
      for (i = 0; i < n; i++) { char bb[64]; const char *s = to_str(e, a[i], bb, sizeof bb, &er); if (!s) { gx_wb_free(&w); return v_err(er); } gx_wb_bytes(&w, s, (gx_u32)strlen(s)); }
      gx_wb_u8(&w, 0); r = v_str(e, (const char *)w.p); gx_wb_free(&w); return r; }
    case 24: { const char *st; size_t len; char *tmp; gx_val r; s1 = to_str(e, a[0], b1, sizeof b1, &er); if (!s1) return v_err(er);
      st = s1; while (*st == ' ') st++; len = strlen(st); while (len && st[len - 1] == ' ') len--;
      tmp = (char *)gx_alloc((gx_u32)len + 1); if (!tmp) return v_err(GE_VALUE); memcpy(tmp, st, len);
      { size_t i, o = 0; for (i = 0; i < len; i++) { if (tmp[i] == ' ' && o && tmp[o - 1] == ' ') continue; tmp[o++] = tmp[i]; } tmp[o] = 0; }
      r = v_str(e, tmp); gx_free(tmp); return r; }
    case 25: if (!to_num(e, a[0], &d, &er)) return v_err(er); return v_num(d > 0 ? 1 : d < 0 ? -1 : 0);
    case 27: { gx_val c = to_scalar(e, a[0]); return v_bool(c.t == V_NUM); }
    case 28: { gx_val c = to_scalar(e, a[0]); return v_bool(c.t == V_BLANK); }
    case 29: { gx_val c = to_scalar(e, a[0]); return c.t == V_ERR ? a[1] : c; }
    case 32: return v_num(3.14159265358979323846);
    case 30: {
      gx_val key = to_scalar(e, a[0]), rng = a[1]; int approx = 1, ci; gx_u32 r, best = 0; int found = 0;
      if (key.t == V_ERR) return key;
      if (rng.t != V_RANGE) return v_err(GE_VALUE);
      if (!to_num(e, a[2], &d, &er)) return v_err(er);
      if (d < 1 || d > rng.c2 - rng.c1 + 1) return v_err(GE_REF);
      ci = (int)d;
      if (n > 3) { if (!to_num(e, a[3], &d2, &er)) return v_err(er); approx = d2 != 0; }
      for (r = rng.r1; r <= rng.r2; r++) {
        gx_val cv = cell_value(e, rng.sheet, r, rng.c1); gx_val cmpv;
        if (cv.t == V_BLANK) continue;
        if (cv.t == V_ERR) continue;
        cmpv = compare(e, T_EQ, cv, key);
        if (cmpv.t == V_BOOL && cmpv.n != 0) { best = r; found = 1; break; }
        if (approx) { gx_val lt = compare(e, T_LE, cv, key); if (lt.t == V_BOOL && lt.n != 0 && rank(cv) == rank(key)) { best = r; found = 1; } else if (lt.t == V_BOOL && lt.n == 0) break; }
      }
      if (!found) return v_err(GE_NA);
      return cell_value(e, rng.sheet, best, (gx_u16)(rng.c1 + ci - 1));
    }
  }
  (void)s2; (void)b2;
  if (id > 120) return gx_func_c(e, id, a, n);
  return gx_func_more(e, id, a, n);
}

#define EVAL_STACK 96
static gx_val run_on(gx_ectx *e, gx_u32 sheet, const gx_u8 *tok, gx_u32 n, gx_val *st) {
  int sp = 0; gx_rbuf r; gx_rb_init(&r, tok, n);
  while (!gx_rb_eof(&r)) {
    gx_u8 t = gx_rb_u8(&r); int cur_sheet = -1;
    if (r.err) return v_err(GE_VALUE);
    if (t == T_SHEET) { cur_sheet = gx_rb_u8(&r); t = gx_rb_u8(&r); }
    if (sp >= 90) return v_err(GE_VALUE);
    switch (t) {
      case T_NUM: st[sp++] = v_num(gx_rb_f64(&r)); break;
      case T_STR: { gx_val s; gx_u32 idx = gx_rb_vu(&r); memset(&s, 0, sizeof s); s.t = V_STR; s.s = gx_grid_str(e->g, idx); st[sp++] = s; break; }
      case T_BOOL: st[sp++] = v_bool(gx_rb_u8(&r)); break;
      case T_MISSING: st[sp++] = v_blank(); break;
      case T_NAME: { gx_val v; char nm[GX_NAME_LEN]; if (gx_rb_pstr(&r, nm, sizeof nm) || !gx_name_range(e->g, nm, &v)) v = v_err(GE_NAME); st[sp++] = v; break; }
      case T_ERR: st[sp++] = v_err(gx_rb_u8(&r)); break;
      case T_REF: case T_RANGE: {
        gx_val v; gx_u16 c1 = gx_rb_u16(&r); gx_u32 r1 = gx_rb_u16(&r); gx_u8 f; gx_u16 c2 = c1; gx_u32 r2 = r1;
        f = gx_rb_u8(&r); (void)f;
        if (t == T_RANGE) { c2 = gx_rb_u16(&r); r2 = gx_rb_u16(&r); gx_rb_u8(&r); }
        memset(&v, 0, sizeof v); v.t = V_RANGE; v.sheet = (gx_u8)(cur_sheet >= 0 ? cur_sheet : (int)sheet);
        v.c1 = c1 < c2 ? c1 : c2; v.c2 = c1 < c2 ? c2 : c1; v.r1 = r1 < r2 ? r1 : r2; v.r2 = r1 < r2 ? r2 : r1;
        st[sp++] = v; break; }
      case T_FUNC: case T_FUNCN: {
        gx_u16 id = 0; int argc; gx_val res; char nm[64];
        if (t == T_FUNC) id = gx_rb_u16(&r); else gx_rb_pstr(&r, nm, sizeof nm);
        argc = gx_rb_u8(&r); if (r.err || argc > sp) return v_err(GE_VALUE);
        if (t == T_FUNCN) res = v_err(GE_NAME); else if (argc < least_args(id)) res = v_err(GE_VALUE); else res = call_func(e, id, &st[sp - argc], argc);
        sp -= argc; st[sp++] = res; break; }
      case T_NEG: case T_POS: case T_PCT: {
        double d; gx_u8 er = 0; if (sp < 1) return v_err(GE_VALUE);
        if (!to_num(e, st[sp - 1], &d, &er)) st[sp - 1] = v_err(er);
        else st[sp - 1] = v_num(t == T_NEG ? -d : t == T_PCT ? d / 100.0 : d);
        break; }
      default:
        if (t >= T_ADD && t <= T_GE) {
          gx_val a, b, res; double x, y; gx_u8 er = 0;
          if (sp < 2) return v_err(GE_VALUE);
          a = st[sp - 2]; b = st[sp - 1]; sp -= 2;
          if (t >= T_EQ) res = compare(e, t, a, b);
          else if (t == T_CAT) {
            char b1[64], b2[64]; const char *s1 = to_str(e, a, b1, sizeof b1, &er), *s2; gx_wbuf w; 
            if (!s1) res = v_err(er);
            else { s2 = to_str(e, b, b2, sizeof b2, &er); if (!s2) res = v_err(er); else { gx_wb_init(&w); gx_wb_bytes(&w, s1, (gx_u32)strlen(s1)); gx_wb_bytes(&w, s2, (gx_u32)strlen(s2)); gx_wb_u8(&w, 0); res = v_str(e, (const char *)w.p); gx_wb_free(&w); } }
          } else if (!to_num(e, a, &x, &er) || !to_num(e, b, &y, &er)) res = v_err(er);
          else {
            double z = 0; int bad = 0;
            switch (t) { case T_ADD: z = x + y; break; case T_SUB: z = x - y; break; case T_MUL: z = x * y; break;
              case T_DIV: if (y == 0) { res = v_err(GE_DIV0); goto have; } z = x / y; break;
              default: z = pow(x, y); if (x == 0 && y <= 0) { res = v_err(y == 0 ? GE_NUM : GE_DIV0); goto have; } }
            bad = !isfinite(z); res = bad ? v_err(GE_NUM) : v_num(z);
          }
        have: st[sp++] = res;
        } else return v_err(GE_VALUE);
    }
  }
  if (sp != 1) return v_err(GE_VALUE);
  return st[0];
}
/* The value stack is on the heap: cell references recurse, and the whole 65816 stack is a few KB. */
static gx_val run_tokens(gx_ectx *e, gx_u32 sheet, const gx_u8 *tok, gx_u32 n) {
  gx_val **st = &e->st[e->depth - 1];
  if (!*st) *st = (gx_val *)gx_realloc(NULL, EVAL_STACK * (gx_u32)sizeof(gx_val));   /* not zeroed: written before read */
  if (!*st) return v_err(GE_VALUE);
  return run_on(e, sheet, tok, n, *st);
}

/* Cells are calculated after the cells they refer to, using a list on the heap instead of recursion: the 65816
 * stack holds only a few levels of the evaluator. vis: 0 waiting, 1 being
 * evaluated, 3 its references are being calculated, 2 done, 4 done and the value changed. */
typedef struct { gx_gcell *c; gx_u8 sheet, far; } Todo;     /* far: it reads another sheet, or a name */
typedef struct { gx_u16 r1, r2, c1, c2; gx_u8 sheet; } Blk;
typedef struct { Todo *v; gx_u32 n, cap; const Blk *blk, *end; gx_u8 far; } Work;   /* blk, far: see reach() */

static int todo(Work *w, gx_gcell *c, gx_u32 sheet) {
  if (w->n == w->cap) {
    gx_u32 nc = w->cap ? w->cap * 2 : 32; Todo *np = (Todo *)gx_realloc(w->v, nc * (gx_u32)sizeof(Todo));
    if (!np) return 0;
    w->v = np; w->cap = nc;
  }
  w->v[w->n].c = c; w->v[w->n].sheet = (gx_u8)sheet; w->n++; return 1;
}
/* add every formula in the rectangle that is still waiting */
static int need(gx_ectx *e, Work *w, gx_u32 sheet, gx_u32 r1, gx_u16 c1, gx_u32 r2, gx_u16 c2) {
  const gx_area *a = e->changed; gx_gcell *c, *end;
  if (sheet >= e->g->nsheets) return 1;
  if (r1 > r2) { gx_u32 t = r1; r1 = r2; r2 = t; }          /* A5:A1, as typed */
  if (c1 > c2) { gx_u16 t = c1; c1 = c2; c2 = t; }
  if (a && sheet == a->sheet && r1 <= a->r2 && r2 >= a->r1 && c1 <= a->c2 && c2 >= a->c1) e->hit = 1;
  if (e->moved && (r2 >= GX_MAX_ROWS - 1u || c2 >= GX_MAX_COLS - 1u)) e->hit = 1;   /* cut off at the sheet's edge */
  for (c = row_start(e, sheet, r1, &end); c < end && c->row <= r2; c++) {
    if (c->type != GC_FORMULA || c->col < c1 || c->col > c2) continue;
    if (c->vis == 0) { if (!todo(w, c, sheet)) return 0; }
    else if (c->vis == 4) e->hit = 1;
    else if (c->vis == 3) e->dyn = 1;              /* circular */
  }
  return 1;
}
int gx_name_range(const gx_grid *g, const char *name, gx_val *out) {
  const gx_name *n = gx_grid_name(g, name); gx_u32 s = 0; const gx_tbl *t;
  memset(out, 0, sizeof *out); out->t = V_RANGE;
  if (n) { out->sheet = n->sheet; out->r1 = n->r1; out->c1 = n->c1; out->r2 = n->r2; out->c2 = n->c2; return 1; }
  if (!(t = gx_grid_table_named(g, name, &s))) return 0;
  out->sheet = (gx_u8)s; out->c1 = t->c1; out->c2 = t->c2; out->r1 = GX_TB_DATA(t); out->r2 = t->r2 - ((t->flags & GX_TB_TOTAL) ? 1 : 0);
  if (out->r2 < out->r1) out->r2 = out->r1;
  return 1;
}
int gx_formula_uses(const gx_u8 *tok, gx_u32 n, gx_u16 id1, gx_u16 id2) {
  gx_rbuf r; gx_rb_init(&r, tok, n);
  while (!gx_rb_eof(&r) && !r.err) {
    gx_u8 t = gx_rb_u8(&r); gx_u32 skip = 0; gx_u16 id;
    switch (t) {
      case T_SHEET: skip = 1; break;
      case T_REF: skip = 5; break;
      case T_RANGE: skip = 10; break;
      case T_NUM: skip = 8; break;
      case T_STR: gx_rb_vu(&r); break;
      case T_BOOL: case T_ERR: skip = 1; break;
      case T_NAME: skip = gx_rb_u8(&r); break;
      case T_FUNCN: skip = gx_rb_u8(&r) + 1u; break;
      case T_FUNC: id = gx_rb_u16(&r); if (id == id1 || id == id2) return 1; skip = 1; break;
      default: break;
    }
    if (skip) gx_rb_take(&r, skip);
  }
  return 0;
}
/* The tokens are read in place: this runs for every formula after every edit, and gx_rb_u8 calls were most of its time. */
/* w->blk set: whether it reads one of those blocks, in e->hit. Otherwise need() for each reference. */
static int need_refs(gx_ectx *e, Work *w, gx_u32 own, const gx_u8 *tok, gx_u32 n) {
  static char name[256];
  const gx_u8 *p = tok, *q = tok + n;
  while (p < q) {
    gx_u8 t = *p++; unsigned sheet = (unsigned)own, k; gx_u16 c1, r1, c2, r2;
    if (t == T_SHEET) { if (q - p < 2) break; w->far = 1; sheet = *p++; t = *p++; }
    switch (t) {
      case T_REF:
        if (q - p < 5) return 1;
        c2 = c1 = U16(p); r2 = r1 = U16(p + 2); p += 5;
        goto rect;
      case T_RANGE:
        if (q - p < 10) return 1;
        c1 = U16(p); r1 = U16(p + 2); c2 = U16(p + 5); r2 = U16(p + 7); p += 10;
      rect:
        if (w->blk) {
          const Blk *b = w->blk, *end = w->end;
          if (r1 > r2) { k = r1; r1 = r2; r2 = k; }            /* A5:A1, as typed */
          if (c1 > c2) { k = c1; c1 = c2; c2 = k; }
          if (e->moved && (r2 >= GX_MAX_ROWS - 1u || c2 >= GX_MAX_COLS - 1u)) { e->hit = 1; return 0; }
          for (; b < end; b++) if (r1 <= b->r2 && r2 >= b->r1 && c1 <= b->c2 && c2 >= b->c1 && sheet == b->sheet) { e->hit = 1; return 0; }
        } else if (!need(e, w, sheet, r1, c1, r2, c2)) return 0;
        break;
      case T_NUM: p += 8; break;
      case T_STR: while (p < q && (*p & 0x80)) p++; p++; break;
      case T_ERR: if (e->moved) e->hit = 1; p++; break;            /* what it named may just have been deleted */
      case T_BOOL: p++; break;
      case T_NAME: case T_FUNCN:
        if (p >= q) return 1;
        k = *p++;
        if ((gx_u32)(q - p) < k || k >= sizeof name) return 1;
        memcpy(name, p, k); name[k] = 0; p += k;
        if (t == T_FUNCN) p++;
        else {
          gx_val v; w->far = 1;
          if (!gx_name_range(e->g, name, &v)) { e->hit |= e->moved; break; }
          sheet = v.sheet; r1 = (gx_u16)v.r1; c1 = v.c1; r2 = (gx_u16)v.r2; c2 = v.c2; goto rect;
        }
        break;
      case T_FUNC:
        if (q - p < 3) return 1;
        k = U16(p); p += 3;
        /* SUBTOTAL, AGGREGATE see hidden rows; SUMIF, COUNTIF, SUMPRODUCT and the like stop at the sheet's last used row */
        if (k == 135 || k == 136 || (k >= 40 && k <= 42) || (k >= 60 && k <= 63) || k == 151) e->hit = 1;
        if (k >= 87 && k <= 90) e->hit |= e->moved;                  /* ROW, COLUMN, ROWS, COLUMNS */
        break;
      default: break;
    }
  }
  return 1;
}
/* Of all formulas, leave waiting (vis 0) those that the changed block can reach, directly or through others. The rest are
 * done. This compares rectangles; the pass after it looks at each cell in them, which is slow, for the few that are left.
 * shortcut: with more than BLK_MAX blocks or ROUNDS passes (a long chain that runs upwards) all formulas wait. */
#define BLK_MAX 32
#define ROUNDS 4
static void reach(gx_ectx *e, Todo *list, const Todo *end) {
  const gx_area *a = e->changed; Todo *t; Work w; const Blk *next; int rounds = 0, sheet, near = 0; Blk *l, *first = (Blk *)gx_alloc((BLK_MAX + 1) * (gx_u32)sizeof(Blk)), *add = first;
  if (!first) return;
  memset(&w, 0, sizeof w);
  add->r1 = (gx_u16)a->r1; add->r2 = (gx_u16)a->r2; add->c1 = a->c1; add->c2 = a->c2; add->sheet = (gx_u8)a->sheet; add++;
  w.blk = first; w.end = add;
  for (t = list; t < end; t++) t->c->vis = 2;
  do {
    if (rounds++ == ROUNDS) goto all;
    next = w.end; sheet = -1;                          /* the next round compares only the blocks found in this one */
    for (t = list; t < end; t++) {
      gx_gcell *c = t->c;
      if (!c->vis) continue;
      if (t->sheet == a->sheet && c->row >= a->r1 && c->row <= a->r2 && c->col >= a->c1 && c->col <= a->c2) { c->vis = 0; continue; }
      if (t->sheet != sheet) { const Blk *b; for (sheet = t->sheet, near = 0, b = w.blk; b < w.end; b++) if (b->sheet == sheet) near = 1; }
      if (rounds > 1 && !near && !t->far) continue;    /* no new block on the only sheet it reads */
      e->hit = 0; w.far = 0;
      need_refs(e, &w, t->sheet, c->tok, c->ntok);
      t->far = w.far;
      if (!e->hit) continue;
      c->vis = 0; near = 1;
      l = add - 1;                                     /* a column of running totals, or a row of sums, is one block */
      if (l >= next && l->sheet == t->sheet) {
        if (l->c1 == l->c2 && l->c1 == c->col && l->r2 + 1u == c->row) { l->r2++; continue; }
        if (l->r1 == l->r2 && l->r1 == c->row && l->c2 + 1u == c->col) { l->c2++; continue; }
      }
      if (add == first + BLK_MAX) goto all;
      add->r1 = add->r2 = (gx_u16)c->row; add->c1 = add->c2 = c->col; add->sheet = t->sheet; add++;
      w.end = add;
    }
    w.blk = next;
  } while (w.blk < w.end);
  gx_free(first); return;
all:
  for (t = list; t < end; t++) t->c->vis = 0;
  gx_free(first);
}
static int eval_all(gx_grid *g, const gx_area *changed, int moved) {
  gx_ectx e; Work w; Todo *all, *end, *f; int rc = GX_OK; gx_u32 s, i, n = 0; memset(&e, 0, sizeof e); e.g = g; e.changed = changed; e.moved = (gx_u8)moved; memset(&w, 0, sizeof w);
  for (s = 0; s < g->nsheets; s++) { gx_gcell *c = g->sheets[s]->cells; for (i = g->sheets[s]->ncells; i; i--, c++) { c->vis = 0; if (c->type == GC_FORMULA) n++; } }
  end = all = (Todo *)gx_alloc((n + 1) * (gx_u32)sizeof(Todo));
  if (!all) goto nomem;
  for (s = 0; s < g->nsheets; s++) { gx_gcell *c = g->sheets[s]->cells; for (i = g->sheets[s]->ncells; i; i--, c++) if (c->type == GC_FORMULA) { end->c = c; end->sheet = (gx_u8)s; end++; } }
  if (changed) reach(&e, all, end);
  for (f = all; f < end; f++) {
    if (f->c->vis) continue;
    if (!todo(&w, f->c, f->sheet)) goto nomem;
    while (w.n) {
      Todo t = w.v[w.n - 1];
      if (t.c->vis == 0) {
        n = w.n; t.c->vis = 3; e.hit = 0;
        if (!need_refs(&e, &w, t.sheet, t.c->tok, t.c->ntok)) goto nomem;
        if (w.n != n) continue;                                  /* its references first */
      } else if (t.c->vis == 3) {
        e.hit = 0;                                               /* which of them changed is known now */
        if (e.changed && !need_refs(&e, &w, t.sheet, t.c->tok, t.c->ntok)) goto nomem;
      } else { w.n--; continue; }
      if (!e.changed || e.hit || (t.sheet == e.changed->sheet && t.c->row >= e.changed->r1 && t.c->row <= e.changed->r2 &&
                                  t.c->col >= e.changed->c1 && t.c->col <= e.changed->c2)) { t.c->vis = 0; eval_cell(&e, t.sheet, t.c->row, t.c->col); }
      else t.c->vis = 2;
      w.n--;
    }
  }
  goto done;
nomem:
  rc = GX_E_NOMEM;
done:
  for (i = 0; i < e.narena; i++) gx_free(e.arena[i]);
  for (i = 0; i < 18; i++) gx_free(e.st[i]);
  if (e.ix) for (i = 0; i < g->nsheets; i++) gx_free(e.ix[i].row);
  gx_free(e.ix);
  gx_free(e.arena); gx_free(w.v); gx_free(all);
  g->calc_ok = !rc && !e.dyn;
  if (!rc && e.dyn && changed) {                     /* only a full pass is right; after two, any value may differ from the screen */
    rc = eval_all(g, NULL, 0);
    for (s = 0; s < g->nsheets; s++) { gx_gcell *c = g->sheets[s]->cells; for (i = g->sheets[s]->ncells; i; i--, c++) if (c->type == GC_FORMULA) c->vis = 4; }
  }
  return rc;
}
int gx_formula_eval_all(gx_grid *g, const gx_area *changed) { return eval_all(g, changed, 0); }
int gx_formula_eval_moved(gx_grid *g, const gx_area *changed) { return eval_all(g, changed, changed != NULL); }
