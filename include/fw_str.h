/* fw_str.h — growable string builder for C23 output paths. */
#ifndef FW_STR_H
#define FW_STR_H

#include <stddef.h>

typedef struct {
    char *p;
    size_t len;
    size_t cap;
} fw_sb;

void sb_init(fw_sb *s);
void sb_free(fw_sb *s);
void sb_clear(fw_sb *s);
void sb_reserve(fw_sb *s, size_t need);
void sb_put(fw_sb *s, const char *text);
void sb_putn(fw_sb *s, const char *text, size_t n);
void sb_putc(fw_sb *s, char c);
void sb_printf(fw_sb *s, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
void sb_repeat(fw_sb *s, char c, int n);
const char *sb_str(fw_sb *s);
void sb_set(fw_sb *s, const char *text);
void fw_group_commas(const char *in, char *out, size_t cap);

#endif /* FW_STR_H */
