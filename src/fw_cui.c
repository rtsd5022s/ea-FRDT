/* fw_cui.c — terminal output: title block, sections, key/value rows, tables,
 * the live progress line and the run summary. */
#include "fw_cui.h"
#include "fw_str.h"

#include <stdio.h>
#include <string.h>

#define C_RST "\033[0m"
#define C_BOLD "\033[1m"
#define C_DIM "\033[2m"
#define C_CYAN "\033[36m"
#define C_GREEN "\033[32m"
#define C_YELLOW "\033[33m"
#define C_RED "\033[31m"
#define C_MAGENTA "\033[35m"
#define C_BLUE "\033[34m"

void cui_clear_line(void) { fputs("\r\033[K", stdout); }

void cui_rule(void) { printf("%s%s%s\n", C_DIM, "--------------------------------------------------------------------------", C_RST); }

/* Title block: product line plus two optional context lines. */
void cui_banner(const char *sub1, const char *sub2) {
    const char *core = fw_tr("C23 纯整数内核", "C23 integer core");
    printf("\n%s%sea-FRDT %s%s %s· %s%s\n", C_BOLD, C_CYAN, FW_VERSION, C_RST, C_DIM, core, C_RST);
    if (sub1 && *sub1) printf("%s%s%s\n", C_DIM, sub1, C_RST);
    if (sub2 && *sub2) printf("%s%s%s\n", C_DIM, sub2, C_RST);
    cui_rule();
}

void cui_section(const char *title) { printf("\n%s%s== %s ==%s\n", C_BOLD, C_CYAN, title, C_RST); }

/* Section bar: a coloured marker, the title, then a dim dash run. */
void cui_section_bar(const char *title) {
    printf("\n%s%s▌%s %s%s%s %s────────────────────────────%s\n", C_BOLD, C_CYAN, C_RST, C_BOLD,
           title, C_RST, C_DIM, C_RST);
}

void cui_kv(const char *key, const char *value) {
    printf("  %s%-14s%s %s\n", C_DIM, key, C_RST, value);
}

void cui_kv_note(const char *key, const char *value, const char *note) {
    if (note && *note)
        printf("  %s%-14s%s %s  %s%s%s\n", C_DIM, key, C_RST, value, C_DIM, note, C_RST);
    else
        cui_kv(key, value);
}

void cui_note(const char *text) { printf("%s%s%s\n", C_DIM, text, C_RST); }

void cui_ok(const char *text) { printf("%s%s%s\n", C_GREEN, text, C_RST); }

void cui_warn(const char *text) {
    fflush(stdout);
    fprintf(stderr, "%s[!!!] %s%s\n", C_YELLOW, text, C_RST);
}

void cui_warn_red(const char *text) {
    fflush(stdout);
    fprintf(stderr, "%s[!!!] %s%s\n", C_RED, text, C_RST);
}

void cui_error(const char *text) {
    fflush(stdout);
    fprintf(stderr, "%s[ERR] %s%s\n", C_RED, text, C_RST);
}

void cui_table_header(void) {
    printf("%s%-11s %-10s %16s %11s %10s  %-14s %s%s\n", C_BOLD, "format", "engine", "steps",
           "elapsed_ms", "steps/s", "reason", "final_value", C_RST);
}

void cui_table_row(const char *name, const char *engine, const fw_u128 *steps, double ms,
                   const char *rate, const char *reason, const char *value) {
    char sbuf[40];
    fw_u128_to_dec(steps, sbuf, sizeof(sbuf));
    printf("%-11s %-10s %16s %11.3f %10s  %-14s %s\n", name, engine, sbuf, ms, rate, reason, value);
}

void cui_table_total(const char *steps, double ms, const char *rate) {
    printf("%s%-11s %-10s %16s %11.3f %10s  %-14s %s%s\n", C_BOLD, "total", "-", steps, ms, rate,
           "-", "-", C_RST);
}

/* One formatting source for "value  bits": used verbatim by the ALL-mode live
 * block and mirrored by cui_live_line so the two can never drift apart. */
void cui_value_bits_text(const fw_fmt *f, const fw_val *v, fw_show_bits bits, fw_disp_fmt df,
                         int digits, char *out, size_t cap) {
    char val[160], b[160], hx[64];
    fw_val_render(f, v, df, digits, val, sizeof(val));
    if (strlen(val) > 34) {
        val[31] = '.';
        val[32] = '.';
        val[33] = '.';
        val[34] = '\0';
    }
    if (bits == FW_BITS_OFF) {
        snprintf(out, cap, "%s", val);
        return;
    }
    fw_val_bits(f, v, b, sizeof(b));
    if (bits == FW_BITS_HEX) {
        fw_bits_to_hex(b, hx, sizeof(hx));
        snprintf(out, cap, "%s  0x%s", val, hx);
    } else {
        snprintf(out, cap, "%s  %s", val, b);
    }
}

/* Live line: counters (with the --steps budget when one is in force), current
 * value, optional bit pattern, elapsed time, throughput and percent done. */
void cui_live_line(const fw_fmt *f, const fw_val *v, const fw_u128 *steps, const fw_u128 *total,
                   double elapsed_ms, fw_show_bits bits, fw_disp_fmt df, int digits, double rate,
                   double progress) {
    char raw[40], counter[128], srate[24], val[160];
    fw_u128_to_dec(steps, raw, sizeof(raw));
    if (total && !fw_u128_is_zero(total)) {
        char t[40], gs[56], gt[56];
        fw_u128_to_dec(total, t, sizeof(t));
        fw_group_commas(raw, gs, sizeof(gs));
        fw_group_commas(t, gt, sizeof(gt));
        snprintf(counter, sizeof(counter), "%s/%s", gs, gt);
    } else {
        fw_group_commas(raw, counter, sizeof(counter));
    }
    fw_val_render(f, v, df, digits, val, sizeof(val));
    if (strlen(val) > 34) { val[31] = '.'; val[32] = '.'; val[33] = '.'; val[34] = '\0'; }
    if (rate >= 1e9) snprintf(srate, sizeof(srate), "%.2f G", rate / 1e9);
    else if (rate >= 1e6) snprintf(srate, sizeof(srate), "%.2f M", rate / 1e6);
    else if (rate >= 1e3) snprintf(srate, sizeof(srate), "%.1f K", rate / 1e3);
    else if (rate > 0.0) snprintf(srate, sizeof(srate), "%.0f", rate);
    else snprintf(srate, sizeof(srate), "-");

    cui_clear_line();
    printf("%s[%18s]%s %s%-6s%s = %s%s%s  %s%9.3f ms%s  %s%10s steps/s%s",
           C_DIM, counter, C_RST, C_BOLD, f->name, C_RST, C_BOLD, val, C_RST, C_DIM, elapsed_ms,
           C_RST, C_GREEN, srate, C_RST);
    if (progress >= 0.0) {
        int pct = (int)(progress * 100.0 + 0.5);
        if (pct > 100) pct = 100;
        printf("  %s%3d%%%s", C_CYAN, pct, C_RST);
    }
    if (bits != FW_BITS_OFF) {
        char b[160], hx[64];
        fw_val_bits(f, v, b, sizeof(b));
        if (bits == FW_BITS_HEX) {
            fw_bits_to_hex(b, hx, sizeof(hx));
            printf("  %s0x%s%s", C_MAGENTA, hx, C_RST);
        } else {
            printf("  %s%s%s", C_MAGENTA, b, C_RST);
        }
    }
    fflush(stdout);
}
