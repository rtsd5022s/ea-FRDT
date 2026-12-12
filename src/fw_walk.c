/* fw_walk.c — the single step driver shared by every format family. */
#include "fw_cui.h"
#include "fw_dump.h"
#include "fw_fmt.h"
#include "fw_plat.h"
#include "fw_str.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define FW_SAFETY_BITS 120
#define FW_IDENT_LIMIT 16
#define FW_SLOW_UPDATE 256

#define C_DIM "\033[2m"
#define C_BOLD "\033[1m"
#define C_RST "\033[0m"

static void render_value(const fw_fmt *f, const fw_val *v, fw_disp_fmt df, int digits, char *out, size_t cap) {
    if (fw_val_is_nan(f, v)) {
        snprintf(out, cap, "nan");
        return;
    }
    fw_val_render(f, v, df, digits, out, cap);
}

/* Counters can exceed a double's exact integer range; only the live display and
 * the summary rate need them as doubles, so a decimal round-trip is enough. */
static double u128_as_double(const fw_u128 *v) {
    char b[40];
    fw_u128_to_dec(v, b, sizeof(b));
    return strtod(b, NULL);
}

/* Fraction of a fixed step budget already spent, or -1 when the run is open-ended
 * (natural termination, timeout, or a user interrupt). */
static double live_progress(const fw_u128 *steps) {
    if (fw_u128_is_zero(&g_fixed_steps)) return -1.0;
    double lim = u128_as_double(&g_fixed_steps);
    if (lim <= 0.0) return -1.0;
    double p = u128_as_double(steps) / lim;
    return p > 1.0 ? 1.0 : p;
}

static double live_rate(const fw_u128 *steps, double elapsed_ms) {
    if (elapsed_ms <= 0.0) return 0.0;
    return u128_as_double(steps) / (elapsed_ms / 1000.0);
}

static void emit_event(const char *kind, const fw_u128 *steps, double elapsed_ms,
                       const char *value, int reason) {
    if (!g_events_file) return;
    char sstep[40];
    fw_u128_to_dec(steps, sstep, sizeof(sstep));
    char esc[256];
    fw_json_escape(value ? value : "", esc, sizeof(esc));
    if (reason >= 0)
        fprintf(g_events_file,
                "{\"event\":\"%s\",\"kind\":\"%s\",\"step\":\"%s\",\"t_ms\":%.3f,\"reason\":\"%s\",\"value\":\"%s\"}\n",
                kind, kind, sstep, elapsed_ms, fw_reason_token(reason), esc);
    else
        fprintf(g_events_file, "{\"event\":\"%s\",\"kind\":\"%s\",\"step\":\"%s\",\"t_ms\":%.3f,\"value\":\"%s\"}\n",
                kind, kind, sstep, elapsed_ms, esc);
    fflush(g_events_file);
}

static double wall_cap_seconds(void) {
    int a = g_timeout_sec;
    int b = g_max_seconds;
    if (a > 0 && b > 0) return a < b ? (double)a : (double)b;
    if (a > 0) return (double)a;
    if (b > 0) return (double)b;
    return 0.0;
}

void fw_walk_format(const fw_fmt *f, const fw_val *start, const fw_val *fac, fw_step_mode sm,
                    double delay_ms, int64_t refresh_ms, fw_show_bits bits, fw_disp_fmt df,
                    int digits, fw_result *out, bool live) {
    fw_walk_format_prog(f, start, fac, sm, delay_ms, refresh_ms, bits, df, digits, out, live, NULL);
}

void fw_progress_read(const fw_progress *p, uint64_t *steps, uint64_t *elapsed_us, char *value,
                      size_t cap) {
    for (int tries = 0; tries < 64; ++tries) {
        uint64_t s1 = atomic_load(&p->seq);
        if (s1 & 1u) continue;
        atomic_thread_fence(memory_order_acquire);
        uint64_t st = atomic_load(&p->steps);
        uint64_t us = atomic_load(&p->elapsed_us);
        if (cap > 0) {
            size_t i = 0;
            for (; i + 1 < sizeof(p->value) && i + 1 < cap && p->value[i]; ++i) value[i] = p->value[i];
            value[i] = '\0';
        }
        atomic_thread_fence(memory_order_acquire);
        if (atomic_load(&p->seq) == s1) {
            if (steps) *steps = st;
            if (elapsed_us) *elapsed_us = us;
            return;
        }
    }
    if (steps) *steps = atomic_load(&p->steps);
    if (elapsed_us) *elapsed_us = atomic_load(&p->elapsed_us);
    if (cap > 0) value[0] = '\0';
}

/* Publish one snapshot: counter, elapsed time and the rendered value text.
 * `text` may be NULL to keep the previous text. */
static void prog_publish(fw_progress *p, const fw_u128 *steps, double elapsed, const char *text) {
    uint64_t s = atomic_load(&p->seq);
    atomic_store(&p->seq, s + 1u);
    atomic_thread_fence(memory_order_release);
    if (text) snprintf(p->value, sizeof(p->value), "%s", text);
    atomic_store(&p->steps, steps->w[0]);
    atomic_store(&p->elapsed_us, (uint64_t)(elapsed * 1000.0));
    /* The observed CPU is only meaningful once the walk has run: at t=0 the
       thread may still be reported on the core it was created on. */
    atomic_store(&p->cpu, elapsed > 0.0 ? fw_current_cpu() : -1);
    atomic_thread_fence(memory_order_release);
    atomic_store(&p->seq, s + 2u);
}

int fw_progress_cpu(const fw_progress *p) { return atomic_load(&p->cpu); }

void fw_walk_format_prog(const fw_fmt *f, const fw_val *start, const fw_val *fac, fw_step_mode sm,
                         double delay_ms, int64_t refresh_ms, fw_show_bits bits, fw_disp_fmt df,
                         int digits, fw_result *out, bool live, fw_progress *prog) {
    fw_val cur = *start;
    fw_u128 steps;
    fw_u128_zero(&steps);
    double t0 = fw_now_ms();
    double next_refresh = t0 + (double)refresh_ms;
    unsigned ident_streak = 0;
    int reason = -1;
    double elapsed = 0.0;
    double cap_s = wall_cap_seconds();
    char val[192];

    double seg_t0 = t0;
    fw_u128 seg_steps;
    fw_u128_zero(&seg_steps);

    memset(out, 0, sizeof(*out));
    snprintf(out->name, sizeof(out->name), "%s", f->name);
    if (prog) {
        atomic_store(&prog->steps, 0);
        atomic_store(&prog->elapsed_us, 0);
        atomic_store(&prog->cpu, -1);
    }

    if (live)
        cui_live_line(f, &cur, &steps, fw_u128_is_zero(&g_fixed_steps) ? NULL : &g_fixed_steps, 0.0,
                      bits, df, digits, 0.0, live_progress(&steps));

    render_value(f, &cur, df, digits, val, sizeof(val));
    emit_event("start", &steps, 0.0, val, -1);
    if (prog) {
        char snap[120];
        cui_value_bits_text(f, &cur, bits, df, digits, snap, sizeof(snap));
        prog_publish(prog, &steps, 0.0, snap);
    }

    for (;;) {
        fw_val nxt = fw_val_step(f, cur, *fac, sm, g_json_factor);
        fw_u128_inc(&steps);
        fw_u128_inc(&seg_steps);

        if (fw_val_is_nan(f, &nxt)) {
            reason = FW_R_NAN;
            break;
        }
        if (fw_val_is_inf(f, &nxt)) {
            reason = FW_R_OVERFLOW;
            break;
        }
        if (fw_val_is_zero(f, &nxt) && !fw_val_is_zero(f, &cur)) {
            reason = FW_R_UNDERFLOW;
            break;
        }
        if (fw_val_equal(f, &nxt, &cur)) {
            if (++ident_streak >= FW_IDENT_LIMIT) {
                reason = FW_R_IDENTITY;
                break;
            }
        } else {
            ident_streak = 0;
        }
        cur = nxt;

        if (fw_u128_bit_length(&steps) > FW_SAFETY_BITS) {
            reason = FW_R_SAFETY;
            break;
        }
        if (!fw_u128_is_zero(&g_fixed_steps) && fw_u128_cmp(&steps, &g_fixed_steps) >= 0) {
            reason = FW_R_FIXED;
            break;
        }

        fw_dump_record(f, &cur);

        double now = fw_now_ms();
        elapsed = now - t0;

        if (g_sample_window_ms > 0 && (now - seg_t0) >= (double)g_sample_window_ms) {
            char sbuf[40];
            fw_u128_to_dec(&seg_steps, sbuf, sizeof(sbuf));
            double seg_rate = (double)strtoull(sbuf, NULL, 10) / ((now - seg_t0) / 1000.0);
            fw_rate_push(seg_rate);
            seg_t0 = now;
            fw_u128_zero(&seg_steps);
        }

        if (live) {
            if (now >= next_refresh) {
                render_value(f, &cur, df, digits, val, sizeof(val));
                cui_live_line(f, &cur, &steps,
                              fw_u128_is_zero(&g_fixed_steps) ? NULL : &g_fixed_steps, elapsed, bits,
                              df, digits, live_rate(&steps, elapsed), live_progress(&steps));
                next_refresh = now + (double)refresh_ms;
                emit_event("sample", &steps, elapsed, val, -1);
            }
            if (fw_kbhit()) {
                int ch = fw_getch();
                if (ch == 27 || ch == 3) {
                    reason = FW_R_TIMEOUT;
                    break;
                }
            }
        } else if (g_progress_mirror && (steps.w[0] & (FW_SLOW_UPDATE - 1)) == 0) {
            render_value(f, &cur, df, digits, g_result.cur_value, sizeof(g_result.cur_value));
            g_result.cur_steps = steps;
            g_result.cur_elapsed_ms = elapsed;
        }
        if (prog && (delay_ms > 0.0 || (steps.w[0] & (FW_SLOW_UPDATE - 1)) == 0)) {
            char snap[120];
            cui_value_bits_text(f, &cur, bits, df, digits, snap, sizeof(snap));
            prog_publish(prog, &steps, elapsed, snap);
        }

        if (cap_s > 0.0 && elapsed >= cap_s * 1000.0) {
            reason = FW_R_TIMEOUT;
            break;
        }
        if (delay_ms > 0.0) fw_sleep_ms(delay_ms);
    }

    double now = fw_now_ms();
    elapsed = now - t0;

    if (reason == FW_R_UNDERFLOW) {
        snprintf(val, sizeof(val), "0");
    } else {
        render_value(f, &cur, df, digits, val, sizeof(val));
    }

    out->steps = steps;
    out->reason = reason;
    out->elapsed_ms = elapsed;
    snprintf(out->cur_value, sizeof(out->cur_value), "%s", val);
    out->cur_steps = steps;
    out->cur_elapsed_ms = elapsed;
    out->done = true;
    if (prog) {
        char snap[120];
        cui_value_bits_text(f, &cur, bits, df, digits, snap, sizeof(snap));
        prog_publish(prog, &steps, elapsed, snap);
    }

    if (live) {
        cui_live_line(f, &cur, &steps, fw_u128_is_zero(&g_fixed_steps) ? NULL : &g_fixed_steps,
                      elapsed, bits, df, digits, live_rate(&steps, elapsed), live_progress(&steps));
        printf("\n");
    }
    emit_event("exit", &steps, elapsed, val, reason);
    if (g_sample_window_ms > 0 && elapsed > seg_t0 - t0) {
        char sbuf[40];
        fw_u128_to_dec(&seg_steps, sbuf, sizeof(sbuf));
        double seg_rate = (double)strtoull(sbuf, NULL, 10) / ((now - seg_t0) / 1000.0);
        if (seg_rate > 0.0) fw_rate_push(seg_rate);
    }
}
