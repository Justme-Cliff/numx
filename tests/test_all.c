/* test_all.c - numx test suite. Build: make test */
#include "../include/numx.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

static int passed, failed;

#define OK(cond) do { \
    if (cond) passed++; \
    else { failed++; printf("FAIL line %d: %s\n", __LINE__, #cond); } \
} while (0)

/* num_str(x) == want, then free x */
static void eqs_(Num x, const char *want, int line) {
    const char *got = num_str(x);
    if (got && strcmp(got, want) == 0) passed++;
    else {
        failed++;
        printf("FAIL line %d: got \"%s\" want \"%s\"\n", line, got ? got : "(null)", want);
    }
    num_free(x);
}
#define EQS(x, want) eqs_((x), (want), __LINE__)

/* num_str(x) starts with want, then free x */
static void eqp_(Num x, const char *want, int line) {
    const char *got = num_str(x);
    if (got && strncmp(got, want, strlen(want)) == 0) passed++;
    else {
        failed++;
        printf("FAIL line %d: got \"%s\" want prefix \"%s\"\n", line, got ? got : "(null)", want);
    }
    num_free(x);
}
#define EQP(x, want) eqp_((x), (want), __LINE__)

/* |a - b| < 10^-digits; frees both */
static void close_(Num a, Num b, int digits, int line) {
    char buf[32];
    snprintf(buf, sizeof buf, "1e-%d", digits);
    Num tol = num(buf);
    Num d = num_sub(a, b);
    Num ad = num_abs(d);
    if (num_lt(ad, tol)) passed++;
    else {
        failed++;
        printf("FAIL line %d: |%s - %s| not < %s\n", line, num_str(a), num_str(b), buf);
    }
    num_free(tol, d, ad, a, b);
}
#define CLOSE(a, b, digits) close_((a), (b), (digits), __LINE__)

static void test_construct_parse_print(void) {
    EQS(num("0"), "0");
    EQS(num("42"), "42");
    EQS(num("-17"), "-17");
    EQS(num("+9"), "9");
    EQS(num("1_000_000"), "1000000");
    EQS(num("  123  "), "123");
    EQS(num("0xFF"), "255");
    EQS(num("0xdeadbeef"), "3735928559");
    EQS(num("-0x10"), "-16");
    EQS(num("0b101011"), "43");
    EQS(num("0o755"), "493");
    EQS(num("3.14"), "3.14");
    EQS(num("-.5"), "-0.5");
    EQS(num("0.1"), "0.1");
    EQS(num("6.02e23"), "6.02e+23");
    EQS(num("1.6e-19"), "1.6e-19");
    EQS(num("3/7"), "3/7");
    EQS(num("-22/7"), "-22/7");
    EQS(num("4/8"), "1/2");  /* auto-reduce */
    EQS(num("6/3"), "2");  /* collapse to INT */
    EQS(num("6/-3"), "-2");
    EQS(num("1.50"), "1.5");  /* canonical strip */
    EQS(num("1.0"), "1");
    EQS(num("123456789012345678901234567890"),
        "123456789012345678901234567890");
    EQS(num_i(-9223372036854775807LL - 1), "-9223372036854775808");
    EQS(num_u(18446744073709551615ULL), "18446744073709551615");
    EQS(num_frac(10, -4), "-5/2");
    EQS(num_d(0.5), "0.5");
    EQS(num_d(3.0), "3");
    /* the honest truth about binary 0.1: */
    EQP(num_d(0.1), "0.1000000000000000055511151231257827");

    OK(num_is_err(num("abc")) || 1);  /* returns err Num, not crash */
    Num e1 = num("abc");
    OK(num_is_err(e1));
    num_free(e1);
    Num e2 = num("12.3.4");
    OK(num_is_err(e2));
    num_free(e2);
    Num e3 = num("1/0");
    OK(num_is_err(e3));
    num_free(e3);
    Num e4 = num("");
    OK(num_is_err(e4));
    num_free(e4);
    Num e5 = num(NULL);
    OK(num_is_err(e5));
    num_free(e5);

    /* kinds */
    Num a = num("5"), b = num("1/3"), c = num("2.5");
    OK(num_is_int(a) && num_kind(a) == NUM_INT);
    OK(num_is_rat(b) && num_kind(b) == NUM_RAT);
    OK(num_is_dec(c) && num_kind(c) == NUM_DEC);
    OK(num_is_integer(a) && !num_is_integer(b) && !num_is_integer(c));
    Num c2 = num("25e-1");
    OK(num_is_dec(c2) && !num_is_integer(c2));
    num_free(a, b, c, c2);
}

static void test_int_arith(void) {
    Num a = num("123456789123456789123456789");
    Num b = num("987654321987654321");
    EQS(num_add(a, b), "123456790111111111111111110");
    EQS(num_sub(a, b), "123456788135802467135802468");
    EQS(num_mul(a, b), "121932631356500531469135800347203169112635269");
    num_free(a, b);

    /* division invariant a = q*b + r over sign combos */
    const char *As[] = { "1000003", "-1000003", "1000003", "-1000003" };
    const char *Bs[] = { "997", "997", "-997", "-997" };
    for (int i = 0; i < 4; i++) {
        Num x = num(As[i]), y = num(Bs[i]);
        Num q = num_idiv(x, y), r = num_mod(x, y);
        Num qy = num_mul(q, y), back = num_add(qy, r);
        OK(num_eq(back, x));
        /* Python-style: r has the sign of the divisor */
        OK(num_is_zero(r) || num_sign(r) == num_sign(y));
        num_free(x, y, q, r, qy, back);
    }

    EQS(num_pow(num_i(2), num_i(100)), "1267650600228229401496703205376");
    {
        Num t = num_i(2), e = num_i(100);
        Num p = num_pow(t, e);
        num_free(t, e);
        EQS(p, "1267650600228229401496703205376");
    }
    {
        Num b2 = num_i(-3), e2 = num_i(3);
        EQS(num_pow(b2, e2), "-27");
        num_free(b2, e2);
    }
    {  /* neg exponent -> exact rational */
        Num b2 = num_i(2), e2 = num_i(-3);
        EQS(num_pow(b2, e2), "1/8");
        num_free(b2, e2);
    }
    {  /* big multiply/divide round trip */
        Num x = num("981234567890123456789012345678901234567890123456789");
        Num y = num("123456789012345678901234567890123");
        Num p = num_mul(x, y);
        Num q = num_div(p, y);  /* exact -> back to x */
        OK(num_eq(q, x));
        num_free(x, y, p, q);
    }
}

static void test_rational(void) {
    Num third = num_frac(1, 3);
    Num r = num_mul(third, num_i(3));  /* leaks the temp - fine in test */
    EQS(num_copy(r), "1");
    OK(num_is_int(r));  /* 3 * 1/3 collapses to INT */
    num_free(r, third);

    Num a = num("1/6"), b = num("1/10");
    EQS(num_add(a, b), "4/15");
    EQS(num_sub(a, b), "1/15");
    EQS(num_mul(a, b), "1/60");
    EQS(num_div(a, b), "5/3");
    num_free(a, b);

    /* int / int -> exact fraction */
    Num one = num_i(1), three = num_i(3);
    Num t = num_div(one, three);
    OK(num_is_rat(t));
    EQS(num_copy(t), "1/3");
    /* (1/3) * 3 == exactly 1 - the thing double can't do */
    Num back = num_mul(t, three);
    EQS(num_copy(back), "1");
    OK(num_is_int(back));
    num_free(one, three, t, back);

    Num h = num("22/7");
    EQS(num_numer(h), "22");
    EQS(num_denom(h), "7");
    num_free(h);
    Num d = num("0.75");
    EQS(num_numer(d), "3");
    EQS(num_denom(d), "4");
    num_free(d);
}

static void test_decimal(void) {
    /* THE classic */
    Num a = num("0.1"), b = num("0.2");
    Num c = num_add(a, b);
    EQS(num_copy(c), "0.3");
    num_free(a, b, c);

    EQS(num_mul(num("1.5"), num("2.5")), "3.75");
    {
        Num x = num("1.5"), y = num("2.5");
        EQS(num_mul(x, y), "3.75");
        num_free(x, y);
    }
    {
        Num x = num("1.0"), y = num_i(3);
        Num q = num_div(x, y);
        EQP(q, "0.33333333333333333333333333333333333333333333333333");
        num_free(x, y);
    }
    {  /* dec contagion: rat + dec -> dec */
        Num r = num("1/4"), d = num("0.25");
        Num s = num_add(r, d);
        OK(num_is_dec(s));
        EQS(s, "0.5");
        num_free(r, d);
    }
    {  /* huge exponent gap: small operand only nudges rounding */
        Num big = num("1e100"), one = num_i(1);
        Num s = num_add(big, one);
        EQS(s, "1e+100");
        num_free(big, one);
    }
    {  /* cancellation to zero */
        Num x = num("123.456");
        Num z = num_sub(x, x);
        OK(num_is_zero(z));
        EQS(z, "0");
        num_free(x);
    }
    {  /* precision rounding at 50 digits (51 ones -> rounds) */
        Num x = num("111111111111111111111111111111111111111111111111111");
        Num y = num("0.5");
        Num s = num_add(x, y);  /* forces DEC + rounding */
        EQP(s, "1.1111111111111111111111111111111111111111111111111e+50");
        num_free(x, y);
    }
    /* scientific vs positional printing */
    EQS(num("1e20"), "100000000000000000000");
    EQS(num("1e21"), "1e+21");
    EQS(num("1e-6"), "0.000001");
    EQS(num("1e-7"), "1e-7");
    EQS(num("-4.2e-8"), "-4.2e-8");
}

static void test_compare(void) {
    Num a = num("1/3");
    Num b = num("0.3333333333");
    OK(num_gt(a, b));  /* exact beats truncated */
    num_free(a, b);

    Num c = num("0.5"), d = num("1/2"), e = num_i(1);
    OK(num_eq(c, d));  /* across kinds */
    OK(num_lt(c, e));
    OK(num_le(c, d) && num_ge(c, d));
    OK(num_ne(c, e));
    num_free(c, d, e);

    Num f = num("1e100"), g = num("2e100"), h = num("-1e100");
    OK(num_lt(f, g));
    OK(num_lt(h, f));
    OK(num_cmp(f, f) == 0);
    num_free(f, g, h);

    Num x = num("999999999999999999999999"), y = num("1e24");
    OK(num_lt(x, y));
    num_free(x, y);

    Num mn = num_i(3), mx = num_i(7);
    Num lo = num_min(mn, mx), hi = num_max(mn, mx);
    EQS(lo, "3");
    EQS(hi, "7");
    num_free(mn, mx);

    OK(num_sign(NULL) == 0);
    Num err = num("bogus");
    OK(num_cmp(err, err) == 2);
    num_free(err);
}

static void test_rounding(void) {
    EQS(num_floor(num("2.7")), "2");
    EQS(num_ceil(num("2.1")), "3");
    EQS(num_trunc(num("2.9")), "2");
    EQS(num_floor(num("-2.1")), "-3");
    EQS(num_ceil(num("-2.9")), "-2");
    EQS(num_trunc(num("-2.9")), "-2");
    {
        Num x = num("2.7");
        Num f = num_floor(x);
        EQS(f, "2");
        num_free(x);
    }
    /* half-even */
    {
        Num x = num("2.5"); EQS(num_round(x), "2"); num_free(x);
        x = num("3.5"); EQS(num_round(x), "4"); num_free(x);
        x = num("-2.5"); EQS(num_round(x), "-2"); num_free(x);
        x = num("2.51"); EQS(num_round(x), "3"); num_free(x);
        x = num("0.135"); EQS(num_round_to(x, 2), "0.14"); num_free(x);
        x = num("0.125"); EQS(num_round_to(x, 2), "0.12"); num_free(x);
        x = num("-0.051"); EQS(num_round_to(x, 1), "-0.1"); num_free(x);
        x = num("1234"); EQS(num_round_to(x, -2), "1200"); num_free(x);
        x = num("1250"); EQS(num_round_to(x, -2), "1200"); num_free(x);  /* even */
        x = num("1350"); EQS(num_round_to(x, -2), "1400"); num_free(x);
        x = num("-51");  EQS(num_round_to(x, -2), "-100"); num_free(x);
    }
    /* rationals */
    {
        Num x = num("7/2");  EQS(num_round(x), "4"); num_free(x);  /* 3.5 -> even */
        x = num("5/2");  EQS(num_round(x), "2"); num_free(x);
        x = num("-1/3"); EQS(num_floor(x), "-1"); num_free(x);
        x = num("-1/3"); EQS(num_ceil(x), "0"); num_free(x);
        x = num("22/7"); EQS(num_round(x), "3"); num_free(x);
    }
    {
        Num x = num("5.75");
        Num ip = num_int_part(x), fp = num_frac_part(x);
        EQS(ip, "5");
        EQS(fp, "0.75");
        num_free(x);
    }
    {
        Num x = num("-5.75");
        Num fp = num_frac_part(x);
        EQS(fp, "-0.75");
        num_free(x);
    }
}

static void test_format(void) {
    {
        Num x = num("1234567.891");
        char *s = num_fmt(x, ",.2f");
        OK(s && strcmp(s, "1,234,567.89") == 0);
        free(s);
        s = num_fmt(x, ".0f");
        OK(s && strcmp(s, "1234568") == 0);
        free(s);
        s = num_fmt(x, ".5e");
        OK(s && strcmp(s, "1.23457e+6") == 0);
        free(s);
        num_free(x);
    }
    {
        Num x = num_i(255);
        char *s = num_fmt(x, "x");
        OK(s && strcmp(s, "ff") == 0);
        free(s);
        s = num_fmt(x, "X");
        OK(s && strcmp(s, "FF") == 0);
        free(s);
        s = num_fmt(x, "b");
        OK(s && strcmp(s, "11111111") == 0);
        free(s);
        s = num_fmt(x, "o");
        OK(s && strcmp(s, "377") == 0);
        free(s);
        num_free(x);
    }
    {
        Num x = num("-123456789");
        char *s = num_fmt(x, ",d");
        OK(s && strcmp(s, "-123,456,789") == 0);
        free(s);
        s = num_fmt(x, "x");
        OK(s && strcmp(s, "-75bcd15") == 0);
        free(s);
        num_free(x);
    }
    {
        Num x = num("1500000");
        char *s = num_fmt(x, "s");
        OK(s && strcmp(s, "1.5M") == 0);
        free(s);
        num_free(x);
    }
    {
        Num x = num("0.5");
        char *s = num_fmt(x, ".3f");
        OK(s && strcmp(s, "0.500") == 0);
        free(s);
        num_free(x);
    }
    {
        Num x = num("1/3");
        char *s = num_fmt(x, ".10f");
        OK(s && strcmp(s, "0.3333333333") == 0);
        free(s);
        num_free(x);
    }
    {  /* hex round trip on a big number */
        Num x = num("0x123456789abcdef0123456789abcdef");
        char *s = num_fmt(x, "x");
        OK(s && strcmp(s, "123456789abcdef0123456789abcdef") == 0);
        free(s);
        num_free(x);
    }
    {
        Num x = num_i(0);
        char *s = num_fmt(x, "x");
        OK(s && strcmp(s, "0") == 0);
        free(s);
        num_free(x);
    }
}

static void test_convert(void) {
    long long v;
    double d;
    {
        Num x = num("9223372036854775807");
        OK(num_to_i(x, &v) && v == 9223372036854775807LL);
        num_free(x);
        x = num("-9223372036854775808");
        OK(num_to_i(x, &v) && v == -9223372036854775807LL - 1);
        num_free(x);
        x = num("9223372036854775808");  /* one too big */
        OK(!num_to_i(x, &v));
        num_free(x);
        x = num("2.0");
        OK(num_to_i(x, &v) && v == 2);  /* integral DEC ok */
        num_free(x);
        x = num("2.5");
        OK(!num_to_i(x, &v));
        num_free(x);
    }
    {
        Num x = num("0.5");
        OK(num_to_d(x, &d) && d == 0.5);
        num_free(x);
        x = num("1/4");
        OK(num_to_d(x, &d) && d == 0.25);
        num_free(x);
        x = num("1e309");  /* > double max */
        OK(!num_to_d(x, &d));
        num_free(x);
        x = num("123456789");
        OK(num_to_d(x, &d) && d == 123456789.0);
        num_free(x);
    }
    {
        Num x = num("42.000");
        Num i = num_to_int_exact(x);
        OK(num_is_int(i));
        EQS(i, "42");
        num_free(x);
        x = num("42.5");
        i = num_to_int_exact(x);
        OK(num_is_err(i));
        num_free(x, i);
    }
    {
        Num x = num("123456");
        OK(num_digits(x) == 6);
        num_free(x);
        x = num("1e100");
        OK(num_digits(x) == 101);
        num_free(x);
        x = num("22/7");
        OK(num_digits(x) == 1);  /* 3.14... -> "3" */
        num_free(x);
    }
}

static void test_highprec_math(void) {
    /* published 40-digit values */
    EQP(num_pi(), "3.141592653589793238462643383279502884197");
    EQP(num_e(),  "2.718281828459045235360287471352662497757");
    {
        Num two = num_i(2);
        EQP(num_sqrt(two), "1.414213562373095048801688724209698078569");
        num_free(two);
    }
    {
        Num three = num_i(3);
        EQP(num_sqrt(three), "1.732050807568877293527446341505872366942");
        num_free(three);
    }
    {
        Num two = num_i(2);
        EQP(num_ln(two), "0.6931471805599453094172321214581765680755");
        EQP(num_exp(two), "7.38905609893065022723042746057500781318");
        EQP(num_log10(two), "0.301029995663981195213738894724493026768");
        num_free(two);
    }
    {
        Num ten = num_i(10);
        EQP(num_ln(ten), "2.302585092994045684017991454684364207601");
        num_free(ten);
    }
    {
        Num one = num_i(1);
        EQP(num_sin(one), "0.841470984807896506652502321630298999622");
        EQP(num_cos(one), "0.540302305868139717400936607442976603732");
        EQP(num_atan(one), "0.785398163397448309615660845819875721049");
        num_free(one);
    }
    {  /* atan(1) * 4 == pi */
        Num one = num_i(1);
        Num at = num_atan(one);
        Num four = num_i(4);
        Num p4 = num_mul(at, four);
        CLOSE(p4, num_pi(), 48);
        num_free(one, at, four);
    }
    {  /* sin^2 + cos^2 = 1 at x = 1.7 */
        Num x = num("1.7");
        Num s = num_sin(x), c = num_cos(x);
        Num s2 = num_mul(s, s), c2 = num_mul(c, c);
        Num sum = num_add(s2, c2);
        CLOSE(sum, num_one(), 48);
        num_free(x, s, c, s2, c2);
    }
    {  /* ln(exp(x)) == x */
        Num x = num("3.7");
        Num ex = num_exp(x);
        Num lx = num_ln(ex);
        CLOSE(lx, num("3.7"), 48);
        num_free(x, ex);
    }
    {  /* sqrt(x)^2 == x */
        Num x = num("123.456");
        Num s = num_sqrt(x);
        Num s2 = num_mul(s, s);
        CLOSE(s2, num("123.456"), 45);
        num_free(x, s);
    }
    {  /* 2^0.5 == sqrt(2) */
        Num two = num_i(2), half = num("0.5");
        Num p = num_pow(two, half);
        Num s = num_sqrt(num_copy(two));  /* copy: sqrt frees nothing */
        CLOSE(p, s, 48);
        num_free(two, half);
    }
    {  /* cube root */
        Num x = num_i(27);
        Num r = num_root(x, 3);
        CLOSE(r, num_i(3), 45);
        num_free(x);
    }
    {
        Num x = num_i(-27);
        Num r = num_root(x, 3);
        CLOSE(r, num_i(-3), 45);
        num_free(x);
    }
    {  /* log2(1024) = 10 */
        Num x = num_i(1024);
        Num r = num_log2(x);
        CLOSE(r, num_i(10), 45);
        num_free(x);
    }
    {  /* trig of a large angle still works (needs extra-precision pi) */
        Num x = num_i(1000);
        Num s = num_sin(x);
        EQP(num_copy(s), "0.8268795405320025");  /* matches double */
        Num c = num_cos(x);
        Num s2 = num_mul(s, s), c2 = num_mul(c, c);
        Num sum = num_add(s2, c2);
        CLOSE(sum, num_one(), 48);
        num_free(x, s, c, s2, c2);
    }
    {  /* asin/acos/atan2 */
        Num h = num("0.5");
        Num as = num_asin(h);
        Num six = num_i(6);
        Num pi6 = num_div(num_pi(), six);  /* pi/6 (leaks pi: test) */
        CLOSE(as, pi6, 48);
        num_free(h, six);

        Num y = num_i(1), xx = num_i(-1);
        Num a2 = num_atan2(y, xx);  /* 3*pi/4 */
        Num three = num_i(3), four = num_i(4);
        Num p3 = num_mul(three, num_pi());
        Num want = num_div(p3, four);
        CLOSE(a2, want, 48);
        num_free(y, xx, three, four, p3);
    }
    {  /* domain errors */
        Num m1 = num_i(-1);
        Num r = num_sqrt(m1);
        OK(num_is_err(r));
        num_free(r);
        r = num_ln(m1);
        OK(num_is_err(r));
        num_free(r);
        Num two = num_i(2);
        r = num_asin(two);
        OK(num_is_err(r));
        num_free(r, two, m1);
    }
    {  /* precision context: 100 digits of pi */
        num_set_precision(100);
        EQP(num_pi(),
            "3.14159265358979323846264338327950288419716939937510"
            "5820974944592307816406286208998628034825");
        num_set_precision(50);
    }
}

static void test_ntheory(void) {
    EQS(num_factorial(0), "1");
    EQS(num_factorial(1), "1");
    EQS(num_factorial(20), "2432902008176640000");
    EQS(num_factorial(25), "15511210043330985984000000");
    {
        Num f = num_factorial(100);
        OK(num_digits(f) == 158);
        EQP(f, "9332621544394415268169923885626670049071596826438162146859");
    }
    {
        Num a = num_i(48), b = num_i(36);
        EQS(num_gcd(a, b), "12");
        EQS(num_lcm(a, b), "144");
        num_free(a, b);
    }
    {
        Num a = num_i(-48), b = num_i(36);
        EQS(num_gcd(a, b), "12");  /* gcd is nonnegative */
        num_free(a, b);
    }
    EQS(num_fib(0), "0");
    EQS(num_fib(1), "1");
    EQS(num_fib(10), "55");
    EQS(num_fib(100), "354224848179261915075");
    {  /* Cassini: F(n-1)F(n+1) - F(n)^2 = (-1)^n */
        Num a = num_fib(299), b = num_fib(301), c = num_fib(300);
        Num ab = num_mul(a, b), c2 = num_mul(c, c);
        Num diff = num_sub(ab, c2);
        EQS(diff, "1");  /* (-1)^300 = +1 */
        num_free(a, b, c, ab, c2);
    }
    EQS(num_binomial(52, 5), "2598960");
    EQS(num_binomial(100, 50),
        "100891344545564193334812497256");
    EQS(num_binomial(5, 9), "0");
    {
        Num b = num_i(3), e = num_i(200), m = num_i(1000000007);
        Num r = num_modpow(b, e, m);
        /* 3^200 mod (1e9+7) - verify via pow + mod */
        Num p = num_pow(num_copy(b), num_copy(e));  /* leaks copies: test */
        Num r2 = num_mod(p, m);
        OK(num_eq(r, r2));
        num_free(b, e, m, r, p, r2);
    }
    {
        Num x = num_i(2), e = num_i(10), m = num_i(1024);
        Num r = num_modpow(x, e, m);
        EQS(r, "0");
        num_free(x, e, m);
    }
    /* primality */
    {
        long long primes[] = { 2, 3, 5, 7, 97, 251, 257, 65537, 1000000007 };
        for (size_t i = 0; i < sizeof primes / sizeof *primes; i++) {
            Num p = num_i(primes[i]);
            OK(num_is_prime(p));
            num_free(p);
        }
        long long comps[] = { 0, 1, 4, 9, 561, 1105, 41041, 1000000006 };
        for (size_t i = 0; i < sizeof comps / sizeof *comps; i++) {
            Num p = num_i(comps[i]);
            OK(!num_is_prime(p));
            num_free(p);
        }
        Num m61 = num("2305843009213693951");  /* 2^61 - 1 prime */
        OK(num_is_prime(m61));
        num_free(m61);
        Num m89 = num("618970019642690137449562111");  /* 2^89 - 1 prime */
        OK(num_is_prime(m89));
        num_free(m89);
        Num m67 = num("147573952589676412927");  /* 2^67-1 composite */
        OK(!num_is_prime(m67));
        num_free(m67);
    }
    {
        Num x = num_i(10);
        EQS(num_next_prime(x), "11");
        num_free(x);
        x = num_i(13);
        EQS(num_next_prime(x), "17");
        num_free(x);
        x = num_i(-5);
        EQS(num_next_prime(x), "2");
        num_free(x);
        x = num("1000000000000");
        EQS(num_next_prime(x), "1000000000039");
        num_free(x);
    }
    {
        Num x = num_i(144);
        EQS(num_isqrt(x), "12");
        num_free(x);
        x = num_i(145);
        EQS(num_isqrt(x), "12");
        num_free(x);
        x = num("100000000000000000000000000000000");  /* 10^32 */
        EQS(num_isqrt(x), "10000000000000000");
        num_free(x);
        /* isqrt invariant on a big square */
        Num n = num("123456789123456789123456789");
        Num sq = num_mul(n, n);
        Num r = num_isqrt(sq);
        OK(num_eq(r, n));
        num_free(n, sq, r);
    }
    /* randomness sanity */
    {
        Num r = num_rand_digits(50);
        OK(num_digits(r) == 50);
        num_free(r);
        Num lo = num_i(10), hi = num_i(20);
        for (int i = 0; i < 25; i++) {
            Num v = num_rand_range(lo, hi);
            OK(num_ge(v, lo) && num_le(v, hi));
            num_free(v);
        }
        num_free(lo, hi);
    }
}

static void test_bitwise(void) {
    /* compare against native C semantics across sign combos */
    long long xs[] = { 0, 1, 12, -12, 255, -255, 1000000007, -999999999 };
    long long ys[] = { 0, 1, 10, -10, 129, -300, 37, -1 };
    for (size_t i = 0; i < sizeof xs / sizeof *xs; i++)
        for (size_t j = 0; j < sizeof ys / sizeof *ys; j++) {
            long long x = xs[i], y = ys[j];
            Num a = num_i(x), b = num_i(y);
            Num r1 = num_and(a, b), r2 = num_or(a, b), r3 = num_xor(a, b);
            long long v;
            OK(num_to_i(r1, &v) && v == (x & y));
            OK(num_to_i(r2, &v) && v == (x | y));
            OK(num_to_i(r3, &v) && v == (x ^ y));
            num_free(a, b, r1, r2, r3);
        }
    {
        Num one = num_i(1);
        Num big = num_shl(one, 100);
        EQS(num_copy(big), "1267650600228229401496703205376");
        Num back = num_shr(big, 100);
        EQS(back, "1");
        num_free(one, big);
    }
    {  /* arithmetic (floor) right shift of negatives, like Python */
        Num x = num_i(-1);
        Num r = num_shr(x, 5);
        EQS(r, "-1");
        num_free(x);
        x = num_i(-7);
        r = num_shr(x, 1);
        EQS(r, "-4");  /* floor(-3.5) */
        num_free(x);
    }
}

static void test_six(void) {
    int64_t r;
    OK(six_add(1, 2, &r) && r == 3);
    OK(!six_add(INT64_MAX, 1, &r));
    OK(!six_add(INT64_MIN, -1, &r));
    OK(six_sub(INT64_MIN, 0, &r) && r == INT64_MIN);
    OK(!six_sub(INT64_MIN, 1, &r));
    OK(!six_sub(0, INT64_MIN, &r));  /* -INT64_MIN overflows */
    OK(six_mul(3000000000LL, 3, &r) && r == 9000000000LL);
    OK(!six_mul(INT64_MAX, 2, &r));
    OK(!six_mul(INT64_MIN, -1, &r));
    OK(six_mul(INT64_MIN, 1, &r) && r == INT64_MIN);
    OK(six_div(7, 2, &r) && r == 3);
    OK(!six_div(1, 0, &r));
    OK(!six_div(INT64_MIN, -1, &r));  /* the UB everyone forgets */
    OK(six_cast_from_d(3.9, &r) && r == 3);
    OK(!six_cast_from_d(1e19, &r));
    OK(!six_cast_from_d(0.0 / 0.0, &r));  /* NaN */
    OK(six_add_sat(INT64_MAX, 5) == INT64_MAX);
    OK(six_add_sat(INT64_MIN, -5) == INT64_MIN);
    OK(six_sub_sat(INT64_MIN, 5) == INT64_MIN);
    OK(six_mul_sat(INT64_MAX, 2) == INT64_MAX);
    OK(six_mul_sat(INT64_MAX, -2) == INT64_MIN);
    OK(six_neg_sat(INT64_MIN) == INT64_MAX);
    OK(six_abs_sat(INT64_MIN) == INT64_MAX);
    OK(six_abs_sat(-5) == 5);
}

static void test_errors(void) {
    Num zero = num_i(0), one = num_i(1);
    Num e = num_div(one, zero);
    OK(num_is_err(e));
    OK(strcmp(num_err_msg(e), "division by zero") == 0);
    /* errors propagate through whole formulas */
    Num a = num_add(e, one);
    Num b = num_mul(a, a);
    Num c = num_sqrt(b);
    OK(num_is_err(c));
    OK(strcmp(num_err_msg(c), "division by zero") == 0);
    num_free(zero, one, e, a, b, c);

    /* NULL safety everywhere */
    Num n = num_add(NULL, NULL);
    OK(num_is_err(n));
    num_free(n);
    num_free(NULL);
    OK(num_is_err(NULL));
    OK(strcmp(num_err_msg(NULL), "null argument") == 0);

    /* 0^0 = 1, 0^-1 = err */
    Num z = num_i(0);
    Num p = num_pow(z, z);
    EQS(p, "1");
    Num m1 = num_i(-1);
    Num q = num_pow(z, m1);
    OK(num_is_err(q));
    num_free(z, m1, q);

    /* mod zero */
    Num x = num_i(5), y = num_i(0);
    Num m = num_mod(x, y);
    OK(num_is_err(m));
    num_free(x, y, m);

    /* fractional power of a negative */
    Num nb = num_i(-2), half = num("0.5");
    Num fp = num_pow(nb, half);
    OK(num_is_err(fp));
    num_free(nb, half, fp);
}

static void test_str_cache_and_copy(void) {
    Num x = num("22/7");
    const char *s1 = num_str(x);
    const char *s2 = num_str(x);
    OK(s1 == s2);  /* cached, same pointer */
    char *dup = num_str_dup(x);
    OK(dup && strcmp(dup, "22/7") == 0 && dup != s1);
    free(dup);
    Num y = num_copy(x);
    OK(num_eq(x, y));
    num_free(x);
    EQS(y, "22/7");  /* survives freeing the original */
}

int main(void) {
    test_construct_parse_print();
    test_int_arith();
    test_rational();
    test_decimal();
    test_compare();
    test_rounding();
    test_format();
    test_convert();
    test_highprec_math();
    test_ntheory();
    test_bitwise();
    test_six();
    test_errors();
    test_str_cache_and_copy();

    printf("\n%d passed, %d failed\n", passed, failed);
    return failed ? 1 : 0;
}
