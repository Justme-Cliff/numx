# Changelog

All notable changes to numx are documented here.
Format follows [Keep a Changelog](https://keepachangelog.com/); versioning follows [SemVer](https://semver.org/).

## 1.0.0 (2026-07-01)

First release.

### Added
* Universal `Num` type: arbitrary size integers, arbitrary precision decimals
  (default 50 significant digits, round half even), exact auto reducing
  rationals, and propagating error values, with automatic kind promotion.
* Universal parser `num()`: integers, decimals, scientific notation,
  fractions, hex/binary/octal, underscore separators.
* Full arithmetic: `add sub mul div idiv mod neg abs sqr inv pow`
  (exact integer powers, `exp·ln` fractional powers).
* Exact cross kind comparison suite (`cmp eq ne lt le gt ge min max`).
* Rounding: `floor ceil trunc round round_to int_part frac_part`
  (half even everywhere).
* High precision math at settable precision (1 to 100,000 digits):
  `sqrt root exp ln log10 log2 log sin cos tan atan asin acos atan2 pi e`.
* Number theory: `gcd lcm factorial binomial fib isqrt modpow is_prime
  next_prime rand_digits rand_range`.
* Python semantics bitwise ops: `and or xor shl shr`.
* Formatting engine `num_fmt`: fixed/scientific/grouped/hex/octal/binary/SI.
* `six_*` module: overflow checked and saturating `int64_t` arithmetic.
* Engine: base 10⁹ limbs, Karatsuba multiplication, Knuth Algorithm D
  division, integer Newton roots, Machin formula π, Miller Rabin primality.
* 489 assertion test suite; clean under AddressSanitizer and `leaks`.
