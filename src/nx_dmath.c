/* the real-number stuff: sqrt, exp, ln, trig, pi, e, pow.
 * everything runs a few guard digits above the asked precision and rounds
 * back down at the end. errors just flow through, loops are capped. */
#include "nx_internal.h"
#include <math.h>

static Num round_to_prec(Num x, int prec) {
    if (!x || x->kind == NUM_ERR) return num_copy(x);
    Num d = x->kind == NUM_DEC ? num_copy(x) : nx_to_dec(x);
    if (d->kind != NUM_DEC) return d;
    BI m; nx_bi_init(&m);
    int64_t e = d->exp;
    int rc = nx_bi_copy(&m, &d->a);
    num_free(d);
    if (rc || nx_dec_round_bi(&m, &e, prec)) { nx_bi_clear(&m); return NX_OOM; }
    return nx_dec_from_bi(&m, e, false);
}

static int64_t adj_exp(Num d) {
    if (!d || d->kind != NUM_DEC || d->a.len == 0) return 0;
    return d->exp + nx_bi_digits(&d->a) - 1;
}

static bool negligible(Num term, Num sum, int W) {
    if (!term || term->kind == NUM_ERR) return true;
    if (num_is_zero(term)) return true;
    Num td = term->kind == NUM_DEC ? term : NULL;
    Num sd = sum && sum->kind == NUM_DEC ? sum : NULL;
    int64_t ta = td ? adj_exp(td) : 0;
    int64_t sa = sd ? adj_exp(sd) : 0;
    return ta < sa - W - 2;
}

Num num_sqrt(Num x) {
    Num e = nx_propagate(x, x);
    if (e) return e;
    if (num_is_zero(x)) return num_zero();
    if (num_sign(x) < 0) return nx_err("square root of a negative number");
    Num d = nx_to_dec(x);
    if (d->kind == NUM_ERR) return d;
    int64_t P = (int64_t)nx_precision + NX_GUARD;
    /* split the exponent so we take sqrt of an integer: sqrt(m*10^s) * 10^t */
    int64_t ex = d->exp;
    int64_t t = ex >= 0 ? ex / 2 : -((-ex + 1) / 2);
    int64_t s = ex - 2 * t;  /* 0 or 1 */
    BI M; nx_bi_init(&M);
    int rc = nx_bi_copy(&M, &d->a);
    num_free(d);
    if (!rc) rc = nx_bi_mul_pow10(&M, s + 2 * P);
    BI r; nx_bi_init(&r);
    if (!rc) rc = nx_bi_isqrt(&r, &M);
    nx_bi_clear(&M);
    if (rc) { nx_bi_clear(&r); return NX_OOM; }
    return nx_dec_from_bi(&r, t - P, true);
}

Num num_isqrt(Num x) {
    Num e = nx_propagate(x, x);
    if (e) return e;
    if (!num_is_integer(x)) return nx_err("isqrt of a non-integer");
    if (num_sign(x) < 0) return nx_err("isqrt of a negative number");
    Num t = num_to_int_exact(x);
    if (t->kind != NUM_INT) return t;
    BI r; nx_bi_init(&r);
    int rc = nx_bi_isqrt(&r, &t->a);
    num_free(t);
    if (rc) { nx_bi_clear(&r); return NX_OOM; }
    return nx_int_from_bi(&r);
}

static Num exp_core(Num xin, int W) {
    /* |x| <= ~2e9 assumed; works at W digits */
    int save = nx_precision;
    nx_precision = W + 6;
    Num x = nx_to_dec(xin);  /* keep the series in DEC land */
    nx_precision = save;
    if (x->kind == NUM_ERR) return x;
    double dx = 0;
    (void)num_to_d(x, &dx);
    int k = 0;
    double ax = fabs(dx);
    if (ax > 0.5) {
        k = (int)ceil(log2(ax / 0.5)) + 1;
        if (k < 0) k = 0;
        if (k > 96) { num_free(x); return nx_err("exp argument too large"); }
    }
    int Wk = W + k + 4;
    nx_precision = Wk;

    Num r;
    if (k > 0) {
        Num div = num_i(1ll << (k > 62 ? 62 : k));
        Num tmp = num_div(x, div);
        num_free(div);
        if (k > 62) {
            Num div2 = num_i(1ll << (k - 62));
            Num tmp2 = num_div(tmp, div2);
            num_free(div2, tmp);
            tmp = tmp2;
        }
        r = tmp;
    } else {
        r = num_copy(x);
    }
    num_free(x);

    /* e^r series */
    Num sum = num_one();
    Num term = num_one();
    long i = 1;
    for (; i < 100000; i++) {
        Num t1 = num_mul(term, r);
        Num di = num_i(i);
        Num t2 = num_div(t1, di);
        num_free(t1, di, term);
        term = t2;
        Num s2 = num_add(sum, term);
        num_free(sum);
        sum = s2;
        if (negligible(term, sum, Wk)) break;
    }
    num_free(term, r);

    for (int j = 0; j < k; j++) {  /* undo reduction: square */
        Num s2 = num_mul(sum, sum);
        num_free(sum);
        sum = s2;
        if (sum->kind == NUM_ERR) break;
    }
    nx_precision = save;
    Num out = round_to_prec(sum, W);
    num_free(sum);
    return out;
}

Num nx_exp_dec(Num x, int prec) { return exp_core(x, prec); }

Num num_exp(Num x) {
    Num e = nx_propagate(x, x);
    if (e) return e;
    if (num_is_zero(x)) return num_one();
    Num d = nx_to_dec(x);
    if (d->kind == NUM_ERR) return d;
    if (adj_exp(d) > 9) {  /* |x| >= 1e10: exponent blows up */
        num_free(d);
        return nx_err("exp argument too large");
    }
    Num r = exp_core(d, nx_precision + NX_GUARD);
    num_free(d);
    Num out = round_to_prec(r, nx_precision);
    num_free(r);
    return out;
}

/* newton against exp, a in [1,10): y += a*e^-y - 1 */
static Num ln_newton(Num a, int W) {
    int save = nx_precision;
    nx_precision = W + 6;
    double da = 1;
    (void)num_to_d(a, &da);
    Num y = num_d(log(da));
    /* every round doubles the good digits, the double seed gives ~15 */
    int acc = 13, iters = 0;
    while (acc < W + 6 && iters < 40) { acc *= 2; iters++; }
    for (int i = 0; i < iters; i++) {
        Num ny = num_neg(y);
        Num ey = exp_core(ny, W + 6);
        Num t1 = num_mul(a, ey);
        Num one = num_one();
        Num t2 = num_sub(t1, one);
        Num y2 = num_add(y, t2);
        num_free(ny, ey, t1, one, t2, y);
        y = y2;
        if (y->kind == NUM_ERR) break;
    }
    nx_precision = save;
    Num out = round_to_prec(y, W);
    num_free(y);
    return out;
}

static Num cached_ln10 = NULL;
static int cached_ln10_prec = 0;

static Num ln10_at(int W) {
    if (cached_ln10 && cached_ln10_prec >= W) return round_to_prec(cached_ln10, W);
    Num ten = num_i(10);
    Num l = ln_newton(ten, W);
    num_free(ten);
    if (l->kind == NUM_ERR) return l;
    num_free(cached_ln10);
    cached_ln10 = num_copy(l);
    cached_ln10_prec = W;
    return l;
}

static Num ln_core(Num x, int W) {  /* x > 0, any kind */
    Num d = nx_to_dec(x);
    if (d->kind == NUM_ERR) return d;
    /* x = a * 10^g, a in [1,10) */
    int64_t g = adj_exp(d);
    Num a;
    {
        BI m; nx_bi_init(&m);
        if (nx_bi_copy(&m, &d->a)) { nx_bi_clear(&m); num_free(d); return NX_OOM; }
        int64_t ae = -(nx_bi_digits(&d->a) - 1);
        num_free(d);
        a = nx_dec_from_bi(&m, ae, false);
    }
    if (a->kind == NUM_ERR) return a;

    int save = nx_precision;
    nx_precision = W + 6;
    Num la;
    Num one = num_one();
    la = num_eq(a, one) ? num_zero() : ln_newton(a, W + 6);
    num_free(one);
    Num result;
    if (g == 0) {
        result = num_copy(la);
    } else {
        Num l10 = ln10_at(W + 6);
        Num gg = num_i((long long)g);
        Num t = num_mul(gg, l10);
        result = num_add(la, t);
        num_free(l10, gg, t);
    }
    num_free(a, la);
    nx_precision = save;
    Num out = round_to_prec(result, W);
    num_free(result);
    return out;
}

Num nx_ln_dec(Num x, int prec) { return ln_core(x, prec); }

Num num_ln(Num x) {
    Num e = nx_propagate(x, x);
    if (e) return e;
    if (num_sign(x) <= 0) return nx_err("log of a non-positive number");
    Num one = num_one();
    bool isone = num_eq(x, one);
    num_free(one);
    if (isone) return num_zero();
    Num r = ln_core(x, nx_precision + NX_GUARD);
    Num out = round_to_prec(r, nx_precision);
    num_free(r);
    return out;
}

static Num log_ratio(Num x, Num base_ln_of, int wantW) {
    int W = wantW + NX_GUARD;
    Num lx = ln_core(x, W + 4);
    Num lb = ln_core(base_ln_of, W + 4);
    int save = nx_precision;
    nx_precision = W + 4;
    Num r = num_div(lx, lb);
    nx_precision = save;
    num_free(lx, lb);
    Num out = round_to_prec(r, wantW);
    num_free(r);
    return out;
}

Num num_log10(Num x) {
    Num e = nx_propagate(x, x);
    if (e) return e;
    if (num_sign(x) <= 0) return nx_err("log of a non-positive number");
    Num ten = num_i(10);
    Num r = log_ratio(x, ten, nx_precision);
    num_free(ten);
    return r;
}

Num num_log2(Num x) {
    Num e = nx_propagate(x, x);
    if (e) return e;
    if (num_sign(x) <= 0) return nx_err("log of a non-positive number");
    Num two = num_i(2);
    Num r = log_ratio(x, two, nx_precision);
    num_free(two);
    return r;
}

Num num_log(Num x, Num base) {
    Num e = nx_propagate(x, base);
    if (e) return e;
    if (num_sign(x) <= 0 || num_sign(base) <= 0)
        return nx_err("log of a non-positive number");
    Num one = num_one();
    bool bad = num_eq(base, one);
    num_free(one);
    if (bad) return nx_err("log base 1");
    return log_ratio(x, base, nx_precision);
}

/* S/q - S/(3q^3) + S/(5q^5) - ... all in integers */
static int machin_atan_inv(BI *acc, int64_t S_digits, uint32_t q) {
    BI t; nx_bi_init(&t);
    int rc = nx_bi_set_u64(&t, 1);
    if (!rc) rc = nx_bi_mul_pow10(&t, S_digits);
    uint32_t q2 = q * q;  /* < 1e9 for 5,239 */
    acc->len = 0; acc->sign = 0;
    uint32_t k = 0;
    BI term; nx_bi_init(&term);
    while (!rc) {
        nx_bi_divmod_small(&t, k == 0 ? q : q2);
        if (t.len == 0) break;
        rc = nx_bi_copy(&term, &t);
        if (rc) break;
        nx_bi_divmod_small(&term, 2 * k + 1);
        term.sign = (int8_t)(term.len ? ((k & 1) ? -1 : 1) : 0);
        rc = nx_bi_add(acc, acc, &term);
        k++;
        if (k > 100000000u) break;
    }
    nx_bi_clear(&t); nx_bi_clear(&term);
    return rc;
}

static Num cached_pi = NULL;
static int cached_pi_prec = 0;

Num nx_pi_prec(int prec) {
    if (cached_pi && cached_pi_prec >= prec) return round_to_prec(cached_pi, prec);
    int64_t S = (int64_t)prec + NX_GUARD + 5;
    BI a5, a239, r;
    nx_bi_init(&a5); nx_bi_init(&a239); nx_bi_init(&r);
    int rc = machin_atan_inv(&a5, S, 5);
    if (!rc) rc = machin_atan_inv(&a239, S, 239);
    if (!rc) rc = nx_bi_mul_small(&a5, 16);
    if (!rc) rc = nx_bi_mul_small(&a239, 4);
    if (!rc) rc = nx_bi_sub(&r, &a5, &a239);
    nx_bi_clear(&a5); nx_bi_clear(&a239);
    if (rc) { nx_bi_clear(&r); return NX_OOM; }
    Num pi = nx_dec_from_bi(&r, -S, false);
    Num out = round_to_prec(pi, prec);
    if (out->kind != NUM_ERR) {
        num_free(cached_pi);
        cached_pi = num_copy(pi);
        cached_pi_prec = prec;
    }
    num_free(pi);
    return out;
}

Num num_pi(void) { return nx_pi_prec(nx_precision); }

static Num cached_e = NULL;
static int cached_e_prec = 0;

Num num_e(void) {
    int prec = nx_precision;
    if (cached_e && cached_e_prec >= prec) return round_to_prec(cached_e, prec);
    Num one = num_one();
    Num r = exp_core(one, prec + NX_GUARD);
    num_free(one);
    Num out = round_to_prec(r, prec);
    if (out->kind != NUM_ERR) {
        num_free(cached_e);
        cached_e = num_copy(r);
        cached_e_prec = prec;
    }
    num_free(r);
    return out;
}

/* fold x into [-pi, pi]. NULL return = ok */
static Num trig_reduce(Num x, int W, Num *out_r) {
    Num d = nx_to_dec(x);
    if (d->kind == NUM_ERR) return d;
    int64_t mag = adj_exp(d);
    if (mag > 40) { num_free(d); return nx_err("trig argument too large"); }
    int Wr = W + (int)(mag > 0 ? mag : 0) + 8;
    int save = nx_precision;
    nx_precision = Wr;
    Num pi = nx_pi_prec(Wr);
    Num two = num_i(2);
    Num twopi = num_mul(two, pi);
    Num q = num_div(d, twopi);
    Num n = num_round(q);
    Num t = num_mul(n, twopi);
    Num r = num_sub(d, t);
    num_free(pi, two, twopi, q, n, t, d);
    nx_precision = save;
    if (r->kind == NUM_ERR) return r;
    *out_r = r;
    return NULL;
}

static Num sincos_series(Num r, int W, bool is_sin) {
    int save = nx_precision;
    nx_precision = W + 6;
    Num r2 = num_mul(r, r);
    Num term = is_sin ? num_copy(r) : num_one();
    Num sum = num_copy(term);
    for (long k = 1; k < 100000; k++) {
        long a = is_sin ? 2 * k : 2 * k - 1;
        long b = is_sin ? 2 * k + 1 : 2 * k;
        Num t1 = num_mul(term, r2);
        Num dab = num_i(a * b);
        Num t2 = num_div(t1, dab);
        Num t3 = num_neg(t2);
        num_free(t1, dab, t2, term);
        term = t3;
        Num s2 = num_add(sum, term);
        num_free(sum);
        sum = s2;
        if (negligible(term, sum, W + 6)) break;
    }
    num_free(r2, term);
    nx_precision = save;
    Num out = round_to_prec(sum, W);
    num_free(sum);
    return out;
}

static Num sin_or_cos(Num x, bool is_sin) {
    Num e = nx_propagate(x, x);
    if (e) return e;
    int W = nx_precision + NX_GUARD;
    if (num_is_zero(x)) return is_sin ? num_zero() : num_one();
    Num r = NULL;
    Num err = trig_reduce(x, W, &r);
    if (err) return err;
    Num out = sincos_series(r, W, is_sin);
    num_free(r);
    Num fin = round_to_prec(out, nx_precision);
    num_free(out);
    return fin;
}

Num num_sin(Num x) { return sin_or_cos(x, true); }
Num num_cos(Num x) { return sin_or_cos(x, false); }

Num num_tan(Num x) {
    Num e = nx_propagate(x, x);
    if (e) return e;
    int save = nx_precision;
    nx_precision = save + NX_GUARD;
    Num s = num_sin(x);
    Num c = num_cos(x);
    if (num_is_zero(c)) {
        num_free(s, c);
        nx_precision = save;
        return nx_err("tan undefined (cos is zero)");
    }
    Num r = num_div(s, c);
    num_free(s, c);
    nx_precision = save;
    Num out = round_to_prec(r, save);
    num_free(r);
    return out;
}

/* atan on [0,1]: shrink with half-angle until the series converges fast */
static Num atan_core(Num x, int W) {
    int save = nx_precision;
    nx_precision = W + 6;
    Num v = nx_to_dec(x);  /* keep the series in DEC land */
    int count = 0;
    Num small = num("0.05");
    Num one = num_one();
    while (count < 8 && num_gt(v, small)) {
        /* v = v / (1 + sqrt(1 + v^2)) */
        Num v2 = num_mul(v, v);
        Num s1 = num_add(one, v2);
        Num sq = num_sqrt(s1);
        Num dn = num_add(one, sq);
        Num nv = num_div(v, dn);
        num_free(v2, s1, sq, dn, v);
        v = nv;
        count++;
        if (v->kind == NUM_ERR) break;
    }
    num_free(small);
    /* v - v^3/3 + v^5/5 - ... */
    Num v2 = num_mul(v, v);
    Num pw = num_copy(v);
    Num sum = num_copy(v);
    for (long k = 1; k < 100000; k++) {
        Num t1 = num_mul(pw, v2);
        Num t2 = num_neg(t1);
        num_free(t1, pw);
        pw = t2;
        Num dk = num_i(2 * k + 1);
        Num term = num_div(pw, dk);
        Num s2 = num_add(sum, term);
        bool done = negligible(term, s2, W + 6);
        num_free(dk, term, sum);
        sum = s2;
        if (done) break;
    }
    num_free(v, v2, pw, one);
    /* every reduction halved the angle */
    for (int i = 0; i < count; i++) {
        Num two = num_i(2);
        Num s2 = num_mul(sum, two);
        num_free(two, sum);
        sum = s2;
    }
    nx_precision = save;
    Num out = round_to_prec(sum, W);
    num_free(sum);
    return out;
}

Num num_atan(Num x) {
    Num e = nx_propagate(x, x);
    if (e) return e;
    if (num_is_zero(x)) return num_zero();
    int W = nx_precision + NX_GUARD;
    int save = nx_precision;
    nx_precision = W + 6;
    Num ax = num_abs(x);
    Num one = num_one();
    Num r;
    if (num_gt(ax, one)) {
        Num inv = num_div(one, ax);
        Num at = atan_core(inv, W + 4);
        Num pi = nx_pi_prec(W + 4);
        Num two = num_i(2);
        Num half = num_div(pi, two);
        r = num_sub(half, at);
        num_free(inv, at, pi, two, half);
    } else {
        r = atan_core(ax, W + 4);
    }
    num_free(ax, one);
    if (num_sign(x) < 0 && r->kind != NUM_ERR) {
        Num nr = num_neg(r);
        num_free(r);
        r = nr;
    }
    nx_precision = save;
    Num out = round_to_prec(r, save);
    num_free(r);
    return out;
}

Num num_asin(Num x) {
    Num e = nx_propagate(x, x);
    if (e) return e;
    Num one = num_one();
    Num ax = num_abs(x);
    int c = num_cmp(ax, one);
    num_free(ax);
    if (c == 1 || c == 2) { num_free(one); return nx_err("asin domain: |x| must be <= 1"); }
    if (c == 0) {
        num_free(one);
        Num pi = num_pi();
        Num two = num_i(2);
        Num half = num_div(pi, two);
        num_free(pi, two);
        if (num_sign(x) < 0) { Num n = num_neg(half); num_free(half); return n; }
        return half;
    }
    if (num_is_zero(x)) { num_free(one); return num_zero(); }
    int save = nx_precision;
    nx_precision = save + NX_GUARD + 6;
    /* asin(x) = atan(x / sqrt(1 - x^2)) */
    Num x2 = num_mul(x, x);
    Num d = num_sub(one, x2);
    Num sq = num_sqrt(d);
    Num arg = num_div(x, sq);
    Num r = num_atan(arg);
    num_free(one, x2, d, sq, arg);
    nx_precision = save;
    Num out = round_to_prec(r, save);
    num_free(r);
    return out;
}

Num num_acos(Num x) {
    Num e = nx_propagate(x, x);
    if (e) return e;
    Num one = num_one();
    Num ax = num_abs(x);
    int c = num_cmp(ax, one);
    num_free(ax, one);
    if (c == 1 || c == 2) return nx_err("acos domain: |x| must be <= 1");
    int save = nx_precision;
    nx_precision = save + NX_GUARD + 6;
    Num as = num_asin(x);
    Num pi = num_pi();
    Num two = num_i(2);
    Num half = num_div(pi, two);
    Num r = num_sub(half, as);
    num_free(as, pi, two, half);
    nx_precision = save;
    Num out = round_to_prec(r, save);
    num_free(r);
    return out;
}

Num num_atan2(Num y, Num x) {
    Num e = nx_propagate(y, x);
    if (e) return e;
    int sx = num_sign(x), sy = num_sign(y);
    if (sx == 0 && sy == 0) return nx_err("atan2(0, 0) is undefined");
    if (sx == 0) {
        Num pi = num_pi();
        Num two = num_i(2);
        Num half = num_div(pi, two);
        num_free(pi, two);
        if (sy < 0) { Num n = num_neg(half); num_free(half); return n; }
        return half;
    }
    if (sx > 0) {
        Num q = num_div(y, x);
        Num r = num_atan(q);
        num_free(q);
        return r;
    }
    /* x < 0: atan(y/x) + pi (y >= 0) or - pi (y < 0) */
    int save = nx_precision;
    nx_precision = save + NX_GUARD;
    Num q = num_div(y, x);
    Num at = num_atan(q);
    Num pi = num_pi();
    Num r = sy < 0 ? num_sub(at, pi) : num_add(at, pi);
    num_free(q, at, pi);
    nx_precision = save;
    Num out = round_to_prec(r, save);
    num_free(r);
    return out;
}

/* (p/q)^e exactly, e > 0 */
static int bi_binpow(BI *rp, BI *rq, const BI *p, const BI *q, unsigned long long e) {
    BI bp, bq;
    nx_bi_init(&bp); nx_bi_init(&bq);
    int rc = nx_bi_copy(&bp, p);
    if (!rc) rc = nx_bi_copy(&bq, q);
    if (!rc) rc = nx_bi_set_u64(rp, 1);
    if (!rc) rc = nx_bi_set_u64(rq, 1);
    while (!rc && e) {
        if (e & 1) {
            rc = nx_bi_mul(rp, rp, &bp);
            if (!rc) rc = nx_bi_mul(rq, rq, &bq);
        }
        e >>= 1;
        if (e && !rc) {
            rc = nx_bi_mul(&bp, &bp, &bp);
            if (!rc) rc = nx_bi_mul(&bq, &bq, &bq);
        }
    }
    nx_bi_clear(&bp); nx_bi_clear(&bq);
    return rc;
}

Num num_pow(Num base, Num expn) {
    Num e = nx_propagate(base, expn);
    if (e) return e;

    if (num_is_zero(expn)) {
        return num_one();  /* 0^0 = 1 by convention */
    }
    if (num_is_zero(base)) {
        if (num_sign(expn) < 0) return nx_err("zero to a negative power");
        return num_zero();
    }

    if (num_is_integer(expn)) {
        long long ei;
        if (!num_to_i(expn, &ei)) {
            Num one = num_one();
            Num none = num_i(-1);
            int cb1 = num_cmp(base, one);
            int cbm1 = num_cmp(base, none);
            num_free(one, none);
            if (cb1 == 0) return num_one();
            if (cbm1 == 0) {  /* (-1)^e: parity */
                Num two = num_i(2);
                Num m = num_mod(expn, two);
                bool even = num_is_zero(m);
                num_free(two, m);
                return even ? num_one() : num_i(-1);
            }
            return nx_err("exponent too large");
        }
        if (ei > 2000000000ll || ei < -2000000000ll)
            return nx_err("exponent too large");
        bool neg = ei < 0;
        unsigned long long ue = neg ? (unsigned long long)(-ei) : (unsigned long long)ei;

        if (base->kind == NUM_INT || base->kind == NUM_RAT) {
            const BI *p = &base->a;
            static uint32_t onelimb[1] = { 1 };
            static BI one_bi = { onelimb, 1, 1, 1 };
            const BI *q = base->kind == NUM_RAT ? &base->b : &one_bi;
            BI rp, rq;
            nx_bi_init(&rp); nx_bi_init(&rq);
            if (bi_binpow(&rp, &rq, p, q, ue)) {
                nx_bi_clear(&rp); nx_bi_clear(&rq);
                return NX_OOM;
            }
            if (neg) nx_bi_swap(&rp, &rq);
            return nx_rat_from_bi(&rp, &rq);
        }
        /* decimal base: rounded square-and-multiply */
        int bits = 0;
        for (unsigned long long t = ue; t; t >>= 1) bits++;
        int save = nx_precision;
        nx_precision = save + NX_GUARD + bits + 2;
        Num acc = num_one();
        Num sq = num_copy(base);
        unsigned long long t = ue;
        while (t) {
            if (t & 1) {
                Num a2 = num_mul(acc, sq);
                num_free(acc);
                acc = a2;
            }
            t >>= 1;
            if (t) {
                Num s2 = num_mul(sq, sq);
                num_free(sq);
                sq = s2;
            }
        }
        num_free(sq);
        if (neg) {
            Num inv = num_inv(acc);
            num_free(acc);
            acc = inv;
        }
        nx_precision = save;
        Num out = round_to_prec(acc, save);
        num_free(acc);
        return out;
    }

    /* fractional exponent: base must be positive */
    if (num_sign(base) < 0)
        return nx_err("negative base with a fractional exponent");
    int save = nx_precision;
    int W = save + NX_GUARD;
    nx_precision = W + 6;
    Num lb = ln_core(base, W + 6);
    Num t = num_mul(expn, lb);
    Num r;
    Num td = nx_to_dec(t);
    if (td->kind != NUM_ERR && adj_exp(td) > 9) {
        r = nx_err("exp argument too large");
    } else {
        r = exp_core(td, W);
    }
    num_free(lb, t, td);
    nx_precision = save;
    Num out = round_to_prec(r, save);
    num_free(r);
    return out;
}

Num num_root(Num x, int n) {
    Num e = nx_propagate(x, x);
    if (e) return e;
    if (n == 0) return nx_err("zeroth root");
    if (n < 0) {
        Num r = num_root(x, -n);
        Num inv = num_inv(r);
        num_free(r);
        return inv;
    }
    if (n == 1) return num_copy(x);
    if (num_is_zero(x)) return num_zero();
    if (num_sign(x) < 0) {
        if (n % 2 == 0) return nx_err("even root of a negative number");
        Num ax = num_abs(x);
        Num r = num_root(ax, n);
        Num nr = num_neg(r);
        num_free(ax, r);
        return nr;
    }
    if (n == 2) return num_sqrt(x);
    Num en = num_frac(1, n);
    Num r = num_pow(x, en);
    num_free(en);
    return r;
}
