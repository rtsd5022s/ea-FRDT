/* c_api.c — C ABI for libeafrdt (pure C23). Uses the shared integer engines. */
#include "c_api.h"

#include "fw.h"
#include "fw_fmt.h"
#include "fw_str.h"

#include <string.h>

#if defined(_WIN32)
#  include <windows.h>
/* The walk engine reports through process-wide globals, so concurrent callers are
 * serialised here instead of corrupting each other's state. */
static CRITICAL_SECTION g_walk_lock;
static INIT_ONCE g_walk_lock_once = INIT_ONCE_STATIC_INIT;

static BOOL CALLBACK walk_lock_init(PINIT_ONCE once, PVOID param, PVOID* ctx) {
    (void)once;
    (void)param;
    (void)ctx;
    InitializeCriticalSection(&g_walk_lock);
    return TRUE;
}

static void walk_lock(void) {
    InitOnceExecuteOnce(&g_walk_lock_once, walk_lock_init, NULL, NULL);
    EnterCriticalSection(&g_walk_lock);
}

static void walk_unlock(void) { LeaveCriticalSection(&g_walk_lock); }
#else
static void walk_lock(void) {}
static void walk_unlock(void) {}
#endif

static const char* tok_of(enum eafrdt_fmt fmt) {
    switch (fmt) {
        case EAFRDT_FP4: return "fp4";
        case EAFRDT_FP6: return "fp6";
        case EAFRDT_FP8_E4M3: return "fp8";
        case EAFRDT_FP8_E5M2: return "fp8-e5m2";
        case EAFRDT_FP16: return "f16";
        case EAFRDT_BF16: return "bf16";
        case EAFRDT_TF32: return "tf32";
        case EAFRDT_F32: return "f32";
        case EAFRDT_F64: return "f64";
        case EAFRDT_X87: return "x87";
        case EAFRDT_Q128: return "fp128";
        case EAFRDT_BID32: return "dec32";
        case EAFRDT_BID64: return "dec64";
        case EAFRDT_BID128: return "dec128";
        case EAFRDT_DPD32: return "dpd32";
        case EAFRDT_DPD64: return "dpd64";
        case EAFRDT_DPD128: return "dpd128";
        default: return NULL;
    }
}

long long eafrdt_walk(enum eafrdt_fmt fmt, double start, double multiplier, double timeout_sec,
                      int* reason) {
    const fw_fmt* f = fw_fmt_by_token(tok_of(fmt));
    if (!f) {
        if (reason) *reason = EAFRDT_OVERFLOW;
        return 0;
    }

    walk_lock();

    g_timeout_sec = timeout_sec > 0.0 ? (int)(timeout_sec + 0.5) : 0;
    g_max_seconds = 0;
    g_dump_file = NULL;
    g_dump_records_enabled = false;
    g_events_file = NULL;
    g_json = false;
    fw_u128_zero(&g_fixed_steps);
    g_json_factor = multiplier;
    g_sample_window_ms = 0;

    fw_val s = fw_val_from_double(f, start, FW_START_DEFAULT, NULL);
    fw_val fc = fw_val_factor(f, multiplier, FW_STEP_X102);
    fw_result r;
    fw_walk_format(f, &s, &fc, FW_STEP_X102, 0.0, 0, FW_BITS_OFF, FW_DISP_ENG, 6, &r, false);

    long long steps = (long long)r.steps.w[0];
    int rs = EAFRDT_OVERFLOW;
    switch (r.reason) {
        case FW_R_UNDERFLOW: rs = EAFRDT_UNDERFLOW; break;
        case FW_R_TIMEOUT: rs = EAFRDT_TIMEOUT; break;
        case FW_R_IDENTITY: rs = EAFRDT_IDENTITY; break;
        case FW_R_NAN: rs = EAFRDT_NOT_A_NUMBER; break;
        default: rs = EAFRDT_OVERFLOW; break;
    }

    walk_unlock();

    if (reason) *reason = rs;
    return steps;
}

const char* eafrdt_version(void) { return EAFRDT_VERSION_STRING; }

int eafrdt_format_count(void) { return (int)EAFRDT_FMT_COUNT; }

const char* eafrdt_format_token(enum eafrdt_fmt fmt) { return tok_of(fmt); }

const char* eafrdt_format_name(enum eafrdt_fmt fmt) {
    const fw_fmt* f = fw_fmt_by_token(tok_of(fmt));
    return f ? f->name : NULL;
}

int eafrdt_format_bytes(enum eafrdt_fmt fmt) {
    const fw_fmt* f = fw_fmt_by_token(tok_of(fmt));
    return f ? f->bytes : 0;
}

int eafrdt_format_by_token(const char* token) {
    if (!token) return -1;
    const fw_fmt* f = fw_fmt_by_token(token);
    if (!f) return -1;
    for (int i = 0; i < (int)EAFRDT_FMT_COUNT; ++i) {
        const char* t = tok_of((enum eafrdt_fmt)i);
        if (t && strcmp(t, f->tok) == 0) return i;
    }
    return -1;
}
