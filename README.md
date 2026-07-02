# numx

**One number type for C that never overflows, never silently loses precision, and never crashes your program.**

Pure C11. Zero dependencies. One header. MIT licensed. 489 tests green.

📖 [Full API documentation](docs/DOCUMENTATION.md) · 📐 [Design doc](docs/PRD.md) · 📝 [Changelog](CHANGELOG.md) · ⚖️ [License](LICENSE)

## Contents

* [The problem](#the-problem)
* [Sixty seconds of numx](#sixty-seconds-of-numx)
* [Build and install](#build-and-install)
* [Feature tour](#feature-tour)
* [Rules of the road](#rules-of-the-road)
* [Performance](#performance)
* [Project layout](#project-layout)
* [License](#license)

## The problem

| C gives you | numx gives you |
|---|---|
| `int` overflow is undefined behavior | integers limited only by RAM |
| `double` caps at ~17 digits / 1.8e308 | decimals at any precision you ask for |
| `0.1 + 0.2 == 0.30000000000000004` | `0.1 + 0.2 == 0.3`, exactly |
| no fractions | exact rationals: `1/3` stays `1/3` |
| crash or silent `inf` on error | errors are checkable values that propagate |
| `sqrt`/`exp`/`sin` stuck at double | all of libm at 50 to 100,000 digits |

## Sixty seconds of numx

```c
#include "numx.h"

Num a = num("123456789012345678901234567890");   // way past long long
Num b = num("0.1");                               // exactly 0.1, no float lies
Num c = num("1/3");                               // a real fraction
Num d = num_add(a, b);                            // kinds mix automatically
Num e = num_mul(c, num_i(3));                     // exactly 1, not 0.999...
Num f = num_factorial(1000);                      // 2,568 digits, no problem
Num g = num_sqrt(num_i(2));                       // 50 correct digits

printf("%s\n", num_str(d));                       // no leak: string owned by d
num_free(a, b, c, d, e, f, g);                    // one call frees them all
```

A full walkthrough with output lives in [examples/demo.c](examples/demo.c). Run it with `make demo && ./demo`.

## Build and install

```sh
make            # builds libnumx.a and the demo
make test       # builds and runs the test suite (tests/test_all.c)
```

Use it from your own program:

```sh
cc myprog.c libnumx.a -Iinclude -lm -o myprog
```

Or skip the library entirely and compile the five sources from [src/](src) straight into your project. Include [include/numx.h](include/numx.h), link `-lm`, done. No build system, no configure step, no third party code.

More detail in the docs: [Getting started](docs/DOCUMENTATION.md#1-getting-started).

## Feature tour

Every item links to its full reference section in [docs/DOCUMENTATION.md](docs/DOCUMENTATION.md).

### [One constructor parses everything](docs/DOCUMENTATION.md#3-construction)

```c
num("42")  num("-17")  num("1_000_000")  num("0xFF")  num("0b1010")
num("3.14")  num("6.02e23")  num("22/7")  num_i(42)  num_frac(1, 3)
```

The exact grammar is in the [parser reference](docs/DOCUMENTATION.md#16-parser-grammar-reference).

### [Arithmetic that promotes automatically](docs/DOCUMENTATION.md#5-arithmetic)

Integers, fractions, and decimals mix freely. Integer division that doesn't divide evenly gives you an exact fraction instead of a rounded lie:

```c
num_div(num_i(1), num_i(3))      // -> 1/3, exact
num_div(num("1.0"), num_i(3))    // -> 0.3333... to 50 digits
```

The promotion rules live in [Core concepts](docs/DOCUMENTATION.md#2-core-concepts).

### [Comparisons on true value](docs/DOCUMENTATION.md#6-comparison)

```c
num_eq(num("0.5"), num("1/2"))   // true, kinds don't matter
```

### [Rounding done right](docs/DOCUMENTATION.md#7-rounding--parts)

`floor`, `ceil`, `trunc`, `round`, plus `num_round_to(x, places)` for any decimal position, negative places included. Everything ties to even, the IEEE 754 default, so long computations don't drift upward.

### [The math library at any precision](docs/DOCUMENTATION.md#8-high-precision-math)

`sqrt`, nth `root`, `exp`, `ln`, `log10`, `log2`, `sin`, `cos`, `tan`, `atan`, `asin`, `acos`, `atan2`, `pi`, `e`. Set the precision once and everything honors it:

```c
num_set_precision(1000);
Num pi = num_pi();               // 1,000 correct digits, under a millisecond
```

### [Number theory built in](docs/DOCUMENTATION.md#9-number-theory--integer-ops)

`gcd`, `lcm`, `factorial`, `binomial`, fast doubling `fib`, exact integer `isqrt`, `modpow`, Miller Rabin `is_prime`, `next_prime`, unbiased big random numbers. Plus [Python style bitwise ops](docs/DOCUMENTATION.md#10-bitwise-operations) on integers of any size.

### [Formatting](docs/DOCUMENTATION.md#15-format-specifier-reference)

```c
num_fmt(x, ",.2f")   // "1,234,567.89"
num_fmt(x, ".5e")    // "1.23457e+6"
num_fmt(x, "x")      // hex; also "b" binary, "o" octal, ",d" grouped, "s" SI
```

### [Errors are values, not crashes](docs/DOCUMENTATION.md#17-error-message-catalog)

```c
Num r = num_div(x, num_i(0));    // no crash, no signal, no exit()
num_is_err(r);                   // true
num_err_msg(r);                  // "division by zero"
Num s = num_sqrt(num_add(r, x)); // errors flow through whole formulas
```

Nothing in the library ever aborts, prints, or crashes on any input. That includes `NULL` arguments, garbage strings, and out of memory.

### [Overflow safe fixed ints for hot paths](docs/DOCUMENTATION.md#14-six_-overflow-safe-fixed-integers)

When you want raw `int64_t` speed but not undefined behavior:

```c
int64_t out;
six_add(a, b, &out);             // false on overflow instead of UB
six_mul_sat(a, b);               // clamps to INT64_MIN/MAX
six_div(INT64_MIN, -1, &out);    // catches the overflow everyone forgets
```

## Rules of the road

* Every operation returns a **new** Num; arguments are never modified.
* Free what you create: `num_free(a, b, c, ...)` takes up to 16 at a time and ignores NULLs.
* `num_str(x)` is owned by `x`: print it freely, never free it. Strings from `num_str_dup` and `num_fmt` are yours to `free()`.
* INT and RAT math is always exact. DEC math rounds half even to `num_get_precision()` significant digits (default 50).
* Once a decimal enters an expression the result is decimal, same as float contagion in Python.

The full ownership story is in [Memory management](docs/DOCUMENTATION.md#13-memory-management).

## Performance

Measured on Apple Silicon at `-O2`:

| operation | time |
|---|---|
| 10,000 digit × 10,000 digit multiply | ~1 ms |
| factorial(5000), 16,326 digits | ~5 ms |
| exp / sin / ln at 50 digits | ~0.05 to 0.16 ms |
| π to 1,000 digits | ~0.7 ms |
| π to 10,000 digits | ~57 ms |

Engine: base 10⁹ limbs so decimal I/O is O(n), Karatsuba multiplication, Knuth Algorithm D division, integer Newton square roots, Machin formula π. The reasoning behind every choice is in the [design doc](docs/PRD.md).

## Project layout

| Path | What it is |
|---|---|
| [include/numx.h](include/numx.h) | the only header you include |
| [src/nx_bigint.c](src/nx_bigint.c) | big integer engine (limbs, Karatsuba, Knuth D) |
| [src/nx_num.c](src/nx_num.c) | the Num type: promotion, arithmetic, parsing, printing |
| [src/nx_dmath.c](src/nx_dmath.c) | sqrt, exp, ln, trig, π, e at any precision |
| [src/nx_ntheory.c](src/nx_ntheory.c) | gcd, factorial, primes, modpow, random, bitwise |
| [src/nx_safeint.c](src/nx_safeint.c) | the `six_*` overflow safe int64 helpers |
| [docs/DOCUMENTATION.md](docs/DOCUMENTATION.md) | complete API reference, every function |
| [docs/PRD.md](docs/PRD.md) | product requirements and architecture |
| [tests/test_all.c](tests/test_all.c) | 489 assertion suite, `make test` |
| [examples/demo.c](examples/demo.c) | guided tour, `make demo` |
| [Makefile](Makefile) | build, test, clean |

## License

MIT, see [LICENSE](LICENSE). Do whatever you want with it.
