/* fw_cui.c — terminal output: banner, sections, table, live step line. */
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

void cui_clear_line(void) { fputs("\r\033[K", stdout); }

void cui_rule(void) { printf("%s%s%s\n", C_DIM, "--------------------------------------------------------------------------", C_RST); }

void cui_banner(void) {
    printf("%s%s ea-FRDT %s %s\n", C_BOLD, C_CYAN, FW_VERSION, C_RST);
    printf("%s17 种浮点格式 · 纯整数位级遍历器 · C23%s\n", C_DIM, C_RST);
    cui_rule();
}

void cui_section(const char *title) {
    printf("\n%s%s== %s ==%s\n", C_BOLD, C_CYAN, title, C_RST);
}

void cui_kv(const char *key, const char *value) {
    printf("  %s%-18s%s %s\n", C_DIM, key, C_RST, value);
}

void cui_note(const char *text) { printf("%s%s%s\n", C_DIM, text, C_RST); }

void cui_ok(const char *text) { printf("%s%s%s\n", C_GREEN, text, C_RST); }

void cui_warn(const char *text) {
    fflush(stdout);
    fprintf(stderr, "%s[!!!] %s%s\n", C_YELLOW, text, C_RST);
}

void cui_error(const char *text) {
    fflush(stdout);
    fprintf(stderr, "%s[ERR] %s%s\n", C_RED, text, C_RST);
}

void cui_table_header(void) {
    printf("%s%-12s %18s %12s  %-22s %s%s\n", C_BOLD, "format", "steps", "elapsed_ms", "reason", "final_value", C_RST);
    printf("%s%-12s %18s %12s  %-22s %s%s\n", C_DIM,
           "------------", "------------------", "------------",
           "----------------------", "------------------------------", C_RST);
}

void cui_table_row(const char *name, const fw_u128 *steps, double ms,
                   const char *reason, const char *value) {
    char sbuf[40];
    fw_u128_to_dec(steps, sbuf, sizeof(sbuf));
    printf("%-12s %18s %12.3f  %-22s %s\n", name, sbuf, ms, reason, value);
}

void cui_live_line(const fw_fmt *f, const fw_val *v, const fw_u128 *steps,
                   double elapsed_ms, fw_show_bits bits, fw_disp_fmt df,
                   int digits, bool first) {
    (void)first;
    char ssteps[40], val[192];
    fw_u128_to_dec(steps, ssteps, sizeof(ssteps));
    fw_val_render(f, v, df, digits, val, sizeof(val));
    cui_clear_line();
    printf("%s[step %s]%s %s = %s%s%s  %s(%.3f ms)%s",
           C_DIM, ssteps, C_RST, f->name, C_BOLD, val, C_RST,
           C_DIM, elapsed_ms, C_RST);
    if (bits != FW_BITS_OFF) {
        char b[160], hx[48];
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
