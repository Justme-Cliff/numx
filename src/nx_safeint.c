/* overflow-checked and saturating int64 ops. no builtins, no UB. */
#include "../include/numx.h"
#include <math.h>

bool six_add(int64_t a, int64_t b, int64_t *out) {
    if (b > 0 ? a > INT64_MAX - b : a < INT64_MIN - b) return false;
    *out = a + b;
    return true;
}

bool six_sub(int64_t a, int64_t b, int64_t *out) {
    if (b < 0 ? a > INT64_MAX + b : a < INT64_MIN + b) return false;
    *out = a - b;
    return true;
}

bool six_mul(int64_t a, int64_t b, int64_t *out) {
    if (a == 0 || b == 0) { *out = 0; return true; }
    if (a == -1) {  /* -1 * INT64_MIN overflows */
        if (b == INT64_MIN) return false;
        *out = -b;
        return true;
    }
    if (b == -1) {
        if (a == INT64_MIN) return false;
        *out = -a;
        return true;
    }
    if (a > 0 ? (b > 0 ? a > INT64_MAX / b : b < INT64_MIN / a)
              : (b > 0 ? a < INT64_MIN / b : a < INT64_MAX / b))
        return false;
    *out = a * b;
    return true;
}

bool six_div(int64_t a, int64_t b, int64_t *out) {
    if (b == 0) return false;
    if (a == INT64_MIN && b == -1) return false;  /* the hidden one */
    *out = a / b;
    return true;
}

bool six_cast_from_d(double v, int64_t *out) {
    if (!(v >= -9223372036854775808.0 && v < 9223372036854775808.0))
        return false;  /* also rejects NaN */
    *out = (int64_t)v;
    return true;
}

int64_t six_add_sat(int64_t a, int64_t b) {
    int64_t r;
    if (six_add(a, b, &r)) return r;
    return b > 0 ? INT64_MAX : INT64_MIN;
}

int64_t six_sub_sat(int64_t a, int64_t b) {
    int64_t r;
    if (six_sub(a, b, &r)) return r;
    return b < 0 ? INT64_MAX : INT64_MIN;
}

int64_t six_mul_sat(int64_t a, int64_t b) {
    int64_t r;
    if (six_mul(a, b, &r)) return r;
    return ((a > 0) == (b > 0)) ? INT64_MAX : INT64_MIN;
}

int64_t six_neg_sat(int64_t a) {
    return a == INT64_MIN ? INT64_MAX : -a;
}

int64_t six_abs_sat(int64_t a) {
    if (a == INT64_MIN) return INT64_MAX;
    return a < 0 ? -a : a;
}
