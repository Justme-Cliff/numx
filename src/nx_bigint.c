/* big integer engine. limbs are base 1e9 little-endian, sign + magnitude.
 * base 1e9 instead of 2^32 so decimal io and *10^k are trivial. */
#include "nx_internal.h"
#include <math.h>
#include <stdio.h>

#define KARAT_CUTOFF 32

void nx_bi_init(BI *x) { x->limb = NULL; x->len = 0; x->cap = 0; x->sign = 0; }

void nx_bi_clear(BI *x) { free(x->limb); nx_bi_init(x); }

int nx_bi_reserve(BI *x, int32_t limbs) {
    if (limbs <= x->cap) return NX_OK;
    int32_t ncap = x->cap ? x->cap : 4;
    while (ncap < limbs) ncap *= 2;
    uint32_t *p = realloc(x->limb, (size_t)ncap * sizeof *p);
    if (!p) return NX_ENOMEM;
    x->limb = p; x->cap = ncap;
    return NX_OK;
}

void nx_bi_norm(BI *x) {
    while (x->len > 0 && x->limb[x->len - 1] == 0) x->len--;
    if (x->len == 0) x->sign = 0;
    else if (x->sign == 0) x->sign = 1;
}

void nx_bi_swap(BI *a, BI *b) { BI t = *a; *a = *b; *b = t; }

int nx_bi_set_u64(BI *x, uint64_t v) {
    if (nx_bi_reserve(x, 3)) return NX_ENOMEM;
    x->len = 0;
    while (v) { x->limb[x->len++] = (uint32_t)(v % NX_BASE); v /= NX_BASE; }
    x->sign = x->len ? 1 : 0;
    return NX_OK;
}

int nx_bi_set_i64(BI *x, int64_t v) {
    uint64_t mag = v < 0 ? (uint64_t)(-(v + 1)) + 1u : (uint64_t)v;
    if (nx_bi_set_u64(x, mag)) return NX_ENOMEM;
    if (v < 0) x->sign = -1;
    return NX_OK;
}

int nx_bi_copy(BI *dst, const BI *src) {
    if (dst == src) return NX_OK;
    if (nx_bi_reserve(dst, src->len ? src->len : 1)) return NX_ENOMEM;
    memcpy(dst->limb, src->limb, (size_t)src->len * sizeof *dst->limb);
    dst->len = src->len; dst->sign = src->sign;
    return NX_OK;
}

bool nx_bi_is_zero(const BI *x) { return x->len == 0; }

bool nx_bi_is_one(const BI *x) {
    return x->sign > 0 && x->len == 1 && x->limb[0] == 1;
}

bool nx_bi_fits_u64(const BI *x, uint64_t *out) {
    if (x->len > 3) return false;
    uint64_t v = 0;
    if (x->len == 3) {
        if (x->limb[2] > 18u) return false;
        uint64_t hi = (uint64_t)x->limb[2] * 1000000000000000000ull;
        uint64_t lo = (uint64_t)x->limb[1] * NX_BASE + x->limb[0];
        if (lo > UINT64_MAX - hi) return false;
        v = hi + lo;
    } else if (x->len == 2) {
        v = (uint64_t)x->limb[1] * NX_BASE + x->limb[0];
    } else if (x->len == 1) {
        v = x->limb[0];
    }
    if (out) *out = v;
    return true;
}

int nx_bi_cmp_mag(const BI *a, const BI *b) {
    if (a->len != b->len) return a->len < b->len ? -1 : 1;
    for (int32_t i = a->len - 1; i >= 0; i--)
        if (a->limb[i] != b->limb[i]) return a->limb[i] < b->limb[i] ? -1 : 1;
    return 0;
}

int nx_bi_cmp(const BI *a, const BI *b) {
    if (a->sign != b->sign) return a->sign < b->sign ? -1 : 1;
    int c = nx_bi_cmp_mag(a, b);
    return a->sign < 0 ? -c : c;
}

static int trimlen(const uint32_t *a, int n) {
    while (n > 0 && a[n - 1] == 0) n--;
    return n;
}

/* r needs max(an,bn)+1 limbs, aliasing is fine */
static int mag_add_raw(uint32_t *r, const uint32_t *a, int an,
                       const uint32_t *b, int bn) {
    if (an < bn) { const uint32_t *tp = a; a = b; b = tp; int tn = an; an = bn; bn = tn; }
    uint32_t carry = 0;
    int i = 0;
    for (; i < bn; i++) {
        uint32_t s = a[i] + b[i] + carry;
        carry = s >= NX_BASE; if (carry) s -= NX_BASE;
        r[i] = s;
    }
    for (; i < an; i++) {
        uint32_t s = a[i] + carry;
        carry = s >= NX_BASE; if (carry) s -= NX_BASE;
        r[i] = s;
    }
    if (carry) r[an++] = 1;
    return an;
}

/* assumes |a| >= |b| */
static int mag_sub_raw(uint32_t *r, const uint32_t *a, int an,
                       const uint32_t *b, int bn) {
    int32_t borrow = 0;
    int i = 0;
    for (; i < bn; i++) {
        int64_t s = (int64_t)a[i] - b[i] - borrow;
        borrow = s < 0; if (borrow) s += NX_BASE;
        r[i] = (uint32_t)s;
    }
    for (; i < an; i++) {
        int64_t s = (int64_t)a[i] - borrow;
        borrow = s < 0; if (borrow) s += NX_BASE;
        r[i] = (uint32_t)s;
    }
    return trimlen(r, an);
}

static void mag_add_at(uint32_t *r, int rn, const uint32_t *t, int tn, int at) {
    uint32_t carry = 0;
    int i = 0;
    for (; i < tn; i++) {
        uint32_t s = r[at + i] + t[i] + carry;
        carry = s >= NX_BASE; if (carry) s -= NX_BASE;
        r[at + i] = s;
    }
    while (carry && at + i < rn) {
        uint32_t s = r[at + i] + carry;
        carry = s >= NX_BASE; if (carry) s -= NX_BASE;
        r[at + i] = s;
        i++;
    }
}

/* r must not alias the inputs */
static void mag_mul_school(uint32_t *r, const uint32_t *a, int an,
                           const uint32_t *b, int bn) {
    for (int i = 0; i < an; i++) {
        uint64_t ai = a[i], carry = 0;
        if (!ai) continue;
        for (int j = 0; j < bn; j++) {
            uint64_t cur = r[i + j] + ai * b[j] + carry;
            r[i + j] = (uint32_t)(cur % NX_BASE);
            carry = cur / NX_BASE;
        }
        int k = i + bn;
        while (carry) {
            uint64_t cur = r[k] + carry;
            r[k] = (uint32_t)(cur % NX_BASE);
            carry = cur / NX_BASE;
            k++;
        }
    }
}

static int mag_mul(uint32_t *r, const uint32_t *a, int an,
                   const uint32_t *b, int bn) {
    memset(r, 0, (size_t)(an + bn) * sizeof *r);
    an = trimlen(a, an); bn = trimlen(b, bn);
    if (an == 0 || bn == 0) return NX_OK;
    if (an < bn) { const uint32_t *tp = a; a = b; b = tp; int tn = an; an = bn; bn = tn; }
    if (bn < KARAT_CUTOFF) { mag_mul_school(r, a, an, b, bn); return NX_OK; }

    int m = (an + 1) / 2;
    if (bn <= m) {
        uint32_t *t = malloc((size_t)(an - m + bn) * sizeof *t);
        if (!t) return NX_ENOMEM;
        int rc = mag_mul(r, a, m, b, bn);
        if (!rc) rc = mag_mul(t, a + m, an - m, b, bn);
        if (!rc) mag_add_at(r, an + bn, t, an - m + bn, m);
        free(t);
        return rc;
    }

    /* karatsuba: a = a1*W + a0, b = b1*W + b0, W = BASE^m */
    const uint32_t *a0 = a, *a1 = a + m;
    const uint32_t *b0 = b, *b1 = b + m;
    int a0n = trimlen(a0, m), a1n = an - m;
    int b0n = trimlen(b0, m), b1n = bn - m;

    int rc = mag_mul(r + 2 * m, a1, a1n, b1, b1n);
    if (rc) return rc;

    size_t z0sz = (size_t)(a0n + b0n ? a0n + b0n : 1);
    uint32_t *z0 = malloc(z0sz * sizeof *z0);
    int san = (a0n > a1n ? a0n : a1n) + 1;
    int sbn = (b0n > b1n ? b0n : b1n) + 1;
    uint32_t *sa = malloc((size_t)san * sizeof *sa);
    uint32_t *sb = malloc((size_t)sbn * sizeof *sb);
    uint32_t *z1 = malloc((size_t)(san + sbn) * sizeof *z1);
    if (!z0 || !sa || !sb || !z1) {
        free(z0); free(sa); free(sb); free(z1);
        return NX_ENOMEM;
    }

    rc = mag_mul(z0, a0, a0n, b0, b0n);
    if (!rc) {
        int z0n = trimlen(z0, a0n + b0n);
        memcpy(r, z0, (size_t)z0n * sizeof *r);

        san = mag_add_raw(sa, a0, a0n, a1, a1n);
        sbn = mag_add_raw(sb, b0, b0n, b1, b1n);
        rc = mag_mul(z1, sa, san, sb, sbn);
        if (!rc) {
            int z1n = trimlen(z1, san + sbn);
            int z2n = trimlen(r + 2 * m, an + bn - 2 * m);
            z1n = mag_sub_raw(z1, z1, z1n, z0, z0n);
            z1n = mag_sub_raw(z1, z1, z1n, r + 2 * m, z2n);
            mag_add_at(r, an + bn, z1, z1n, m);
        }
    }
    free(z0); free(sa); free(sb); free(z1);
    return rc;
}

static int bi_addsub(BI *r, const BI *a, const BI *b, int bsign) {
    int sa = a->sign, sb = b->sign * bsign;
    if (sa == 0) {
        BI t; nx_bi_init(&t);
        if (nx_bi_copy(&t, b)) { nx_bi_clear(&t); return NX_ENOMEM; }
        t.sign = (int8_t)(t.len ? sb : 0);
        nx_bi_clear(r); nx_bi_swap(r, &t);
        return NX_OK;
    }
    if (sb == 0) {
        if (r != a) return nx_bi_copy(r, a);
        return NX_OK;
    }
    BI t; nx_bi_init(&t);
    int maxlen = (a->len > b->len ? a->len : b->len) + 1;
    if (nx_bi_reserve(&t, maxlen)) { nx_bi_clear(&t); return NX_ENOMEM; }
    if (sa == sb) {
        t.len = mag_add_raw(t.limb, a->limb, a->len, b->limb, b->len);
        t.sign = (int8_t)sa;
    } else {
        int c = nx_bi_cmp_mag(a, b);
        if (c == 0) { t.len = 0; t.sign = 0; }
        else if (c > 0) {
            t.len = mag_sub_raw(t.limb, a->limb, a->len, b->limb, b->len);
            t.sign = (int8_t)sa;
        } else {
            t.len = mag_sub_raw(t.limb, b->limb, b->len, a->limb, a->len);
            t.sign = (int8_t)sb;
        }
    }
    nx_bi_norm(&t);
    nx_bi_clear(r); nx_bi_swap(r, &t);
    return NX_OK;
}

int nx_bi_add(BI *r, const BI *a, const BI *b) { return bi_addsub(r, a, b, 1); }
int nx_bi_sub(BI *r, const BI *a, const BI *b) { return bi_addsub(r, a, b, -1); }

int nx_bi_mul(BI *r, const BI *a, const BI *b) {
    if (a->len == 0 || b->len == 0) {
        nx_bi_clear(r);
        return NX_OK;
    }
    BI t; nx_bi_init(&t);
    if (nx_bi_reserve(&t, a->len + b->len)) { nx_bi_clear(&t); return NX_ENOMEM; }
    int rc = mag_mul(t.limb, a->limb, a->len, b->limb, b->len);
    if (rc) { nx_bi_clear(&t); return rc; }
    t.len = trimlen(t.limb, a->len + b->len);
    t.sign = (int8_t)(t.len ? a->sign * b->sign : 0);
    nx_bi_clear(r); nx_bi_swap(r, &t);
    return NX_OK;
}

int nx_bi_sqr(BI *r, const BI *a) { return nx_bi_mul(r, a, a); }

int nx_bi_mul_small(BI *x, uint32_t m) {
    if (m == 0 || x->len == 0) { x->len = 0; x->sign = 0; return NX_OK; }
    if (m == 1) return NX_OK;
    if (nx_bi_reserve(x, x->len + 1)) return NX_ENOMEM;
    uint64_t carry = 0;
    for (int32_t i = 0; i < x->len; i++) {
        uint64_t cur = (uint64_t)x->limb[i] * m + carry;
        x->limb[i] = (uint32_t)(cur % NX_BASE);
        carry = cur / NX_BASE;
    }
    while (carry) {
        if (nx_bi_reserve(x, x->len + 1)) return NX_ENOMEM;
        x->limb[x->len++] = (uint32_t)(carry % NX_BASE);
        carry /= NX_BASE;
    }
    return NX_OK;
}

int nx_bi_add_small(BI *x, uint32_t m) {  /* adds to magnitude */
    if (m == 0) return NX_OK;
    if (nx_bi_reserve(x, x->len + 1)) return NX_ENOMEM;
    uint32_t carry = m;
    for (int32_t i = 0; i < x->len && carry; i++) {
        uint64_t s = (uint64_t)x->limb[i] + carry;
        x->limb[i] = (uint32_t)(s % NX_BASE);
        carry = (uint32_t)(s / NX_BASE);
    }
    if (carry) x->limb[x->len++] = carry;
    if (x->sign == 0 && x->len) x->sign = 1;
    return NX_OK;
}

uint32_t nx_bi_divmod_small(BI *x, uint32_t d) {  /* magnitude /= d */
    uint64_t rem = 0;
    for (int32_t i = x->len - 1; i >= 0; i--) {
        uint64_t cur = rem * NX_BASE + x->limb[i];
        x->limb[i] = (uint32_t)(cur / d);
        rem = cur % d;
    }
    nx_bi_norm(x);
    return (uint32_t)rem;
}

static const uint32_t POW10[10] = { 1, 10, 100, 1000, 10000, 100000,
                                    1000000, 10000000, 100000000, 1000000000u };

int nx_bi_mul_pow10(BI *x, int64_t k) {
    if (k <= 0 || x->len == 0) return NX_OK;
    int64_t limbs = k / NX_LIMB_DIGITS;
    int rest = (int)(k % NX_LIMB_DIGITS);
    if (rest && nx_bi_mul_small(x, POW10[rest])) return NX_ENOMEM;
    if (limbs) {
        if (limbs > INT32_MAX - x->len) return NX_ENOMEM;
        if (nx_bi_reserve(x, x->len + (int32_t)limbs)) return NX_ENOMEM;
        memmove(x->limb + limbs, x->limb, (size_t)x->len * sizeof *x->limb);
        memset(x->limb, 0, (size_t)limbs * sizeof *x->limb);
        x->len += (int32_t)limbs;
    }
    return NX_OK;
}

int nx_bi_div_pow10(BI *x, int64_t k) {
    if (k <= 0 || x->len == 0) return NX_OK;
    int64_t limbs = k / NX_LIMB_DIGITS;
    int rest = (int)(k % NX_LIMB_DIGITS);
    if (limbs >= x->len) { x->len = 0; x->sign = 0; return NX_OK; }
    if (limbs) {
        memmove(x->limb, x->limb + limbs, (size_t)(x->len - limbs) * sizeof *x->limb);
        x->len -= (int32_t)limbs;
    }
    if (rest) nx_bi_divmod_small(x, POW10[rest]);
    nx_bi_norm(x);
    return NX_OK;
}

int64_t nx_bi_digits(const BI *x) {
    if (x->len == 0) return 1;
    uint32_t top = x->limb[x->len - 1];
    int d = 1;
    while (top >= 10) { top /= 10; d++; }
    return (int64_t)(x->len - 1) * NX_LIMB_DIGITS + d;
}

bool nx_bi_div10_exact_possible(const BI *x, int64_t k) {
    if (x->len == 0) return true;
    if (k <= 0) return true;
    int64_t limbs = k / NX_LIMB_DIGITS;
    int rest = (int)(k % NX_LIMB_DIGITS);
    if (limbs >= x->len) return false;
    for (int64_t i = 0; i < limbs; i++)
        if (x->limb[i]) return false;
    if (rest && x->limb[limbs] % POW10[rest]) return false;
    return true;
}

char *nx_bi_mag_str(const BI *x) {
    if (x->len == 0) {
        char *s = malloc(2);
        if (s) { s[0] = '0'; s[1] = 0; }
        return s;
    }
    size_t maxlen = (size_t)x->len * NX_LIMB_DIGITS + 1;
    char *s = malloc(maxlen);
    if (!s) return NULL;
    char *p = s;
    p += snprintf(p, 12, "%u", x->limb[x->len - 1]);
    for (int32_t i = x->len - 2; i >= 0; i--)
        p += snprintf(p, 11, "%09u", x->limb[i]);
    return s;
}

int nx_bi_from_digits(BI *x, const char *digits, size_t n) {
    while (n > 1 && digits[0] == '0') { digits++; n--; }
    int32_t limbs = (int32_t)((n + NX_LIMB_DIGITS - 1) / NX_LIMB_DIGITS);
    if (nx_bi_reserve(x, limbs ? limbs : 1)) return NX_ENOMEM;
    x->len = 0;
    /* limbs are literally 9-digit groups, just peel from the right */
    size_t pos = n;
    while (pos > 0) {
        size_t start = pos >= NX_LIMB_DIGITS ? pos - NX_LIMB_DIGITS : 0;
        uint32_t v = 0;
        for (size_t i = start; i < pos; i++) v = v * 10 + (uint32_t)(digits[i] - '0');
        x->limb[x->len++] = v;
        pos = start;
    }
    nx_bi_norm(x);
    if (x->len) x->sign = 1;
    return NX_OK;
}

static uint32_t mag_div_small(uint32_t *q, const uint32_t *a, int an, uint32_t d) {
    uint64_t rem = 0;
    for (int i = an - 1; i >= 0; i--) {
        uint64_t cur = rem * NX_BASE + a[i];
        q[i] = (uint32_t)(cur / d);
        rem = cur % d;
    }
    return (uint32_t)rem;
}

int nx_bi_divmod(BI *q, BI *rem, const BI *a, const BI *b) {
    if (b->len == 0) return NX_EDIV;
    int qsign = a->sign * b->sign;
    int rsign = a->sign;

    int cm = nx_bi_cmp_mag(a, b);
    if (cm < 0) {
        if (rem) { if (nx_bi_copy(rem, a)) return NX_ENOMEM; }
        if (q) { nx_bi_clear(q); }
        return NX_OK;
    }
    if (b->len == 1) {
        BI tq; nx_bi_init(&tq);
        if (nx_bi_reserve(&tq, a->len)) { nx_bi_clear(&tq); return NX_ENOMEM; }
        uint32_t r0 = mag_div_small(tq.limb, a->limb, a->len, b->limb[0]);
        tq.len = trimlen(tq.limb, a->len);
        tq.sign = (int8_t)(tq.len ? qsign : 0);
        if (rem) {
            if (nx_bi_set_u64(rem, r0)) { nx_bi_clear(&tq); return NX_ENOMEM; }
            if (rem->len) rem->sign = (int8_t)rsign;
        }
        if (q) { nx_bi_clear(q); nx_bi_swap(q, &tq); } else nx_bi_clear(&tq);
        return NX_OK;
    }

    /* knuth algorithm D from here down */
    int n = b->len, m = a->len - b->len;
    uint32_t d = NX_BASE / (b->limb[n - 1] + 1);  /* normalizer */

    uint32_t *u = malloc((size_t)(a->len + 1) * sizeof *u);
    uint32_t *v = malloc((size_t)n * sizeof *v);
    uint32_t *tq = malloc((size_t)(m + 1) * sizeof *tq);
    if (!u || !v || !tq) { free(u); free(v); free(tq); return NX_ENOMEM; }

    {
        uint64_t carry = 0;
        for (int i = 0; i < a->len; i++) {
            uint64_t cur = (uint64_t)a->limb[i] * d + carry;
            u[i] = (uint32_t)(cur % NX_BASE);
            carry = cur / NX_BASE;
        }
        u[a->len] = (uint32_t)carry;
        carry = 0;
        for (int i = 0; i < n; i++) {
            uint64_t cur = (uint64_t)b->limb[i] * d + carry;
            v[i] = (uint32_t)(cur % NX_BASE);
            carry = cur / NX_BASE;
        }
    }

    for (int j = m; j >= 0; j--) {
        /* guess qhat from the top two limbs */
        uint64_t num2 = (uint64_t)u[j + n] * NX_BASE + u[j + n - 1];
        uint64_t qh = num2 / v[n - 1];
        uint64_t rh = num2 % v[n - 1];
        while (qh >= NX_BASE ||
               qh * v[n - 2] > rh * NX_BASE + u[j + n - 2]) {
            qh--; rh += v[n - 1];
            if (rh >= NX_BASE) break;
        }
        uint64_t carry = 0;
        for (int i = 0; i < n; i++) {
            uint64_t p = qh * v[i] + carry;
            carry = p / NX_BASE;
            int64_t t = (int64_t)u[j + i] - (int64_t)(p % NX_BASE);
            if (t < 0) { t += NX_BASE; carry++; }
            u[j + i] = (uint32_t)t;
        }
        int64_t t = (int64_t)u[j + n] - (int64_t)carry;
        bool neg = t < 0;
        u[j + n] = (uint32_t)(neg ? t + NX_BASE : t);
        if (neg) {  /* qhat was one too big: add back */
            qh--;
            uint64_t c = 0;
            for (int i = 0; i < n; i++) {
                uint64_t s = (uint64_t)u[j + i] + v[i] + c;
                c = s >= NX_BASE; if (c) s -= NX_BASE;
                u[j + i] = (uint32_t)s;
            }
            u[j + n] = (uint32_t)((u[j + n] + c) % NX_BASE);
        }
        tq[j] = (uint32_t)qh;
    }

    int rc = NX_OK;
    if (q) {
        BI outq; nx_bi_init(&outq);
        if (nx_bi_reserve(&outq, m + 1)) rc = NX_ENOMEM;
        else {
            memcpy(outq.limb, tq, (size_t)(m + 1) * sizeof *tq);
            outq.len = trimlen(outq.limb, m + 1);
            outq.sign = (int8_t)(outq.len ? qsign : 0);
            nx_bi_clear(q); nx_bi_swap(q, &outq);
        }
        nx_bi_clear(&outq);
    }
    if (!rc && rem) {
        BI outr; nx_bi_init(&outr);
        if (nx_bi_reserve(&outr, n)) rc = NX_ENOMEM;
        else {
            /* undo the normalization */
            mag_div_small(outr.limb, u, n, d);
            outr.len = trimlen(outr.limb, n);
            outr.sign = (int8_t)(outr.len ? rsign : 0);
            nx_bi_clear(rem); nx_bi_swap(rem, &outr);
        }
        nx_bi_clear(&outr);
    }
    free(u); free(v); free(tq);
    return rc;
}

static uint64_t u64_isqrt(uint64_t v) {
    if (v == 0) return 0;
    uint64_t s = (uint64_t)sqrt((double)v);
    /* sqrt() can be off by one either way */
    while (s > 0 && s > v / s) s--;
    while ((s + 1) <= v / (s + 1)) s++;
    return s;
}

int nx_bi_isqrt(BI *r, const BI *nn) {
    if (nn->sign < 0) return NX_EDIV;
    uint64_t v;
    if (nx_bi_fits_u64(nn, &v)) {
        BI t; nx_bi_init(&t);
        if (nx_bi_set_u64(&t, u64_isqrt(v))) { nx_bi_clear(&t); return NX_ENOMEM; }
        nx_bi_clear(r); nx_bi_swap(r, &t);
        return NX_OK;
    }
    /* seed newton from the high half so we start >= sqrt(n) */
    int32_t s = (nn->len - 2) / 2;
    if (s < 1) s = 1;
    BI hi, x, y, t;
    nx_bi_init(&hi); nx_bi_init(&x); nx_bi_init(&y); nx_bi_init(&t);
    int rc = nx_bi_copy(&hi, nn);
    if (!rc) {
        hi.sign = 1;
        rc = nx_bi_div_pow10(&hi, (int64_t)2 * s * NX_LIMB_DIGITS);
        if (!rc) rc = nx_bi_isqrt(&x, &hi);
        if (!rc) rc = nx_bi_add_small(&x, 1);
        if (!rc) rc = nx_bi_mul_pow10(&x, (int64_t)s * NX_LIMB_DIGITS);
    }
    while (!rc) {
        rc = nx_bi_divmod(&t, NULL, nn, &x);
        if (rc) break;
        rc = nx_bi_add(&y, &x, &t);
        if (rc) break;
        nx_bi_divmod_small(&y, 2);
        if (nx_bi_cmp_mag(&y, &x) >= 0) break;
        nx_bi_swap(&x, &y);
    }
    if (!rc) { nx_bi_clear(r); nx_bi_swap(r, &x); r->sign = (int8_t)(r->len ? 1 : 0); }
    nx_bi_clear(&hi); nx_bi_clear(&x); nx_bi_clear(&y); nx_bi_clear(&t);
    return rc;
}

int nx_bi_gcd(BI *r, const BI *a, const BI *b) {
    BI x, y, t;
    nx_bi_init(&x); nx_bi_init(&y); nx_bi_init(&t);
    int rc = nx_bi_copy(&x, a);
    if (!rc) rc = nx_bi_copy(&y, b);
    x.sign = (int8_t)(x.len ? 1 : 0);
    y.sign = (int8_t)(y.len ? 1 : 0);
    while (!rc && y.len) {
        rc = nx_bi_divmod(NULL, &t, &x, &y);
        if (rc) break;
        nx_bi_swap(&x, &y);
        nx_bi_swap(&y, &t);
    }
    if (!rc) { nx_bi_clear(r); nx_bi_swap(r, &x); }
    nx_bi_clear(&x); nx_bi_clear(&y); nx_bi_clear(&t);
    return rc;
}

double nx_bi_to_double(const BI *x) {
    double r = 0;
    int32_t top = x->len, cnt = 0;
    for (int32_t i = top - 1; i >= 0 && cnt < 3; i--, cnt++)
        r = r * (double)NX_BASE + x->limb[i];
    int32_t skipped = top - cnt;
    if (skipped > 0) r *= pow(10.0, 9.0 * skipped);
    return x->sign < 0 ? -r : r;
}
