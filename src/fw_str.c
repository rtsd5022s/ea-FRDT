/* fw_str.c — string builder plus the display-layer helpers (bits, numbers). */
#include "fw_str.h"

#include "fw.h"

#include <ctype.h>
#include <errno.h>
#include <math.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------ builder */
void sb_init(fw_sb *s) {
    s->p = NULL;
    s->len = 0;
    s->cap = 0;
}

void sb_free(fw_sb *s) {
    free(s->p);
    s->p = NULL;
    s->len = s->cap = 0;
}

void sb_clear(fw_sb *s) {
    s->len = 0;
    if (s->p) s->p[0] = '\0';
}

void sb_reserve(fw_sb *s, size_t need) {
    if (s->cap >= need) return;
    size_t cap = s->cap ? s->cap : 256;
    while (cap < need) cap *= 2;
    char *p = (char *)realloc(s->p, cap);
    if (!p) abort();
    s->p = p;
    s->cap = cap;
    if (s->len == 0) s->p[0] = '\0';
}

void sb_putn(fw_sb *s, const char *text, size_t n) {
    sb_reserve(s, s->len + n + 1);
    memcpy(s->p + s->len, text, n);
    s->len += n;
    s->p[s->len] = '\0';
}

void sb_put(fw_sb *s, const char *text) {
    if (text) sb_putn(s, text, strlen(text));
}

void sb_putc(fw_sb *s, char c) {
    sb_reserve(s, s->len + 2);
    s->p[s->len++] = c;
    s->p[s->len] = '\0';
}

void sb_printf(fw_sb *s, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    va_list ap2;
    va_copy(ap2, ap);
    int need = vsnprintf(NULL, 0, fmt, ap);
    va_end(ap);
    if (need < 0) {
        va_end(ap2);
        return;
    }
    sb_reserve(s, s->len + (size_t)need + 1);
    vsnprintf(s->p + s->len, (size_t)need + 1, fmt, ap2);
    va_end(ap2);
    s->len += (size_t)need;
}

void sb_repeat(fw_sb *s, char c, int n) {
    if (n <= 0) return;
    sb_reserve(s, s->len + (size_t)n + 1);
    memset(s->p + s->len, c, (size_t)n);
    s->len += (size_t)n;
    s->p[s->len] = '\0';
}

const char *sb_str(fw_sb *s) {
    if (!s->p) {
        sb_reserve(s, 1);
        s->p[0] = '\0';
    }
    return s->p;
}

void sb_set(fw_sb *s, const char *text) {
    sb_clear(s);
    sb_put(s, text);
}

/* Group a plain decimal digit string in threes with commas: "1252586" ->
 * "1,252,586". Anything that is not all digits is copied verbatim. */
void fw_group_commas(const char *in, char *out, size_t cap) {
    size_t n = strlen(in), pos = 0;
    bool digits = n > 0;
    for (size_t i = 0; i < n; i++)
        if (in[i] < '0' || in[i] > '9') digits = false;
    if (!digits) {
        snprintf(out, cap, "%s", in);
        return;
    }
    for (size_t i = 0; i < n; i++) {
        if (i > 0 && (n - i) % 3 == 0) {
            if (pos + 2 > cap) break;
            out[pos++] = ',';
        }
        if (pos + 2 > cap) break;
        out[pos++] = in[i];
    }
    out[pos] = '\0';
}

/* --------------------------------------------------------------- bit render */
void fw_bits_to_hex(const char *bits, char *out, size_t cap) {
    size_t n = strlen(bits);
    size_t pad = (4 - (n % 4)) % 4;
    size_t pos = 0;
    static const char *hexd = "0123456789ABCDEF";
    size_t total = (n + pad) / 4;
    if (cap == 0) return;
    for (size_t i = 0; i < total; ++i) {
        int nib = 0;
        for (int j = 0; j < 4; ++j) {
            size_t idx = i * 4 + (size_t)j;
            nib <<= 1;
            if (idx >= pad) {
                size_t k = idx - pad;
                if (k < n && bits[k] == '1') nib |= 1;
            }
        }
        if (pos + 1 < cap) out[pos++] = hexd[nib];
    }
    if (cap) out[pos] = '\0';
}

void fw_raw_to_bits(uint64_t raw, int nbits, char *out, size_t cap) {
    size_t pos = 0;
    if (cap == 0) return;
    for (int i = nbits - 1; i >= 0 && pos + 1 < cap; --i) {
        out[pos++] = ((raw >> i) & 1u) ? '1' : '0';
    }
    out[pos] = '\0';
}

void fw_group_bits(const char *bits, int exp_bits, int man_bits, char *out, size_t cap) {
    size_t n = strlen(bits);
    size_t pos = 0;
    if (cap == 0) return;
    size_t sign_n = n > 0 ? 1 : 0;
    size_t exp_n = (size_t)(exp_bits > 0 ? exp_bits : 0);
    size_t man_n = (size_t)(man_bits > 0 ? man_bits : 0);
    if (exp_n > n - sign_n) exp_n = n - sign_n;
    if (man_n > n - sign_n - exp_n) man_n = n - sign_n - exp_n;
    for (size_t i = 0; i < sign_n && pos + 1 < cap; ++i) out[pos++] = bits[i];
    if (pos + 1 < cap) out[pos++] = ' ';
    for (size_t i = 0; i < exp_n && pos + 1 < cap; ++i) out[pos++] = bits[sign_n + i];
    if (pos + 1 < cap) out[pos++] = ' ';
    for (size_t i = 0; i < man_n && pos + 1 < cap; ++i) out[pos++] = bits[sign_n + exp_n + i];
    out[pos] = '\0';
}

void fw_group_dec_bits(const char *bits, int exp_cont, int coeff_bits, char *out, size_t cap) {
    size_t n = strlen(bits);
    size_t pos = 0;
    if (cap == 0) return;
    size_t head = n > 0 ? 1 : 0;
    size_t combo = (n >= 6) ? 5 : (n > 1 ? n - 1 : 0);
    size_t ec = (size_t)(exp_cont > 0 ? exp_cont : 0);
    if (ec > n - head - combo) ec = n - head - combo;
    size_t cb = (size_t)(coeff_bits > 0 ? coeff_bits : 0);
    if (cb > n - head - combo - ec) cb = n - head - combo - ec;
    for (size_t i = 0; i < head && pos + 1 < cap; ++i) out[pos++] = bits[i];
    if (pos + 1 < cap) out[pos++] = ' ';
    for (size_t i = 0; i < combo && pos + 1 < cap; ++i) out[pos++] = bits[head + i];
    if (pos + 1 < cap) out[pos++] = ' ';
    for (size_t i = 0; i < ec && pos + 1 < cap; ++i) out[pos++] = bits[head + combo + i];
    if (pos + 1 < cap) out[pos++] = ' ';
    for (size_t i = 0; i < cb && pos + 1 < cap; ++i) out[pos++] = bits[head + combo + ec + i];
    out[pos] = '\0';
}

/* ------------------------------------------------------------ number render */
void fw_format_value(double v, fw_disp_fmt fmt, int digits, char *out, size_t cap) {
    char buf[256];
    if (!isfinite(v)) {
        snprintf(buf, sizeof(buf), "%g", v);
        snprintf(out, cap, "%s", buf);
        return;
    }
    switch (fmt) {
        case FW_DISP_SCI:
            if (digits == -1) snprintf(buf, sizeof(buf), "%.17e", v);
            else snprintf(buf, sizeof(buf), "%.*e", digits, v);
            break;
        case FW_DISP_FULL:
            snprintf(buf, sizeof(buf), "%.12f", v);
            break;
        default: {
            if (v == 0.0) {
                snprintf(buf, sizeof(buf), "0e0");
                break;
            }
            int e = (int)floor(log10(fabs(v)));
            int e3 = (int)floor((double)e / 3.0) * 3;
            double m = v / pow(10.0, (double)e3);
            if (!isfinite(m)) {
                if (digits == -1) snprintf(buf, sizeof(buf), "%.17e", v);
                else snprintf(buf, sizeof(buf), "%.*e", digits, v);
                break;
            }
            if (digits == -1) snprintf(buf, sizeof(buf), "%ge%d", m, e3);
            else snprintf(buf, sizeof(buf), "%.*fe%d", digits, m, e3);
            break;
        }
    }
    snprintf(out, cap, "%s", buf);
}

/* ------------------------------------------------------------------ parsing */
static double half_bits_to_double(uint16_t h) {
    int sign = (h >> 15) & 1;
    int exp = (h >> 10) & 0x1F;
    int man = h & 0x3FF;
    double val;
    if (exp == 0) {
        val = ldexp((double)man, -24);
    } else if (exp == 31) {
        val = man ? NAN : INFINITY;
    } else {
        val = ldexp((double)(man | 0x400), exp - 25);
    }
    return sign ? -val : val;
}

bool fw_parse_number(const char *s, double *out) {
    if (!s || !*s) return false;
    if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
        const char *h = s + 2;
        size_t n = strlen(h);
        if (n == 0 || n > 16) return false;
        for (size_t i = 0; i < n; ++i) {
            if (!isxdigit((unsigned char)h[i])) return false;
        }
        unsigned long long bits = strtoull(h, NULL, 16);
        if (n <= 4) {
            *out = half_bits_to_double((uint16_t)bits);
            return true;
        }
        if (n <= 8) {
            uint32_t b32 = (uint32_t)bits;
            float f;
            memcpy(&f, &b32, 4);
            *out = (double)f;
            return true;
        }
        double d;
        memcpy(&d, &bits, 8);
        *out = d;
        return true;
    }
    if (strlen(s) > 128) return false;
    char *end = NULL;
    errno = 0;
    double v = strtod(s, &end);
    if (end == s) return false;
    while (end && *end && isspace((unsigned char)*end)) ++end;
    if (end && *end) return false;
    *out = v;
    return true;
}

void fw_trim_ws(char *s) {
    if (!s) return;
    char *p = s;
    while (*p && isspace((unsigned char)*p)) ++p;
    if (p != s) memmove(s, p, strlen(p) + 1);
    size_t n = strlen(s);
    while (n > 0 && isspace((unsigned char)s[n - 1])) s[--n] = '\0';
}

/* ------------------------------------------------------------------ filters */
void fw_sanitize(const char *in, char *out, size_t cap) {
    size_t pos = 0;
    if (cap == 0) return;
    for (const char *p = in; *p; ++p) {
        unsigned char uc = (unsigned char)*p;
        if (uc == 0x1B) continue;
        if (uc < 0x20) continue;
        if (uc == 0x7F) continue;
        if (pos + 1 < cap) out[pos++] = *p;
    }
    out[pos] = '\0';
}

void fw_json_escape(const char *in, char *out, size_t cap) {
    size_t pos = 0;
    if (cap == 0) return;
    for (const char *p = in; *p; ++p) {
        unsigned char c = (unsigned char)*p;
        const char *rep = NULL;
        char tmp[8];
        if (c == '"') rep = "\\\"";
        else if (c == '\\') rep = "\\\\";
        else if (c == '\n') rep = "\\n";
        else if (c == '\r') rep = "\\r";
        else if (c == '\t') rep = "\\t";
        else if (c < 0x20) {
            snprintf(tmp, sizeof(tmp), "\\u%04x", c);
            rep = tmp;
        }
        if (rep) {
            size_t n = strlen(rep);
            if (pos + n < cap) {
                memcpy(out + pos, rep, n);
                pos += n;
            }
        } else if (pos + 1 < cap) {
            out[pos++] = (char)c;
        }
    }
    out[pos] = '\0';
}
