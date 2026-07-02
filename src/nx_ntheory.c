/* integer extras: gcd, factorial, fib, primes, modpow, random, bitwise */
#include "nx_internal.h"
#include <time.h>

#if defined(__APPLE__) || defined(__FreeBSD__) || defined(__OpenBSD__)
#include <stdlib.h>
#define NX_HAVE_ARC4 1
#endif

static Num want_int(Num x, const char *what) {
    if (!x) return nx_err("null argument");
    if (x->kind == NUM_ERR) return num_copy(x);
    if (!num_is_integer(x)) return nx_errf("%s requires an integer", what);
    return num_to_int_exact(x);
}

Num num_gcd(Num a, Num b) {
    Num ia = want_int(a, "gcd");
    if (ia->kind == NUM_ERR) return ia;
    Num ib = want_int(b, "gcd");
    if (ib->kind == NUM_ERR) { num_free(ia); return ib; }
    BI g; nx_bi_init(&g);
    int rc = nx_bi_gcd(&g, &ia->a, &ib->a);
    num_free(ia, ib);
    if (rc) { nx_bi_clear(&g); return NX_OOM; }
    return nx_int_from_bi(&g);
}

Num num_lcm(Num a, Num b) {
    Num ia = want_int(a, "lcm");
    if (ia->kind == NUM_ERR) return ia;
    Num ib = want_int(b, "lcm");
    if (ib->kind == NUM_ERR) { num_free(ia); return ib; }
    if (num_is_zero(ia) || num_is_zero(ib)) {
        num_free(ia, ib);
        return num_zero();
    }
    BI g, t, l;
    nx_bi_init(&g); nx_bi_init(&t); nx_bi_init(&l);
    int rc = nx_bi_gcd(&g, &ia->a, &ib->a);
    if (!rc) rc = nx_bi_divmod(&t, NULL, &ia->a, &g);
    if (!rc) rc = nx_bi_mul(&l, &t, &ib->a);
    num_free(ia, ib);
    nx_bi_clear(&g); nx_bi_clear(&t);
    if (rc) { nx_bi_clear(&l); return NX_OOM; }
    l.sign = (int8_t)(l.len ? 1 : 0);
    return nx_int_from_bi(&l);
}

Num num_factorial(unsigned n) {
    BI r; nx_bi_init(&r);
    if (nx_bi_set_u64(&r, 1)) { nx_bi_clear(&r); return NX_OOM; }
    /* multiply a run of small factors in one go */
    uint64_t batch = 1;
    for (unsigned i = 2; i <= n; i++) {
        if (batch * i < NX_BASE) {
            batch *= i;
        } else {
            if (nx_bi_mul_small(&r, (uint32_t)batch)) { nx_bi_clear(&r); return NX_OOM; }
            batch = i;
            if (batch >= NX_BASE) {
                BI f; nx_bi_init(&f);
                if (nx_bi_set_u64(&f, batch) || nx_bi_mul(&r, &r, &f)) {
                    nx_bi_clear(&f); nx_bi_clear(&r);
                    return NX_OOM;
                }
                nx_bi_clear(&f);
                batch = 1;
            }
        }
    }
    if (batch > 1 && nx_bi_mul_small(&r, (uint32_t)batch)) {
        nx_bi_clear(&r);
        return NX_OOM;
    }
    return nx_int_from_bi(&r);
}

Num num_binomial(unsigned n, unsigned k) {
    if (k > n) return num_zero();
    if (k > n - k) k = n - k;
    BI c; nx_bi_init(&c);
    if (nx_bi_set_u64(&c, 1)) { nx_bi_clear(&c); return NX_OOM; }
    int rc = NX_OK;
    for (unsigned i = 1; i <= k && !rc; i++) {
        uint64_t f = (uint64_t)(n - k) + i;
        if (f < NX_BASE) rc = nx_bi_mul_small(&c, (uint32_t)f);
        else {
            BI bf; nx_bi_init(&bf);
            rc = nx_bi_set_u64(&bf, f);
            if (!rc) rc = nx_bi_mul(&c, &c, &bf);
            nx_bi_clear(&bf);
        }
        if (rc) break;
        if (i < NX_BASE) nx_bi_divmod_small(&c, i);  /* always exact */
        else {
            BI bi_, q;
            nx_bi_init(&bi_); nx_bi_init(&q);
            rc = nx_bi_set_u64(&bi_, i);
            if (!rc) rc = nx_bi_divmod(&q, NULL, &c, &bi_);
            if (!rc) nx_bi_swap(&c, &q);
            nx_bi_clear(&bi_); nx_bi_clear(&q);
        }
    }
    if (rc) { nx_bi_clear(&c); return NX_OOM; }
    return nx_int_from_bi(&c);
}

Num num_fib(unsigned n) {
    /* fast doubling: F(2k) = F(k)(2F(k+1)-F(k)), F(2k+1) = F(k)^2+F(k+1)^2 */
    BI fa, fb, t1, t2, t3;
    nx_bi_init(&fa); nx_bi_init(&fb);
    nx_bi_init(&t1); nx_bi_init(&t2); nx_bi_init(&t3);
    int rc = nx_bi_set_u64(&fa, 0);
    if (!rc) rc = nx_bi_set_u64(&fb, 1);
    int bits = 0;
    for (unsigned t = n; t; t >>= 1) bits++;
    for (int i = bits - 1; i >= 0 && !rc; i--) {
        rc = nx_bi_add(&t1, &fb, &fb);
        if (!rc) rc = nx_bi_sub(&t1, &t1, &fa);
        if (!rc) rc = nx_bi_mul(&t1, &t1, &fa);
        if (!rc) rc = nx_bi_mul(&t2, &fa, &fa);
        if (!rc) rc = nx_bi_mul(&t3, &fb, &fb);
        if (!rc) rc = nx_bi_add(&t2, &t2, &t3);
        if (rc) break;
        if ((n >> i) & 1) {
            rc = nx_bi_add(&t3, &t1, &t2);
            nx_bi_swap(&fa, &t2);
            nx_bi_swap(&fb, &t3);
        } else {
            nx_bi_swap(&fa, &t1);
            nx_bi_swap(&fb, &t2);
        }
    }
    nx_bi_clear(&fb); nx_bi_clear(&t1); nx_bi_clear(&t2); nx_bi_clear(&t3);
    if (rc) { nx_bi_clear(&fa); return NX_OOM; }
    return nx_int_from_bi(&fa);
}

static int bi_modpow(BI *r, const BI *b, const BI *e, const BI *m) {
    BI base, ecpy, res, t;
    nx_bi_init(&base); nx_bi_init(&ecpy); nx_bi_init(&res); nx_bi_init(&t);
    int rc = nx_bi_divmod(NULL, &base, b, m);
    if (!rc && base.sign < 0) rc = nx_bi_add(&base, &base, m);  /* nonneg */
    if (!rc) rc = nx_bi_copy(&ecpy, e);
    if (!rc) rc = nx_bi_set_u64(&res, 1);
    ecpy.sign = (int8_t)(ecpy.len ? 1 : 0);
    while (!rc && ecpy.len) {
        uint32_t chunk = nx_bi_divmod_small(&ecpy, 536870912u);  /* 2^29 */
        int nbits = ecpy.len ? 29 : 0;
        if (!nbits) { uint32_t c = chunk; while (c) { nbits++; c >>= 1; } }
        for (int i = 0; i < nbits && !rc; i++) {
            if (chunk & (1u << i)) {
                rc = nx_bi_mul(&t, &res, &base);
                if (!rc) rc = nx_bi_divmod(NULL, &res, &t, m);
                if (!rc && res.sign < 0) res.sign = 1;
            }
            if (!rc && (i + 1 < nbits || ecpy.len)) {
                rc = nx_bi_mul(&t, &base, &base);
                if (!rc) rc = nx_bi_divmod(NULL, &base, &t, m);
            }
        }
    }
    nx_bi_clear(&base); nx_bi_clear(&ecpy); nx_bi_clear(&t);
    if (rc) { nx_bi_clear(&res); return rc; }
    nx_bi_clear(r);
    nx_bi_swap(r, &res);
    return NX_OK;
}

Num num_modpow(Num base, Num exp, Num mod) {
    Num ib = want_int(base, "modpow");
    if (ib->kind == NUM_ERR) return ib;
    Num ie = want_int(exp, "modpow");
    if (ie->kind == NUM_ERR) { num_free(ib); return ie; }
    Num im = want_int(mod, "modpow");
    if (im->kind == NUM_ERR) { num_free(ib, ie); return im; }
    if (num_is_zero(im)) { num_free(ib, ie, im); return nx_err("modpow with zero modulus"); }
    if (num_is_neg(ie)) { num_free(ib, ie, im); return nx_err("modpow with negative exponent"); }
    BI m; nx_bi_init(&m);
    int rc = nx_bi_copy(&m, &im->a);
    m.sign = 1;
    BI r; nx_bi_init(&r);
    if (!rc) rc = bi_modpow(&r, &ib->a, &ie->a, &m);
    num_free(ib, ie, im);
    nx_bi_clear(&m);
    if (rc) { nx_bi_clear(&r); return NX_OOM; }
    return nx_int_from_bi(&r);
}

static const uint32_t SMALL_PRIMES[] = {
    2,3,5,7,11,13,17,19,23,29,31,37,41,43,47,53,59,61,67,71,73,79,83,89,97,
    101,103,107,109,113,127,131,137,139,149,151,157,163,167,173,179,181,191,
    193,197,199,211,223,227,229,233,239,241,251
};
#define N_SMALL (sizeof SMALL_PRIMES / sizeof *SMALL_PRIMES)

/* one miller-rabin round */
static int mr_round(const BI *n, uint32_t a, bool *composite) {
    /* n-1 = d * 2^s */
    BI nm1, d, x, t;
    nx_bi_init(&nm1); nx_bi_init(&d); nx_bi_init(&x); nx_bi_init(&t);
    BI one; nx_bi_init(&one);
    int rc = nx_bi_set_u64(&one, 1);
    if (!rc) rc = nx_bi_sub(&nm1, n, &one);
    if (!rc) rc = nx_bi_copy(&d, &nm1);
    int64_t s = 0;
    while (!rc && d.len && (d.limb[0] & 1) == 0) {
        nx_bi_divmod_small(&d, 2);
        s++;
    }
    BI ba; nx_bi_init(&ba);
    if (!rc) rc = nx_bi_set_u64(&ba, a);
    if (!rc) rc = bi_modpow(&x, &ba, &d, n);
    nx_bi_clear(&ba);
    if (!rc) {
        *composite = true;
        if (nx_bi_is_one(&x) || nx_bi_cmp(&x, &nm1) == 0) *composite = false;
        else {
            for (int64_t i = 1; i < s; i++) {
                rc = nx_bi_mul(&t, &x, &x);
                if (!rc) rc = nx_bi_divmod(NULL, &x, &t, n);
                if (rc) break;
                if (nx_bi_cmp(&x, &nm1) == 0) { *composite = false; break; }
                if (nx_bi_is_one(&x)) break;  /* definitely composite */
            }
        }
    }
    nx_bi_clear(&nm1); nx_bi_clear(&d); nx_bi_clear(&x);
    nx_bi_clear(&t); nx_bi_clear(&one);
    return rc;
}

bool num_is_prime(Num x) {
    if (!x || x->kind == NUM_ERR || !num_is_integer(x)) return false;
    Num t = num_to_int_exact(x);
    if (t->kind != NUM_INT) { num_free(t); return false; }
    bool result = false;
    const BI *n = &t->a;
    do {
        if (n->sign <= 0) break;
        uint64_t v;
        if (nx_bi_fits_u64(n, &v) && v < 4) { result = v == 2 || v == 3; break; }
        bool small_factor = false;
        for (size_t i = 0; i < N_SMALL; i++) {
            BI c; nx_bi_init(&c);
            if (nx_bi_copy(&c, n)) { nx_bi_clear(&c); small_factor = true; break; }
            uint32_t r = nx_bi_divmod_small(&c, SMALL_PRIMES[i]);
            bool was_p_itself = c.len == 1 && c.limb[0] == 1 && r == 0;
            /* quotient 1 + remainder 0 means n IS that prime */
            nx_bi_clear(&c);
            if (r == 0) {
                if (was_p_itself) { result = true; }
                small_factor = true;
                break;
            }
        }
        if (small_factor) break;
        /* first 13 bases make this deterministic below 3.3e24 */
        static const uint32_t MR_BASES[] = {
            2,3,5,7,11,13,17,19,23,29,31,37,41,43,47,53,59,61,67,71
        };
        result = true;
        for (size_t i = 0; i < sizeof MR_BASES / sizeof *MR_BASES; i++) {
            bool composite = false;
            if (mr_round(n, MR_BASES[i], &composite) || composite) {
                result = false;
                break;
            }
        }
    } while (0);
    num_free(t);
    return result;
}

Num num_next_prime(Num x) {
    Num e = nx_propagate(x, x);
    if (e) return e;
    Num f = num_floor(x);
    if (f->kind != NUM_INT) return f;
    Num two = num_i(2);
    if (num_lt(f, two)) { num_free(f); return two; }
    num_free(two);
    Num one = num_one();
    Num c = num_add(f, one);
    num_free(f);
    {
        Num t2 = num_i(2);
        Num m = num_mod(c, t2);
        if (num_is_zero(m)) {
            Num c2 = num_add(c, one);
            num_free(c);
            c = c2;
        }
        num_free(t2, m);
    }
    for (long guard = 0; guard < 10000000L; guard++) {
        if (c->kind == NUM_ERR) break;
        if (num_is_prime(c)) { num_free(one); return c; }
        Num t2 = num_i(2);
        Num c2 = num_add(c, t2);
        num_free(t2, c);
        c = c2;
    }
    num_free(one, c);
    return nx_err("next_prime: search limit exceeded");
}

static uint32_t nx_rand32(void) {
#ifdef NX_HAVE_ARC4
    return arc4random();
#else
    static uint64_t rng_state;
    if (!rng_state) {
        rng_state = (uint64_t)time(NULL) ^ ((uint64_t)clock() << 32) ^ 0x9e3779b97f4a7c15ull;
    }
    rng_state ^= rng_state << 13;
    rng_state ^= rng_state >> 7;
    rng_state ^= rng_state << 17;
    return (uint32_t)(rng_state >> 32);
#endif
}

static uint32_t rand_below(uint32_t n) {  /* uniform in [0, n) */
    uint32_t lim = UINT32_MAX - UINT32_MAX % n;
    uint32_t v;
    do { v = nx_rand32(); } while (v >= lim);
    return v % n;
}

Num num_rand_digits(int ndigits) {
    if (ndigits < 1) return nx_err("rand_digits needs at least 1 digit");
    char *buf = malloc((size_t)ndigits);
    if (!buf) return NX_OOM;
    buf[0] = (char)('1' + rand_below(9));
    for (int i = 1; i < ndigits; i++) buf[i] = (char)('0' + rand_below(10));
    BI r; nx_bi_init(&r);
    int rc = nx_bi_from_digits(&r, buf, (size_t)ndigits);
    free(buf);
    if (rc) { nx_bi_clear(&r); return NX_OOM; }
    return nx_int_from_bi(&r);
}

Num num_rand_range(Num lo, Num hi) {
    Num il = want_int(lo, "rand_range");
    if (il->kind == NUM_ERR) return il;
    Num ih = want_int(hi, "rand_range");
    if (ih->kind == NUM_ERR) { num_free(il); return ih; }
    if (num_gt(il, ih)) { num_free(il, ih); return nx_err("rand_range: lo > hi"); }
    Num one = num_one();
    Num span0 = num_sub(ih, il);
    Num span = num_add(span0, one);
    num_free(ih, span0, one);
    if (span->kind != NUM_INT) { num_free(il); return span; }
    int64_t k = nx_bi_digits(&span->a);
    /* rejection sampling, acceptance is at worst ~10% */
    char *buf = malloc((size_t)k);
    if (!buf) { num_free(il, span); return NX_OOM; }
    Num r = NULL;
    for (int tries = 0; tries < 200; tries++) {
        for (int64_t i = 0; i < k; i++) buf[i] = (char)('0' + rand_below(10));
        BI cand; nx_bi_init(&cand);
        if (nx_bi_from_digits(&cand, buf, (size_t)k)) { nx_bi_clear(&cand); break; }
        Num c = nx_int_from_bi(&cand);
        if (num_lt(c, span)) { r = c; break; }
        num_free(c);
    }
    free(buf);
    num_free(span);
    if (!r) { num_free(il); return nx_err("rand_range: sampling failed"); }
    Num out = num_add(il, r);
    num_free(il, r);
    return out;
}

#define CHUNK_BITS 29
#define CHUNK_VAL  536870912u  /* 2^29 */
#define CHUNK_MASK (CHUNK_VAL - 1u)

static uint32_t *to_chunks(const BI *x, size_t *outn) {
    BI c; nx_bi_init(&c);
    if (nx_bi_copy(&c, x)) { nx_bi_clear(&c); return NULL; }
    c.sign = (int8_t)(c.len ? 1 : 0);
    size_t cap = (size_t)(x->len ? x->len : 1) * 2 + 2, n = 0;
    uint32_t *ch = malloc(cap * sizeof *ch);
    if (!ch) { nx_bi_clear(&c); return NULL; }
    while (c.len) {
        if (n == cap) {
            cap *= 2;
            uint32_t *p = realloc(ch, cap * sizeof *ch);
            if (!p) { free(ch); nx_bi_clear(&c); return NULL; }
            ch = p;
        }
        ch[n++] = nx_bi_divmod_small(&c, CHUNK_VAL);
    }
    nx_bi_clear(&c);
    *outn = n;
    return ch;
}

static int from_chunks(BI *out, const uint32_t *ch, size_t n) {
    BI r; nx_bi_init(&r);
    int rc = NX_OK;
    for (size_t i = n; i-- > 0 && !rc;) {
        rc = nx_bi_mul_small(&r, CHUNK_VAL);
        if (!rc) rc = nx_bi_add_small(&r, ch[i] & CHUNK_MASK);
    }
    if (rc) { nx_bi_clear(&r); return rc; }
    nx_bi_clear(out);
    nx_bi_swap(out, &r);
    return NX_OK;
}

/* two's-complement view with infinite sign extension */
static uint32_t tc_chunk(const uint32_t *mag, size_t n, bool neg, size_t i,
                         bool *borrow_active) {
    uint32_t m = i < n ? mag[i] : 0;
    if (!neg) return m;
    /* -x = ~(x-1), the -1 rides along as a borrow */
    uint32_t v;
    if (*borrow_active) {
        if (m == 0) v = CHUNK_MASK;
        else { v = m - 1; *borrow_active = false; }
    } else v = m;
    return (~v) & CHUNK_MASK;
}

static Num bitop(Num a, Num b, int op) {  /* 0=and 1=or 2=xor */
    Num ia = want_int(a, "bitwise op");
    if (ia->kind == NUM_ERR) return ia;
    Num ib = want_int(b, "bitwise op");
    if (ib->kind == NUM_ERR) { num_free(ia); return ib; }
    bool na = ia->a.sign < 0, nb = ib->a.sign < 0;
    size_t n1, n2;
    uint32_t *c1 = to_chunks(&ia->a, &n1);
    uint32_t *c2 = to_chunks(&ib->a, &n2);
    num_free(ia, ib);
    if (!c1 || !c2) { free(c1); free(c2); return NX_OOM; }
    size_t n = (n1 > n2 ? n1 : n2) + 1;
    uint32_t *ro = malloc(n * sizeof *ro);
    if (!ro) { free(c1); free(c2); return NX_OOM; }
    bool bo1 = na, bo2 = nb;
    bool rneg = op == 0 ? (na && nb) : op == 1 ? (na || nb) : (na != nb);
    for (size_t i = 0; i < n; i++) {
        uint32_t x1 = tc_chunk(c1, n1, na, i, &bo1);
        uint32_t x2 = tc_chunk(c2, n2, nb, i, &bo2);
        uint32_t v = op == 0 ? (x1 & x2) : op == 1 ? (x1 | x2) : (x1 ^ x2);
        ro[i] = v & CHUNK_MASK;
    }
    free(c1); free(c2);
    if (rneg) {  /* back out of two's complement */
        for (size_t i = 0; i < n; i++) ro[i] = (~ro[i]) & CHUNK_MASK;
        size_t i = 0;
        while (i < n) {
            if (ro[i] == CHUNK_MASK) { ro[i] = 0; i++; }
            else { ro[i]++; break; }
        }
    }
    BI r; nx_bi_init(&r);
    int rc = from_chunks(&r, ro, n);
    free(ro);
    if (rc) { nx_bi_clear(&r); return NX_OOM; }
    if (r.len && rneg) r.sign = -1;
    return nx_int_from_bi(&r);
}

Num num_and(Num a, Num b) { return bitop(a, b, 0); }
Num num_or(Num a, Num b)  { return bitop(a, b, 1); }
Num num_xor(Num a, Num b) { return bitop(a, b, 2); }

Num num_shl(Num a, unsigned bits) {
    Num ia = want_int(a, "shift");
    if (ia->kind == NUM_ERR) return ia;
    BI r; nx_bi_init(&r);
    int rc = nx_bi_copy(&r, &ia->a);
    num_free(ia);
    unsigned left = bits;
    while (!rc && left) {
        unsigned step = left > 29 ? 29 : left;
        rc = nx_bi_mul_small(&r, 1u << step);
        left -= step;
    }
    if (rc) { nx_bi_clear(&r); return NX_OOM; }
    return nx_int_from_bi(&r);
}

Num num_shr(Num a, unsigned bits) {
    Num ia = want_int(a, "shift");
    if (ia->kind == NUM_ERR) return ia;
    BI r; nx_bi_init(&r);
    int rc = nx_bi_copy(&r, &ia->a);
    num_free(ia);
    bool neg = r.sign < 0;
    bool lost = false;
    unsigned left = bits;
    while (!rc && left && r.len) {
        unsigned step = left > 29 ? 29 : left;
        if (nx_bi_divmod_small(&r, 1u << step)) lost = true;
        left -= step;
    }
    if (!rc && neg) {
        if (r.len) r.sign = -1;
        if (lost) {  /* floor semantics */
            BI one; nx_bi_init(&one);
            rc = nx_bi_set_i64(&one, 1);
            if (!rc) rc = nx_bi_sub(&r, &r, &one);
            nx_bi_clear(&one);
        }
    }
    if (rc) { nx_bi_clear(&r); return NX_OOM; }
    return nx_int_from_bi(&r);
}
