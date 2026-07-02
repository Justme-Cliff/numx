/* internals shared between the .c files. nothing here is public. */
#ifndef NX_INTERNAL_H
#define NX_INTERNAL_H

#include "../include/numx.h"
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* bignum: little-endian limbs in base 1e9, separate sign */

#define NX_BASE 1000000000u
#define NX_LIMB_DIGITS 9

typedef struct {
    uint32_t *limb;
    int32_t   len;   /* 0 means the value is 0 */
    int32_t   cap;
    int8_t    sign;  /* -1/0/+1, 0 iff len == 0 */
} BI;

#define NX_OK      0
#define NX_ENOMEM  1
#define NX_EDIV    2

void nx_bi_init(BI *x);
void nx_bi_clear(BI *x);
int  nx_bi_reserve(BI *x, int32_t limbs);
void nx_bi_norm(BI *x);
int  nx_bi_set_u64(BI *x, uint64_t v);
int  nx_bi_set_i64(BI *x, int64_t v);
int  nx_bi_copy(BI *dst, const BI *src);
void nx_bi_swap(BI *a, BI *b);
bool nx_bi_is_zero(const BI *x);
bool nx_bi_is_one(const BI *x);
bool nx_bi_fits_u64(const BI *x, uint64_t *out);

int nx_bi_cmp_mag(const BI *a, const BI *b);
int nx_bi_cmp(const BI *a, const BI *b);

/* result may alias the inputs */
int nx_bi_add(BI *r, const BI *a, const BI *b);
int nx_bi_sub(BI *r, const BI *a, const BI *b);
int nx_bi_mul(BI *r, const BI *a, const BI *b);
int nx_bi_sqr(BI *r, const BI *a);

/* q = trunc(a/b), rem takes a's sign. either output can be NULL,
 * but don't alias them with each other or the inputs */
int nx_bi_divmod(BI *q, BI *rem, const BI *a, const BI *b);

/* in-place helpers, operand < NX_BASE. divmod_small returns the remainder */
int  nx_bi_mul_small(BI *x, uint32_t m);
int  nx_bi_add_small(BI *x, uint32_t m);
uint32_t nx_bi_divmod_small(BI *x, uint32_t d);

int nx_bi_mul_pow10(BI *x, int64_t k);
int nx_bi_div_pow10(BI *x, int64_t k);  /* truncating */

int64_t nx_bi_digits(const BI *x);
bool    nx_bi_div10_exact_possible(const BI *x, int64_t k);

char *nx_bi_mag_str(const BI *x);  /* malloc'd, unsigned */
int nx_bi_from_digits(BI *x, const char *digits, size_t n);

int nx_bi_isqrt(BI *r, const BI *n);
int nx_bi_gcd(BI *r, const BI *a, const BI *b);
double nx_bi_to_double(const BI *x);  /* rough, can be inf */

/* the Num itself */

struct NumRep {
    NumKind  kind;
    BI       a;    /* INT value / RAT numerator / DEC mantissa */
    BI       b;    /* RAT denominator */
    int64_t  exp;  /* DEC: value = a * 10^exp */
    char    *cache;      /* num_str result */
    const char *err;
    bool     err_owned;
    bool     is_static;  /* the OOM singleton, never freed */
};

extern struct NumRep nx_oom_rep;
#define NX_OOM (&nx_oom_rep)

Num  nx_new(NumKind k);
Num  nx_err(const char *static_msg);
Num  nx_errf(const char *fmt, ...);
void nx_drop_cache(Num x);

/* these three take ownership of the BIs handed in */
Num nx_int_from_bi(BI *moved);
Num nx_rat_from_bi(BI *p, BI *q);  /* reduces, collapses q==1 to INT */
Num nx_dec_from_bi(BI *mant, int64_t exp, bool round_to_prec);

Num nx_to_dec(Num x);

int nx_dec_round_bi(BI *mant, int64_t *exp, int64_t digits);
void nx_dec_strip(BI *mant, int64_t *exp);

extern int nx_precision;
#define NX_GUARD 10

Num nx_propagate(Num a, Num b);  /* NULL means both args are usable */

Num nx_pi_prec(int prec);
Num nx_ln_dec(Num x, int prec);
Num nx_exp_dec(Num x, int prec);

#endif
