/* demo.c - a guided tour of numx. Build & run: make demo && ./demo */
#include "../include/numx.h"
#include <stdio.h>
#include <stdlib.h>

int main(void) {
    printf("=== numx demo: one number type, no limits ===\n\n");

    printf("--- 1. Integers beyond long long ---\n");
    Num big = num("123456789012345678901234567890");
    Num sq  = num_mul(big, big);
    printf("big   = %s\n", num_str(big));
    printf("big^2 = %s\n", num_str(sq));
    Num f = num_factorial(100);
    printf("100!  = %s\n", num_str(f));
    printf("        (%lld digits - try that with uint64_t)\n\n", num_digits(f));
    num_free(big, sq, f);

    printf("--- 2. Decimals that don't lie ---\n");
    printf("double says 0.1 + 0.2 = %.17f\n", 0.1 + 0.2);
    Num a = num("0.1"), b = num("0.2");
    Num c = num_add(a, b);
    printf("numx   says 0.1 + 0.2 = %s\n\n", num_str(c));
    num_free(a, b, c);

    printf("--- 3. Exact fractions ---\n");
    Num one = num_i(1), three = num_i(3);
    Num third = num_div(one, three);  /* stays exact */
    printf("1/3           = %s   (an exact rational, not 0.3333...)\n", num_str(third));
    Num back = num_mul(third, three);
    printf("(1/3) * 3     = %s   (exactly - doubles give 0.9999...)\n", num_str(back));
    Num h1 = num("1/6"), h2 = num("1/10");
    Num sum = num_add(h1, h2);
    printf("1/6 + 1/10    = %s\n\n", num_str(sum));
    num_free(one, three, third, back, h1, h2, sum);

    printf("--- 4. Types mix automatically ---\n");
    Num i = num("2");  /* INT */
    Num r = num("1/4");  /* RAT */
    Num d = num("0.5");  /* DEC */
    Num m1 = num_add(i, r);  /* INT + RAT -> 9/4 */
    Num m2 = num_add(m1, d);  /* RAT + DEC -> 2.75 */
    printf("2 + 1/4       = %s\n", num_str(m1));
    printf("9/4 + 0.5     = %s\n\n", num_str(m2));
    num_free(i, r, d, m1, m2);

    printf("--- 5. 50 digits of everything (default precision) ---\n");
    Num two = num_i(2);
    Num s2 = num_sqrt(two);
    Num pi = num_pi();
    Num e  = num_e();
    printf("sqrt(2) = %s\n", num_str(s2));
    printf("pi      = %s\n", num_str(pi));
    printf("e       = %s\n", num_str(e));
    num_free(two, s2, pi, e);

    num_set_precision(200);
    Num pi200 = num_pi();
    printf("\npi to 200 digits:\n%s\n\n", num_str(pi200));
    num_free(pi200);
    num_set_precision(50);

    printf("--- 6. Real math functions at any precision ---\n");
    Num x = num("2.5");
    Num ex = num_exp(x), lx = num_ln(x), sx = num_sin(x);
    printf("exp(2.5) = %s\n", num_str(ex));
    printf("ln(2.5)  = %s\n", num_str(lx));
    printf("sin(2.5) = %s\n", num_str(sx));
    num_free(x, ex, lx, sx);
    printf("\n");

    printf("--- 7. Number theory ---\n");
    Num n = num("340282366920938463463374607431768211507");
    printf("is %s prime?  %s\n", num_str(n), num_is_prime(n) ? "yes" : "no");
    Num googol = num("1e100");
    Num np = num_next_prime(googol);
    printf("next prime after a googol:\n%s\n", num_str(np));
    Num fib = num_fib(200);
    printf("fib(200) = %s\n", num_str(fib));
    num_free(n, googol, np, fib);
    printf("\n");

    printf("--- 8. Formatting ---\n");
    Num money = num("1234567.891");
    char *s;
    s = num_fmt(money, ",.2f"); printf("money  ,.2f -> %s\n", s); free(s);
    s = num_fmt(money, ".3e");  printf("money  .3e  -> %s\n", s); free(s);
    s = num_fmt(money, "s");    printf("money  s    -> %s\n", s); free(s);
    Num ff = num_i(48879);
    s = num_fmt(ff, "x");       printf("48879  x    -> 0x%s\n", s); free(s);
    s = num_fmt(ff, "b");       printf("48879  b    -> 0b%s\n", s); free(s);
    num_free(money, ff);
    printf("\n");

    printf("--- 9. Errors are values, not crashes ---\n");
    Num zero = num_i(0), five = num_i(5);
    Num oops = num_div(five, zero);
    printf("5 / 0            -> %s\n", num_str(oops));
    Num chain = num_sqrt(num_add(oops, five));  /* propagates */
    printf("sqrt(that + 5)   -> %s\n", num_str(chain));
    printf("num_is_err(...)  -> %s\n", num_is_err(chain) ? "true" : "false");
    Num bad = num("12three45");
    printf("num(\"12three45\") -> %s\n", num_str(bad));
    num_free(zero, five, oops, chain, bad);
    printf("\n");

    printf("--- 10. Overflow-safe fixed ints (six_*) ---\n");
    int64_t out;
    printf("INT64_MAX + 1 (checked)    -> %s\n",
           six_add(INT64_MAX, 1, &out) ? "ok" : "overflow caught");
    printf("INT64_MAX + 1 (saturating) -> %lld\n",
           (long long)six_add_sat(INT64_MAX, 1));
    printf("INT64_MIN / -1 (checked)   -> %s   (classic hidden UB)\n",
           six_div(INT64_MIN, -1, &out) ? "ok" : "overflow caught");

    printf("\n=== end of tour ===\n");
    return 0;
}
