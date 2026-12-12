/* fw_dpd.c — DPD (densely packed decimal) dec32/64/128 on digit arrays. */
#include "fw_internal.h"

#include <math.h>
#include <string.h>

unsigned dpd_encode3(unsigned d2, unsigned d1, unsigned d0) {
    unsigned a3 = d2 >> 3, a2 = (d2 >> 2) & 1, a1 = (d2 >> 1) & 1, a0 = d2 & 1;
    unsigned b3 = d1 >> 3, b2 = (d1 >> 2) & 1, b1 = (d1 >> 1) & 1, b0 = d1 & 1;
    unsigned c3 = d0 >> 3, c2 = (d0 >> 2) & 1, c1 = (d0 >> 1) & 1, c0 = d0 & 1;
    unsigned w = (a3 << 2) | (b3 << 1) | c3;
    switch (w) {
        case 0:
            return (a2 << 8) | (a1 << 7) | (a0 << 6) | (b2 << 5) | (b1 << 4) | (b0 << 3) |
                   (c2 << 2) | (c1 << 1) | c0;
        case 1: return (1u << 9) | (a2 << 6) | (a1 << 5) | (a0 << 4) | (b2 << 3) | (b1 << 2) | (b0 << 1) | c0;
        case 2:
            return (1u << 9) | (1u << 7) | (a2 << 6) | (a1 << 5) | (a0 << 4) | (b0 << 3) |
                   (c2 << 2) | (c1 << 1) | c0;
        case 4:
            return (1u << 9) | (1u << 8) | (1u << 7) | (a0 << 6) | (b2 << 5) | (b1 << 4) |
                   (b0 << 3) | (c2 << 2) | (c1 << 1) | c0;
        case 3: return (1u << 9) | (1u << 8) | (a2 << 4) | (a1 << 3) | (a0 << 2) | (b0 << 1) | c0;
        case 5:
            return (1u << 9) | (1u << 8) | (1u << 5) | (a0 << 4) | (b2 << 3) | (b1 << 2) |
                   (b0 << 1) | c0;
        case 6:
            return (1u << 9) | (1u << 8) | (1u << 6) | (a0 << 4) | (b0 << 3) | (c2 << 2) |
                   (c1 << 1) | c0;
        case 7: return (1u << 9) | (1u << 8) | (1u << 6) | (1u << 5) | (a0 << 4) | (b0 << 3) | (c0 << 2);
    }
    return 0;
}

void dpd_decode3(unsigned code, unsigned *d2, unsigned *d1, unsigned *d0) {
    for (unsigned d = 0; d < 1000; ++d) {
        unsigned x = d / 100, y = (d / 10) % 10, z = d % 10;
        if (dpd_encode3(x, y, z) == code) {
            *d2 = x;
            *d1 = y;
            *d0 = z;
            return;
        }
    }
    *d2 = *d1 = *d0 = 0;
}

static void dpd_set_one(const fw_fmt *f, fw_val *v) {
    memset(v->digits, 0, sizeof(v->digits));
    v->digits[0] = 1;
    v->nd = (uint8_t)f->sig;
    v->exp = -(f->sig - 1);
}

fw_val dpd_from_double(const fw_fmt *f, double v) {
    fw_val r;
    memset(&r, 0, sizeof(r));
    r.kind = FK_DPD;
    if (v == 0.0) {
        r.nd = 1;
        r.digits[0] = 0;
        return r;
    }
    r.sign = v < 0.0 ? 1u : 0u;
    dpd_set_one(f, &r);
    return r;
}

/* factor -> integer numerator / 10^k, reduced to the fewest decimal digits */
static void dpd_factor_ratio(double factor, unsigned long long *num, int *k) {
    char buf[64];
    snprintf(buf, sizeof(buf), "%.6f", factor);
    unsigned long long n = 0;
    int frac = 0;
    for (const char *p = buf; *p; ++p) {
        if (*p >= '0' && *p <= '9') {
            n = n * 10 + (unsigned long long)(*p - '0');
            if (frac) ++frac;
        } else if (*p == '.') {
            frac = 1;
        }
    }
    int den_exp = 6;
    while (den_exp > 0 && n % 10 == 0) {
        n /= 10;
        --den_exp;
    }
    *num = n;
    *k = den_exp;
}

fw_val dpd_mul(const fw_fmt *f, fw_val a, double factor) {
    fw_val r;
    memset(&r, 0, sizeof(r));
    r.kind = FK_DPD;
    if (a.inf) {
        r.inf = 1;
        return r;
    }
    r.sign = a.sign;
    r.exp = a.exp;
    unsigned long long num = 0;
    int k = 0;
    dpd_factor_ratio(factor, &num, &k);

    uint8_t v[64];
    int vn = a.nd;
    if (vn <= 0) {
        vn = 1;
        v[0] = 0;
    }
    memcpy(v, a.digits, (size_t)vn);
    unsigned long long carry = 0;
    for (int i = vn - 1; i >= 0; --i) {
        unsigned long long x = (unsigned long long)v[i] * num + carry;
        v[i] = (uint8_t)(x % 10);
        carry = x / 10;
    }
    while (carry > 0) {
        memmove(v + 1, v, (size_t)vn);
        v[0] = (uint8_t)(carry % 10);
        carry /= 10;
        ++vn;
    }
    r.exp -= k;

    int maxd = f->sig;
    while (vn > maxd) {
        int rd = v[vn - 1];
        --vn;
        if (rd >= 5) {
            int i = vn - 1;
            while (i >= 0 && v[i] == 9) {
                v[i] = 0;
                --i;
            }
            if (i < 0) {
                memmove(v + 1, v, (size_t)vn);
                v[0] = 1;
                ++vn;
            } else {
                v[i] += 1;
            }
        }
        ++r.exp;
    }
    int p = 0;
    while (p + 1 < vn && v[p] == 0) ++p;
    r.nd = (uint8_t)(vn - p);
    memcpy(r.digits, v + p, (size_t)r.nd);

    int top_exp = r.exp + r.nd - 1;
    if (top_exp > f->emax) {
        r.inf = 1;
    } else if (top_exp < 1 - f->emax) {
        /* Underflow keys on the leading digit's exponent, not the last digit's:
           a min-normal start (10^(emin)) must survive the first multiply. */
        r.nd = 1;
        r.digits[0] = 0;
        r.exp = 0;
    }
    return r;
}

fw_val dpd_ulp(const fw_fmt *f, fw_val a, int dir) {
    if (a.inf) return a;
    int up = dir > 0 ? !a.sign : a.sign;
    int n = a.nd;
    if (up) {
        int i = n - 1;
        while (i >= 0 && a.digits[i] == 9) {
            a.digits[i] = 0;
            --i;
        }
        if (i < 0) {
            memmove(a.digits + 1, a.digits, (size_t)n);
            a.digits[0] = 1;
            a.nd = (uint8_t)(n + 1);
            a.exp -= 1;
            if (a.nd > f->sig) {
                a.nd = (uint8_t)f->sig;
                a.exp += 1;
            }
        } else {
            a.digits[i] += 1;
        }
    } else {
        if (n == 1 && a.digits[0] <= 1) {
            a.nd = 1;
            a.digits[0] = 0;
            a.exp = 0;
            a.sign = 0;
            return a;
        }
        int i = n - 1;
        while (i >= 0 && a.digits[i] == 0) {
            a.digits[i] = 9;
            --i;
        }
        if (i >= 0) a.digits[i] -= 1;
        int p = 0;
        while (p + 1 < a.nd && a.digits[p] == 0) ++p;
        if (p) {
            memmove(a.digits, a.digits + p, (size_t)(a.nd - p));
            a.nd = (uint8_t)(a.nd - p);
        }
    }
    return a;
}

int dpd_is_inf(const fw_val *v) { return (int)v->inf; }
int dpd_is_zero(const fw_val *v) { return v->nd == 1 && v->digits[0] == 0 && !v->inf; }
int dpd_equal(const fw_val *a, const fw_val *b) {
    if (a->sign != b->sign || a->inf != b->inf || a->exp != b->exp || a->nd != b->nd) return 0;
    return memcmp(a->digits, b->digits, a->nd) == 0;
}

double dpd_to_double(const fw_val *v) {
    if (v->inf) return v->sign ? -INFINITY : INFINITY;
    double m = 0.0;
    for (int i = 0; i < v->nd; ++i) m = m * 10.0 + (double)v->digits[i];
    m *= pow(10.0, (double)v->exp);
    return v->sign ? -m : m;
}

void dpd_render(const fw_fmt *f, const fw_val *v, fw_disp_fmt df, int digits, char *out, size_t cap) {
    (void)f;
    if (v->inf) {
        snprintf(out, cap, "%s", v->sign ? "-inf" : "+inf");
        return;
    }
    char coeff[40];
    int n = 0;
    for (int i = 0; i < v->nd && n < (int)sizeof(coeff) - 1; ++i) coeff[n++] = (char)('0' + v->digits[i]);
    coeff[n] = '\0';
    fw_render_decimal(v->sign ? "-" : "", coeff, v->exp, f->sig, df, digits, out, cap);
}

void dpd_bits(const fw_fmt *f, const fw_val *v, char *out, size_t cap) {
    int exp_cont = f->exp_bits;         /* 6 / 8 / 12 */
    int groups = (f->sig - 1) / 3;      /* 2 / 5 / 11 */
    size_t p = 0;
    if (cap == 0) return;
    if (p + 1 < cap) out[p++] = v->sign ? '1' : '0';
    if (v->inf) {
        for (int i = 0; i < 5 && p + 1 < cap; ++i) out[p++] = '1';
        for (int i = 0; i < exp_cont && p + 1 < cap; ++i) out[p++] = '0';
        for (int i = 0; i < groups * 10 && p + 1 < cap; ++i) out[p++] = '0';
        out[p] = '\0';
        return;
    }
    int be = v->exp + f->dbias;
    int msw = v->nd > 0 ? v->digits[0] : 0;
    int e2 = (be >> exp_cont) & 0x3;
    int combo = (msw <= 7) ? ((e2 << 3) | (msw & 0x7)) : (0x18 | (e2 << 1) | (msw - 8));
    for (int i = 4; i >= 0 && p + 1 < cap; --i) out[p++] = ((combo >> i) & 1) ? '1' : '0';
    for (int i = exp_cont - 1; i >= 0 && p + 1 < cap; --i) out[p++] = ((be >> i) & 1) ? '1' : '0';
    /* remaining digits, 3 per 10-bit group, most significant group first */
    for (int g = 0; g < groups; ++g) {
        int base = 1 + g * 3;
        unsigned d2 = (base < v->nd) ? v->digits[base] : 0;
        unsigned d1 = (base + 1 < v->nd) ? v->digits[base + 1] : 0;
        unsigned d0 = (base + 2 < v->nd) ? v->digits[base + 2] : 0;
        unsigned code = dpd_encode3(d2, d1, d0);
        for (int i = 9; i >= 0 && p + 1 < cap; --i) out[p++] = ((code >> i) & 1u) ? '1' : '0';
    }
    out[p] = '\0';
}

int dpd_pack(const fw_fmt *f, const fw_val *v, unsigned char *buf, int cap) {
    char bits[160];
    dpd_bits(f, v, bits, sizeof(bits));
    return fw_bits_pack_bytes(bits, buf, cap);
}
