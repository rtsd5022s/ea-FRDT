/* fw_fmt.c — registry, family dispatch, walk driver, shared display helpers. */
#include "fw_internal.h"
#include "fw_str.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* ------------------------------------------------------------------ registry */
static const fw_fmt kFormats[] = {
    {0,  "FP4",         "fp4",        {NULL, NULL, NULL}, FK_BIN,    1,  2,  1,    1,   0,    0,    0,   0},
    {1,  "FP6",         "fp6",        {NULL, NULL, NULL}, FK_BIN,    1,  3,  2,    3,   0,    0,    0,   0},
    {2,  "FP8(E4M3)",   "fp8",        {"fp8-e4m3", "e4m3", NULL}, FK_BIN, 1, 4, 3, 7, 0, 0, 0, 0},
    {3,  "FP8(E5M2)",   "fp8-e5m2",   {"e5m2", NULL, NULL}, FK_BIN,  1,  5,  2,   15,   0,    0,    0,   0},
    {4,  "FP16",        "f16",        {"fp16", NULL, NULL}, FK_BIN,   2,  5, 10,   15,   0,    0,    0,   0},
    {5,  "BF16",        "bf16",       {NULL, NULL, NULL}, FK_BIN,    2,  8,  7,  127,   0,    0,    0,   0},
    {6,  "TF32",        "tf32",       {NULL, NULL, NULL}, FK_BIN,    4,  8, 10,  127,   0,    0,    0,   0},
    {7,  "FP32",        "f32",        {"fp32", NULL, NULL}, FK_BIN,   4,  8, 23,  127,   0,    0,    0,   0},
    {8,  "Dec32[BID]",  "dec32",      {"decimal32", NULL, NULL}, FK_DEC, 4, 0, 0, 0, 7, 96, 101, 6},
    {9,  "DPD32",       "dpd32",      {"dpd-dec32", NULL, NULL}, FK_DPD, 4, 0, 0, 0, 7, 96, 101, 6},
    {10, "FP64",        "f64",        {"fp64", NULL, NULL}, FK_BIN,   8, 11, 52, 1023,   0,    0,    0,   0},
    {11, "Dec64[BID]",  "dec64",      {"decimal64", NULL, NULL}, FK_DEC, 8, 0, 0, 0, 16, 384, 398, 8},
    {12, "DPD64",       "dpd64",      {"dpd-dec64", NULL, NULL}, FK_DPD, 8, 0, 0, 0, 16, 384, 398, 8},
    {13, "x87",         "x87",        {NULL, NULL, NULL}, FK_X87,   16, 15, 63, 16383,   0,    0,    0,   0},
    {14, "FP128",       "fp128",      {NULL, NULL, NULL}, FK_Q128,  16, 15, 112, 16383,  0,    0,    0,   0},
    {15, "Dec128[BID]", "dec128",     {"decimal128", NULL, NULL}, FK_BIGDEC, 16, 0, 0, 0, 34, 6144, 6176, 12},
    {16, "DPD128",      "dpd128",     {"dpd-dec128", NULL, NULL}, FK_DPD, 16, 0, 0, 0, 34, 6144, 6176, 12},
};

int fw_fmt_count(void) { return (int)(sizeof(kFormats) / sizeof(kFormats[0])); }

const fw_fmt *fw_fmt_at(int index) {
    if (index < 0 || index >= fw_fmt_count()) return NULL;
    return &kFormats[index];
}

const fw_fmt *fw_fmt_by_id(int id) {
    for (int i = 0; i < fw_fmt_count(); ++i)
        if (kFormats[i].id == id) return &kFormats[i];
    return NULL;
}

const fw_fmt *fw_fmt_by_token(const char *token) {
    if (!token) return NULL;
    char low[64];
    size_t n = strlen(token);
    if (n >= sizeof(low)) n = sizeof(low) - 1;
    for (size_t i = 0; i < n; ++i) {
        char c = token[i];
        low[i] = (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c;
    }
    low[n] = '\0';
    for (int i = 0; i < fw_fmt_count(); ++i) {
        const fw_fmt *f = &kFormats[i];
        if (strcmp(low, f->tok) == 0) return f;
        for (int a = 0; a < 3; ++a)
            if (f->alias[a] && strcmp(low, f->alias[a]) == 0) return f;
    }
    return NULL;
}

/* ------------------------------------------------------------------ helpers */
int fw_bits_pack_bytes(const char *bits, unsigned char *buf, int cap) {
    size_t n = strlen(bits);
    int nbytes = (int)((n + 7) / 8);
    if (nbytes > cap) return 0;
    memset(buf, 0, (size_t)nbytes);
    for (int i = 0; i < nbytes; ++i) {
        unsigned v = 0;
        for (int j = 0; j < 8; ++j) {
            int idx = i * 8 + j; /* MSB-first, trailing bits zero-filled */
            v <<= 1;
            if (idx < (int)n && bits[idx] == '1') v |= 1u;
        }
        buf[i] = (unsigned char)v;
    }
    if (g_dump_endian == 0) {
        for (int i = 0, j = nbytes - 1; i < j; ++i, --j) {
            unsigned char t = buf[i];
            buf[i] = buf[j];
            buf[j] = t;
        }
    }
    return nbytes;
}

void fw_render_decimal(const char *sign, const char *coeff, int exp10, int sig,
                       fw_disp_fmt df, int digits, char *out, size_t cap) {
    (void)sig; /* caller already rounded the coefficient to its significant digits */
    char d[48];
    snprintf(d, sizeof(d), "%s", coeff);
    char *p = d;
    while (p[0] == '0' && p[1]) ++p;
    if (p != d) memmove(d, p, strlen(p) + 1);
    int nd = (int)strlen(d);
    if (nd == 1 && d[0] == '0') {
        snprintf(out, cap, "0");
        return;
    }
    int e = exp10 + nd - 1;
    int prec = (digits < 0) ? 17 : digits;
    if (prec > 24) prec = 24;

    if (df == FW_DISP_FULL) {
        /* full positional form */
        int int_len = e + 1;
        size_t pos = 0;
        if (cap) out[0] = '\0';
        if (sign && sign[0] && pos + 1 < cap) out[pos++] = '-';
        if (int_len <= 0) {
            if (pos + 1 < cap) out[pos++] = '0';
            if (pos + 1 < cap) out[pos++] = '.';
            for (int i = 0; i < -int_len && pos + 1 < cap; ++i) out[pos++] = '0';
            for (int i = 0; i < nd && pos + 1 < cap; ++i) out[pos++] = d[i];
        } else {
            for (int i = 0; i < int_len && pos + 1 < cap; ++i)
                out[pos++] = (i < nd) ? d[i] : '0';
            if (pos + 1 < cap) out[pos++] = '.';
            if (nd > int_len) {
                for (int i = int_len; i < nd && pos + 1 < cap; ++i) out[pos++] = d[i];
            } else if (pos + 1 < cap) {
                out[pos++] = '0';
            }
        }
        out[pos] = '\0';
        return;
    }

    int e3 = e;
    if (df == FW_DISP_ENG) {
        e3 = (int)floor((double)e / 3.0) * 3;
    }
    int int_digits = e - e3 + 1; /* 1..3 for ENG, 1 for SCI */
    size_t pos = 0;
    if (cap) out[0] = '\0';
    if (sign && sign[0] && pos + 1 < cap) out[pos++] = '-';
    for (int i = 0; i < int_digits && pos + 1 < cap; ++i) out[pos++] = (i < nd) ? d[i] : '0';
    if (prec > 0) {
        if (pos + 1 < cap) out[pos++] = '.';
        for (int i = 0; i < prec && pos + 1 < cap; ++i) {
            int idx = int_digits + i;
            out[pos++] = (idx < nd) ? d[idx] : '0';
        }
    }
    if (pos + 4 < cap) {
        pos += (size_t)snprintf(out + pos, cap - pos, "e%+d", e3);
    }
    out[pos < cap ? pos : cap - 1] = '\0';
}

void fw_factor_digits(double factor, char *num, char *den, int *num_digits, int *den_digits) {
    snprintf(num, 24, "%.6f", factor);
    int n = 0;
    for (char *p = num; *p; ++p)
        if (*p >= '0' && *p <= '9') num[n++] = *p;
    num[n] = '\0';
    int nd = n;
    while (nd > 1 && num[0] == '0') {
        memmove(num, num + 1, (size_t)nd);
        --nd;
    }
    snprintf(den, 8, "1");
    for (int i = 0; i < 6; ++i) strcat(den, "0");
    *num_digits = nd;
    *den_digits = 7;
}

/* ------------------------------------------------------------------ dispatch */
fw_val fw_val_zero_of(const fw_fmt *f) {
    fw_val v;
    memset(&v, 0, sizeof(v));
    v.kind = (uint32_t)f->kind;
    return v;
}

fw_val fw_val_from_double(const fw_fmt *f, double v, fw_start_kind sk, const char *raw_start) {
    if (sk == FW_START_SUBNORMAL || sk == FW_START_MIN_NORMAL || sk == FW_START_MAX_FINITE) {
        /* boundary starts are built by the caller through fw_start_boundary() */
        (void)raw_start;
    }
    switch (f->kind) {
        case FK_BIN: return bin_from_double(f, v);
        case FK_X87: return x87_from_double(v);
        case FK_Q128: return q128_from_double(v);
        case FK_DEC: return dec_from_double(f, v);
        case FK_BIGDEC: return bigdec_from_double(v);
        case FK_DPD: return dpd_from_double(f, v);
        default: return fw_val_zero_of(f);
    }
}

fw_val fw_val_factor(const fw_fmt *f, double factor, fw_step_mode sm) {
    if (sm == FW_STEP_MUL_ULP) {
        /* multiplier = 1 + 1ULP in this format */
        switch (f->kind) {
            case FK_BIN: {
                fw_val one = bin_from_double(f, 1.0);
                return bin_ulp(f, one, +1);
            }
            case FK_X87: return x87_ulp(x87_from_double(1.0), +1);
            case FK_Q128: return q128_ulp(q128_from_double(1.0), +1);
            case FK_DEC: {
                fw_val one = dec_from_double(f, 1.0);
                return dec_ulp(f, one, +1);
            }
            case FK_BIGDEC: return bigdec_ulp(bigdec_from_double(1.0), +1);
            case FK_DPD: {
                fw_val one = dpd_from_double(f, 1.0);
                return dpd_ulp(f, one, +1);
            }
            default: break;
        }
    }
    switch (f->kind) {
        case FK_BIN: return bin_factor(f, factor);
        case FK_X87: return x87_factor(factor);
        case FK_Q128: return q128_factor(factor);
        case FK_DEC: return dec_factor(f, factor);
        case FK_BIGDEC: return bigdec_factor(factor);
        case FK_DPD: return dpd_from_double(f, 1.0);
        default: return fw_val_zero_of(f);
    }
}

fw_val fw_val_mul(const fw_fmt *f, fw_val a, fw_val b) {
    switch (f->kind) {
        case FK_BIN: return bin_mul(f, a, b);
        case FK_X87: return x87_mul(a, b);
        case FK_Q128: return q128_mul(a, b);
        case FK_DEC: return dec_mul(f, a, b);
        case FK_BIGDEC: return bigdec_mul(a, b);
        default: return a;
    }
}

fw_val fw_val_step(const fw_fmt *f, fw_val a, fw_val b, fw_step_mode sm, double factor) {
    if (f->kind == FK_DPD) {
        if (sm == FW_STEP_ADD_ULP) return dpd_ulp(f, a, +1);
        if (sm == FW_STEP_SUB_ULP) return dpd_ulp(f, a, -1);
        return dpd_mul(f, a, factor);
    }
    if (sm == FW_STEP_ADD_ULP || sm == FW_STEP_SUB_ULP) {
        int dir = (sm == FW_STEP_ADD_ULP) ? +1 : -1;
        switch (f->kind) {
            case FK_BIN: return bin_ulp(f, a, dir);
            case FK_X87: return x87_ulp(a, dir);
            case FK_Q128: return q128_ulp(a, dir);
            case FK_DEC: return dec_ulp(f, a, dir);
            case FK_BIGDEC: return bigdec_ulp(a, dir);
            default: return a;
        }
    }
    return fw_val_mul(f, a, b);
}

fw_val fw_val_ulp(const fw_fmt *f, fw_val a, int dir) {
    switch (f->kind) {
        case FK_BIN: return bin_ulp(f, a, dir);
        case FK_X87: return x87_ulp(a, dir);
        case FK_Q128: return q128_ulp(a, dir);
        case FK_DEC: return dec_ulp(f, a, dir);
        case FK_BIGDEC: return bigdec_ulp(a, dir);
        case FK_DPD: return dpd_ulp(f, a, dir);
        default: return a;
    }
}

int fw_val_is_inf(const fw_fmt *f, const fw_val *v) {
    switch (f->kind) {
        case FK_BIN: return bin_is_inf(v);
        case FK_X87: return x87_is_inf(v);
        case FK_Q128: return q128_is_inf(v);
        case FK_DEC: return dec_is_inf(v);
        case FK_BIGDEC: return bigdec_is_inf(v);
        case FK_DPD: return dpd_is_inf(v);
        default: return 0;
    }
}

int fw_val_is_zero(const fw_fmt *f, const fw_val *v) {
    switch (f->kind) {
        case FK_BIN: return bin_is_zero(v);
        case FK_X87: return x87_is_zero(v);
        case FK_Q128: return q128_is_zero(v);
        case FK_DEC: return dec_is_zero(v);
        case FK_BIGDEC: return bigdec_is_zero(v);
        case FK_DPD: return dpd_is_zero(v);
        default: return 0;
    }
}

int fw_val_is_nan(const fw_fmt *f, const fw_val *v) {
    switch (f->kind) {
        case FK_BIN: return bin_is_nan(v);
        case FK_X87: return x87_is_nan(v);
        case FK_Q128: return q128_is_nan(v);
        default: return 0;
    }
}

int fw_val_equal(const fw_fmt *f, const fw_val *a, const fw_val *b) {
    switch (f->kind) {
        case FK_BIN: return bin_equal(a, b);
        case FK_X87: return x87_equal(a, b);
        case FK_Q128: return q128_equal(a, b);
        case FK_DEC: return dec_equal(a, b);
        case FK_BIGDEC: return bigdec_equal(a, b);
        case FK_DPD: return dpd_equal(a, b);
        default: return 0;
    }
}

void fw_val_render(const fw_fmt *f, const fw_val *v, fw_disp_fmt df, int digits, char *out, size_t cap) {
    switch (f->kind) {
        case FK_BIN: bin_render(f, v, df, digits, out, cap); break;
        case FK_X87: x87_render(v, df, digits, out, cap); break;
        case FK_Q128: q128_render(v, df, digits, out, cap); break;
        case FK_DEC: dec_render(f, v, df, digits, out, cap); break;
        case FK_BIGDEC: bigdec_render(v, df, digits, out, cap); break;
        case FK_DPD: dpd_render(f, v, df, digits, out, cap); break;
        default: snprintf(out, cap, "?");
    }
}

void fw_val_bits(const fw_fmt *f, const fw_val *v, char *out, size_t cap) {
    switch (f->kind) {
        case FK_BIN: bin_bits(f, v, out, cap); break;
        case FK_X87: x87_bits(v, out, cap); break;
        case FK_Q128: q128_bits(v, out, cap); break;
        case FK_DEC: dec_bits(f, v, out, cap); break;
        case FK_BIGDEC: bigdec_bits(v, out, cap); break;
        case FK_DPD: dpd_bits(f, v, out, cap); break;
        default: if (cap) out[0] = '\0';
    }
}

void fw_val_extra(const fw_fmt *f, const fw_val *v, char *out, size_t cap) {
    (void)f;
    (void)v;
    if (cap) out[0] = '\0';
}

int fw_val_pack(const fw_fmt *f, const fw_val *v, int packed, unsigned char *buf, int cap) {
    switch (f->kind) {
        case FK_BIN:
            if (packed && f->id == 6) {
                /* tf32 tight record: 19-bit significand, 3 bytes */
                char tbits[40];
                bin_bits(f, v, tbits, sizeof(tbits));
                tbits[19] = '\0';
                return fw_bits_pack_bytes(tbits, buf, cap);
            }
            return bin_pack(f, v, packed, buf, cap);
        case FK_X87: return x87_pack(v, packed, buf, cap);
        case FK_Q128: return q128_pack(v, packed, buf, cap);
        case FK_DEC: return dec_pack(f, v, buf, cap);
        case FK_BIGDEC: return bigdec_pack(v, buf, cap);
        case FK_DPD: return dpd_pack(f, v, buf, cap);
        default: return 0;
    }
}

double fw_val_to_double(const fw_fmt *f, const fw_val *v) {
    switch (f->kind) {
        case FK_BIN: return bin_to_double(f, v);
        case FK_X87: return x87_to_double(v);
        case FK_Q128: return q128_to_double(v);
        case FK_DEC: return dec_to_double(v);
        case FK_BIGDEC: return bigdec_to_double(v);
        case FK_DPD: return dpd_to_double(v);
        default: return 0.0;
    }
}
