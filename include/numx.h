/* numx.h - one number type for C: big ints, exact fractions, arbitrary
 * precision decimals. plain C11, no dependencies. docs live in
 * docs/DOCUMENTATION.md, this header just lists what exists. */
#ifndef NUMX_H
#define NUMX_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct NumRep *Num;  /* opaque, immutable */

typedef enum {
    NUM_ERR = 0,
    NUM_INT = 1,
    NUM_RAT = 2,  /* reduced p/q, q > 1 */
    NUM_DEC = 3   /* mantissa * 10^exp */
} NumKind;

/* constructors. num() parses pretty much anything: "42", "1_000_000",
 * "0xFF", "3.14", "6.02e23", "22/7"... bad input gives an error Num,
 * never NULL, never a crash. */
Num num(const char *s);
Num num_i(long long v);
Num num_u(unsigned long long v);
Num num_d(double v);  /* exact bits of the double - you probably want num("0.1") */
Num num_frac(long long p, long long q);
Num num_copy(Num x);
Num num_zero(void);
Num num_one(void);

/* num_str's result is cached inside x and freed with it, so printf away.
 * num_str_dup and num_fmt give you a malloc'd string you free yourself. */
const char *num_str(Num x);
char *num_str_dup(Num x);
char *num_fmt(Num x, const char *spec);  /* ".2f" ",d" ".5e" "x" "b" "o" "s" */
bool num_to_i(Num x, long long *out);    /* only if exactly representable */
bool num_to_d(Num x, double *out);
Num  num_to_int_exact(Num x);

/* arithmetic. any kinds mix, errors flow through.
 * int/int division gives an exact fraction when it doesn't divide. */
Num num_add(Num a, Num b);
Num num_sub(Num a, Num b);
Num num_mul(Num a, Num b);
Num num_div(Num a, Num b);
Num num_idiv(Num a, Num b);  /* floor */
Num num_mod(Num a, Num b);   /* sign follows divisor, python style */
Num num_neg(Num x);
Num num_abs(Num x);
Num num_sqr(Num x);
Num num_inv(Num x);
Num num_pow(Num base, Num exp);

/* comparisons are exact across kinds: 0.5 == 1/2 */
int  num_cmp(Num a, Num b);  /* -1/0/+1, or 2 when an error is involved */
bool num_eq(Num a, Num b);
bool num_ne(Num a, Num b);
bool num_lt(Num a, Num b);
bool num_le(Num a, Num b);
bool num_gt(Num a, Num b);
bool num_ge(Num a, Num b);
bool num_is_zero(Num x);
bool num_is_neg(Num x);
bool num_is_pos(Num x);
int  num_sign(Num x);
Num  num_min(Num a, Num b);
Num  num_max(Num a, Num b);

/* rounding is half-even everywhere */
Num num_floor(Num x);
Num num_ceil(Num x);
Num num_round(Num x);
Num num_trunc(Num x);
Num num_round_to(Num x, int places);  /* negative places round to tens etc */
Num num_int_part(Num x);
Num num_frac_part(Num x);

/* the math library, at whatever precision is set (default 50 digits).
 * angles in radians. domain errors come back as error Nums. */
Num num_sqrt(Num x);
Num num_root(Num x, int n);
Num num_exp(Num x);
Num num_ln(Num x);
Num num_log10(Num x);
Num num_log2(Num x);
Num num_log(Num x, Num base);
Num num_sin(Num x);
Num num_cos(Num x);
Num num_tan(Num x);
Num num_atan(Num x);
Num num_asin(Num x);
Num num_acos(Num x);
Num num_atan2(Num y, Num x);
Num num_pi(void);
Num num_e(void);

/* number theory - arguments must be whole numbers */
Num num_gcd(Num a, Num b);
Num num_lcm(Num a, Num b);
Num num_factorial(unsigned n);
Num num_binomial(unsigned n, unsigned k);
Num num_fib(unsigned n);
Num num_isqrt(Num x);
Num num_modpow(Num base, Num exp, Num mod);
bool num_is_prime(Num x);
Num num_next_prime(Num x);
Num num_rand_digits(int ndigits);
Num num_rand_range(Num lo, Num hi);

/* bitwise, python semantics for negatives */
Num num_and(Num a, Num b);
Num num_or(Num a, Num b);
Num num_xor(Num a, Num b);
Num num_shl(Num a, unsigned bits);
Num num_shr(Num a, unsigned bits);

NumKind     num_kind(Num x);
bool        num_is_int(Num x);
bool        num_is_rat(Num x);
bool        num_is_dec(Num x);
bool        num_is_err(Num x);
bool        num_is_integer(Num x);  /* whole-number value, any kind */
const char *num_err_msg(Num x);
long long   num_digits(Num x);
Num         num_numer(Num x);
Num         num_denom(Num x);

void num_set_precision(int sig_digits);  /* 1..100000 */
int  num_get_precision(void);

/* num_free(a, b, c) frees up to 16 at once, NULLs are fine */
void nx_free_list(int n, ...);
#define NX_NARG_(_1,_2,_3,_4,_5,_6,_7,_8,_9,_10,_11,_12,_13,_14,_15,_16,N,...) N
#define NX_NARG(...) NX_NARG_(__VA_ARGS__,16,15,14,13,12,11,10,9,8,7,6,5,4,3,2,1,0)
#define num_free(...) nx_free_list(NX_NARG(__VA_ARGS__), __VA_ARGS__)

/* six_*: overflow-safe int64 helpers. checked ones return false on
 * overflow and leave *out alone, _sat ones clamp. */
bool six_add(int64_t a, int64_t b, int64_t *out);
bool six_sub(int64_t a, int64_t b, int64_t *out);
bool six_mul(int64_t a, int64_t b, int64_t *out);
bool six_div(int64_t a, int64_t b, int64_t *out);  /* /0 and MIN/-1 too */
bool six_cast_from_d(double v, int64_t *out);

int64_t six_add_sat(int64_t a, int64_t b);
int64_t six_sub_sat(int64_t a, int64_t b);
int64_t six_mul_sat(int64_t a, int64_t b);
int64_t six_neg_sat(int64_t a);
int64_t six_abs_sat(int64_t a);

#ifdef __cplusplus
}
#endif

#endif
