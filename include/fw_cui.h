/* fw_cui.h — console presentation helpers (ANSI, VT enabled at startup). */
#ifndef FW_CUI_H
#define FW_CUI_H

#include "fw_fmt.h"

void cui_banner(const char *sub1, const char *sub2); /* title + 2 dim context lines */
void cui_section(const char *title);
void cui_section_bar(const char *title);
void cui_kv(const char *key, const char *value);
void cui_kv_note(const char *key, const char *value, const char *note);
void cui_note(const char *text);
void cui_ok(const char *text);
void cui_warn(const char *text);      /* stderr, yellow [!!!] prefix */
void cui_warn_red(const char *text);  /* stderr, red [!!!] prefix */
void cui_error(const char *text);     /* stderr, [ERR] prefix */
void cui_clear_line(void);
void cui_table_header(void);
void cui_table_row(const char *name, const char *engine, const fw_u128 *steps, double ms,
                   const char *rate, const char *reason, const char *value);
void cui_table_total(const char *steps, double ms, const char *rate);
void cui_live_line(const fw_fmt *f, const fw_val *v, const fw_u128 *steps, const fw_u128 *total,
                   double elapsed_ms, fw_show_bits bits, fw_disp_fmt df, int digits, double rate,
                   double progress);
/* Plain "value  bits" text (no ANSI, no cursor control), shared by the
   single-format live line and the ALL-mode live block. */
void cui_value_bits_text(const fw_fmt *f, const fw_val *v, fw_show_bits bits, fw_disp_fmt df,
                         int digits, char *out, size_t cap);
void cui_rule(void);

#endif /* FW_CUI_H */
