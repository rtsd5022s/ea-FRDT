/* fw_fmt.h — format registry, integer value union, engine entry points.
 *
 * Every format is represented by pure integers: sign, exponent, and either a
 * binary mantissa, a decimal coefficient (digits), or a BID/DPD bit pattern.
 */
#ifndef FW_FMT_H
#define FW_FMT_H

#include "fw.h"

#include <stdatomic.h>
#include <stddef.h>

typedef enum {
    FK_BIN = 0,  /* parameterized binary: fp4, fp6, fp8-e4m3, fp8-e5m2, f16, bf16, tf32, f32, f64 */
    FK_X87,      /* x87 80-bit, explicit integer bit */
    FK_Q128,     /* binary128, 113-bit significand */
    FK_DEC,      /* BID dec32/dec64, uint64 coefficient */
    FK_BIGDEC,   /* BID dec128, decimal-string coefficient */
    FK_DPD       /* DPD dec32/64/128, digit array */
} fw_kind;

typedef struct {
    int id;
    const char *name;      /* display name, exactly as printed in tables */
    const char *tok;       /* canonical CLI token */
    const char *alias[3];  /* extra CLI spellings */
    int kind;
    int bytes;             /* natural record width */
    int E, M, bias;        /* binary parameters */
    int sig;               /* decimal significant digits */
    int emax;              /* decimal maximum exponent */
    int dbias;             /* decimal exponent bias (101/398/6176) */
    int exp_bits;          /* decimal/DPD exponent continuation width */
} fw_fmt;

typedef struct {
    uint32_t kind;
    uint32_t sign;
    uint32_t inf;
    int32_t exp;        /* binary exponent (value = man * 2^(exp-M)) or decimal exponent */
    uint64_t man;       /* binary mantissa / x87 significand / dec32-64 coefficient */
    uint64_t lo;        /* q128 low 48 bits of the 113-bit significand */
    char coeff[40];     /* bigdec coefficient, decimal digits, NUL-terminated */
    uint8_t digits[34]; /* dpd digits, MSB first */
    uint8_t nd;         /* dpd digit count */
} fw_val;

/* registry */
int fw_fmt_count(void);
const fw_fmt *fw_fmt_at(int index);
const fw_fmt *fw_fmt_by_id(int id);
const fw_fmt *fw_fmt_by_token(const char *token);

/* value construction / arithmetic */
fw_val fw_val_zero_of(const fw_fmt *f);
fw_val fw_val_from_double(const fw_fmt *f, double v, fw_start_kind sk, const char *raw_start);
fw_val fw_val_mul(const fw_fmt *f, fw_val a, fw_val b);
fw_val fw_val_step(const fw_fmt *f, fw_val a, fw_val b, fw_step_mode sm, double factor);
fw_val fw_val_ulp(const fw_fmt *f, fw_val a, int dir);
fw_val fw_val_factor(const fw_fmt *f, double factor, fw_step_mode sm);

int fw_val_is_inf(const fw_fmt *f, const fw_val *v);
int fw_val_is_zero(const fw_fmt *f, const fw_val *v);
int fw_val_is_nan(const fw_fmt *f, const fw_val *v);
int fw_val_equal(const fw_fmt *f, const fw_val *a, const fw_val *b);

/* render / inspect */
double fw_val_to_double(const fw_fmt *f, const fw_val *v);
void fw_val_render(const fw_fmt *f, const fw_val *v, fw_disp_fmt df, int digits, char *out, size_t cap);
void fw_val_bits(const fw_fmt *f, const fw_val *v, char *out, size_t cap);
void fw_val_extra(const fw_fmt *f, const fw_val *v, char *out, size_t cap);

/* serialization: packed record bytes for --dump (natural or tight width). */
int fw_val_pack(const fw_fmt *f, const fw_val *v, int packed, unsigned char *buf, int cap);

/* Out-of-band progress sink for concurrent mode. Each walk owns one slot; the
   worker publishes into it and the renderer thread reads it via
   fw_progress_read(), so workers never print and no lock is needed. `steps`
   carries the low 64 bits of the counter, which is all a live line shows; the
   value text is the only non-atomic field and is protected by `seq`. */
typedef struct {
    _Atomic uint64_t seq; /* even = stable, odd = a write is in flight */
    _Atomic uint64_t steps;
    _Atomic uint64_t elapsed_us;
    _Atomic int cpu; /* logical CPU the worker last ran on, -1 when unknown */
    char value[120]; /* current value (+ bits when enabled), guarded by seq */
} fw_progress;

/* Consistent read of one progress slot; retries while a write is in flight.
   `value` always ends up NUL-terminated ("" when nothing was published yet). */
void fw_progress_read(const fw_progress *p, uint64_t *steps, uint64_t *elapsed_us, char *value,
                      size_t cap);

/* Last logical CPU the publishing worker observed (-1 when unknown). */
int fw_progress_cpu(const fw_progress *p);

/* single-format walk; ui==NULL means quiet collection. */
void fw_walk_format(const fw_fmt *f, const fw_val *start, const fw_val *fac, fw_step_mode sm,
                    double delay_ms, int64_t refresh_ms, fw_show_bits bits, fw_disp_fmt df,
                    int digits, fw_result *out, bool live);

/* same walk, additionally publishing counters into `prog` (may be NULL). */
void fw_walk_format_prog(const fw_fmt *f, const fw_val *start, const fw_val *fac, fw_step_mode sm,
                         double delay_ms, int64_t refresh_ms, fw_show_bits bits, fw_disp_fmt df,
                         int digits, fw_result *out, bool live, fw_progress *prog);

#endif /* FW_FMT_H */
