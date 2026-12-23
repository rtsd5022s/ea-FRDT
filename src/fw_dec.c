/* fw_dec.c — BID decimal formats: dec32/dec64 (uint64 coefficient) and
 * dec128 (34-digit decimal-string coefficient). All arithmetic is integer. */
#include "fw_internal.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

static uint64_t pow10u(int n) {
    uint64_t v = 1;
    while (n-- > 0) v *= 10;
    return v;
}

/* decimal digits of a double, `sig` significant digits, rounded by libc printf.
 * Returns digit string (no point) and the decimal exponent of its last digit. */
static void dec_digits_from_double(double v, int sig, char *digits, int *exp10) {
    char buf[64];
    snprintf(buf, sizeof(buf), "%.*e", sig - 1, fabs(v));
    int e = 0;
    char *ep = strchr(buf, 'e');
    if (ep) e = atoi(ep + 1);
    int n = 0;
    for (char *p = buf; *p && *p != 'e'; ++p) {
        if (*p >= '0' && *p <= '9') digits[n++] = *p;
    }
    digits[n] = '\0';
    *exp10 = e - (n - 1);
}

/* ------------------------------------------------------------------ FK_DEC */
fw_val dec_from_double(const fw_fmt *f, double v) {
    fw_val r;
    memset(&r, 0, sizeof(r));
    r.kind = FK_DEC;
    if (v == 0.0) return r;
    if (isnan(v)) {
        r.inf = 1;
        return r;
    }
    r.sign = v < 0.0 ? 1u : 0u;
    char digits[40];
    int exp10 = 0;
    dec_digits_from_double(v, f->sig, digits, &exp10);
    uint64_t c = 0;
    for (char *p = digits; *p; ++p) c = c * 10 + (uint64_t)(*p - '0');
    r.man = c;
    r.exp = exp10;
    return r;
}

/* divide P by 10 while it exceeds maxc, rounding half-to-even, bumping exp */
static uint64_t dec_round(fw_u128 *P, int *exp, uint64_t maxc) {
    while (fw_u128_ge_u64(P, maxc)) {
        uint64_t r = fw_u128_div10(P);
        if (r > 5 || (r == 5 && (P->w[0] & 1ULL))) fw_u128_add_small(P, 1);
        ++(*exp);
        if (fw_u128_ge_u64(P, maxc) && P->w[0] == maxc && P->w[1] == 0) {
            P->w[0] = maxc / 10;
            ++(*exp);
        }
    }
    return P->w[0];
}

fw_val dec_mul(const fw_fmt *f, fw_val a, fw_val b) {
    fw_val r;
    memset(&r, 0, sizeof(r));
    r.kind = FK_DEC;
    if (a.inf || b.inf) {
        r.inf = 1;
        return r;
    }
    r.sign = a.sign ^ b.sign;
    fw_u128 P = fw_u128_mul64(a.man, b.man);
    int exp = a.exp + b.exp;
    uint64_t maxc = pow10u(f->sig);
    r.man = dec_round(&P, &exp, maxc);
    int cdigits = 0;
    for (uint64_t t = r.man; t > 0; t /= 10) ++cdigits;
    if (cdigits > 0 && exp + cdigits - 1 > f->emax) {
        r.inf = 1;
        return r;
    }
    if (exp + cdigits <= -f->emax + 1) {
        r.man = 0;
        r.exp = 0;
        r.sign = 0;
        return r;
    }
    r.exp = exp;
    return r;
}

fw_val dec_ulp(const fw_fmt *f, fw_val a, int dir) {
    if (a.inf) return a;
    uint64_t maxc = pow10u(f->sig);
    int up = dir > 0 ? !a.sign : a.sign;
    if (up) {
        a.man += 1;
        if (a.man >= maxc) {
            a.man /= 10;
            a.exp += 1;
        }
    } else {
        if (a.man <= 1) {
            a.man = 0;
            a.exp = 0;
            a.sign = 0;
        } else {
            a.man -= 1;
        }
    }
    return a;
}

fw_val dec_factor(const fw_fmt *f, double factor) { return dec_from_double(f, factor); }
int dec_is_inf(const fw_val *v) { return (int)v->inf; }
int dec_is_zero(const fw_val *v) { return v->man == 0 && !v->inf; }
int dec_equal(const fw_val *a, const fw_val *b) {
    return a->sign == b->sign && a->exp == b->exp && a->man == b->man && a->inf == b->inf;
}

double dec_to_double(const fw_val *v) {
    if (v->inf) return v->sign ? -INFINITY : INFINITY;
    double m = (double)v->man * pow(10.0, (double)v->exp);
    return v->sign ? -m : m;
}

void dec_render(const fw_fmt *f, const fw_val *v, fw_disp_fmt df, int digits, char *out, size_t cap) {
    if (v->inf) {
        snprintf(out, cap, "%s", v->sign ? "-inf" : "+inf");
        return;
    }
    char coeff[40];
    snprintf(coeff, sizeof(coeff), "%llu", (unsigned long long)v->man);
    fw_render_decimal(v->sign ? "-" : "", coeff, v->exp, f->sig, df, digits, out, cap);
}

void dec_bits(const fw_fmt *f, const fw_val *v, char *out, size_t cap) {
    /* BID: sign | combo(5) | exponent continuation | coefficient continuation */
    int exp_cont = f->exp_bits;                 /* 6 / 8 */
    int cbits = (f->sig == 7) ? 20 : 50;        /* dec32 / dec64 */
    int be = v->inf ? 0 : (v->exp + f->dbias);
    size_t p = 0;
    if (cap == 0) return;
    if (p + 1 < cap) out[p++] = v->sign ? '1' : '0';
    if (v->inf) {
        for (int i = 0; i < 5 && p + 1 < cap; ++i) out[p++] = '1';
        for (int i = 0; i < exp_cont && p + 1 < cap; ++i) out[p++] = '0';
        for (int i = 0; i < cbits && p + 1 < cap; ++i) out[p++] = '0';
        out[p] = '\0';
        return;
    }
    char buf[24];
    snprintf(buf, sizeof(buf), "%llu", (unsigned long long)v->man);
    int ndig = (int)strlen(buf);
    int msw = 0;
    uint64_t rest = 0;
    if (ndig > 0) {
        msw = buf[0] - '0';
        rest = strtoull(buf + 1, NULL, 10);
        if (ndig - 1 < f->sig - 1) {
            for (int i = 0; i < f->sig - ndig; ++i) rest *= 10;
        }
    }
    int e2 = (be >> exp_cont) & 0x3;
    int combo = (msw <= 7) ? ((e2 << 3) | (msw & 0x7)) : (0x18 | (e2 << 1) | (msw - 8));
    for (int i = 4; i >= 0 && p + 1 < cap; --i) out[p++] = ((combo >> i) & 1) ? '1' : '0';
    for (int i = exp_cont - 1; i >= 0 && p + 1 < cap; --i) out[p++] = ((be >> i) & 1) ? '1' : '0';
    for (int i = cbits - 1; i >= 0 && p + 1 < cap; --i) out[p++] = ((rest >> i) & 1ULL) ? '1' : '0';
    out[p] = '\0';
}

int dec_pack(const fw_fmt *f, const fw_val *v, unsigned char *buf, int cap) {
    char bits[80];
    dec_bits(f, v, bits, sizeof(bits));
    return fw_bits_pack_bytes(bits, buf, cap);
}

/* --------------------------------------------------------------- FK_BIGDEC */
static int dec_str_digits(const char *s) { return (int)strlen(s); }

static void dec_str_strip(char *s) {
    char *p = s;
    while (p[0] == '0' && p[1]) ++p;
    if (p != s) memmove(s, p, strlen(p) + 1);
}

/* multiply decimal strings: out gets a*b */
static void dec_str_mul(const char *a, const char *b, char *out, size_t cap) {
    int la = (int)strlen(a), lb = (int)strlen(b);
    int tmp[80] = {0};
    if (la + lb >= (int)(sizeof(tmp) / sizeof(tmp[0]))) {
        if (cap) out[0] = '\0';
        return;
    }
    for (int i = la - 1; i >= 0; --i) {
        for (int j = lb - 1; j >= 0; --j) {
            tmp[i + j + 1] += (a[i] - '0') * (b[j] - '0');
        }
    }
    for (int k = la + lb - 1; k > 0; --k) {
        tmp[k - 1] += tmp[k] / 10;
        tmp[k] %= 10;
    }
    int n = 0;
    size_t pos = 0;
    while (n < la + lb - 1 && tmp[n] == 0) ++n;
    for (int k = n; k < la + lb && pos + 1 < cap; ++k) out[pos++] = (char)('0' + tmp[k]);
    out[pos] = '\0';
    if (pos == 0 && cap) {
        out[0] = '0';
        out[1] = '\0';
    }
}

/* shortest round-trip decimal digits of |v| (matches the reference engine, which
   feeds bigdec the human-readable form: 1.02 -> "102" x 10^-2, not the 34-digit
   binary expansion). */
static void bigdec_digits_short(double v, char *digits, int *exp10) {
    char buf[80];
    snprintf(buf, sizeof(buf), "%.17g", v < 0.0 ? -v : v);
    char *e = strchr(buf, 'e');
    int e10 = e ? atoi(e + 1) : 0;
    if (e) *e = '\0';
    char *dot = strchr(buf, '.');
    int fraclen = 0;
    if (dot) {
        fraclen = (int)strlen(dot + 1);
        memmove(dot, dot + 1, strlen(dot + 1) + 1);
    }
    char *p = buf;
    while (*p == '0' && p[1]) ++p;
    int nd = (int)strlen(p);
    int stripped = 0;
    while (nd > 1 && p[nd - 1] == '0') {
        p[--nd] = '\0';
        ++stripped;
    }
    *exp10 = e10 - fraclen + stripped;
    memcpy(digits, p, (size_t)nd + 1);
}

fw_val bigdec_from_double(double v) {
    fw_val r;
    memset(&r, 0, sizeof(r));
    r.kind = FK_BIGDEC;
    if (v == 0.0) return r;
    r.sign = v < 0.0 ? 1u : 0u;
    char digits[40];
    int exp10 = 0;
    bigdec_digits_short(v, digits, &exp10);
    snprintf(r.coeff, sizeof(r.coeff), "%s", digits);
    r.exp = exp10;
    return r;
}

fw_val bigdec_mul(fw_val a, fw_val b) {
    fw_val r;
    memset(&r, 0, sizeof(r));
    r.kind = FK_BIGDEC;
    if (a.inf || b.inf) {
        r.inf = 1;
        return r;
    }
    r.sign = a.sign ^ b.sign;
    char prod[80];
    dec_str_mul(a.coeff, b.coeff, prod, sizeof(prod));
    int exp = a.exp + b.exp;
    /* round once at the 34-digit boundary, round-half-to-even with sticky.
       (Rounds a single time: rounding digit-by-digit would double-round.) */
    int n = dec_str_digits(prod);
    if (n > 34) {
        int drop = n - 34;
        int rd = prod[34] - '0';
        int sticky = 0;
        for (int i = 35; i < n; ++i) {
            if (prod[i] != '0') {
                sticky = 1;
                break;
            }
        }
        prod[34] = '\0';
        if (rd > 5 || (rd == 5 && (sticky || ((prod[33] - '0') & 1)))) {
            int i = 33;
            while (i >= 0 && prod[i] == '9') {
                prod[i] = '0';
                --i;
            }
            if (i < 0) {
                memmove(prod + 1, prod, 34);
                prod[0] = '1';
                prod[35] = '\0';
            } else {
                prod[i] += 1;
            }
        }
        exp += drop;
    }
    dec_str_strip(prod);
    snprintf(r.coeff, sizeof(r.coeff), "%s", prod);
    int nd = dec_str_digits(prod);
    if (nd > 0 && exp + nd - 1 > 6144) {
        r.inf = 1;
        return r;
    }
    if (nd > 0 && exp + nd - 1 < 1 - 6144) {
        /* Underflow keys on the leading digit: a min-normal start (10^-6143)
           must survive the first multiply instead of collapsing to zero. */
        snprintf(r.coeff, sizeof(r.coeff), "0");
        r.exp = 0;
        r.sign = 0;
        return r;
    }
    r.exp = exp;
    return r;
}

fw_val bigdec_ulp(fw_val a, int dir) {
    if (a.inf) return a;
    int up = dir > 0 ? !a.sign : a.sign;
    if (!a.coeff[0] || (a.coeff[0] == '0' && !a.coeff[1])) {
        if (!up) {
            snprintf(a.coeff, sizeof(a.coeff), "0");
            a.exp = 0;
            a.sign = 0;
            return a;
        }
        snprintf(a.coeff, sizeof(a.coeff), "1");
        a.exp = 1 - 6144 - 33; /* smallest positive subnormal: 10^-6176 */
        a.sign = 0;
        return a;
    }
    int n = (int)strlen(a.coeff);
    /* One ULP is the last digit of the 34-significant-digit grid. The stored
       coefficient is shortest-form ("1", "102", ...), so pad it out to the
       grid before touching the last digit; subnormals clamp to 10^-6176. */
    int etiny = 1 - 6144 - 33;
    int q = a.exp + n - 34;
    if (q < etiny) q = etiny;
    int pad = a.exp - q;
    if (pad < 0) pad = 0;
    if (n + pad > 34) pad = 34 - n;
    char dig[40];
    int len = 0;
    for (int i = 0; i < n && len < 34; ++i) dig[len++] = a.coeff[i];
    for (int i = 0; i < pad && len < 34; ++i) dig[len++] = '0';
    dig[len] = '\0';
    if (up) {
        int i = len - 1;
        while (i >= 0 && dig[i] == '9') {
            dig[i] = '0';
            --i;
        }
        if (i >= 0) {
            dig[i] += 1;
        } else {
            memmove(dig + 1, dig, (size_t)len + 1);
            dig[0] = '1';
            ++len;
        }
    } else {
        int i = len - 1;
        while (i >= 0 && dig[i] == '0') {
            dig[i] = '9';
            --i;
        }
        if (i < 0) {
            snprintf(a.coeff, sizeof(a.coeff), "0");
            a.exp = 0;
            a.sign = 0;
            return a;
        }
        dig[i] -= 1;
    }
    int lead = 0;
    while (lead < len - 1 && dig[lead] == '0') ++lead;
    if (lead > 0) {
        memmove(dig, dig + lead, (size_t)(len - lead) + 1);
        len -= lead;
    }
    if (len == 1 && dig[0] == '0') {
        snprintf(a.coeff, sizeof(a.coeff), "0");
        a.exp = 0;
        a.sign = 0;
        return a;
    }
    int z = 0;
    while (len - 1 - z > 0 && dig[len - 1 - z] == '0') ++z;
    if (z > 0) {
        len -= z;
        q += z;
        dig[len] = '\0';
    }
    snprintf(a.coeff, sizeof(a.coeff), "%s", dig);
    a.exp = q;
    if (q + (int)strlen(a.coeff) - 1 > 6144) a.inf = 1;
    return a;
}

fw_val bigdec_factor(double factor) { return bigdec_from_double(factor); }
int bigdec_is_inf(const fw_val *v) { return (int)v->inf; }
int bigdec_is_zero(const fw_val *v) {
    return !v->inf && (v->coeff[0] == '0' || v->coeff[0] == '\0');
}
int bigdec_equal(const fw_val *a, const fw_val *b) {
    return a->sign == b->sign && a->exp == b->exp && a->inf == b->inf &&
           strcmp(a->coeff, b->coeff) == 0;
}

double bigdec_to_double(const fw_val *v) {
    if (v->inf) return v->sign ? -INFINITY : INFINITY;
    double m = strtod(v->coeff, NULL) * pow(10.0, (double)v->exp);
    return v->sign ? -m : m;
}

void bigdec_render(const fw_val *v, fw_disp_fmt df, int digits, char *out, size_t cap) {
    if (v->inf) {
        snprintf(out, cap, "%s", v->sign ? "-inf" : "+inf");
        return;
    }
    fw_render_decimal(v->sign ? "-" : "", v->coeff, v->exp, 34, df, digits, out, cap);
}

void bigdec_bits(const fw_val *v, char *out, size_t cap) {
    int be = v->inf ? 0 : (v->exp + 6176);
    size_t p = 0;
    if (cap == 0) return;
    if (p + 1 < cap) out[p++] = v->sign ? '1' : '0';
    if (v->inf) {
        for (int i = 0; i < 5 && p + 1 < cap; ++i) out[p++] = '1';
        for (int i = 0; i < 12 && p + 1 < cap; ++i) out[p++] = '0';
        for (int i = 0; i < 110 && p + 1 < cap; ++i) out[p++] = '0';
        out[p] = '\0';
        return;
    }
    char buf[48];
    snprintf(buf, sizeof(buf), "%s", v->coeff);
    dec_str_strip(buf);
    int nd = (int)strlen(buf);
    if (nd < 34) {
        /* the reference codec right-pads the coefficient to 34 digits; the
           exponent must drop by the same pad so the encoded value is unchanged */
        int pad = 34 - nd;
        be -= pad;
        memset(buf + nd, '0', (size_t)pad);
        buf[34] = '\0';
        nd = 34;
    }
    int msw = buf[0] - '0';
    fw_u256 rest;
    fw_u256_from_dec_str(&rest, buf + 1);
    int e2 = (be >> 12) & 0x3;
    int combo = (msw <= 7) ? ((e2 << 3) | (msw & 0x7)) : (0x18 | (e2 << 1) | (msw - 8));
    for (int i = 4; i >= 0 && p + 1 < cap; --i) out[p++] = ((combo >> i) & 1) ? '1' : '0';
    for (int i = 11; i >= 0 && p + 1 < cap; --i) out[p++] = ((be >> i) & 1) ? '1' : '0';
    for (int i = 109; i >= 0 && p + 1 < cap; --i) {
        int bit = 0;
        if (i < 64) bit = (int)((rest.w[0] >> i) & 1ULL);
        else if (i < 128) bit = (int)((rest.w[1] >> (i - 64)) & 1ULL);
        out[p++] = bit ? '1' : '0';
    }
    out[p] = '\0';
}

int bigdec_pack(const fw_val *v, unsigned char *buf, int cap) {
    char bits[160];
    bigdec_bits(v, bits, sizeof(bits));
    return fw_bits_pack_bytes(bits, buf, cap);
}
