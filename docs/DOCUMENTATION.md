# numx API Documentation

**Version 1.0** · Pure C11 · zero dependencies · one header: `include/numx.h`

This is the full reference for every public function. For the elevator pitch see
the [README](../README.md); for design rationale and internals see the
[PRD](PRD.md).

## Table of contents

1. [Getting started](#1-getting-started)
2. [Core concepts](#2-core-concepts)
3. [Construction](#3-construction)
4. [Output & conversion](#4-output--conversion)
5. [Arithmetic](#5-arithmetic)
6. [Comparison](#6-comparison)
7. [Rounding & parts](#7-rounding--parts)
8. [High precision math](#8-high-precision-math)
9. [Number theory & integer ops](#9-number-theory--integer-ops)
10. [Bitwise operations](#10-bitwise-operations)
11. [Introspection](#11-introspection)
12. [Precision context](#12-precision-context)
13. [Memory management](#13-memory-management)
14. [six_* overflow safe fixed integers](#14-six_-overflow-safe-fixed-integers)
15. [Format specifier reference](#15-format-specifier-reference)
16. [Parser grammar reference](#16-parser-grammar-reference)
17. [Error message catalog](#17-error-message-catalog)
18. [Gotchas & FAQ](#18-gotchas--faq)

## 1. Getting started

### Build the library

```sh
make            # builds libnumx.a and the demo
make test       # builds and runs the 489-assertion test suite
```

### Use it in your project

Either link the static library:

```sh
cc myprog.c libnumx.a -Iinclude -lm -o myprog
```

or just compile the sources straight in, there is no build system dependency:

```sh
cc myprog.c src/*.c -Iinclude -lm -o myprog
```

### Hello, numx

```c
#include "numx.h"
#include <stdio.h>

int main(void) {
    Num f = num_factorial(100);
    printf("100! = %s\n", num_str(f));
    num_free(f);
    return 0;
}
```

## 2. Core concepts

### The `Num` type

`Num` is an opaque pointer to an **immutable** heap value. Every operation
returns a *new* `Num`; arguments are never modified. There is no aliasing to
reason about and no operation order that can corrupt a value.

Internally a `Num` is one of four kinds:

| Kind | Holds | Created by (examples) |
|---|---|---|
| `NUM_INT` | arbitrary size integer | `num("42")`, `num_i(7)`, `num_factorial` |
| `NUM_RAT` | exact reduced fraction p/q, q > 1 | `num("1/3")`, `num_div(1, 3)` |
| `NUM_DEC` | decimal mantissa × 10^exp | `num("0.1")`, `num_sqrt`, `num_pi` |
| `NUM_ERR` | an error carrying a message | `num_div(x, zero)`, `num("junk")` |

You almost never need to care which kind you have, **every operation accepts
every kind** and promotes automatically.

### Promotion ("contagion") rules

| left \ right | INT | RAT | DEC | ERR |
|---|---|---|---|---|
| **INT** | INT¹ | RAT | DEC | ERR |
| **RAT** | RAT | RAT | DEC | ERR |
| **DEC** | DEC | DEC | DEC | ERR |
| **ERR** | ERR | ERR | ERR | ERR |

¹ `num_div(int, int)` yields an exact RAT when the division isn't exact.

* **INT and RAT arithmetic is always exact**, unlimited size, no rounding, ever.
* **DEC is contagious**: once a decimal enters an expression, the result is
  decimal, rounded half even to the current precision (like float contagion in
  Python).
* **ERR is maximally contagious**: any operation involving an error returns
  that error, so you can run a whole formula and check once at the end.
* **Auto demotion**: a RAT that reduces to denominator 1 becomes an INT
  (`num("6/3")` is the INT `2`).

### Errors are values

Nothing in numx ever crashes, calls `exit()`, or prints. Domain errors, parse
errors, division by zero, and even out of memory all return an error `Num`:

```c
Num r = num_div(x, num_i(0));      // no crash
if (num_is_err(r)) {
    printf("failed: %s\n", num_err_msg(r));   // "division by zero"
}
```

Passing `NULL` where a `Num` is expected is safe and produces an error Num.

### Precision

One global setting controls how many significant digits **inexact** operations
produce (DEC arithmetic and all the functions in §8):

```c
num_set_precision(200);    // default 50, range 1..100000
```

Exact (INT/RAT) math ignores precision entirely. Results are correctly rounded
half even; internal computation carries guard digits.

### Memory in one paragraph

Free every Num you create with `num_free(a, b, c, ...)` (up to 16 per call,
NULL safe). The one deliberate convenience: `num_str(x)` returns a string
*owned by x*, print it, compare it, but don't free it; it dies with `x`.
Strings from `num_str_dup` and `num_fmt` are yours to `free()`.

## 3. Construction

### `Num num(const char *s)`

The universal parser. Accepts integers, decimals, scientific notation,
fractions, hex/binary/octal, underscores, and surrounding whitespace.
See [§16](#16-parser-grammar-reference) for the exact grammar.

```c
num("42")          // INT 42
num("-17")         // INT -17
num("1_000_000")   // INT 1000000
num("0xFF")        // INT 255
num("0b1010")      // INT 10
num("0o755")       // INT 493
num("3.14")        // DEC 3.14 (exactly)
num("-.5")         // DEC -0.5
num("6.02e23")     // DEC 6.02 x 10^23
num("22/7")        // RAT 22/7
num("4/8")         // RAT 1/2 (auto reduced)
num("abc")         // ERR "parse error near 'abc'"
```

Never returns `NULL`. Bad input returns an error Num with position info.
Parsed decimals are kept **exact** at any length, rounding only happens when
you operate on them.

### `Num num_i(long long v)` / `Num num_u(unsigned long long v)`

Exact conversion from native integers. Full range supported, including
`INT64_MIN` and `UINT64_MAX`.

### `Num num_d(double v)`

Converts a double to the **exact decimal value of its bits**. This is honest
but surprising:

```c
num_d(0.5)   // 0.5           (0.5 is exact in binary)
num_d(0.1)   // 0.1000000000000000055511151231257827021181583404541015625
```

That long tail is what your `double` actually stores. If you mean a tenth,
write `num("0.1")`. NaN and infinity return error Nums.

### `Num num_frac(long long p, long long q)`

The fraction p/q, reduced, sign normalized. `q == 0` → error Num.

```c
num_frac(10, -4)   // -5/2
```

### `Num num_copy(Num x)`

Independent deep copy (works on errors too, the message is preserved).

### `Num num_zero(void)` / `Num num_one(void)`

Convenience constructors for the two most common constants.

## 4. Output & conversion

### `const char *num_str(Num x)`

Canonical string form. **Owned by `x`**, cached (second call is free), freed
automatically with `x`. Safe by construction in printf:

```c
printf("%s\n", num_str(x));      // never leaks
```

Canonical forms: INT `"-123"`, RAT `"-22/7"`, DEC positional
(`"0.5"`, `"123.45"`) when the exponent is moderate, scientific
(`"1.5e+40"`, `"-4.2e-8"`) otherwise. Errors render as `"error: <message>"`.
Returns `NULL` only on out of memory.

### `char *num_str_dup(Num x)`

Same text, but an independent `malloc`'d copy that outlives `x`.
Caller frees.

### `char *num_fmt(Num x, const char *spec)`

Formatted output, thousands separators, fixed decimals, scientific, hex,
binary, octal, SI suffixes. Returns a `malloc`'d string (caller frees).
Full spec table in [§15](#15-format-specifier-reference).

```c
num_fmt(x, ",.2f")   // "1,234,567.89"
num_fmt(x, "x")      // "beef"
num_fmt(x, "s")      // "1.5M"
```

### `bool num_to_i(Num x, long long *out)`

Writes the value into `*out` if, and only if, it is **exactly** representable
as a `long long` (integral value, in range). Returns `false` otherwise;
`*out` untouched on failure.

```c
long long v;
num_to_i(num("2.0"), &v)                   // true, v = 2
num_to_i(num("2.5"), &v)                   // false
num_to_i(num("9223372036854775808"), &v)   // false (one past INT64_MAX)
```

### `bool num_to_d(Num x, double *out)`

Nearest double approximation. Returns `false` if the value overflows to
infinity (e.g. `1e309`) or `x` is an error.

### `Num num_to_int_exact(Num x)`

Converts to INT if the value is mathematically integral (`42.000` → `42`),
error Num otherwise. Use `num_round`/`num_floor`/`num_trunc` when you *want*
rounding.

## 5. Arithmetic

All functions here take any kinds, promote per the table in §2, propagate
errors, and return a new Num.

| Function | Result |
|---|---|
| `num_add(a, b)` | a + b |
| `num_sub(a, b)` | a − b |
| `num_mul(a, b)` | a × b |
| `num_div(a, b)` | a ÷ b, **exact RAT** for INT/RAT inputs; DEC at precision otherwise; ÷0 → error |
| `num_idiv(a, b)` | floor(a ÷ b) as INT |
| `num_mod(a, b)` | a mod b, **sign follows the divisor** (Python style); satisfies `a == idiv(a,b)*b + mod(a,b)` |
| `num_neg(x)` | −x |
| `num_abs(x)` | \|x\| |
| `num_sqr(x)` | x² |
| `num_inv(x)` | 1/x (exact RAT for INT/RAT input) |
| `num_pow(b, e)` | see below |

### Division: the marquee behavior

```c
num_div(num_i(1), num_i(3))     // -> 1/3   exact rational
num_div(num_i(6), num_i(3))     // -> 2     exact integer
num_div(num("1.0"), num_i(3))   // -> 0.3333... (50 digits)
num_div(x, num_i(0))            // -> error "division by zero"
```

If you want a decimal answer from integer inputs, make either operand decimal
(`num("1.0")`) or convert the result.

### `num_pow(base, exp)` in detail

* **Integer exponent** (any kind whose value is integral):
  * INT/RAT base → exact result: `pow(2, 100)` → the full 31 digit integer;
    `pow(2, -3)` → `1/8`; `pow(-3, 3)` → `-27`.
  * DEC base → correctly rounded decimal power.
  * Exponent magnitude is capped at 2×10⁹ (`"exponent too large"` beyond , 
    the result wouldn't fit in memory anyway). `1^huge` and `(-1)^huge` are
    still answered exactly via parity.
* **Fractional exponent**: computed as `exp(e·ln b)` at precision.
  Negative base → error (`(-2)^0.5` isn't real).
* **Edge cases**: `0^0 = 1` (the useful convention), `0^positive = 0`,
  `0^negative` → error.

## 6. Comparison

Comparisons are **exact across kinds**, they compare true mathematical
values, never rounded intermediates:

```c
num_eq(num("0.5"), num("1/2"))          // true
num_gt(num("1/3"), num("0.3333333333")) // true, 1/3 really is bigger
```

| Function | Returns |
|---|---|
| `int num_cmp(a, b)` | −1, 0, +1, or **2** if either argument is an error/NULL |
| `num_eq / num_ne / num_lt / num_le / num_gt / num_ge` | `bool`; all return `false` when an error is involved (`num_ne` too, errors are incomparable, not unequal) |
| `num_is_zero(x)` / `num_is_neg(x)` / `num_is_pos(x)` | sign predicates (`false` for errors) |
| `int num_sign(x)` | −1, 0, +1 (0 for errors) |
| `num_min(a, b)` / `num_max(a, b)` | copy of the winner (error propagates) |

Always check `num_cmp` against the specific values −1/0/+1; a returned 2 means
"couldn't compare".

## 7. Rounding & parts

All return new Nums; INT inputs pass through unchanged (already integral).

| Function | Behavior | Example |
|---|---|---|
| `num_floor(x)` | toward −∞ → INT | `floor(-2.1)` → `-3` |
| `num_ceil(x)` | toward +∞ → INT | `ceil(2.1)` → `3` |
| `num_trunc(x)` | toward 0 → INT | `trunc(-2.9)` → `-2` |
| `num_round(x)` | nearest, **ties to even** → INT | `round(2.5)` → `2`, `round(3.5)` → `4` |
| `num_round_to(x, places)` | half even at a decimal position | see below |
| `num_int_part(x)` | same as trunc | |
| `num_frac_part(x)` | `x - trunc(x)`, keeps sign | `frac(-5.75)` → `-0.75` |

`num_round_to` accepts negative places to round left of the decimal point:

```c
num_round_to(num("2.675"), 2)    // 2.68
num_round_to(num("0.125"), 2)    // 0.12   (tie -> even digit)
num_round_to(num("1250"), -2)    // 1200   (tie -> even hundred)
num_round_to(num("22/7"), 4)     // 3.1429 (works on fractions)
```

Half even ("banker's rounding") is the IEEE 754 default and eliminates the
systematic upward drift of round half up over many operations.

## 8. High precision math

Every function here produces a DEC with `num_get_precision()` significant
digits (default 50), correctly rounded, computed internally with guard digits.
Angles are radians. Domain violations return error Nums.

| Function | Domain notes |
|---|---|
| `num_sqrt(x)` | x ≥ 0; exact 0 for 0 |
| `num_root(x, n)` | nth root; n < 0 → reciprocal root; odd n allows negative x; n = 0 → error |
| `num_exp(x)` | \|x\| < 10¹⁰ (beyond that the *exponent* of the result overflows) |
| `num_ln(x)` | x > 0 |
| `num_log10(x)` / `num_log2(x)` | x > 0 |
| `num_log(x, base)` | x > 0, base > 0, base ≠ 1 |
| `num_sin(x)` / `num_cos(x)` / `num_tan(x)` | any x up to ~10⁴⁰ (argument reduction uses π computed at extended precision) |
| `num_atan(x)` | any x |
| `num_asin(x)` / `num_acos(x)` | \|x\| ≤ 1 |
| `num_atan2(y, x)` | full quadrant handling; (0,0) → error |
| `num_pi()` | π at current precision (Machin formula, cached per precision) |
| `num_e()` | e at current precision (cached) |

```c
num_set_precision(100);
Num pi = num_pi();     // 100 correct digits
Num s  = num_sin(num_i(1000));   // large angle reduction handled correctly
```

Accuracy: verified in the test suite against published 40 digit constants and
identities (`sin²+cos²=1`, `ln(exp(x))=x`, `atan(1)·4=π`) at 48+ digits, and
`sqrt` at 2,000 digits.

## 9. Number theory & integer ops

These require **integral** arguments (INT, or a DEC/RAT whose value is a whole
number, e.g. `42.0`). Non integers produce a descriptive error Num.

| Function | Description |
|---|---|
| `num_gcd(a, b)` | greatest common divisor (always ≥ 0) |
| `num_lcm(a, b)` | least common multiple; `lcm(0, x) = 0` |
| `num_factorial(unsigned n)` | n!, `factorial(5000)` (16,326 digits) in ~5 ms |
| `num_binomial(unsigned n, unsigned k)` | C(n, k) exactly; 0 when k > n |
| `num_fib(unsigned n)` | Fibonacci by fast doubling, `fib(1,000,000)` is feasible |
| `num_isqrt(x)` | ⌊√x⌋ for x ≥ 0, exact integer square root at any size |
| `num_modpow(b, e, m)` | bᵉ mod m; e ≥ 0, m ≠ 0; result in [0, \|m\|) |
| `bool num_is_prime(x)` | trial division + Miller Rabin (20 fixed bases: deterministic below 3.3×10²⁴, error probability < 4⁻²⁰ beyond); `false` for errors/non integers |
| `num_next_prime(x)` | smallest prime > x |
| `num_rand_digits(int n)` | uniform random n digit integer (arc4random on macOS/BSD) |
| `num_rand_range(lo, hi)` | uniform integer in [lo, hi], unbiased (rejection sampling) |

```c
Num g = num("1e100");
Num p = num_next_prime(g);      // 10^100 + 267 in about a second
```

## 10. Bitwise operations

Integers only. Semantics match **Python**: negative numbers behave as
infinite precision two's complement, and right shift is arithmetic (floor).

| Function | Example |
|---|---|
| `num_and(a, b)` | `-12 & 10` → same answer C gives for in range values |
| `num_or(a, b)` | |
| `num_xor(a, b)` | |
| `num_shl(a, bits)` | `1 << 100` → 1267650600228229401496703205376 |
| `num_shr(a, bits)` | `-7 >> 1` → `-4` (floor, like Python; not truncation) |

The test suite cross checks all three logical ops against native C `int64_t`
results over positive and negative operands.

## 11. Introspection

| Function | Returns |
|---|---|
| `NumKind num_kind(x)` | `NUM_INT` / `NUM_RAT` / `NUM_DEC` / `NUM_ERR` |
| `num_is_int / num_is_rat / num_is_dec(x)` | exact kind test |
| `bool num_is_err(x)` | true for errors **and for NULL** |
| `bool num_is_integer(x)` | true if the *value* is a whole number, whatever the kind (`42.0` → true; `1/3` → false) |
| `const char *num_err_msg(x)` | the message, `""` if not an error, `"null argument"` for NULL |
| `long long num_digits(x)` | decimal digits of the integer part (`1e100` → 101; `22/7` → 1) |
| `num_numer(x)` / `num_denom(x)` | exact numerator/denominator as Nums: `22/7` → 22, 7; `0.75` → 3, 4; INT x → x, 1 |

## 12. Precision context

```c
void num_set_precision(int sig_digits);   // clamped to 1..100000
int  num_get_precision(void);             // default 50
```

Applies to all *inexact* operations at the moment they execute. Exact INT/RAT
math is unaffected. π, e, and ln 10 are cached and transparently recomputed
when you raise precision.

**Note:** the setting is a process wide global, set it once at startup in
multithreaded programs (per context API is on the v2 roadmap).

## 13. Memory management

```c
num_free(a);                  // frees one
num_free(a, b, c, d);         // frees up to 16 per call
num_free(NULL);               // safe to do
```

Rules:

1. **Every constructor and every operation returns a Num you own.** Free it.
2. Operations never free or modify their arguments, you can reuse inputs
   freely, including passing the same Num twice (`num_mul(x, x)`).
3. `num_str(x)` is owned by `x`. `num_str_dup` / `num_fmt` results are owned
   by you.
4. Freeing a Num does not affect copies made from it.

The out of memory error Num is a static singleton, so even allocation failure
follows the same "errors are values" contract, and `num_free` knows not to
free it.

The whole test suite runs clean under AddressSanitizer and macOS `leaks`
(0 bytes leaked).

## 14. six_* overflow safe fixed integers

For hot paths where a heap allocated Num is overkill but C's silent overflow
(undefined behavior on signed types!) is unacceptable.

### Checked, returns `false` on overflow, `*out` untouched

```c
bool six_add(int64_t a, int64_t b, int64_t *out);
bool six_sub(int64_t a, int64_t b, int64_t *out);
bool six_mul(int64_t a, int64_t b, int64_t *out);
bool six_div(int64_t a, int64_t b, int64_t *out);  // catches /0 AND INT64_MIN / -1
bool six_cast_from_d(double v, int64_t *out);      // rejects NaN, inf, out of range
```

### Saturating, clamps to `INT64_MIN` / `INT64_MAX`

```c
int64_t six_add_sat(int64_t a, int64_t b);
int64_t six_sub_sat(int64_t a, int64_t b);
int64_t six_mul_sat(int64_t a, int64_t b);
int64_t six_neg_sat(int64_t a);    // six_neg_sat(INT64_MIN) == INT64_MAX
int64_t six_abs_sat(int64_t a);
```

`INT64_MIN / -1` and `-INT64_MIN` are the two overflows almost every C
codebase forgets; both are handled.

## 15. Format specifier reference

`num_fmt(x, spec)`, spec is `[,][.N][conversion]`:

| Spec | Meaning | `num("1234567.891")` gives |
|---|---|---|
| `""` | canonical (same as `num_str`) | `1234567.891` |
| `".2f"` | fixed, 2 decimal places, half even | `1234567.89` |
| `",.2f"` | fixed + thousands separators | `1,234,567.89` |
| `".0f"` | rounded to whole | `1234568` |
| `".5e"` | scientific, 5 digits after the point | `1.23457e+6` |
| `"d"` | integer digits (value must be integral) |, |
| `",d"` | grouped integer | `-123,456,789` |
| `"x"` / `"X"` | lowercase / uppercase hex (integers) | `beef` / `BEEF` |
| `"o"` / `"b"` | octal / binary (integers) | |
| `"s"` | SI suffix, 4 significant figures | `1.235M` |

Notes: no `0x`/`0b` prefixes are added (add your own); negative numbers get a
leading `-` in every base; `"d"`/`"x"`/... on a non integral value returns the
string `"error: not an integer"` rather than failing silently; error Nums
format as their message under every spec.

## 16. Parser grammar reference

```
input      := ws sign? body ws
sign       := '+' | '-'
body       := radix | rational | decimal
radix      := '0x' hexdigits | '0b' bindigits | '0o' octdigits
rational   := digits '/' sign? digits              (integers only)
decimal    := digits? ('.' digits)? exponent?      (at least one digit)
exponent   := ('e'|'E') sign? digits
digits     := [0-9_]+                              (underscores ignored)
```

* Underscores may appear anywhere between digits: `1_000_000`, `0xDEAD_BEEF`.
* Radix forms and rationals cannot carry decimal points or exponents.
* Exponents are limited to ±10¹⁵ (`"exponent too large"` beyond).
* Anything unrecognized → `"parse error near '<offending text>'"`.

## 17. Error message catalog

| Message | Produced by |
|---|---|
| `division by zero` | `num_div`, `num_mod`, `num_idiv`, `num_inv`, `num_frac(p,0)`, `num("1/0")` |
| `parse error near '...'` | `num()` on malformed input |
| `exponent too large` | parser (>1e15), `num_pow` (>2e9) |
| `square root of a negative number` | `num_sqrt` |
| `isqrt of a non-integer` / `isqrt of a negative number` | `num_isqrt` |
| `log of a non-positive number` | `num_ln`, `num_log10`, `num_log2`, `num_log` |
| `log base 1` | `num_log` |
| `exp argument too large` | `num_exp`, fractional `num_pow` |
| `trig argument too large` | `num_sin/cos/tan` beyond ~10⁴⁰ |
| `asin domain: |x| must be <= 1` (and acos) | `num_asin`, `num_acos` |
| `atan2(0, 0) is undefined` | `num_atan2` |
| `zero to a negative power` | `num_pow` |
| `negative base with a fractional exponent` | `num_pow` |
| `even root of a negative number` / `zeroth root` | `num_root` |
| `not an integral value` | `num_to_int_exact` |
| `<op> requires an integer` | number theory/bitwise ops on non integers |
| `modpow with zero modulus` / `modpow with negative exponent` | `num_modpow` |
| `rand_range: lo > hi` | `num_rand_range` |
| `cannot convert NaN` / `cannot convert infinity` | `num_d` |
| `null argument` | any function handed NULL |
| `decimal exponent overflow` | DEC exponent beyond ±10¹⁷ |
| `out of memory` | any allocation failure (static singleton) |

Compare messages with `num_err_msg()`; don't parse the `"error: "` prefix that
`num_str` adds for display.

## 18. Gotchas & FAQ

**Why does `num_d(0.1)` have 55 digits?**
Because your double really stores that value. `num("0.1")` is what you want , 
the parser is exact in decimal.

**Why did my integer division return a fraction?**
`num_div(int, int)` is exact by design. Use `num_idiv` for floor division, or
make an operand decimal for a rounded decimal quotient.

**How do I get 1/3 as a decimal?**
`num_div(num("1.0"), num_i(3))`, the DEC operand makes the result decimal.
Or convert after: any RAT prints exactly via `num_fmt(x, ".20f")`.

**Is `num_str` returning scientific notation when I don't want it?**
Use `num_fmt(x, ".Nf")` to force positional with N decimals.

**Can I use it from multiple threads?**
Yes for independent values, with one caveat: `num_set_precision` and the
π/e caches are process global. Set precision once at startup and you're fine.

**How fast is it?**
10,000 digit multiply ~1 ms, factorial(5000) ~5 ms, 50 digit exp/sin
~0.05 to 0.16 ms, 1,000 digit π < 1 ms (Apple Silicon, `-O2`). For
million digit work you want GMP's FFT multiplication; for everything else
this is plenty.

**What's not included (yet)?**
Complex numbers, interval arithmetic, per thread precision contexts,
serialization, all listed as v2 ideas in the [PRD](PRD.md).
