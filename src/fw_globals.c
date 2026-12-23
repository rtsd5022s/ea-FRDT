/* fw_globals.c — global state, bilingual strings, reason/step naming, rate stats. */
#include "fw.h"

#include <stdlib.h>
#include <string.h>
#include <stdatomic.h>

_Atomic int g_timeout_sec = 0;
bool g_json = false;
bool g_single_summary = false;
bool g_progress_mirror = true;
fw_result g_result;
char g_fmt_name[32] = {0};
double g_json_factor = 1.02;
double g_json_start = 1.0;
int g_json_step_mode = 0;
int g_json_digits = 6;
double g_json_delay_ms = 0;
int g_json_loop = 1;
char g_compare_path[512] = {0};
char g_compare_key[64] = {0};
fw_u128 g_fixed_steps;
int g_pin_core = -1;
bool g_boost_enabled = false;
FILE *g_events_file = NULL;
_Atomic int g_max_seconds = 0;
bool g_iron_preset = false;
long long g_sample_window_ms = 0;
double *g_rate_segments = NULL;
int g_rate_segments_n = 0;
int g_rate_segments_cap = 0;
double g_seg_prev_ms = 0.0;
fw_u128 g_seg_prev_steps;
double g_rate_min = 0.0, g_rate_avg = 0.0, g_rate_p95 = 0.0, g_rate_max = 0.0;
int g_rate_n = 0;
FILE *g_dump_file = NULL;
bool g_dump_records_enabled = false;
int g_dump_endian = 0;
int g_dump_packed = 0;
int g_dump_packed_active = 0;
bool g_assume_yes = false;
bool g_dump_raw = false;
const char *g_dump_path = NULL;
long g_dump_bytes_written = 0;
int g_dump_record_size = 0;
int g_dump_format_id = 0;
double g_dump_factor = 1.02;
int g_dump_start_kind = 0;
int g_dump_step_mode = 0;
double g_dump_start_value = 1.0;
fw_lang g_lang = FW_LANG_ZH;

void fw_globals_init(void) {
    fw_u128_zero(&g_fixed_steps);
    fw_u128_zero(&g_seg_prev_steps);
    fw_u128_zero(&g_result.steps);
    fw_u128_zero(&g_result.cur_steps);
}

const char *fw_tr(const char *zh, const char *en) { return g_lang == FW_LANG_ZH ? zh : en; }

const char *fw_reason_name(int r) {
    switch (r) {
        case FW_R_OVERFLOW: return "overflow->inf";
        case FW_R_UNDERFLOW: return "underflow->0";
        case FW_R_IDENTITY: return "identity->stop";
        case FW_R_SAFETY: return "safety->limit";
        case FW_R_TIMEOUT: return "timeout";
        case FW_R_NAN: return "nan->nan";
        case FW_R_FIXED: return "fixed-steps";
        default: return "?";
    }
}

const char *fw_reason_token(int r) {
    switch (r) {
        case FW_R_OVERFLOW: return "overflow";
        case FW_R_UNDERFLOW: return "underflow";
        case FW_R_IDENTITY: return "identity";
        case FW_R_SAFETY: return "safety";
        case FW_R_TIMEOUT: return "timeout";
        case FW_R_NAN: return "nan";
        case FW_R_FIXED: return "fixed";
        default: return "unknown";
    }
}

const char *fw_step_name(fw_step_mode sm) {
    switch (sm) {
        case FW_STEP_X102: return "multiplied";
        case FW_STEP_MUL_ULP: return "mululp(x1+1ULP)";
        case FW_STEP_ADD_ULP: return "addulp(+1ULP)";
        case FW_STEP_SUB_ULP: return "subulp(-1ULP)";
    }
    return "?";
}

void fw_step_factor_str(fw_step_mode sm, double factor, char *out, size_t cap) {
    if (sm == FW_STEP_X102) {
        char buf[64];
        if (factor == (double)(long long)factor) snprintf(buf, sizeof(buf), "x%lld", (long long)factor);
        else snprintf(buf, sizeof(buf), "x%g", factor);
        snprintf(out, cap, "step=multiplied, %s", buf);
        return;
    }
    snprintf(out, cap, "step=%s", fw_step_name(sm));
}

void fw_rate_clear(void) {
    free(g_rate_segments);
    g_rate_segments = NULL;
    g_rate_segments_n = 0;
    g_rate_segments_cap = 0;
    g_rate_min = g_rate_avg = g_rate_p95 = g_rate_max = 0.0;
    g_rate_n = 0;
    g_seg_prev_ms = 0.0;
    fw_u128_zero(&g_seg_prev_steps);
}

static atomic_flag g_rate_lock = ATOMIC_FLAG_INIT;

void fw_rate_push(double v) {
    /* Workers in -m all can sample concurrently; serialise the segment list. */
    while (atomic_flag_test_and_set_explicit(&g_rate_lock, memory_order_acquire)) { }
    if (g_rate_segments_n == g_rate_segments_cap) {
        int cap = g_rate_segments_cap ? g_rate_segments_cap * 2 : 64;
        double *p = (double *)realloc(g_rate_segments, (size_t)cap * sizeof(double));
        if (!p) {
            atomic_flag_clear_explicit(&g_rate_lock, memory_order_release);
            return;
        }
        g_rate_segments = p;
        g_rate_segments_cap = cap;
    }
    g_rate_segments[g_rate_segments_n++] = v;
    atomic_flag_clear_explicit(&g_rate_lock, memory_order_release);
}

static int cmp_double(const void *a, const void *b) {
    double x = *(const double *)a, y = *(const double *)b;
    return (x < y) ? -1 : (x > y) ? 1 : 0;
}

void fw_rate_finish(void) {
    if (g_rate_segments_n <= 0) return;
    double *copy = (double *)malloc((size_t)g_rate_segments_n * sizeof(double));
    if (!copy) return;
    memcpy(copy, g_rate_segments, (size_t)g_rate_segments_n * sizeof(double));
    qsort(copy, (size_t)g_rate_segments_n, sizeof(double), cmp_double);
    double sum = 0.0;
    for (int i = 0; i < g_rate_segments_n; ++i) sum += g_rate_segments[i];
    g_rate_min = copy[0];
    g_rate_max = copy[g_rate_segments_n - 1];
    g_rate_avg = sum / (double)g_rate_segments_n;
    int idx = (int)(0.95 * (double)(g_rate_segments_n - 1) + 0.5);
    g_rate_p95 = copy[idx];
    g_rate_n = g_rate_segments_n;
    free(copy);
}
