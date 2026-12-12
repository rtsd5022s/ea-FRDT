/* fw_num.c — hand-rolled 128/256-bit unsigned integers on uint64_t limbs.
 * Pure integer, no __int128, no external dependencies. */
#include "fw.h"

#include <string.h>

/* ======================================================================= u128 */
void fw_u128_zero(fw_u128 *v) { v->w[0] = 0; v->w[1] = 0; }

fw_u128 fw_u128_from_u64(uint64_t v) {
    fw_u128 r;
    r.w[0] = v;
    r.w[1] = 0;
    return r;
}

void fw_u128_add_small(fw_u128 *v, uint64_t add) {
    uint64_t s = v->w[0] + add;
    if (s < v->w[0]) v->w[1] += 1;
    v->w[0] = s;
}

void fw_u128_add(fw_u128 *a, const fw_u128 *b) {
    uint64_t s1 = a->w[0] + b->w[0];
    uint64_t c1 = (s1 < a->w[0]) ? 1u : 0u;
    uint64_t s2 = a->w[1] + b->w[1];
    uint64_t c2 = (s2 < a->w[1]) ? 1u : 0u;
    a->w[0] = s1;
    a->w[1] = s2 + c1;
    (void)c2; /* 128-bit wrap: the counter never reaches 2^128 in practice */
}

void fw_u128_inc(fw_u128 *v) {
    v->w[0] += 1;
    if (v->w[0] == 0) v->w[1] += 1;
}

uint64_t fw_u128_mul_small(fw_u128 *v, uint64_t m) {
    uint64_t carry = 0;
    for (int i = 0; i < 2; ++i) {
        fw_u128 p = fw_u128_mul64(v->w[i], m);
        uint64_t lo = p.w[0] + carry;
        uint64_t hi = p.w[1];
        if (lo < carry) hi += 1;
        v->w[i] = lo;
        carry = hi;
    }
    return carry;
}

uint64_t fw_u128_div10(fw_u128 *v) {
    uint64_t rem = 0;
    for (int i = 1; i >= 0; --i) {
        uint64_t q = v->w[i] / 10;
        uint64_t r = v->w[i] % 10;
        q += rem * 0x1999999999999999ULL;
        r += rem * 6ULL;
        q += r / 10;
        r %= 10;
        v->w[i] = q;
        rem = r;
    }
    return rem;
}

uint64_t fw_u128_div_small(fw_u128 *v, uint64_t d) {
    uint64_t rem = 0;
    if (d == 10) return fw_u128_div10(v);
    for (int i = 1; i >= 0; --i) {
        uint64_t q = 0;
        for (int shift = 63; shift >= 0; --shift) {
            uint64_t bit = (v->w[i] >> shift) & 1u;
            uint64_t nr = (rem << 1) | bit;
            q <<= 1;
            if (nr >= d) {
                nr -= d;
                q |= 1u;
            }
            rem = nr;
        }
        v->w[i] = q;
    }
    return rem;
}

int fw_u128_cmp(const fw_u128 *a, const fw_u128 *b) {
    if (a->w[1] != b->w[1]) return a->w[1] < b->w[1] ? -1 : 1;
    if (a->w[0] != b->w[0]) return a->w[0] < b->w[0] ? -1 : 1;
    return 0;
}

bool fw_u128_is_zero(const fw_u128 *v) { return (v->w[0] | v->w[1]) == 0; }

bool fw_u128_ge_u64(const fw_u128 *v, uint64_t x) {
    if (v->w[1]) return true;
    return v->w[0] >= x;
}

fw_u128 fw_u128_shr(const fw_u128 *v, int n) {
    fw_u128 r;
    if (n <= 0) return *v;
    if (n >= 128) {
        r.w[0] = r.w[1] = 0;
        return r;
    }
    int limbs = n / 64, bits = n % 64;
    r.w[0] = r.w[1] = 0;
    for (int i = 0; i < 2 - limbs; ++i) {
        r.w[i] = v->w[i + limbs] >> bits;
        if (bits && i + limbs + 1 < 2) r.w[i] |= v->w[i + limbs + 1] << (64 - bits);
    }
    return r;
}

fw_u128 fw_u128_shl(const fw_u128 *v, int n) {
    fw_u128 r;
    if (n <= 0) return *v;
    if (n >= 128) {
        r.w[0] = r.w[1] = 0;
        return r;
    }
    int limbs = n / 64, bits = n % 64;
    r.w[0] = r.w[1] = 0;
    for (int i = 1; i >= limbs; --i) {
        r.w[i] = v->w[i - limbs] << bits;
        if (bits && i - limbs - 1 >= 0) r.w[i] |= v->w[i - limbs - 1] >> (64 - bits);
    }
    return r;
}

int fw_u128_bit_length(const fw_u128 *v) {
    if (v->w[1]) return 64 + (64 - __builtin_clzll(v->w[1]));
    if (v->w[0]) return 64 - __builtin_clzll(v->w[0]);
    return 0;
}

void fw_u128_to_dec(const fw_u128 *v, char *out, size_t cap) {
    char buf[48];
    int pos = (int)sizeof(buf) - 1;
    fw_u128 t = *v;
    buf[pos] = '\0';
    if (fw_u128_is_zero(&t)) {
        if (cap) {
            out[0] = '0';
            out[1] = '\0';
        }
        return;
    }
    while (!fw_u128_is_zero(&t)) {
        uint64_t r = fw_u128_div10(&t);
        buf[--pos] = (char)('0' + (int)r);
    }
    if (cap) {
        size_t n = strlen(&buf[pos]);
        if (n >= cap) n = cap - 1;
        memcpy(out, &buf[pos], n);
        out[n] = '\0';
    }
}

void fw_u128_to_hex(const fw_u128 *v, char *out, size_t cap) {
    static const char *h = "0123456789abcdef";
    char buf[33];
    size_t p = 0;
    bool started = false;
    for (int i = 1; i >= 0; --i) {
        for (int k = 15; k >= 0; --k) {
            int nib = (int)((v->w[i] >> (k * 4)) & 0xF);
            if (nib || started || (i == 0 && k == 0)) {
                if (p + 1 < sizeof(buf)) buf[p++] = h[nib];
                if (nib) started = true;
            }
        }
    }
    buf[p] = '\0';
    if (cap) {
        size_t n = p < cap - 1 ? p : cap - 1;
        memcpy(out, buf, n);
        out[n] = '\0';
    }
}

fw_u128 fw_u128_mul64(uint64_t a, uint64_t b) {
    fw_u128 r;
    uint64_t a0 = a & 0xFFFFFFFFULL, a1 = a >> 32;
    uint64_t b0 = b & 0xFFFFFFFFULL, b1 = b >> 32;
    uint64_t p0 = a0 * b0, p1 = a0 * b1, p2 = a1 * b0, p3 = a1 * b1;
    uint64_t mid = (p0 >> 32) + (p1 & 0xFFFFFFFFULL) + (p2 & 0xFFFFFFFFULL);
    r.w[0] = (p0 & 0xFFFFFFFFULL) | (mid << 32);
    r.w[1] = p3 + (p1 >> 32) + (p2 >> 32) + (mid >> 32);
    return r;
}

uint64_t fw_mul64_hi(uint64_t a, uint64_t b) { return fw_u128_mul64(a, b).w[1]; }

fw_u128 fw_u128_mul(const fw_u128 *a, const fw_u128 *b) {
    fw_u128 r;
    fw_u128 t = fw_u128_mul64(a->w[0], b->w[0]);
    r.w[0] = t.w[0];
    r.w[1] = t.w[1];
    t = fw_u128_mul64(a->w[0], b->w[1]);
    r.w[1] += t.w[0];
    t = fw_u128_mul64(a->w[1], b->w[0]);
    r.w[1] += t.w[0];
    return r;
}

/* ======================================================================= u256 */
void fw_u256_zero(fw_u256 *v) { v->w[0] = v->w[1] = v->w[2] = v->w[3] = 0; }

fw_u256 fw_u256_from_u64(uint64_t v) {
    fw_u256 r;
    r.w[0] = v;
    r.w[1] = r.w[2] = r.w[3] = 0;
    return r;
}

void fw_u256_add_small(fw_u256 *v, uint64_t add) {
    uint64_t s = v->w[0] + add;
    uint64_t carry = (s < v->w[0]) ? 1u : 0u;
    v->w[0] = s;
    for (int i = 1; i < 4 && carry; ++i) {
        uint64_t t = v->w[i] + carry;
        carry = (t < v->w[i]) ? 1u : 0u;
        v->w[i] = t;
    }
}

void fw_u256_inc(fw_u256 *v) { fw_u256_add_small(v, 1); }

uint64_t fw_u256_mul_small(fw_u256 *v, uint64_t m) {
    uint64_t carry = 0;
    for (int i = 0; i < 4; ++i) {
        fw_u128 p = fw_u128_mul64(v->w[i], m);
        uint64_t lo = p.w[0] + carry;
        uint64_t hi = p.w[1];
        if (lo < carry) hi += 1;
        v->w[i] = lo;
        carry = hi;
    }
    return carry;
}

uint64_t fw_u256_div10(fw_u256 *v) {
    uint64_t rem = 0;
    for (int i = 3; i >= 0; --i) {
        uint64_t q = v->w[i] / 10;
        uint64_t r = v->w[i] % 10;
        q += rem * 0x1999999999999999ULL;
        r += rem * 6ULL;
        q += r / 10;
        r %= 10;
        v->w[i] = q;
        rem = r;
    }
    return rem;
}

void fw_u256_div10_full(fw_u256 *v, uint64_t *rem_out) { *rem_out = fw_u256_div10(v); }

int fw_u256_cmp(const fw_u256 *a, const fw_u256 *b) {
    for (int i = 3; i >= 0; --i) {
        if (a->w[i] != b->w[i]) return a->w[i] < b->w[i] ? -1 : 1;
    }
    return 0;
}

bool fw_u256_is_zero(const fw_u256 *v) {
    return (v->w[0] | v->w[1] | v->w[2] | v->w[3]) == 0;
}

bool fw_u256_ge_u64(const fw_u256 *v, uint64_t x) {
    if (v->w[1] | v->w[2] | v->w[3]) return true;
    return v->w[0] >= x;
}

fw_u256 fw_u256_shr(const fw_u256 *v, int n) {
    fw_u256 r;
    if (n <= 0) return *v;
    if (n >= 256) {
        fw_u256_zero(&r);
        return r;
    }
    int limbs = n / 64, bits = n % 64;
    fw_u256_zero(&r);
    for (int i = 0; i < 4 - limbs; ++i) {
        r.w[i] = v->w[i + limbs] >> bits;
        if (bits && i + limbs + 1 < 4) r.w[i] |= v->w[i + limbs + 1] << (64 - bits);
    }
    return r;
}

fw_u256 fw_u256_shl(const fw_u256 *v, int n) {
    fw_u256 r;
    if (n <= 0) return *v;
    if (n >= 256) {
        fw_u256_zero(&r);
        return r;
    }
    int limbs = n / 64, bits = n % 64;
    fw_u256_zero(&r);
    for (int i = 3; i >= limbs; --i) {
        r.w[i] = v->w[i - limbs] << bits;
        if (bits && i - limbs - 1 >= 0) r.w[i] |= v->w[i - limbs - 1] >> (64 - bits);
    }
    return r;
}

/* r->w[idx..] += v with full carry propagation */
static void u256_add_at(fw_u256 *r, int idx, uint64_t v) {
    while (v && idx < 4) {
        uint64_t s = r->w[idx] + v;
        v = (s < r->w[idx]) ? 1u : 0u;
        r->w[idx] = s;
        ++idx;
    }
}

fw_u256 fw_u256_mul128(uint64_t a_lo, uint64_t a_hi, uint64_t b_lo, uint64_t b_hi) {
    fw_u256 r;
    fw_u128 p;
    fw_u256_zero(&r);

    p = fw_u128_mul64(a_lo, b_lo);
    r.w[0] = p.w[0];
    r.w[1] = p.w[1];

    p = fw_u128_mul64(a_hi, b_lo);
    u256_add_at(&r, 1, p.w[0]);
    u256_add_at(&r, 2, p.w[1]);

    p = fw_u128_mul64(a_lo, b_hi);
    u256_add_at(&r, 1, p.w[0]);
    u256_add_at(&r, 2, p.w[1]);

    p = fw_u128_mul64(a_hi, b_hi);
    u256_add_at(&r, 2, p.w[0]);
    u256_add_at(&r, 3, p.w[1]);
    return r;
}

fw_u256 fw_u256_mul(const fw_u256 *a, const fw_u256 *b) {
    fw_u256 r;
    fw_u256_zero(&r);
    for (int i = 0; i < 4; ++i) {
        if (!a->w[i]) continue;
        uint64_t carry = 0;
        for (int j = 0; j < 4 - i; ++j) {
            fw_u128 p = fw_u128_mul64(a->w[i], b->w[j]);
            uint64_t t = r.w[i + j] + p.w[0];
            uint64_t c1 = (t < r.w[i + j]) ? 1u : 0u; /* carry out of r + plo */
            uint64_t s = t + carry;
            uint64_t c2 = (s < t) ? 1u : 0u; /* carry out of (r + plo) + carry */
            r.w[i + j] = s;
            carry = p.w[1] + c1 + c2;
        }
    }
    return r;
}

int fw_u256_bit_length(const fw_u256 *v) {
    for (int i = 3; i >= 0; --i) {
        if (v->w[i]) return i * 64 + (64 - __builtin_clzll(v->w[i]));
    }
    return 0;
}

void fw_u256_to_dec(const fw_u256 *v, char *out, size_t cap) {
    char buf[96];
    int pos = (int)sizeof(buf) - 1;
    fw_u256 t = *v;
    buf[pos] = '\0';
    if (fw_u256_is_zero(&t)) {
        if (cap) {
            out[0] = '0';
            out[1] = '\0';
        }
        return;
    }
    while (!fw_u256_is_zero(&t)) {
        uint64_t r = fw_u256_div10(&t);
        buf[--pos] = (char)('0' + (int)r);
    }
    if (cap) {
        size_t n = strlen(&buf[pos]);
        if (n >= cap) n = cap - 1;
        memcpy(out, &buf[pos], n);
        out[n] = '\0';
    }
}

void fw_u256_from_dec_str(fw_u256 *v, const char *s) {
    fw_u256_zero(v);
    for (; *s; ++s) {
        if (*s < '0' || *s > '9') break;
        fw_u256_mul_small(v, 10);
        fw_u256_add_small(v, (uint64_t)(*s - '0'));
    }
}

uint64_t fw_u256_lo(const fw_u256 *v) { return v->w[0]; }
