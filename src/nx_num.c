/* the Num type itself: promotion, arithmetic, parsing, printing, memory */
#include "nx_internal.h"
#include <math.h>
#include <stdarg.h>
#include <stdio.h>

int nx_precision = 50;

struct NumRep nx_oom_rep = {
    .kind = NUM_ERR,
    .a = { NULL, 0, 0, 0 }, .b = { NULL, 0, 0, 0 },
    .exp = 0, .cache = NULL,
    .err = "out of memory", .err_owned = false, .is_static = true,
};

Num nx_new(NumKind k) {
    Num x = calloc(1, sizeof *x);
    if (!x) return NX_OOM;
    x->kind = k;
    nx_bi_init(&x->a);
    nx_bi_init(&x->b);
    return x;
}

Num nx_err(const char *static_msg) {
    Num x = nx_new(NUM_ERR);
    if (x == NX_OOM) return x;
    x->err = static_msg;
    return x;
}

Num nx_errf(const char *fmt, ...) {
    Num x = nx_new(NUM_ERR);
    if (x == NX_OOM) return x;
    va_list ap;
    va_start(ap, fmt);
    char buf[256];
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    char *m = malloc(strlen(buf) + 1);
    if (!m) { free(x); return NX_OOM; }
    strcpy(m, buf);
    x->err = m;
    x->err_owned = true;
    return x;
}

static void free_one(Num x) {
    if (!x || x->is_static) return;
    nx_bi_clear(&x->a);
    nx_bi_clear(&x->b);
    free(x->cache);
    if (x->err_owned) free((char *)x->err);
    free(x);
}

void nx_free_list(int n, ...) {
    va_list ap;
    va_start(ap, n);
    for (int i = 0; i < n; i++) free_one(va_arg(ap, Num));
    va_end(ap);
}

void nx_drop_cache(Num x) {
    if (x && !x->is_static) { free(x->cache); x->cache = NULL; }
}

Num num_copy(Num x) {
    if (!x) return nx_err("null argument");
    if (x->is_static) return x;  /* the OOM singleton */
    Num c = nx_new(x->kind);
    if (c == NX_OOM) return c;
    c->exp = x->exp;
    if (x->kind == NUM_ERR) {
        if (x->err_owned) {
            char *m = malloc(strlen(x->err) + 1);
            if (!m) { free_one(c); return NX_OOM; }
            strcpy(m, x->err);
            c->err = m; c->err_owned = true;
        } else c->err = x->err;
        return c;
    }
    if (nx_bi_copy(&c->a, &x->a) || nx_bi_copy(&c->b, &x->b)) {
        free_one(c);
        return NX_OOM;
    }
    return c;
}

/* NULL result = both args usable, otherwise the propagated error */
Num nx_propagate(Num a, Num b) {
    if (!a || !b) return nx_err("null argument");
    if (a->kind == NUM_ERR) return num_copy(a);
    if (b->kind == NUM_ERR) return num_copy(b);
    return NULL;
}

static Num prop1(Num a) {
    if (!a) return nx_err("null argument");
    if (a->kind == NUM_ERR) return num_copy(a);
    return NULL;
}

static const uint32_t POW10S[10] = { 1, 10, 100, 1000, 10000, 100000,
                                     1000000, 10000000, 100000000, 1000000000u };

static int bi_digit_at(const BI *x, int64_t pos) {  /* LSD = position 0 */
    if (pos < 0) return 0;
    int64_t li = pos / NX_LIMB_DIGITS;
    if (li >= x->len) return 0;
    return (int)(x->limb[li] / POW10S[pos % NX_LIMB_DIGITS] % 10u);
}

static bool bi_nonzero_below(const BI *x, int64_t pos) { /* digits [0,pos) */
    if (pos <= 0) return false;
    int64_t full = pos / NX_LIMB_DIGITS;
    if (full > x->len) full = x->len;
    for (int64_t i = 0; i < full; i++)
        if (x->limb[i]) return true;
    int rest = (int)(pos % NX_LIMB_DIGITS);
    if (rest && full < x->len && x->limb[full] % POW10S[rest]) return true;
    return false;
}

/* drop low digits, round half-even */
static int bi_round_drop(BI *x, int64_t drop) {
    if (drop <= 0) return NX_OK;
    int8_t sign = x->sign;  /* survive a zero quotient */
    int d = bi_digit_at(x, drop - 1);
    bool below = bi_nonzero_below(x, drop - 1);
    if (nx_bi_div_pow10(x, drop)) return NX_ENOMEM;
    bool up = d > 5 || (d == 5 && below);
    if (d == 5 && !below)  /* exact tie: to even */
        up = (bi_digit_at(x, 0) & 1) != 0;
    if (up && nx_bi_add_small(x, 1)) return NX_ENOMEM;
    nx_bi_norm(x);
    if (x->len) x->sign = sign;
    return NX_OK;
}

void nx_dec_strip(BI *mant, int64_t *exp) {
    if (mant->len == 0) { *exp = 0; return; }
    int64_t z = 0;
    int32_t i = 0;
    while (i < mant->len && mant->limb[i] == 0) { z += NX_LIMB_DIGITS; i++; }
    if (i < mant->len) {
        uint32_t v = mant->limb[i];
        while (v % 10 == 0) { z++; v /= 10; }
    }
    if (z > 0) {
        nx_bi_div_pow10(mant, z);
        *exp += z;
    }
}

int nx_dec_round_bi(BI *mant, int64_t *exp, int64_t digits) {
    int64_t nd = nx_bi_digits(mant);
    if (mant->len == 0 || nd <= digits) return NX_OK;
    int64_t drop = nd - digits;
    if (bi_round_drop(mant, drop)) return NX_ENOMEM;
    *exp += drop;
    return NX_OK;
}

Num nx_int_from_bi(BI *moved) {
    Num x = nx_new(NUM_INT);
    if (x == NX_OOM) { nx_bi_clear(moved); return x; }
    nx_bi_swap(&x->a, moved);
    nx_bi_clear(moved);
    return x;
}

Num nx_rat_from_bi(BI *p, BI *q) {
    if (q->len == 0) {
        nx_bi_clear(p); nx_bi_clear(q);
        return nx_err("division by zero");
    }
    if (q->sign < 0) { q->sign = 1; p->sign = (int8_t)-p->sign; }
    if (p->len == 0) { nx_bi_clear(p); nx_bi_clear(q); BI z; nx_bi_init(&z); return nx_int_from_bi(&z); }
    BI g; nx_bi_init(&g);
    if (nx_bi_gcd(&g, p, q)) {
        nx_bi_clear(p); nx_bi_clear(q); nx_bi_clear(&g);
        return NX_OOM;
    }
    if (!nx_bi_is_one(&g)) {
        BI tp, tq;
        nx_bi_init(&tp); nx_bi_init(&tq);
        int rc = nx_bi_divmod(&tp, NULL, p, &g);
        if (!rc) rc = nx_bi_divmod(&tq, NULL, q, &g);
        if (rc) {
            nx_bi_clear(p); nx_bi_clear(q); nx_bi_clear(&g);
            nx_bi_clear(&tp); nx_bi_clear(&tq);
            return NX_OOM;
        }
        nx_bi_swap(p, &tp); nx_bi_swap(q, &tq);
        nx_bi_clear(&tp); nx_bi_clear(&tq);
    }
    nx_bi_clear(&g);
    if (nx_bi_is_one(q)) { nx_bi_clear(q); return nx_int_from_bi(p); }
    Num x = nx_new(NUM_RAT);
    if (x == NX_OOM) { nx_bi_clear(p); nx_bi_clear(q); return x; }
    nx_bi_swap(&x->a, p);
    nx_bi_swap(&x->b, q);
    nx_bi_clear(p); nx_bi_clear(q);
    return x;
}

Num nx_dec_from_bi(BI *mant, int64_t exp, bool round_to_prec) {
    if (round_to_prec && nx_dec_round_bi(mant, &exp, nx_precision)) {
        nx_bi_clear(mant);
        return NX_OOM;
    }
    nx_dec_strip(mant, &exp);
    if (mant->len == 0) exp = 0;
    else if (exp > (int64_t)1e17 || exp < (int64_t)-1e17) {
        nx_bi_clear(mant);
        return nx_err("decimal exponent overflow");
    }
    Num x = nx_new(NUM_DEC);
    if (x == NX_OOM) { nx_bi_clear(mant); return x; }
    nx_bi_swap(&x->a, mant);
    nx_bi_clear(mant);
    x->exp = exp;
    return x;
}

Num num_i(long long v) {
    BI t; nx_bi_init(&t);
    if (nx_bi_set_i64(&t, v)) { nx_bi_clear(&t); return NX_OOM; }
    return nx_int_from_bi(&t);
}

Num num_u(unsigned long long v) {
    BI t; nx_bi_init(&t);
    if (nx_bi_set_u64(&t, v)) { nx_bi_clear(&t); return NX_OOM; }
    return nx_int_from_bi(&t);
}

Num num_zero(void) { return num_i(0); }
Num num_one(void)  { return num_i(1); }

Num num_frac(long long p, long long q) {
    if (q == 0) return nx_err("division by zero");
    BI bp, bq;
    nx_bi_init(&bp); nx_bi_init(&bq);
    if (nx_bi_set_i64(&bp, p) || nx_bi_set_i64(&bq, q)) {
        nx_bi_clear(&bp); nx_bi_clear(&bq);
        return NX_OOM;
    }
    return nx_rat_from_bi(&bp, &bq);
}

Num num_d(double v) {
    if (isnan(v)) return nx_err("cannot convert NaN");
    if (isinf(v)) return nx_err("cannot convert infinity");
    if (v == 0.0) { BI z; nx_bi_init(&z); return nx_int_from_bi(&z); }
    int e;
    double f = frexp(fabs(v), &e);  /* |v| = f * 2^e, f in [0.5,1) */
    int64_t m = (int64_t)ldexp(f, 53);  /* 53-bit integer mantissa */
    e -= 53;
    BI t; nx_bi_init(&t);
    if (nx_bi_set_i64(&t, m)) { nx_bi_clear(&t); return NX_OOM; }
    if (v < 0) t.sign = -1;
    if (e >= 0) {
        while (e > 0) {
            int step = e > 29 ? 29 : e;
            if (nx_bi_mul_small(&t, 1u << step)) { nx_bi_clear(&t); return NX_OOM; }
            e -= step;
        }
        return nx_int_from_bi(&t);
    }
    /* m / 2^k = m * 5^k / 10^k, so it has an exact decimal form */
    int k = -e;
    int left = k;
    while (left > 0) {  /* 5^12 = 244140625 < 10^9 */
        int step = left > 12 ? 12 : left;
        uint32_t p5 = 1;
        for (int i = 0; i < step; i++) p5 *= 5u;
        if (nx_bi_mul_small(&t, p5)) { nx_bi_clear(&t); return NX_OOM; }
        left -= step;
    }
    return nx_dec_from_bi(&t, -(int64_t)k, false);
}

static Num parse_radix(const char *p, int sign, int base) {
    BI t; nx_bi_init(&t);
    bool any = false;
    for (; *p; p++) {
        if (*p == '_') continue;
        int d;
        char c = *p;
        if (c >= '0' && c <= '9') d = c - '0';
        else if (c >= 'a' && c <= 'f') d = c - 'a' + 10;
        else if (c >= 'A' && c <= 'F') d = c - 'A' + 10;
        else break;
        if (d >= base) break;
        if (nx_bi_mul_small(&t, (uint32_t)base) || nx_bi_add_small(&t, (uint32_t)d)) {
            nx_bi_clear(&t);
            return NX_OOM;
        }
        any = true;
    }
    while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') p++;
    if (!any || *p) {
        nx_bi_clear(&t);
        return nx_errf("parse error near '%.20s'", *p ? p : "(end)");
    }
    if (t.len && sign < 0) t.sign = -1;
    return nx_int_from_bi(&t);
}

Num num(const char *s) {
    if (!s) return nx_err("null string");
    const char *p = s;
    while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') p++;
    int sign = 1;
    if (*p == '+') p++;
    else if (*p == '-') { sign = -1; p++; }

    if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) return parse_radix(p + 2, sign, 16);
    if (p[0] == '0' && (p[1] == 'b' || p[1] == 'B')) return parse_radix(p + 2, sign, 2);
    if (p[0] == '0' && (p[1] == 'o' || p[1] == 'O')) return parse_radix(p + 2, sign, 8);

    char *digits = malloc(strlen(s) + 2);
    if (!digits) return NX_OOM;
    size_t nd = 0;
    bool any_int = false, any_frac = false, has_dot = false;
    int64_t fraclen = 0;
    for (; *p; p++) {
        if (*p >= '0' && *p <= '9') {
            digits[nd++] = *p;
            if (has_dot) { any_frac = true; fraclen++; }
            else any_int = true;
        } else if (*p == '_') {
            continue;
        } else if (*p == '.' && !has_dot) {
            has_dot = true;
        } else break;
    }
    if (!any_int && !any_frac) {
        free(digits);
        return nx_errf("parse error near '%.20s'", *p ? p : "(end)");
    }

    /* optional exponent */
    int64_t e10 = 0;
    bool has_exp = false;
    if (*p == 'e' || *p == 'E') {
        const char *q = p + 1;
        int es = 1;
        if (*q == '+') q++;
        else if (*q == '-') { es = -1; q++; }
        if (*q < '0' || *q > '9') {
            free(digits);
            return nx_errf("parse error near '%.20s'", p);
        }
        while (*q >= '0' && *q <= '9') {
            if (e10 < (int64_t)2e15) e10 = e10 * 10 + (*q - '0');
            q++;
        }
        e10 *= es;
        has_exp = true;
        p = q;
        if (e10 > (int64_t)1e15 || e10 < (int64_t)-1e15) {
            free(digits);
            return nx_err("exponent too large");
        }
    }

    /* optional /denominator (only if no dot/exponent) */
    if (*p == '/' && !has_dot && !has_exp) {
        const char *q = p + 1;
        int dsign = 1;
        if (*q == '+') q++;
        else if (*q == '-') { dsign = -1; q++; }
        char *dd = malloc(strlen(q) + 1);
        if (!dd) { free(digits); return NX_OOM; }
        size_t dn = 0;
        while ((*q >= '0' && *q <= '9') || *q == '_') {
            if (*q != '_') dd[dn++] = *q;
            q++;
        }
        while (*q == ' ' || *q == '\t' || *q == '\n' || *q == '\r') q++;
        if (dn == 0 || *q) {
            free(digits); free(dd);
            return nx_errf("parse error near '%.20s'", *q ? q : "(end)");
        }
        BI bp, bq;
        nx_bi_init(&bp); nx_bi_init(&bq);
        int rc = nx_bi_from_digits(&bp, digits, nd);
        if (!rc) rc = nx_bi_from_digits(&bq, dd, dn);
        free(digits); free(dd);
        if (rc) { nx_bi_clear(&bp); nx_bi_clear(&bq); return NX_OOM; }
        if (bp.len && sign * dsign < 0) bp.sign = -1;
        return nx_rat_from_bi(&bp, &bq);
    }

    while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') p++;
    if (*p) {
        Num e = nx_errf("parse error near '%.20s'", p);
        free(digits);
        return e;
    }

    BI m; nx_bi_init(&m);
    int rc = nx_bi_from_digits(&m, digits, nd);
    free(digits);
    if (rc) { nx_bi_clear(&m); return NX_OOM; }
    if (m.len && sign < 0) m.sign = -1;

    if (!has_dot && !has_exp) return nx_int_from_bi(&m);
    return nx_dec_from_bi(&m, e10 - fraclen, false);
}

/* to DEC: exact for INT, long division at prec+guard for RAT */
Num nx_to_dec(Num x) {
    if (x->kind == NUM_DEC) return num_copy(x);
    if (x->kind == NUM_INT) {
        BI m; nx_bi_init(&m);
        if (nx_bi_copy(&m, &x->a)) { nx_bi_clear(&m); return NX_OOM; }
        return nx_dec_from_bi(&m, 0, false);
    }
    int64_t T = (int64_t)nx_precision + NX_GUARD;
    int64_t k = T - (nx_bi_digits(&x->a) - nx_bi_digits(&x->b));
    if (k < 0) k = 0;
    BI numr, q;
    nx_bi_init(&numr); nx_bi_init(&q);
    int rc = nx_bi_copy(&numr, &x->a);
    if (!rc) rc = nx_bi_mul_pow10(&numr, k);
    if (!rc) rc = nx_bi_divmod(&q, NULL, &numr, &x->b);
    nx_bi_clear(&numr);
    if (rc) { nx_bi_clear(&q); return NX_OOM; }
    return nx_dec_from_bi(&q, -k, false);
}

/* a shared 1 so INT can pose as p/q */
static const BI *BI_ONE(void) {
    static uint32_t onelimb[1] = { 1 };
    static BI one = { onelimb, 1, 1, 1 };
    return &one;
}

static Num dec_add_sub(Num a, Num b, int bneg) {
    Num da = nx_to_dec(a), db = nx_to_dec(b);
    if (da->kind == NUM_ERR || db->kind == NUM_ERR) {
        Num e = da->kind == NUM_ERR ? da : db;
        Num other = e == da ? db : da;
        free_one(other);
        return e;
    }
    BI ma, mb;
    nx_bi_init(&ma); nx_bi_init(&mb);
    int rc = nx_bi_copy(&ma, &da->a);
    if (!rc) rc = nx_bi_copy(&mb, &db->a);
    int64_t ea = da->exp, eb = db->exp;
    free_one(da); free_one(db);
    if (rc) { nx_bi_clear(&ma); nx_bi_clear(&mb); return NX_OOM; }
    if (bneg) mb.sign = (int8_t)-mb.sign;

    if (mb.len == 0) { nx_bi_clear(&mb); return nx_dec_from_bi(&ma, ea, true); }
    if (ma.len == 0) { nx_bi_clear(&ma); return nx_dec_from_bi(&mb, eb, true); }

    if (ea < eb) { nx_bi_swap(&ma, &mb); int64_t t = ea; ea = eb; eb = t; }
    int64_t gap = ea - eb;
    int64_t cap = (int64_t)nx_precision + 2 * NX_GUARD + 5;
    BI r; nx_bi_init(&r);
    if (gap > cap + nx_bi_digits(&mb)) {
        /* smaller operand sits way below the rounding point. fold it
         * into a one-ulp nudge so rounding still goes the right way */
        rc = nx_bi_mul_pow10(&ma, cap);
        if (!rc) {
            BI sgn; nx_bi_init(&sgn);
            rc = nx_bi_set_i64(&sgn, mb.sign < 0 ? -1 : 1);
            if (!rc) rc = nx_bi_add(&r, &ma, &sgn);
            nx_bi_clear(&sgn);
        }
        eb = ea - cap;
    } else {
        rc = nx_bi_mul_pow10(&ma, gap);
        if (!rc) rc = nx_bi_add(&r, &ma, &mb);
    }
    nx_bi_clear(&ma); nx_bi_clear(&mb);
    if (rc) { nx_bi_clear(&r); return NX_OOM; }
    return nx_dec_from_bi(&r, eb, true);
}

static Num addsub(Num a, Num b, int bneg) {
    Num e = nx_propagate(a, b);
    if (e) return e;
    NumKind k = a->kind > b->kind ? a->kind : b->kind;
    if (k == NUM_INT) {
        BI r; nx_bi_init(&r);
        int rc = bneg ? nx_bi_sub(&r, &a->a, &b->a) : nx_bi_add(&r, &a->a, &b->a);
        if (rc) { nx_bi_clear(&r); return NX_OOM; }
        return nx_int_from_bi(&r);
    }
    if (k == NUM_RAT) {
        const BI *p1 = &a->a, *q1 = a->kind == NUM_RAT ? &a->b : BI_ONE();
        const BI *p2 = &b->a, *q2 = b->kind == NUM_RAT ? &b->b : BI_ONE();
        BI t1, t2, p, q;
        nx_bi_init(&t1); nx_bi_init(&t2); nx_bi_init(&p); nx_bi_init(&q);
        int rc = nx_bi_mul(&t1, p1, q2);
        if (!rc) rc = nx_bi_mul(&t2, p2, q1);
        if (!rc && bneg) { t2.sign = (int8_t)-t2.sign; }
        if (!rc) rc = nx_bi_add(&p, &t1, &t2);
        if (!rc) rc = nx_bi_mul(&q, q1, q2);
        nx_bi_clear(&t1); nx_bi_clear(&t2);
        if (rc) { nx_bi_clear(&p); nx_bi_clear(&q); return NX_OOM; }
        return nx_rat_from_bi(&p, &q);
    }
    return dec_add_sub(a, b, bneg);
}

Num num_add(Num a, Num b) { return addsub(a, b, 0); }
Num num_sub(Num a, Num b) { return addsub(a, b, 1); }

Num num_mul(Num a, Num b) {
    Num e = nx_propagate(a, b);
    if (e) return e;
    NumKind k = a->kind > b->kind ? a->kind : b->kind;
    if (k == NUM_INT) {
        BI r; nx_bi_init(&r);
        if (nx_bi_mul(&r, &a->a, &b->a)) { nx_bi_clear(&r); return NX_OOM; }
        return nx_int_from_bi(&r);
    }
    if (k == NUM_RAT) {
        const BI *q1 = a->kind == NUM_RAT ? &a->b : BI_ONE();
        const BI *q2 = b->kind == NUM_RAT ? &b->b : BI_ONE();
        BI p, q;
        nx_bi_init(&p); nx_bi_init(&q);
        int rc = nx_bi_mul(&p, &a->a, &b->a);
        if (!rc) rc = nx_bi_mul(&q, q1, q2);
        if (rc) { nx_bi_clear(&p); nx_bi_clear(&q); return NX_OOM; }
        return nx_rat_from_bi(&p, &q);
    }
    Num da = nx_to_dec(a), db = nx_to_dec(b);
    if (da->kind == NUM_ERR || db->kind == NUM_ERR) {
        Num err = da->kind == NUM_ERR ? da : db;
        free_one(err == da ? db : da);
        return err;
    }
    BI r; nx_bi_init(&r);
    int rc = nx_bi_mul(&r, &da->a, &db->a);
    int64_t exp = da->exp + db->exp;
    free_one(da); free_one(db);
    if (rc) { nx_bi_clear(&r); return NX_OOM; }
    return nx_dec_from_bi(&r, exp, true);
}

Num num_div(Num a, Num b) {
    Num e = nx_propagate(a, b);
    if (e) return e;
    if (num_is_zero(b)) return nx_err("division by zero");
    NumKind k = a->kind > b->kind ? a->kind : b->kind;
    if (k == NUM_INT || k == NUM_RAT) {
        /* (p1/q1) / (p2/q2) = p1*q2 / (q1*p2), stays exact */
        const BI *q1 = a->kind == NUM_RAT ? &a->b : BI_ONE();
        const BI *q2 = b->kind == NUM_RAT ? &b->b : BI_ONE();
        BI p, q;
        nx_bi_init(&p); nx_bi_init(&q);
        int rc = nx_bi_mul(&p, &a->a, q2);
        if (!rc) rc = nx_bi_mul(&q, q1, &b->a);
        if (rc) { nx_bi_clear(&p); nx_bi_clear(&q); return NX_OOM; }
        return nx_rat_from_bi(&p, &q);
    }
    Num da = nx_to_dec(a), db = nx_to_dec(b);
    if (da->kind == NUM_ERR || db->kind == NUM_ERR) {
        Num err = da->kind == NUM_ERR ? da : db;
        free_one(err == da ? db : da);
        return err;
    }
    int64_t T = (int64_t)nx_precision + NX_GUARD;
    int64_t kk = T - (nx_bi_digits(&da->a) - nx_bi_digits(&db->a));
    if (kk < 0) kk = 0;
    BI numr, q;
    nx_bi_init(&numr); nx_bi_init(&q);
    int rc = nx_bi_copy(&numr, &da->a);
    if (!rc) rc = nx_bi_mul_pow10(&numr, kk);
    if (!rc) rc = nx_bi_divmod(&q, NULL, &numr, &db->a);
    int64_t exp = da->exp - db->exp - kk;
    nx_bi_clear(&numr);
    free_one(da); free_one(db);
    if (rc) { nx_bi_clear(&q); return NX_OOM; }
    return nx_dec_from_bi(&q, exp, true);
}

Num num_neg(Num x) {
    Num e = prop1(x);
    if (e) return e;
    Num c = num_copy(x);
    if (c->kind != NUM_ERR) c->a.sign = (int8_t)-c->a.sign;
    nx_drop_cache(c);
    return c;
}

Num num_abs(Num x) {
    Num e = prop1(x);
    if (e) return e;
    Num c = num_copy(x);
    if (c->kind != NUM_ERR && c->a.len) c->a.sign = 1;
    nx_drop_cache(c);
    return c;
}

Num num_sqr(Num x) { return num_mul(x, x); }

Num num_inv(Num x) {
    Num e = prop1(x);
    if (e) return e;
    Num one = num_one();
    Num r = num_div(one, x);
    free_one(one);
    return r;
}

Num num_idiv(Num a, Num b) {
    Num e = nx_propagate(a, b);
    if (e) return e;
    if (num_is_zero(b)) return nx_err("division by zero");
    if (a->kind == NUM_INT && b->kind == NUM_INT) {
        BI q, r;
        nx_bi_init(&q); nx_bi_init(&r);
        if (nx_bi_divmod(&q, &r, &a->a, &b->a)) {
            nx_bi_clear(&q); nx_bi_clear(&r);
            return NX_OOM;
        }
        /* turn trunc into floor */
        if (r.len && a->a.sign * b->a.sign < 0) {
            BI one; nx_bi_init(&one);
            int rc = nx_bi_set_i64(&one, 1);
            if (!rc) rc = nx_bi_sub(&q, &q, &one);
            nx_bi_clear(&one);
            if (rc) { nx_bi_clear(&q); nx_bi_clear(&r); return NX_OOM; }
        }
        nx_bi_clear(&r);
        return nx_int_from_bi(&q);
    }
    Num d = num_div(a, b);
    Num f = num_floor(d);
    free_one(d);
    return f;
}

Num num_mod(Num a, Num b) {
    Num e = nx_propagate(a, b);
    if (e) return e;
    if (num_is_zero(b)) return nx_err("division by zero");
    Num q = num_idiv(a, b);
    Num qb = num_mul(q, b);
    Num r = num_sub(a, qb);
    free_one(q); free_one(qb);
    return r;
}

int num_sign(Num x) {
    if (!x || x->kind == NUM_ERR) return 0;
    return x->a.sign;
}

bool num_is_zero(Num x) { return x && x->kind != NUM_ERR && x->a.len == 0; }
bool num_is_neg(Num x)  { return num_sign(x) < 0; }
bool num_is_pos(Num x)  { return num_sign(x) > 0; }

int num_cmp(Num a, Num b) {
    if (!a || !b || a->kind == NUM_ERR || b->kind == NUM_ERR) return 2;
    int sa = num_sign(a), sb = num_sign(b);
    if (sa != sb) return sa < sb ? -1 : 1;
    if (sa == 0) return 0;

    if (a->kind == NUM_INT && b->kind == NUM_INT) return nx_bi_cmp(&a->a, &b->a);

    const BI *m1 = &a->a, *d1 = a->kind == NUM_RAT ? &a->b : BI_ONE();
    const BI *m2 = &b->a, *d2 = b->kind == NUM_RAT ? &b->b : BI_ONE();
    int64_t e1 = a->kind == NUM_DEC ? a->exp : 0;
    int64_t e2 = b->kind == NUM_DEC ? b->exp : 0;

    /* try to decide by magnitude first, avoids huge shifts like 1e17 */
    int64_t o1 = nx_bi_digits(m1) - nx_bi_digits(d1) + e1;
    int64_t o2 = nx_bi_digits(m2) - nx_bi_digits(d2) + e2;
    if (o1 - o2 >= 2 || o2 - o1 >= 2) {
        int c = o1 < o2 ? -1 : 1;
        return sa < 0 ? -c : c;
    }

    BI L, R;
    nx_bi_init(&L); nx_bi_init(&R);
    int rc = nx_bi_mul(&L, m1, d2);
    if (!rc) rc = nx_bi_mul(&R, m2, d1);
    if (!rc) {
        if (e1 > e2) rc = nx_bi_mul_pow10(&L, e1 - e2);
        else if (e2 > e1) rc = nx_bi_mul_pow10(&R, e2 - e1);
    }
    int c = 2;
    if (!rc) {
        c = nx_bi_cmp_mag(&L, &R);
        if (sa < 0) c = -c;
    }
    nx_bi_clear(&L); nx_bi_clear(&R);
    return c;
}

bool num_eq(Num a, Num b) { return num_cmp(a, b) == 0; }
bool num_ne(Num a, Num b) { int c = num_cmp(a, b); return c != 0 && c != 2; }
bool num_lt(Num a, Num b) { return num_cmp(a, b) == -1; }
bool num_le(Num a, Num b) { int c = num_cmp(a, b); return c == -1 || c == 0; }
bool num_gt(Num a, Num b) { return num_cmp(a, b) == 1; }
bool num_ge(Num a, Num b) { int c = num_cmp(a, b); return c == 1 || c == 0; }

Num num_min(Num a, Num b) {
    Num e = nx_propagate(a, b);
    if (e) return e;
    return num_copy(num_cmp(a, b) <= 0 ? a : b);
}

Num num_max(Num a, Num b) {
    Num e = nx_propagate(a, b);
    if (e) return e;
    return num_copy(num_cmp(a, b) >= 0 ? a : b);
}

enum { RM_FLOOR, RM_CEIL, RM_TRUNC, RM_HALF_EVEN };

static int dec_to_int_bi(BI *out, const BI *mant, int64_t exp, int mode) {
    int64_t drop = -exp;
    int rc = nx_bi_copy(out, mant);
    if (rc) return rc;
    int d = bi_digit_at(mant, drop - 1);
    bool below = bi_nonzero_below(mant, drop - 1);
    bool inexact = d != 0 || below;
    rc = nx_bi_div_pow10(out, drop);
    if (rc) return rc;
    bool up = false;
    switch (mode) {
    case RM_TRUNC: break;
    case RM_FLOOR: up = mant->sign < 0 && inexact; break;
    case RM_CEIL:  up = mant->sign > 0 && inexact; break;
    case RM_HALF_EVEN:
        if (d > 5 || (d == 5 && below)) up = true;
        else if (d == 5 && !below) up = (bi_digit_at(out, 0) & 1) != 0;
        break;
    }
    if (up) {
        rc = nx_bi_add_small(out, 1);
        if (rc) return rc;
    }
    out->sign = (int8_t)(out->len ? mant->sign : 0);
    nx_bi_norm(out);
    return NX_OK;
}

static int rat_to_int_bi(BI *out, const BI *p, const BI *q, int mode) {
    BI r;
    nx_bi_init(&r);
    int rc = nx_bi_divmod(out, &r, p, q);
    if (rc) { nx_bi_clear(&r); return rc; }
    bool up = false;
    if (r.len) {
        switch (mode) {
        case RM_TRUNC: break;
        case RM_FLOOR: up = p->sign < 0; break;
        case RM_CEIL:  up = p->sign > 0; break;
        case RM_HALF_EVEN: {
            BI r2; nx_bi_init(&r2);
            rc = nx_bi_add(&r2, &r, &r);  /* 2|r| vs |q| */
            if (!rc) {
                r2.sign = 1;
                int c = nx_bi_cmp_mag(&r2, q);
                if (c > 0) up = true;
                else if (c == 0) up = (bi_digit_at(out, 0) & 1) != 0;
            }
            nx_bi_clear(&r2);
        } break;
        }
    }
    nx_bi_clear(&r);
    if (rc) return rc;
    if (up) {
        int8_t s = (int8_t)(out->len ? out->sign : p->sign);
        rc = nx_bi_add_small(out, 1);  /* magnitude grows = away from 0 */
        if (rc) return rc;
        out->sign = s;
    }
    nx_bi_norm(out);
    return NX_OK;
}

static Num round_generic(Num x, int mode) {
    Num e = prop1(x);
    if (e) return e;
    BI out; nx_bi_init(&out);
    int rc;
    if (x->kind == NUM_INT) {
        return num_copy(x);
    } else if (x->kind == NUM_RAT) {
        rc = rat_to_int_bi(&out, &x->a, &x->b, mode);
    } else { /* DEC */
        if (x->exp >= 0) {
            rc = nx_bi_copy(&out, &x->a);
            if (!rc) rc = nx_bi_mul_pow10(&out, x->exp);
        } else {
            rc = dec_to_int_bi(&out, &x->a, x->exp, mode);
        }
    }
    if (rc) { nx_bi_clear(&out); return NX_OOM; }
    return nx_int_from_bi(&out);
}

Num num_floor(Num x) { return round_generic(x, RM_FLOOR); }
Num num_ceil(Num x)  { return round_generic(x, RM_CEIL); }
Num num_trunc(Num x) { return round_generic(x, RM_TRUNC); }
Num num_round(Num x) { return round_generic(x, RM_HALF_EVEN); }
Num num_int_part(Num x) { return round_generic(x, RM_TRUNC); }

Num num_frac_part(Num x) {
    Num e = prop1(x);
    if (e) return e;
    Num t = num_trunc(x);
    Num r = num_sub(x, t);
    free_one(t);
    return r;
}

Num num_round_to(Num x, int places) {
    Num e = prop1(x);
    if (e) return e;
    if (x->kind == NUM_INT) {
        if (places >= 0) return num_copy(x);
        BI m; nx_bi_init(&m);
        if (nx_bi_copy(&m, &x->a) || bi_round_drop(&m, -(int64_t)places)) {
            nx_bi_clear(&m);
            return NX_OOM;
        }
        int64_t ex = -(int64_t)places;
        if (nx_bi_mul_pow10(&m, ex)) { nx_bi_clear(&m); return NX_OOM; }
        return nx_int_from_bi(&m);
    }
    if (x->kind == NUM_DEC) {
        int64_t drop = -(int64_t)places - x->exp;
        if (drop <= 0) return num_copy(x);
        BI m; nx_bi_init(&m);
        if (nx_bi_copy(&m, &x->a) || bi_round_drop(&m, drop)) {
            nx_bi_clear(&m);
            return NX_OOM;
        }
        return nx_dec_from_bi(&m, x->exp + drop, false);
    }
    BI p, q, out;
    nx_bi_init(&p); nx_bi_init(&q); nx_bi_init(&out);
    int rc = nx_bi_copy(&p, &x->a);
    if (!rc) rc = nx_bi_copy(&q, &x->b);
    if (!rc) {
        if (places >= 0) rc = nx_bi_mul_pow10(&p, places);
        else rc = nx_bi_mul_pow10(&q, -(int64_t)places);
    }
    if (!rc) rc = rat_to_int_bi(&out, &p, &q, RM_HALF_EVEN);
    nx_bi_clear(&p); nx_bi_clear(&q);
    if (rc) { nx_bi_clear(&out); return NX_OOM; }
    return nx_dec_from_bi(&out, -(int64_t)places, false);
}

Num num_to_int_exact(Num x) {
    Num e = prop1(x);
    if (e) return e;
    if (x->kind == NUM_INT) return num_copy(x);
    if (x->kind == NUM_RAT) return nx_err("not an integral value");
    if (x->exp >= 0) {
        BI m; nx_bi_init(&m);
        if (nx_bi_copy(&m, &x->a) || nx_bi_mul_pow10(&m, x->exp)) {
            nx_bi_clear(&m);
            return NX_OOM;
        }
        return nx_int_from_bi(&m);
    }
    if (!nx_bi_div10_exact_possible(&x->a, -x->exp))
        return nx_err("not an integral value");
    BI m; nx_bi_init(&m);
    if (nx_bi_copy(&m, &x->a) || nx_bi_div_pow10(&m, -x->exp)) {
        nx_bi_clear(&m);
        return NX_OOM;
    }
    return nx_int_from_bi(&m);
}

bool num_to_i(Num x, long long *out) {
    if (!x || x->kind == NUM_ERR) return false;
    Num t = num_to_int_exact(x);
    bool ok = false;
    if (t->kind == NUM_INT) {
        uint64_t mag;
        if (nx_bi_fits_u64(&t->a, &mag)) {
            if (t->a.sign >= 0 && mag <= (uint64_t)INT64_MAX) {
                *out = (long long)mag;
                ok = true;
            } else if (t->a.sign < 0 && mag <= (uint64_t)INT64_MAX + 1u) {
                *out = (long long)(-(int64_t)(mag - 1)) - 1;
                ok = true;
            }
        }
    }
    free_one(t);
    return ok;
}

bool num_to_d(Num x, double *out) {
    if (!x || x->kind == NUM_ERR) return false;
    double d;
    if (x->kind == NUM_INT) {
        d = nx_bi_to_double(&x->a);
    } else if (x->kind == NUM_RAT) {
        int64_t dp = nx_bi_digits(&x->a), dq = nx_bi_digits(&x->b);
        if (dp > 250 && dq > 250) {
            int64_t cut = (dp < dq ? dp : dq) - 30;
            BI p, q;
            nx_bi_init(&p); nx_bi_init(&q);
            if (nx_bi_copy(&p, &x->a) || nx_bi_copy(&q, &x->b) ||
                nx_bi_div_pow10(&p, cut) || nx_bi_div_pow10(&q, cut)) {
                nx_bi_clear(&p); nx_bi_clear(&q);
                return false;
            }
            d = nx_bi_to_double(&p) / nx_bi_to_double(&q);
            nx_bi_clear(&p); nx_bi_clear(&q);
        } else {
            d = nx_bi_to_double(&x->a) / nx_bi_to_double(&x->b);
        }
    } else {
        int64_t nd = nx_bi_digits(&x->a);
        int64_t adj = x->exp + nd;
        if (x->a.len == 0) d = 0.0;
        else if (adj > 330) d = x->a.sign < 0 ? -INFINITY : INFINITY;
        else if (adj < -330) d = 0.0;
        else if (nd <= 18) {
            d = nx_bi_to_double(&x->a) * pow(10.0, (double)x->exp);
        } else {
            BI top; nx_bi_init(&top);
            if (nx_bi_copy(&top, &x->a) || nx_bi_div_pow10(&top, nd - 18)) {
                nx_bi_clear(&top);
                return false;
            }
            d = nx_bi_to_double(&top) * pow(10.0, (double)(x->exp + nd - 18));
            nx_bi_clear(&top);
        }
    }
    if (!isfinite(d)) return false;
    *out = d;
    return true;
}

static char *dec_to_str(const BI *mant, int64_t exp) {
    char *mag = nx_bi_mag_str(mant);
    if (!mag) return NULL;
    int64_t nd = (int64_t)strlen(mag);
    if (mant->len == 0) { return mag; }
    int64_t adj = exp + nd - 1;  /* exponent of lead digit */
    bool sci = !((exp <= 0 && adj >= -6) || (exp > 0 && adj < 21));
    /* positional output is bounded (adj stays in [-6,21)), sci adds ~25 */
    char *s = malloc((size_t)nd + 80);
    if (!s) { free(mag); return NULL; }
    char *p = s;
    if (mant->sign < 0) *p++ = '-';
    if (sci) {
        *p++ = mag[0];
        if (nd > 1) {
            *p++ = '.';
            memcpy(p, mag + 1, (size_t)(nd - 1));
            p += nd - 1;
        }
        p += snprintf(p, 32, "e%+lld", (long long)adj);
    } else if (exp >= 0) {
        memcpy(p, mag, (size_t)nd); p += nd;
        for (int64_t i = 0; i < exp; i++) *p++ = '0';
    } else if (adj >= 0) {  /* point inside digits */
        int64_t ip = nd + exp;  /* digits before point */
        memcpy(p, mag, (size_t)ip); p += ip;
        *p++ = '.';
        memcpy(p, mag + ip, (size_t)(nd - ip)); p += nd - ip;
    } else {  /* 0.00ddd */
        *p++ = '0'; *p++ = '.';
        for (int64_t i = 0; i < -adj - 1; i++) *p++ = '0';
        memcpy(p, mag, (size_t)nd); p += nd;
    }
    *p = 0;
    free(mag);
    return s;
}

const char *num_str(Num x) {
    if (!x) return "(null)";
    if (x->cache) return x->cache;
    char *s = NULL;
    switch (x->kind) {
    case NUM_ERR: {
        const char *m = x->err ? x->err : "unknown error";
        s = malloc(strlen(m) + 8);
        if (s) snprintf(s, strlen(m) + 8, "error: %s", m);
        break;
    }
    case NUM_INT: {
        char *mag = nx_bi_mag_str(&x->a);
        if (!mag) break;
        if (x->a.sign < 0) {
            s = malloc(strlen(mag) + 2);
            if (s) { s[0] = '-'; strcpy(s + 1, mag); }
            free(mag);
        } else s = mag;
        break;
    }
    case NUM_RAT: {
        char *ps = nx_bi_mag_str(&x->a);
        char *qs = nx_bi_mag_str(&x->b);
        if (ps && qs) {
            s = malloc(strlen(ps) + strlen(qs) + 3);
            if (s) snprintf(s, strlen(ps) + strlen(qs) + 3, "%s%s/%s", x->a.sign < 0 ? "-" : "", ps, qs);
        }
        free(ps); free(qs);
        break;
    }
    case NUM_DEC:
        s = dec_to_str(&x->a, x->exp);
        break;
    }
    if (x->is_static) { free(s); return x->err; }
    x->cache = s;
    return s;  /* NULL only on OOM */
}

char *num_str_dup(Num x) {
    const char *s = num_str(x);
    if (!s) return NULL;
    char *c = malloc(strlen(s) + 1);
    if (c) strcpy(c, s);
    return c;
}

static char *strdup_(const char *s) {
    char *c = malloc(strlen(s) + 1);
    if (c) strcpy(c, s);
    return c;
}

static char *add_commas(char *s) {
    char *dot = strchr(s, '.');
    size_t intlen = dot ? (size_t)(dot - s) : strlen(s);
    size_t start = (s[0] == '-' || s[0] == '+') ? 1 : 0;
    size_t digits = intlen - start;
    if (digits <= 3) return s;
    size_t commas = (digits - 1) / 3;
    char *r = malloc(strlen(s) + commas + 1);
    if (!r) { free(s); return NULL; }
    size_t si = 0, ri = 0;
    while (si < start) r[ri++] = s[si++];
    size_t lead = digits % 3;
    if (lead == 0) lead = 3;
    while (si < intlen) {
        r[ri++] = s[si++];
        if (--lead == 0 && si < intlen) { r[ri++] = ','; lead = 3; }
    }
    strcpy(r + ri, s + si);
    free(s);
    return r;
}

/* print m / 10^places with every decimal spelled out */
static char *fixed_str(const BI *m, int places) {
    char *mag = nx_bi_mag_str(m);
    if (!mag) return NULL;
    int64_t nd = (int64_t)strlen(mag);
    if (m->len == 0) { nd = 1; }
    int64_t ip = nd - places;  /* integer digits */
    size_t cap = (size_t)(nd + places) + 8;
    char *s = malloc(cap);
    if (!s) { free(mag); return NULL; }
    char *p = s;
    if (m->sign < 0) *p++ = '-';
    if (ip <= 0) {
        *p++ = '0';
        if (places > 0) {
            *p++ = '.';
            for (int64_t i = 0; i < -ip; i++) *p++ = '0';
            memcpy(p, mag, (size_t)nd); p += nd;
        }
    } else {
        memcpy(p, mag, (size_t)ip); p += ip;
        if (places > 0) {
            *p++ = '.';
            memcpy(p, mag + ip, (size_t)places); p += places;
        }
    }
    *p = 0;
    free(mag);
    return s;
}

static char *fmt_base(Num x, unsigned base, bool upper) {
    Num t = num_to_int_exact(x);
    if (t->kind != NUM_INT) { free_one(t); return strdup_("error: not an integer"); }
    if (t->a.len == 0) { free_one(t); return strdup_("0"); }
    unsigned perchunk, chunk;
    switch (base) {
    case 16: perchunk = 7; chunk = 268435456u; break;  /* 16^7 */
    case 8:  perchunk = 9; chunk = 134217728u; break;  /* 8^9 */
    default: perchunk = 29; chunk = 536870912u; break;  /* 2^29 */
    }
    size_t cap = (size_t)nx_bi_digits(&t->a) * 4 + 16;  /* generous */
    char *buf = malloc(cap);
    if (!buf) { free_one(t); return NULL; }
    size_t n = 0;
    const char *hexd = upper ? "0123456789ABCDEF" : "0123456789abcdef";
    bool neg = t->a.sign < 0;
    BI *m = &t->a;
    while (m->len) {
        uint32_t r = nx_bi_divmod_small(m, chunk);
        unsigned emit = m->len ? perchunk : 0;  /* pad unless last chunk */
        if (base == 16)
            for (unsigned i = 0; i < (emit ? emit : 7); i++) {
                buf[n++] = hexd[r & 15]; r >>= 4;
                if (!emit && r == 0) break;
            }
        else if (base == 8)
            for (unsigned i = 0; i < (emit ? emit : 9); i++) {
                buf[n++] = (char)('0' + (r & 7)); r >>= 3;
                if (!emit && r == 0) break;
            }
        else
            for (unsigned i = 0; i < (emit ? emit : 29); i++) {
                buf[n++] = (char)('0' + (r & 1)); r >>= 1;
                if (!emit && r == 0) break;
            }
    }
    if (n == 0) buf[n++] = '0';
    char *s = malloc(n + 2);
    if (!s) { free(buf); free_one(t); return NULL; }
    char *p = s;
    if (neg) *p++ = '-';
    for (size_t i = 0; i < n; i++) *p++ = buf[n - 1 - i];
    *p = 0;
    free(buf); free_one(t);
    return s;
}

static char *fmt_si(Num x) {
    double d;
    if (!num_to_d(x, &d)) return num_str_dup(x);
    static const char *big[] = { "", "k", "M", "G", "T", "P", "E" };
    static const char *small[] = { "", "m", "u", "n", "p" };
    int bi_ = 0, si_ = 0;
    double a = fabs(d);
    if (a >= 1000) { while (a >= 1000 && bi_ < 6) { a /= 1000; d /= 1000; bi_++; } }
    else if (a > 0 && a < 1) { while (a < 1 && si_ < 4) { a *= 1000; d *= 1000; si_++; } }
    char buf[64];
    snprintf(buf, sizeof buf, "%.4g%s", d, si_ ? small[si_] : big[bi_]);
    return strdup_(buf);
}

char *num_fmt(Num x, const char *spec) {
    if (!x) return strdup_("(null)");
    if (x->kind == NUM_ERR) return num_str_dup(x);
    if (!spec || !*spec) return num_str_dup(x);

    bool commas = false;
    const char *p = spec;
    if (*p == ',') { commas = true; p++; }
    int places = -1;
    if (*p == '.') {
        p++;
        places = 0;
        while (*p >= '0' && *p <= '9') places = places * 10 + (*p++ - '0');
        if (places > 100000) places = 100000;
    }
    char conv = *p ? *p : (places >= 0 ? 'f' : 0);

    switch (conv) {
    case 'f': {
        if (places < 0) places = 2;
        Num r = num_round_to(x, places);
        if (r->kind == NUM_ERR) { char *s = num_str_dup(r); free_one(r); return s; }
        BI m; nx_bi_init(&m);
        int rc;
        if (r->kind == NUM_INT) {
            rc = nx_bi_copy(&m, &r->a);
            if (!rc) rc = nx_bi_mul_pow10(&m, places);
        } else { /* DEC with exp >= -places */
            rc = nx_bi_copy(&m, &r->a);
            if (!rc) rc = nx_bi_mul_pow10(&m, r->exp + places);
        }
        free_one(r);
        if (rc) { nx_bi_clear(&m); return NULL; }
        char *s = fixed_str(&m, places);
        nx_bi_clear(&m);
        if (s && commas) s = add_commas(s);
        return s;
    }
    case 'e': {
        if (places < 0) places = 6;
        Num d = nx_to_dec(x);
        if (d->kind == NUM_ERR) { char *s = num_str_dup(d); free_one(d); return s; }
        BI m; nx_bi_init(&m);
        int64_t exp = d->exp;
        int rc = nx_bi_copy(&m, &d->a);
        free_one(d);
        if (!rc) rc = nx_dec_round_bi(&m, &exp, (int64_t)places + 1);
        if (rc) { nx_bi_clear(&m); return NULL; }
        int64_t nd = m.len ? nx_bi_digits(&m) : 1;
        if (m.len && nd < places + 1) {
            rc = nx_bi_mul_pow10(&m, places + 1 - nd);
            exp -= places + 1 - nd;
            nd = places + 1;
        }
        if (rc) { nx_bi_clear(&m); return NULL; }
        char *mag = nx_bi_mag_str(&m);
        int8_t sign = m.sign;
        int64_t adj = m.len ? exp + nd - 1 : 0;
        nx_bi_clear(&m);
        if (!mag) return NULL;
        size_t need = strlen(mag);  /* zero pads out to `places` */
        if ((size_t)places + 2 > need) need = (size_t)places + 2;
        char *s = malloc(need + 32);
        if (!s) { free(mag); return NULL; }
        char *q = s;
        if (sign < 0) *q++ = '-';
        *q++ = mag[0];
        if (places > 0) {
            *q++ = '.';
            size_t have = strlen(mag) - 1;
            memcpy(q, mag + 1, have); q += have;
            for (size_t i = have; i < (size_t)places; i++) *q++ = '0';
        }
        snprintf(q, 24, "e%+lld", (long long)adj);
        free(mag);
        return s;
    }
    case 'd': {
        Num t = num_to_int_exact(x);
        if (t->kind != NUM_INT) { free_one(t); return strdup_("error: not an integer"); }
        char *s = num_str_dup(t);
        free_one(t);
        if (s && commas) s = add_commas(s);
        return s;
    }
    case 'x': return fmt_base(x, 16, false);
    case 'X': return fmt_base(x, 16, true);
    case 'o': return fmt_base(x, 8, false);
    case 'b': return fmt_base(x, 2, false);
    case 's': return fmt_si(x);
    default:  return num_str_dup(x);
    }
}

NumKind num_kind(Num x)   { return x ? x->kind : NUM_ERR; }
bool num_is_int(Num x)    { return x && x->kind == NUM_INT; }
bool num_is_rat(Num x)    { return x && x->kind == NUM_RAT; }
bool num_is_dec(Num x)    { return x && x->kind == NUM_DEC; }
bool num_is_err(Num x)    { return !x || x->kind == NUM_ERR; }

bool num_is_integer(Num x) {
    if (!x || x->kind == NUM_ERR) return false;
    if (x->kind == NUM_INT) return true;
    if (x->kind == NUM_RAT) return false;  /* always reduced, q>1 */
    return x->exp >= 0;  /* DEC is kept stripped */
}

const char *num_err_msg(Num x) {
    if (!x) return "null argument";
    return x->kind == NUM_ERR ? (x->err ? x->err : "unknown error") : "";
}

long long num_digits(Num x) {
    if (!x || x->kind == NUM_ERR) return 0;
    if (x->kind == NUM_INT) return (long long)nx_bi_digits(&x->a);
    if (x->kind == NUM_DEC) {
        if (x->a.len == 0) return 1;
        int64_t d = nx_bi_digits(&x->a) + x->exp;
        return d > 0 ? (long long)d : 1;
    }
    BI q; nx_bi_init(&q);
    if (nx_bi_divmod(&q, NULL, &x->a, &x->b)) { nx_bi_clear(&q); return 0; }
    long long d = (long long)nx_bi_digits(&q);
    nx_bi_clear(&q);
    return d;
}

Num num_numer(Num x) {
    Num e = prop1(x);
    if (e) return e;
    if (x->kind == NUM_INT) return num_copy(x);
    if (x->kind == NUM_RAT) {
        BI p; nx_bi_init(&p);
        if (nx_bi_copy(&p, &x->a)) { nx_bi_clear(&p); return NX_OOM; }
        return nx_int_from_bi(&p);
    }
    if (x->exp >= 0) return num_to_int_exact(x);
    BI p, q;
    nx_bi_init(&p); nx_bi_init(&q);
    int rc = nx_bi_copy(&p, &x->a);
    if (!rc) rc = nx_bi_set_u64(&q, 1);
    if (!rc) rc = nx_bi_mul_pow10(&q, -x->exp);
    if (rc) { nx_bi_clear(&p); nx_bi_clear(&q); return NX_OOM; }
    Num r = nx_rat_from_bi(&p, &q);
    Num n = num_numer(r);
    free_one(r);
    return n;
}

Num num_denom(Num x) {
    Num e = prop1(x);
    if (e) return e;
    if (x->kind == NUM_INT) return num_one();
    if (x->kind == NUM_RAT) {
        BI q; nx_bi_init(&q);
        if (nx_bi_copy(&q, &x->b)) { nx_bi_clear(&q); return NX_OOM; }
        return nx_int_from_bi(&q);
    }
    if (x->exp >= 0) return num_one();
    BI p, q;
    nx_bi_init(&p); nx_bi_init(&q);
    int rc = nx_bi_copy(&p, &x->a);
    if (!rc) rc = nx_bi_set_u64(&q, 1);
    if (!rc) rc = nx_bi_mul_pow10(&q, -x->exp);
    if (rc) { nx_bi_clear(&p); nx_bi_clear(&q); return NX_OOM; }
    Num r = nx_rat_from_bi(&p, &q);
    Num d = num_denom(r);
    free_one(r);
    return d;
}

void num_set_precision(int sig_digits) {
    if (sig_digits < 1) sig_digits = 1;
    if (sig_digits > 100000) sig_digits = 100000;
    nx_precision = sig_digits;
}

int num_get_precision(void) { return nx_precision; }
