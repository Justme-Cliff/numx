# numx Product Requirements Document

**One number type for C that never overflows, never silently loses precision, and never crashes your program.**

| | |
|---|---|
| Project | numx (`numx.h` / `libnumx`) |
| Language | Pure C11, zero dependencies (only libc) |
| Status | v1.0 |
| Author | Cliff |
| Date | 2026-07-01 |

## 1. The Problem

C's built in numeric types are 50 years old and they show it. Every C programmer eventually hits every one of these walls:

### 1.1 Integers silently overflow
```c
int x = 2147483647;
x = x + 1;              // -2147483648. No error. No warning at runtime.
```
`long long` tops out at ~9.2 × 10^18. Want `factorial(25)`? Too bad, it's 1.55 × 10^25.
Signed overflow isn't even wraparound, it's **undefined behavior**: the compiler is
allowed to do literally anything.

### 1.2 `double` can't go past 64 bits, and lies constantly
```c
double d = 0.1 + 0.2;   // 0.30000000000000004
double big = 1e308 * 10; // inf
double money = 0.10 + 0.20; // wrong answer for CURRENCY. In 2026.
```
* Only ~15 to 17 significant decimal digits.
* Max value ~1.8 × 10^308, then it's `inf` forever.
* Binary floating point cannot represent 0.1 exactly. Ever.

### 1.3 There is no exact fraction type
`1.0/3.0` immediately becomes `0.3333333333333333`. Multiply it back by 3 and you get
`0.9999999999999999`. Mathematics has had exact rationals for 2,500 years; C has none.

### 1.4 Every type is a different API
`int`, `long`, `float`, `double`, `long double`, `intmax_t`, `size_t`... each with its
own printf format, its own conversion traps, its own overflow rules. Mixing them is a
minefield (`-1 < 1u` is **false** in C).

### 1.5 Errors are invisible
Divide by zero: crash (integers) or silent `inf`/`nan` (floats). Parse errors from
`atoi`: silently returns 0. Overflow: undefined behavior. There is no way to *ask a
number what went wrong*.

### 1.6 The math library is stuck at double precision
`sqrt`, `exp`, `log`, `sin`, all capped at ~16 digits. Want 100 digits of π or
`exp(2)` to 50 places? You need an external library like GMP/MPFR, which is a heavy
dependency with a hostile API.

## 2. The Vision

**One type. One syntax. Every kind of number. No limits. No surprises.**

```c
#include "numx.h"

Num a = num("123456789012345678901234567890");   // way past long long
Num b = num("0.1");                                // exact decimal, no 0.30000000004
Num c = num("1/3");                                // a real fraction
Num d = num_add(a, b);                             // types mix automatically
Num e = num_mul(c, num_i(3));                      // exactly 1, not 0.999...
Num f = num_factorial(1000);                       // 2,568 digits, no problem
Num g = num_sqrt(num_i(2));                        // 1.4142135623730950488... (50 digits)

printf("%s\n", num_str(d));
num_free(a, b, c, d, e, f, g);                     // one call frees them all
```

Everything is a `Num`. `num_add` works on any combination. Integers are unlimited.
Decimals are exact. Fractions stay exact. Errors are values you can check, never
crashes. The API reads like Python but it's pure, portable, zero dependency C.

## 3. Goals & Non Goals

### Goals
1. **Unlimited integers**, size bounded only by memory.
2. **Arbitrary precision decimals**, user settable precision (default 50 significant
   digits), *decimal* base so `0.1` is exactly `0.1`.
3. **Exact rationals**, `1/3` is `1/3`, automatically reduced, automatically
   collapsing to an integer when the denominator becomes 1.
4. **Automatic type promotion**, int ÷ int gives an exact fraction; anything mixed
   with a decimal becomes a decimal. The user never converts manually.
5. **Full math function suite at arbitrary precision**, sqrt, nth root, pow, exp, ln,
   log10, log2, sin, cos, tan, atan, asin, acos, π, e, all to the configured precision.
6. **Number theory toolkit**, gcd, lcm, factorial, binomial, fibonacci, modular
   exponentiation, Miller Rabin primality, next prime, integer sqrt, random big numbers.
7. **Errors as values**, nothing ever crashes or exits; failed operations return an
   error `Num` carrying a human readable message, and errors propagate through
   subsequent operations (like NaN, but explicit and informative).
8. **Overflow safe fixed size integers**, a bonus module (`six_*`) of checked and
   saturating 64 bit operations for when you want raw speed but not undefined behavior.
9. **Great ergonomics**, one header, consistent `num_` prefix, variadic `num_free`,
   cached `num_str` so `printf("%s", num_str(x))` never leaks, rich parser
   (`"1_000_000"`, `"0xFF"`, `"0b1010"`, `"6.02e23"`, `"-3/7"`).
10. **Zero dependencies, portable**, C11 + libc only. Builds with `cc *.c`. No GMP,
    no configure scripts.

### Non Goals (v1)
* Beating GMP on raw speed for million digit numbers. numx uses schoolbook + Karatsuba
  multiplication, excellent up to tens of thousands of digits, which covers 99.9% of
  real use. (Design leaves room for FFT multiplication later.)
* Complex numbers, matrices, symbolic algebra (candidates for v2).
* Thread safety of the *global precision setting* (each op is otherwise pure; a
  per context API can come in v2).
* Operator overloading, impossible in C; the function API is the interface.

## 4. Users & Use Cases

| User | Use case |
|---|---|
| Student / learner | Do math homework scale computation (huge factorials, exact fractions) without fighting the language |
| Fintech / billing code | Exact decimal money math, no binary float rounding bugs |
| Scientist / engineer | 50 to 1000 digit constants, high precision evaluation, checking double precision results |
| Crypto / CTF tinkerer | modpow, primality tests, big random numbers, base conversion |
| Systems programmer | `six_*` checked arithmetic to kill integer overflow CVEs |

## 5. The `Num` Type, Semantics Specification

### 5.1 Internal kinds (invisible to the user unless asked)

| Kind | Represents | Example sources |
|---|---|---|
| `NUM_INT` | Arbitrary size integer | `num("123")`, `num_i(42)`, factorial |
| `NUM_RAT` | Exact fraction p/q, reduced, q > 1 | `num("1/3")`, `num_div(1,3)` |
| `NUM_DEC` | Decimal: mantissa × 10^exp | `num("0.1")`, `num_sqrt`, `num_d(3.14)` |
| `NUM_ERR` | An error with a message | `num_div(x, num_i(0))`, `num("abc")` |

The user can query the kind (`num_kind`, `num_is_int`, `num_is_err`, ...) but never
needs to: all operations accept all kinds.

### 5.2 Promotion rules (the "contagion" table)

| left \ right | INT | RAT | DEC | ERR |
|---|---|---|---|---|
| **INT** | INT (÷ may give RAT) | RAT | DEC | ERR |
| **RAT** | RAT | RAT | DEC | ERR |
| **DEC** | DEC | DEC | DEC | ERR |
| **ERR** | ERR | ERR | ERR | ERR |

* **Exactness is preserved as long as possible.** INT and RAT operations are always
  exact, unlimited, and never round.
* **DEC is "contagious"**: once a decimal enters an expression the result is decimal,
  rounded to the current precision (like float contagion in Python/Scheme).
* **ERR is maximally contagious**: any operation on an error returns that error
  (first error wins), so you can write a whole formula and check once at the end.
* **Auto demotion:** a RAT whose denominator reduces to 1 becomes an INT; a DEC with
  no fractional part stays DEC (explicit `num_to_int_exact` converts).

### 5.3 Division, the marquee behavior
```c
num_div(num_i(1), num_i(3))    // → 1/3        (exact rational!)
num_div(num_i(6), num_i(3))    // → 2          (exact int)
num_div(num("1.0"), num_i(3))  // → 0.33333... (decimal, 50 digits)
num_div(x, num_i(0))           // → error "division by zero"
```
Also provided: `num_idiv` (floor division), `num_mod` (sign follows divisor, like
Python), `num_divmod` semantics via both.

### 5.4 Precision model
* Global context: `num_set_precision(int sig_digits)`, default **50**, max 100,000.
* Applies only to **inexact** operations (decimal arithmetic, transcendental
  functions). Integer/rational math is always exact regardless.
* Rounding mode: round half even (banker's rounding), the IEEE 754 / decimal
  standard default. Internal computations carry guard digits so results are correctly
  rounded to the requested precision for all practical inputs.
* `num_get_precision()` reads it back.

### 5.5 Error model
* `Num` returned by any failing operation has kind `NUM_ERR`.
* `bool num_is_err(Num)` checks; `const char *num_err_msg(Num)` explains
  (`"division by zero"`, `"parse error at 'abc'"`, `"log of non-positive number"`,
  `"out of memory"`...).
* Errors propagate: `num_add(err, anything)` → copy of `err`.
* **The library never calls `exit()`, never crashes on any input, and never prints
  to stderr on its own.** Even out of memory returns an error Num (a static one, so
  it needs no allocation).
* Passing `NULL` as a Num is safe and yields an error Num.

### 5.6 Memory model
* `Num` is an opaque pointer to an immutable heap value. Every operation returns a
  **new** Num; arguments are never modified (value semantics, no aliasing bugs).
* `num_free(a, b, c, ...)`, variadic macro, frees up to 16 per call, NULL safe.
* `num_str(x)` returns a string **owned by x** (cached inside it, freed with it) , 
  so `printf("%s", num_str(x))` is leak free by construction. Want an independent
  copy? `num_str_dup(x)` returns a `malloc`'d string you free yourself.

## 6. Full API Surface

All functions take/return `Num` unless noted. Everything lives in **`numx.h`**.

### 6.1 Construction
| Function | Description |
|---|---|
| `num(const char *s)` | Universal parser, see grammar below |
| `num_i(long long)` / `num_u(unsigned long long)` | From native integers |
| `num_d(double)` | From double (exact decimal expansion of the double's value, flagged: prefer `num("0.1")` over `num_d(0.1)`) |
| `num_frac(long long p, long long q)` | Fraction p/q |
| `num_copy(x)` | Independent deep copy |
| `num_zero()` / `num_one()` | Convenience constants |

**Parser grammar** accepted by `num()`:
`"42"`, `"-17"`, `"+9"`, `"1_000_000"` (underscore separators), `"0xDEADBEEF"`,
`"0b101011"`, `"0o755"`, `"3.14159"`, `"-.5"`, `"6.02e23"`, `"1.6e-19"`, `"3/7"`,
`"-22/7"`, leading/trailing whitespace OK. Anything else → error Num with position info.

### 6.2 Output & conversion
| Function | Description |
|---|---|
| `num_str(x)` | Canonical string, cached, owned by x |
| `num_str_dup(x)` | malloc'd copy caller frees |
| `num_fmt(x, const char *spec)` | Formatted malloc'd string: `".10f"` (10 decimal places), `",d"` (thousands separators), `"x"`/`"X"` (hex), `"b"` (binary), `"o"` (octal), `".20e"` (scientific), `"s"` (SI suffix: 1.5M) |
| `num_to_i(x, long long *out)` | → false if not exactly representable |
| `num_to_d(x, double *out)` | Nearest double; false on overflow to ±inf |
| `num_to_int_exact(x)` | DEC/RAT → INT if value is integral, else error |

### 6.3 Arithmetic (all kinds, auto promoting)
`num_add`, `num_sub`, `num_mul`, `num_div`, `num_idiv` (floor ÷), `num_mod`
(Python style sign), `num_neg`, `num_abs`, `num_pow` (integer exponents exact, works
on RAT too; fractional exponents via exp/ln), `num_sqr`, `num_inv` (1/x).

### 6.4 Comparison
`int num_cmp(a, b)` (−1/0/+1, exact across kinds, compares true mathematical value),
`num_eq`, `num_ne`, `num_lt`, `num_le`, `num_gt`, `num_ge`, `num_is_zero`,
`num_is_neg`, `num_is_pos`, `num_sign`, `num_min`, `num_max`.
Comparisons involving an error Num return false (`num_cmp` returns 2 as a sentinel).

### 6.5 Rounding & parts
`num_floor`, `num_ceil`, `num_round` (half even), `num_trunc`,
`num_round_to(x, int places)` (also negative places: round to tens/hundreds),
`num_int_part`, `num_frac_part`.

### 6.6 High precision math (results = current precision, correctly rounded)
`num_sqrt`, `num_root(x, n)` (nth root), `num_exp`, `num_ln`, `num_log10`, `num_log2`,
`num_log(x, base)`, `num_pow` (general real), `num_sin`, `num_cos`, `num_tan`,
`num_atan`, `num_asin`, `num_acos`, `num_atan2`,
`num_pi()`, `num_e()` (computed to current precision, internally cached).
Angles in radians. Domain errors (sqrt of negative, ln of ≤0, asin of |x|>1) → error Num.

### 6.7 Number theory & integer ops (INT domain; non integers → error)
`num_gcd`, `num_lcm`, `num_factorial(unsigned n)`, `num_binomial(n, k)`,
`num_fib(unsigned n)` (fast doubling), `num_isqrt` (floor integer sqrt),
`num_modpow(base, exp, mod)`, `num_is_prime(x)` (deterministic Miller Rabin < 3.3×10^24,
strong probabilistic beyond), `num_next_prime(x)`,
`num_rand_digits(int n)`, `num_rand_range(lo, hi)` (uniform, CSPRNG seeded),
bitwise: `num_and`, `num_or`, `num_xor`, `num_shl`, `num_shr` (two's complement
semantics for negatives, like Python).

### 6.8 Introspection
`num_kind` (enum), `num_is_int`, `num_is_rat`, `num_is_dec`, `num_is_err`,
`num_is_integer` (mathematically integral, any kind), `num_err_msg`,
`num_digits(x)` (significant digits of integer part), `num_numer(x)`, `num_denom(x)`.

### 6.9 Context
`num_set_precision(int)`, `num_get_precision(void)`.

### 6.10 Safe fixed size integers (bonus module, same header)
For hot paths where you want raw `int64_t` speed but no UB:

| Checked (returns `bool` ok, writes `*out`) | Saturating (returns clamped value) |
|---|---|
| `six_add(a, b, &out)` | `six_add_sat(a, b)` |
| `six_sub(a, b, &out)` | `six_sub_sat(a, b)` |
| `six_mul(a, b, &out)` | `six_mul_sat(a, b)` |
| `six_div(a, b, &out)`, catches ÷0 **and** INT64_MIN/−1 | `six_neg_sat`, `six_abs_sat` |
| `six_cast_from_d(double, &out)`, checked double→int | |

## 7. Architecture

```
include/numx.h      ← the ONLY file users include
src/
  nx_internal.h     ← shared internals (BigInt struct, helpers)
  nx_bigint.c       ← core engine: arbitrary precision integer arithmetic
  nx_num.c          ← Num tagged type: promotion, arithmetic, parse, format, memory
  nx_dmath.c        ← decimal engine + transcendentals (sqrt…atan, π, e)
  nx_ntheory.c      ← gcd, primes, factorial, fib, modpow, random, bitwise
  nx_safeint.c      ← six_* checked/saturating fixed size ops
docs/
  DOCUMENTATION.md  ← complete API reference
  PRD.md            ← this document
tests/test_all.c    ← assertion test suite (489 checks)
examples/demo.c     ← guided tour producing readable output
Makefile            ← lib + tests + examples; `make test`
README.md           ← quick start
LICENSE             ← MIT
CHANGELOG.md        ← release history
```

### 7.1 Core engine: BigInt
* Sign magnitude; magnitude = dynamic array of `uint32_t` **limbs in base 10^9**
  (little endian).
* **Why base 10^9 instead of 2^32?** Decimal I/O and decimal arithmetic (the heart of
  this library) become natural and fast: printing is O(n), `× 10^k` is limb shifts,
  and the DEC type shares the engine directly. Products of limbs fit in `uint64_t`
  with room for carries. The ~7% density loss vs binary limbs is a non issue at this
  library's scale.
* Multiplication: schoolbook, switching to **Karatsuba** above 32 limbs (~288 digits).
* Division: Knuth Algorithm D (normalized long division) in base 10^9, with fast paths
  for single limb divisors.
* All BigInt ops report allocation failure upward; nothing aborts.

### 7.2 DEC = BigInt mantissa × 10^exp
Arithmetic = integer arithmetic + exponent bookkeeping + one rounding step
(half even at `precision` significant digits). This is the same model as Python's
`decimal` and IBM's General Decimal Arithmetic spec.

### 7.3 RAT = two BigInts
Always reduced (GCD), denominator always positive, denominator 1 auto collapses to INT.

### 7.4 Transcendentals, how each is computed
| Function | Algorithm |
|---|---|
| `sqrt` | Integer Newton's method on scaled mantissa (quadratic convergence, double seeded) |
| `exp` | Argument reduction x → x/2^k so |x|<0.5, Maclaurin series, then k squarings |
| `ln` | Newton's method on exp: y ← y + x·e^(−y) − 1 (double seeded, quadratic) |
| `pow(a,b)` | Integer b → binary exponentiation (exact); else exp(b·ln a) |
| `π` | Machin's formula: 16·atan(1/5) − 4·atan(1/239), integer series, cached per precision |
| `sin`, `cos` | Range reduce mod 2π (using high precision π + extra guard digits), Maclaurin |
| `atan` | For |x|≤ small: Maclaurin; else identities atan(x) = π/2 − atan(1/x), half angle reduction |
| `asin`, `acos` | Via atan: asin(x) = atan(x/√(1−x²)) with endpoint handling |
| All | Computed with guard digits (precision + 10 + log margin), rounded half even at the end |

### 7.5 Performance targets (v1, M series Mac)
* 10,000 digit multiply: < 5 ms (Karatsuba)
* `factorial(5000)` (16,326 digits): < 50 ms
* 50 digit `sin`/`exp`/`ln`: < 1 ms; 1,000 digit π: < 1 s
* Small number ops (< 18 digits): tens of ns overhead beyond malloc

## 8. Quality Plan

* **Test suite** (`make test`): 500+ assertions covering every public function , 
  identities (e.g. `sin²+cos²=1` at 50 digits, `ln(exp(x))=x`), known constants
  (π, e, √2 to 50 digits vs published values), boundary cases (0, ±1, INT64 edges,
  denormal scale exponents), parser fuzz cases, error propagation, promotion matrix,
  round half even cases, `six_*` overflow edges (INT64_MIN/−1, etc.).
* Cross checks: big multiplication/division verified by `(a*b)/b == a` and `a = q*b + r`
  invariants at random sizes.
* Memory: every op has a single owner; test suite is designed to run clean under
  `leaks`/ASan.
* Warnings: builds clean with `-Wall -Wextra -Wpedantic`.

## 9. Milestones

| # | Deliverable |
|---|---|
| M1 | BigInt engine (add/sub/mul/div/cmp/str) + tests |
| M2 | `Num` core: kinds, promotion, arithmetic, parser, formatter, memory |
| M3 | Decimal engine + sqrt/exp/ln/pow |
| M4 | Trig + π/e; number theory module; bitwise |
| M5 | `six_*` module; `num_fmt`; random |
| M6 | Full test suite green, examples, README, Makefile |

## 10. v2 Ideas (out of scope, noted for the future)
Complex numbers · interval arithmetic · FFT multiplication for 100k+ digits ·
per thread precision contexts · serialization (bytes/hex round trip) · constexpr style
compile time literals via macros · arena allocator mode for zero free batch math.
