/* fw.h — ea-FRDT C23 core: shared types, enums, globals.
 *
 * Pure C23, pure integer arithmetic. No C++, no third-party runtime.
 * GCC / Clang only; MSVC and LLVM's windows-msvc target are refused by design.
 */
#ifndef FW_H
#define FW_H

#if defined(_WIN32) && !defined(__MINGW32__)
#error "ea-FRDT requires a GNU target (x86_64-w64-mingw32 / x86_64-w64-windows-gnu). Do not use MSVC or LLVM's default windows-msvc clang; use MSYS2 clang64 or ucrt64."
#endif

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#define FW_VERSION "1.0.7"

/* ---------------------------------------------------------------- u128 counter
 * Step counters and big-number products are hand-rolled on uint64_t limbs.
 * No __int128 anywhere: the code must stay valid under -std=c23 -pedantic. */
typedef struct {
    uint64_t w[2]; /* w[0] = low, w[1] = high */
} fw_u128;

typedef struct {
    uint64_t w[4]; /* w[0] = least significant */
} fw_u256;

void fw_u128_zero(fw_u128 *v);
fw_u128 fw_u128_from_u64(uint64_t v);
void fw_u128_add_small(fw_u128 *v, uint64_t add);
void fw_u128_add(fw_u128 *a, const fw_u128 *b);
void fw_u128_inc(fw_u128 *v);
uint64_t fw_u128_mul_small(fw_u128 *v, uint64_t m);
uint64_t fw_u128_div10(fw_u128 *v);
uint64_t fw_u128_div_small(fw_u128 *v, uint64_t d);
int fw_u128_cmp(const fw_u128 *a, const fw_u128 *b);
bool fw_u128_is_zero(const fw_u128 *v);
bool fw_u128_ge_u64(const fw_u128 *v, uint64_t x);
fw_u128 fw_u128_shr(const fw_u128 *v, int n);
fw_u128 fw_u128_shl(const fw_u128 *v, int n);
int fw_u128_bit_length(const fw_u128 *v);
void fw_u128_to_dec(const fw_u128 *v, char *out, size_t cap);
void fw_u128_to_hex(const fw_u128 *v, char *out, size_t cap);
fw_u128 fw_u128_mul64(uint64_t a, uint64_t b);
uint64_t fw_mul64_hi(uint64_t a, uint64_t b);
fw_u128 fw_u128_mul(const fw_u128 *a, const fw_u128 *b);

void fw_u256_zero(fw_u256 *v);
fw_u256 fw_u256_from_u64(uint64_t v);
void fw_u256_add_small(fw_u256 *v, uint64_t add);
void fw_u256_inc(fw_u256 *v);
uint64_t fw_u256_mul_small(fw_u256 *v, uint64_t m);
uint64_t fw_u256_div10(fw_u256 *v);
void fw_u256_div10_full(fw_u256 *v, uint64_t *rem_out);
int fw_u256_cmp(const fw_u256 *a, const fw_u256 *b);
bool fw_u256_is_zero(const fw_u256 *v);
bool fw_u256_ge_u64(const fw_u256 *v, uint64_t x);
fw_u256 fw_u256_shr(const fw_u256 *v, int n);
fw_u256 fw_u256_shl(const fw_u256 *v, int n);
fw_u256 fw_u256_mul128(uint64_t a_lo, uint64_t a_hi, uint64_t b_lo, uint64_t b_hi);
fw_u256 fw_u256_mul(const fw_u256 *a, const fw_u256 *b);
int fw_u256_bit_length(const fw_u256 *v);
void fw_u256_to_dec(const fw_u256 *v, char *out, size_t cap);
void fw_u256_from_dec_str(fw_u256 *v, const char *s);
uint64_t fw_u256_lo(const fw_u256 *v);

/* ------------------------------------------------------------------- enums */
typedef enum {
    FW_STEP_X102 = 0,
    FW_STEP_MUL_ULP,
    FW_STEP_ADD_ULP,
    FW_STEP_SUB_ULP
} fw_step_mode;

typedef enum { FW_DISP_ENG = 0, FW_DISP_SCI, FW_DISP_FULL } fw_disp_fmt;

typedef enum {
    FW_START_DEFAULT = 0,
    FW_START_SUBNORMAL,
    FW_START_MIN_NORMAL,
    FW_START_MAX_FINITE
} fw_start_kind;

typedef enum { FW_BITS_OFF = 0, FW_BITS_HEX, FW_BITS_BIN } fw_show_bits;

/* RunResult::Reason, in the historical order used by the CLI/dump header. */
typedef enum {
    FW_R_OVERFLOW = 0,
    FW_R_UNDERFLOW,
    FW_R_IDENTITY,
    FW_R_SAFETY,
    FW_R_TIMEOUT,
    FW_R_NAN,
    FW_R_FIXED
} fw_reason;

typedef enum { FW_LANG_ZH = 0, FW_LANG_EN } fw_lang;

/* ---------------------------------------------------------------- run result */
typedef struct {
    fw_u128 steps;
    int reason;
    double elapsed_ms;
    char cur_value[192];
    fw_u128 cur_steps;
    double cur_elapsed_ms;
    bool done;
    char name[32];
} fw_result;

/* --------------------------------------------------------------- globals */
extern _Atomic int g_timeout_sec;
extern bool g_json;
extern bool g_single_summary;
/* When true (single-format runs) the walker mirrors its progress into g_result.
   ALL mode clears it so no thread writes a process-global progress register. */
extern bool g_progress_mirror;
extern fw_result g_result;
extern char g_fmt_name[32];
extern double g_json_factor;
extern double g_json_start;
extern int g_json_step_mode;
extern int g_json_digits;
extern double g_json_delay_ms;
extern int g_json_loop;
extern char g_compare_path[512];
extern char g_compare_key[64];
extern fw_u128 g_fixed_steps;
extern int g_pin_core;
extern bool g_boost_enabled;
extern FILE *g_events_file;
extern _Atomic int g_max_seconds;
extern bool g_iron_preset;
extern long long g_sample_window_ms;
extern double *g_rate_segments;
extern int g_rate_segments_n;
extern int g_rate_segments_cap;
extern double g_seg_prev_ms;
extern fw_u128 g_seg_prev_steps;
extern double g_rate_min, g_rate_avg, g_rate_p95, g_rate_max;
extern int g_rate_n;
extern FILE *g_dump_file;
extern bool g_dump_records_enabled;
extern int g_dump_endian;
extern int g_dump_packed;
extern int g_dump_packed_active;
extern bool g_assume_yes;
extern bool g_dump_raw;
extern const char *g_dump_path;
extern long g_dump_bytes_written;
extern int g_dump_record_size;
extern int g_dump_format_id;
extern double g_dump_factor;
extern int g_dump_start_kind;
extern int g_dump_step_mode;
extern double g_dump_start_value;
extern fw_lang g_lang;

/* ------------------------------------------------------------------ helpers */
const char *fw_tr(const char *zh, const char *en);
void fw_globals_init(void);
void fw_rate_push(double v);
void fw_rate_clear(void);
void fw_rate_finish(void);

const char *fw_reason_name(int r);          /* "overflow->inf" ... */
const char *fw_reason_token(int r);         /* "overflow" ... */
const char *fw_step_name(fw_step_mode sm);
void fw_step_factor_str(fw_step_mode sm, double factor, char *out, size_t cap);

/* JSON escaping into a caller buffer (returns bytes written, always NUL-terminated). */
void fw_json_escape(const char *in, char *out, size_t cap);

/* sanitize: strip ANSI ESC and C0 controls. */
void fw_sanitize(const char *in, char *out, size_t cap);

/* ------------------------------------------------------- display formatting */
void fw_bits_to_hex(const char *bits, char *out, size_t cap);
void fw_raw_to_bits(uint64_t raw, int nbits, char *out, size_t cap);
void fw_group_bits(const char *bits, int exp_bits, int man_bits, char *out, size_t cap);
void fw_group_dec_bits(const char *bits, int exp_cont, int coeff_bits, char *out, size_t cap);
void fw_format_value(double v, fw_disp_fmt fmt, int digits, char *out, size_t cap);
bool fw_parse_number(const char *s, double *out);
void fw_trim_ws(char *s);

#endif /* FW_H */
