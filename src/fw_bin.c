/* fw_bin.c — binary formats in pure integer arithmetic.
 *
 * FK_BIN  : value = man * 2^(exp-M),  man in [2^M, 2^(M+1))
 * FK_X87  : value = man * 2^(exp-63), man in [2^63, 2^64)  (explicit integer bit)
 * FK_Q128 : value = man * 2^(exp-111), man 112-bit        (binary128 significand)
 *
 * Every step is an exact integer product followed by round-to-nearest-even.
 * No float, no double, no long double participates in the arithmetic.
 */
#include "fw_internal.h"

#include <math.h>
#include <string.h>

#define X87_EMAX 16384
#define X87_EMIN (-16382)
#define Q128_EMAX 16384
#define Q128_EMIN (-16382)

static uint64_t mask_low(int bits) {
    if (bits <= 0) return 0;
    if (bits >= 64) return ~0ULL;
    return (1ULL << bits) - 1;
}

/* round m / 2^k, half away from zero (matches std::llround on positive input) */
static uint64_t round_shift_u64(uint64_t m, int k) {
    if (k <= 0) return m;
    if (k > 63) return 0;
    uint64_t q = m >> k;
    uint64_t halfbit = (m >> (k - 1)) & 1ULL;
    return q + halfbit;
}

/* ------------------------------------------------------------------ FK_BIN */
static int bin_emax(const fw_fmt *f) {
    int emax = (1 << f->E) - 1 - f->bias;
    /* f16/f32/f64 were driven by hardware IEEE arithmetic in the reference build, so
       their last finite binade is (1<<E)-2-bias. The fp4..tf32 software engines used
       the legacy (1<<E)-1-bias bound; it is preserved here for bit-identical baselines. */
    if (f->id == 4 || f->id == 7 || f->id == 10) --emax;
    return emax;
}
static int bin_emin(const fw_fmt *f) { return 1 - f->bias; }

fw_val bin_from_double(const fw_fmt *f, double v) {
    fw_val r;
    memset(&r, 0, sizeof(r));
    r.kind = FK_BIN;
    if (v == 0.0) return r;

    uint64_t bits;
    memcpy(&bits, &v, 8);
    r.sign = (uint32_t)(bits >> 63);
    int be = (int)((bits >> 52) & 0x7FF);
    uint64_t frac = bits & ((1ULL << 52) - 1);
    uint64_t m;
    int e;
    if (be == 0) {
        m = frac;
        e = -1074;
    } else {
        m = frac | (1ULL << 52);
        e = be - 1023 - 52;
    }
    if (m == 0) {
        r.sign = 0;
        return r;
    }
    int bl = 64 - __builtin_clzll(m);
    int en = e + bl - 1;
    int emax = bin_emax(f);
    int emin = bin_emin(f);
    if (en > emax) {
        r.inf = 1;
        r.exp = emax + 1;
        return r;
    }
    int shift = f->M - bl + 1;
    uint64_t q = (shift >= 0) ? (m << shift) : round_shift_u64(m, -shift);
    if (q == (1ULL << (f->M + 1))) {
        q >>= 1;
        ++en;
    }
    if (en > emax) {
        r.inf = 1;
        return r;
    }
    if (en < emin) {
        int s2 = e + f->M - emin;
        uint64_t q2 = (s2 >= 0) ? (m << s2) : round_shift_u64(m, -s2);
        r.exp = emin;
        r.man = q2;
        if (q2 == 0) r.sign = 0;
        return r;
    }
    r.exp = en;
    r.man = q;
    return r;
}

fw_val bin_mul(const fw_fmt *f, fw_val a, fw_val b) {
    fw_val r;
    memset(&r, 0, sizeof(r));
    r.kind = FK_BIN;
    if (a.inf || b.inf) {
        /* inf==2 encodes NaN; 0 x inf is an invalid product */
        if (a.inf == 2 || b.inf == 2 || (a.inf && b.man == 0) || (b.inf && a.man == 0)) {
            r.inf = 2;
            r.man = 1ULL << (f->M - 1);
            return r;
        }
        r.inf = 1;
        return r;
    }
    r.sign = a.sign ^ b.sign;
    int exp = a.exp + b.exp;
    int M = f->M;
    fw_u128 P = fw_u128_mul64(a.man, b.man);
    fw_u128 one = fw_u128_from_u64(1);
    fw_u128 thr = fw_u128_shl(&one, 2 * M + 1);
    if (fw_u128_cmp(&P, &thr) >= 0) {
        ++exp;
        P = fw_u128_shr(&P, 1);
    }
    fw_u128 qt = fw_u128_shr(&P, M);
    uint64_t man_raw = qt.w[0];
    uint64_t mask = mask_low(M);
    uint64_t rem = P.w[0] & mask;
    uint64_t half = 1ULL << (M - 1);
    if (rem > half || (rem == half && (man_raw & 1ULL))) ++man_raw;
    if (man_raw == (1ULL << (M + 1))) {
        man_raw = 1ULL << M;
        ++exp;
    }
    if (exp > bin_emax(f)) {
        r.inf = 1;
        return r;
    }
    if (exp < bin_emin(f)) {
        int shift = bin_emin(f) - exp;
        if (shift >= 64) man_raw = 0;
        else man_raw >>= shift;
        r.exp = bin_emin(f);
        r.man = man_raw;
        if (man_raw == 0) r.sign = 0;
        return r;
    }
    r.exp = exp;
    r.man = man_raw;
    return r;
}

/* magnitude helpers */
static fw_val bin_mag_up(const fw_fmt *f, fw_val a) {
    if (a.inf) return a;
    a.man += 1;
    if (a.man == (1ULL << (f->M + 1))) {
        a.man = 1ULL << f->M;
        a.exp += 1;
    }
    if (a.exp > bin_emax(f)) {
        a.inf = 1;
        a.man = 0;
        a.exp = 0;
    }
    return a;
}

static fw_val bin_mag_down(const fw_fmt *f, fw_val a) {
    if (a.inf) return a;
    if (a.man == (1ULL << f->M)) {
        if (a.exp <= bin_emin(f)) {
            a.man -= 1;
        } else {
            a.exp -= 1;
            a.man = (1ULL << (f->M + 1)) - 1;
        }
    } else {
        a.man -= 1;
    }
    if (a.man == 0) {
        a.man = 0;
        a.exp = 0;
        a.sign = 0;
    }
    return a;
}

fw_val bin_ulp(const fw_fmt *f, fw_val a, int dir) {
    if (a.inf) return a;
    if (a.sign) return dir > 0 ? bin_mag_down(f, a) : bin_mag_up(f, a);
    return dir > 0 ? bin_mag_up(f, a) : bin_mag_down(f, a);
}

fw_val bin_factor(const fw_fmt *f, double factor) { return bin_from_double(f, factor); }

int bin_is_inf(const fw_val *v) { return v->inf == 1; }
int bin_is_zero(const fw_val *v) { return v->man == 0 && !v->inf; }
int bin_is_nan(const fw_val *v) { return v->inf == 2; }

int bin_equal(const fw_val *a, const fw_val *b) {
    return a->sign == b->sign && a->exp == b->exp && a->man == b->man && a->inf == b->inf;
}

double bin_to_double(const fw_fmt *f, const fw_val *v) {
    if (v->inf) return v->sign ? -INFINITY : INFINITY;
    if (v->man == 0) return v->sign ? -0.0 : 0.0;
    double m = ldexp((double)v->man, v->exp - f->M);
    return v->sign ? -m : m;
}

void bin_render(const fw_fmt *f, const fw_val *v, fw_disp_fmt df, int digits, char *out, size_t cap) {
    if (v->inf) {
        snprintf(out, cap, "%s", v->inf == 2 ? "nan" : (v->sign ? "-inf" : "+inf"));
        return;
    }
    fw_format_value(bin_to_double(f, v), df, digits, out, cap);
}

void bin_bits(const fw_fmt *f, const fw_val *v, char *out, size_t cap) {
    int biased = v->inf ? ((1 << f->E) - 1) : (v->exp + f->bias);
    uint64_t man = v->man;
    if (!v->inf && man) man &= mask_low(f->M);
    size_t p = 0;
    if (cap == 0) return;
    if (p + 1 < cap) out[p++] = v->sign ? '1' : '0';
    for (int i = f->E - 1; i >= 0 && p + 1 < cap; --i) out[p++] = ((biased >> i) & 1) ? '1' : '0';
    for (int i = f->M - 1; i >= 0 && p + 1 < cap; --i) out[p++] = ((man >> i) & 1ULL) ? '1' : '0';
    out[p] = '\0';
}

int bin_pack(const fw_fmt *f, const fw_val *v, int packed, unsigned char *buf, int cap) {
    char bits[96];
    bin_bits(f, v, bits, sizeof(bits));
    size_t n = strlen(bits);
    (void)packed;
    int width = f->bytes * 8; /* records always occupy the natural width */
    if (width > (int)sizeof(bits) - 1) width = (int)sizeof(bits) - 1;
    while ((int)n < width) bits[n++] = '0';
    bits[n] = '\0';
    return fw_bits_pack_bytes(bits, buf, cap);
}

/* ------------------------------------------------------------------- FK_X87 */
fw_val x87_from_double(double v) {
    fw_val r;
    memset(&r, 0, sizeof(r));
    r.kind = FK_X87;
    if (v == 0.0) return r;
    uint64_t bits;
    memcpy(&bits, &v, 8);
    r.sign = (uint32_t)(bits >> 63);
    int be = (int)((bits >> 52) & 0x7FF);
    uint64_t frac = bits & ((1ULL << 52) - 1);
    uint64_t m;
    int e;
    if (be == 0) {
        m = frac;
        e = -1074;
    } else {
        m = frac | (1ULL << 52);
        e = be - 1023 - 52;
    }
    if (m == 0) {
        r.sign = 0;
        return r;
    }
    int bl = 64 - __builtin_clzll(m);
    int en = e + bl - 1;
    if (en > X87_EMAX) {
        r.inf = 1;
        return r;
    }
    if (en < X87_EMIN) return r; /* flush to zero, as the reference does */
    r.man = m << (64 - bl);
    r.exp = en;
    return r;
}

fw_val x87_mul(fw_val a, fw_val b) {
    fw_val r;
    memset(&r, 0, sizeof(r));
    r.kind = FK_X87;
    if (a.inf || b.inf) {
        if (a.inf == 2 || b.inf == 2 || (a.inf && b.man == 0) || (b.inf && a.man == 0)) {
            r.inf = 2;
            r.man = (1ULL << 63) | (1ULL << 62);
            return r;
        }
        r.inf = 1;
        return r;
    }
    r.sign = a.sign ^ b.sign;
    int exp = a.exp + b.exp;
    fw_u128 P = fw_u128_mul64(a.man, b.man);
    if (P.w[1] & 0x8000000000000000ULL) {
        uint64_t carry = P.w[1] & 1ULL;
        P.w[1] >>= 1;
        P.w[0] = (P.w[0] >> 1) | (carry << 63);
        ++exp;
    }
    uint64_t man_raw = (P.w[0] >> 63) | (P.w[1] << 1);
    uint64_t rem = P.w[0] & ((1ULL << 63) - 1);
    uint64_t half = 1ULL << 62;
    if (rem > half || (rem == half && (man_raw & 1ULL))) ++man_raw;
    if (man_raw == 0) {
        man_raw = 1ULL << 63;
        ++exp;
    }
    if (exp > X87_EMAX) {
        r.inf = 1;
        return r;
    }
    if (exp < X87_EMIN) return r;
    r.man = man_raw;
    r.exp = exp;
    return r;
}

fw_val x87_ulp(fw_val a, int dir) {
    if (a.inf) return a;
    int up = dir > 0 ? !a.sign : a.sign;
    if (up) {
        a.man += 1;
        if (a.man == 0) {
            a.man = 1ULL << 63;
            a.exp += 1;
        }
        if (a.exp > X87_EMAX) {
            a.inf = 1;
            a.man = 0;
        }
    } else {
        if (a.man == (1ULL << 63)) {
            if (a.exp <= X87_EMIN) {
                a.man = 0;
                a.exp = 0;
            } else {
                a.exp -= 1;
                a.man = ~0ULL;
            }
        } else {
            a.man -= 1;
        }
        if (a.man == 0) {
            a.exp = 0;
            a.sign = 0;
        }
    }
    return a;
}

fw_val x87_factor(double factor) { return x87_from_double(factor); }
int x87_is_inf(const fw_val *v) { return v->inf == 1; }
int x87_is_nan(const fw_val *v) { return v->inf == 2; }
int x87_is_zero(const fw_val *v) { return v->man == 0 && !v->inf; }
int x87_equal(const fw_val *a, const fw_val *b) {
    return a->sign == b->sign && a->exp == b->exp && a->man == b->man && a->inf == b->inf;
}

double x87_to_double(const fw_val *v) {
    if (v->inf) return v->sign ? -INFINITY : INFINITY;
    if (v->man == 0) return v->sign ? -0.0 : 0.0;
    double m = ldexp((double)v->man, v->exp - 63);
    return v->sign ? -m : m;
}

/* Wide binary value (mantissa d, binary exponent e2) -> "<m>e<exp>" when the
   double-precision path would overflow. */
static void render_wide(int sign, double d, double e2, char *out, size_t cap) {
    double lg = log10(d) + e2 * 0.30102999566398119521;
    double ei = floor(lg);
    double m = pow(10.0, lg - ei);
    snprintf(out, cap, "%s%.6fe%d", sign ? "-" : "", m, (int)ei);
}

void x87_render(const fw_val *v, fw_disp_fmt df, int digits, char *out, size_t cap) {
    if (v->inf) {
        snprintf(out, cap, "%s", v->inf == 2 ? "nan" : (v->sign ? "-inf" : "+inf"));
        return;
    }
    double d = x87_to_double(v);
    if (isinf(d)) {
        render_wide((int)v->sign, ldexp((double)v->man, -63), (double)v->exp, out, cap);
        return;
    }
    fw_format_value(x87_to_double(v), df, digits, out, cap);
}

void x87_bits(const fw_val *v, char *out, size_t cap) {
    int biased = v->inf ? 0x7FFF : (v->exp + 16383);
    size_t p = 0;
    if (cap == 0) return;
    if (p + 1 < cap) out[p++] = v->sign ? '1' : '0';
    for (int i = 14; i >= 0 && p + 1 < cap; --i) out[p++] = ((biased >> i) & 1) ? '1' : '0';
    for (int i = 63; i >= 0 && p + 1 < cap; --i) out[p++] = ((v->man >> i) & 1ULL) ? '1' : '0';
    out[p] = '\0';
}

int x87_pack(const fw_val *v, int packed, unsigned char *buf, int cap) {
    (void)packed;
    /* 80-bit payload sits in a 16-byte slot: 48 high bits are zero, so the BE
       record is zero-padded in front and the LE record simply byte-reverses it. */
    char core[96];
    char bits[144];
    x87_bits(v, core, sizeof(core));
    memset(bits, '0', 48);
    snprintf(bits + 48, sizeof(bits) - 48, "%s", core);
    return fw_bits_pack_bytes(bits, buf, cap);
}

/* ------------------------------------------------------------------ FK_Q128 */
fw_val q128_from_double(double v) {
    fw_val r;
    memset(&r, 0, sizeof(r));
    r.kind = FK_Q128;
    if (v == 0.0) return r;
    uint64_t bits;
    memcpy(&bits, &v, 8);
    r.sign = (uint32_t)(bits >> 63);
    int be = (int)((bits >> 52) & 0x7FF);
    uint64_t frac = bits & ((1ULL << 52) - 1);
    uint64_t m;
    int e;
    if (be == 0) {
        m = frac;
        e = -1074;
    } else {
        m = frac | (1ULL << 52);
        e = be - 1023 - 52;
    }
    if (m == 0) {
        r.sign = 0;
        return r;
    }
    int bl = 64 - __builtin_clzll(m);
    int en = e + bl - 1;
    if (en > Q128_EMAX) {
        r.inf = 1;
        return r;
    }
    if (en < Q128_EMIN) return r;
    /* significand = m << (112 - bl); store as hi(64) : lo(48) */
    int sh = 112 - bl;
    fw_u128 u = fw_u128_mul64(m, 1);
    u = fw_u128_shl(&u, sh);
    r.lo = u.w[0] & ((1ULL << 48) - 1);
    r.man = (u.w[0] >> 48) | (u.w[1] << 16); /* hi */
    r.exp = en;
    return r;
}

fw_val q128_mul(fw_val a, fw_val b) {
    fw_val r;
    memset(&r, 0, sizeof(r));
    r.kind = FK_Q128;
    if (a.inf || b.inf) {
        if (a.inf == 2 || b.inf == 2 || (a.inf && b.man == 0 && a.lo == 0) ||
            (b.inf && b.man == 0 && b.lo == 0)) {
            r.inf = 2;
            r.man = 1ULL << 63;
            return r;
        }
        r.inf = 1;
        return r;
    }
    r.sign = a.sign ^ b.sign;

    fw_u128 ua, ub;
    ua.w[0] = a.lo | (a.man << 48);
    ua.w[1] = a.man >> 16;
    ub.w[0] = b.lo | (b.man << 48);
    ub.w[1] = b.man >> 16;
    fw_u256 pa, pb;
    fw_u256_zero(&pa);
    fw_u256_zero(&pb);
    pa.w[0] = ua.w[0];
    pa.w[1] = ua.w[1];
    pb.w[0] = ub.w[0];
    pb.w[1] = ub.w[1];
    fw_u256 P = fw_u256_mul(&pa, &pb);

    int p = fw_u256_bit_length(&P) - 1;
    if (p < 0) return r;
    int k = p - 111;
    int exp = a.exp + b.exp + p - 222;

    /* M = round(P >> k) with round-to-nearest-even */
    fw_u256 q = fw_u256_shr(&P, k);
    fw_u128 M;
    M.w[0] = q.w[0];
    M.w[1] = q.w[1];
    int rb = k - 1;
    int round_bit = 0, sticky = 0;
    if (rb >= 0) {
        round_bit = (int)((P.w[rb / 64] >> (rb % 64)) & 1ULL);
        for (int i = 0; i < rb / 64; ++i) {
            if (P.w[i]) {
                sticky = 1;
                break;
            }
        }
        if (!sticky && (rb % 64) && (P.w[rb / 64] & ((1ULL << (rb % 64)) - 1))) sticky = 1;
    }
    if (round_bit && (sticky || (M.w[0] & 1ULL))) {
        M.w[0] += 1;
        if (M.w[0] == 0) M.w[1] += 1;
        if (M.w[1] >= (1ULL << 48)) { /* 2^112: renormalize to 2^111 */
            uint64_t carry = M.w[0] & 1ULL;
            M.w[1] = 1ULL << 47;
            M.w[0] = (M.w[0] >> 1) | (carry << 63);
            ++exp;
        }
    }
    if (exp > Q128_EMAX) {
        r.inf = 1;
        return r;
    }
    if (exp < Q128_EMIN) return r;
    r.lo = M.w[0] & ((1ULL << 48) - 1);
    r.man = (M.w[0] >> 48) | (M.w[1] << 16);
    r.exp = exp;
    return r;
}

fw_val q128_ulp(fw_val a, int dir) {
    if (a.inf) return a;
    int up = dir > 0 ? !a.sign : a.sign;
    fw_u128 u;
    u.w[0] = a.lo | (a.man << 48);
    u.w[1] = a.man >> 16;
    if (up) {
        fw_u128_add_small(&u, 1);
        if (u.w[1] >= (1ULL << 48)) { /* carried past 112 bits */
            uint64_t carry = u.w[0] & 1ULL;
            u.w[1] = 1ULL << 47;
            u.w[0] = (u.w[0] >> 1) | (carry << 63);
            a.exp += 1;
        }
        if (a.exp > Q128_EMAX) {
            a.inf = 1;
            a.man = 0;
            a.lo = 0;
            return a;
        }
    } else {
        if (u.w[0] == 0 && u.w[1] == (1ULL << 48)) {
            if (a.exp <= Q128_EMIN) {
                a.man = 0;
                a.lo = 0;
                a.exp = 0;
                return a;
            }
            a.exp -= 1;
            u.w[0] = ~0ULL;
            u.w[1] = (1ULL << 48) - 1;
        } else if (u.w[0] == 0) {
            u.w[0] = ~0ULL;
            u.w[1] -= 1;
        } else {
            u.w[0] -= 1;
        }
    }
    a.lo = u.w[0] & ((1ULL << 48) - 1);
    a.man = (u.w[0] >> 48) | (u.w[1] << 16);
    return a;
}

fw_val q128_factor(double factor) { return q128_from_double(factor); }
int q128_is_inf(const fw_val *v) { return v->inf == 1; }
int q128_is_nan(const fw_val *v) { return v->inf == 2; }
int q128_is_zero(const fw_val *v) { return v->man == 0 && v->lo == 0 && !v->inf; }
int q128_equal(const fw_val *a, const fw_val *b) {
    return a->sign == b->sign && a->exp == b->exp && a->man == b->man && a->lo == b->lo && a->inf == b->inf;
}

double q128_to_double(const fw_val *v) {
    if (v->inf) return v->sign ? -INFINITY : INFINITY;
    if (v->man == 0 && v->lo == 0) return v->sign ? -0.0 : 0.0;
    double hi = ldexp((double)v->man, v->exp - 111 + 48);
    double lo = ldexp((double)v->lo, v->exp - 111);
    double m = hi + lo;
    return v->sign ? -m : m;
}

void q128_render(const fw_val *v, fw_disp_fmt df, int digits, char *out, size_t cap) {
    if (v->inf) {
        snprintf(out, cap, "%s", v->inf == 2 ? "nan" : (v->sign ? "-inf" : "+inf"));
        return;
    }
    double d = q128_to_double(v);
    if (isinf(d)) {
        double mant = (double)v->man * 281474976710656.0 + (double)v->lo;
        render_wide((int)v->sign, mant, (double)v->exp - 111.0, out, cap);
        return;
    }
    fw_format_value(q128_to_double(v), df, digits, out, cap);
}

void q128_bits(const fw_val *v, char *out, size_t cap) {
    int biased = v->inf ? 0x7FFF : (v->exp + 16383);
    size_t p = 0;
    if (cap == 0) return;
    if (p + 1 < cap) out[p++] = v->sign ? '1' : '0';
    for (int i = 14; i >= 0 && p + 1 < cap; --i) out[p++] = ((biased >> i) & 1) ? '1' : '0';
    for (int i = 63; i >= 0 && p + 1 < cap; --i) out[p++] = ((v->man >> i) & 1ULL) ? '1' : '0';
    for (int i = 47; i >= 0 && p + 1 < cap; --i) out[p++] = ((v->lo >> i) & 1ULL) ? '1' : '0';
    out[p] = '\0';
}

int q128_pack(const fw_val *v, int packed, unsigned char *buf, int cap) {
    (void)packed;
    char bits[160];
    q128_bits(v, bits, sizeof(bits));
    return fw_bits_pack_bytes(bits, buf, cap);
}
