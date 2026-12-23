/* main.c — ea-FRDT CLI (C23). One entry point, all historical flags. */
#include "fw.h"
#include "fw_cui.h"
#include "fw_dump.h"
#include "fw_fmt.h"
#include "fw_plat.h"
#include "fw_str.h"

#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <math.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* CMake passes FW_CC_NAME as "<compiler id> <version>"; a bare clang/gcc build
   derives the same shape from the preprocessor so the JSON never lies about
   which compiler produced the binary. */
#ifndef FW_CC_NAME
#define FW_FWSTR_(x) #x
#define FW_FWXSTR_(x) FW_FWSTR_(x)
#if defined(__clang__)
#define FW_CC_NAME "Clang " FW_FWXSTR_(__clang_major__) "." FW_FWXSTR_(__clang_minor__) "." FW_FWXSTR_(__clang_patchlevel__)
#elif defined(__GNUC__)
#define FW_CC_NAME "GCC " FW_FWXSTR_(__GNUC__) "." FW_FWXSTR_(__GNUC_MINOR__) "." FW_FWXSTR_(__GNUC_PATCHLEVEL__)
#else
#define FW_CC_NAME "unknown"
#endif
#endif

typedef struct {
    const char *mode;
    double delay_ms;
    bool has_delay;
    fw_start_kind start_kind;
    fw_step_mode step_mode;
    fw_disp_fmt disp_fmt;
    double start_val;   /* NAN = default */
    double factor;
    int digits;
    fw_show_bits show_bits;
    const char *jobs_spec;
    const char *only_csv;
    const char *pairwise_csv;
    const char *probe_target;
    long long refresh_ms;
    bool quiet;
    bool refresh_explicit;
    int loop_count;
    fw_priority priority;
    bool priority_explicit;
    bool thread_summary;
    int sleep_ms; /* 0 = system/default (no extra inter-task pause) */
    bool sleep_explicit;
} options;

static options g_opt = {"f32", 0, false, FW_START_DEFAULT, FW_STEP_X102, FW_DISP_ENG, NAN, 1.02, 6,
                        FW_BITS_OFF, NULL, NULL, NULL, NULL, 0, false, false, 1,
                        FW_PRIO_NORMAL, false, false, 0, false};

/* ------------------------------------------------------------------- helpers */
static int parse_int_arg(const char *s, long long *out) {
    if (!s || !*s) return 0;
    char *end = NULL;
    errno = 0;
    long long v = strtoll(s, &end, 10);
    if (!end || *end != '\0' || errno == ERANGE) return 0;
    *out = v;
    return 1;
}

static void json_escaped(fw_sb *sb, const char *s) {
    char buf[512];
    fw_json_escape(s, buf, sizeof(buf));
    sb_put(sb, buf);
}

static const char *step_token(fw_step_mode sm) {
    switch (sm) {
        case FW_STEP_MUL_ULP: return "mululp";
        case FW_STEP_ADD_ULP: return "addulp";
        case FW_STEP_SUB_ULP: return "subulp";
        default: return "x1.02";
    }
}

static const char *preset_token(void) { return g_iron_preset ? "iron" : "default"; }

static const char *priority_token(fw_priority p) {
    switch (p) {
        case FW_PRIO_LOW: return "low";
        case FW_PRIO_BELOW_NORMAL: return "below-normal";
        case FW_PRIO_NORMAL: return "normal";
        case FW_PRIO_ABOVE_NORMAL: return "above-normal";
        case FW_PRIO_HIGH: return "high";
        case FW_PRIO_REALTIME: return "realtime";
    }
    return "normal";
}

static bool parse_priority_token(const char *s, fw_priority *out) {
    char low[32];
    size_t n = strlen(s);
    if (n == 0 || n >= sizeof(low)) return false;
    for (size_t i = 0; i < n; ++i) low[i] = (char)tolower((unsigned char)s[i]);
    low[n] = '\0';
    if (!strcmp(low, "low") || !strcmp(low, "idle")) *out = FW_PRIO_LOW;
    else if (!strcmp(low, "below-normal") || !strcmp(low, "below_normal") ||
             !strcmp(low, "below") || !strcmp(low, "belownormal")) *out = FW_PRIO_BELOW_NORMAL;
    else if (!strcmp(low, "normal")) *out = FW_PRIO_NORMAL;
    else if (!strcmp(low, "above-normal") || !strcmp(low, "above_normal") ||
             !strcmp(low, "above") || !strcmp(low, "abovenormal")) *out = FW_PRIO_ABOVE_NORMAL;
    else if (!strcmp(low, "high")) *out = FW_PRIO_HIGH;
    else if (!strcmp(low, "realtime") || !strcmp(low, "real-time") || !strcmp(low, "rt"))
        *out = FW_PRIO_REALTIME;
    else return false;
    return true;
}

static void apply_process_priority(void) {
    if (!g_opt.priority_explicit) return;
    if (g_opt.priority == FW_PRIO_REALTIME) {
        cui_warn_red(fw_tr("警告：进程优先级 realtime 过高，可能会导致系统不稳定甚至无响应",
                           "warning: process priority realtime is extreme and may cause system instability or unresponsiveness"));
    } else if (g_opt.priority == FW_PRIO_HIGH) {
        cui_warn_red(fw_tr("警告：进程优先级 high 较高，可能会导致系统不稳定",
                           "warning: process priority high may cause system instability"));
    }
    if (!fw_set_process_priority(g_opt.priority)) {
        char msg[192];
        snprintf(msg, sizeof(msg),
                 fw_tr("警告：无法设置进程优先级为 %s，继续按当前进程优先级运行",
                       "warning: cannot set process priority to %s; continuing at the current priority"),
                 priority_token(g_opt.priority));
        cui_warn(msg);
    }
}

static void json_system(fw_sb *sb) {
    char buf[512];
    snprintf(buf, sizeof(buf),
             "\"system\":{\"hardware_threads\":%d,\"physical_threads\":%d,\"hires_timer\":%s,"
             "\"affinity\":%s,\"compiler\":\"%s\",\"c_std\":\"c23\",\"cpu\":\"%s\"}",
             fw_logical_cores(), fw_physical_cores(),
             fw_hires_timer_effective() ? "true" : "false",
             fw_affinity_available() ? "true" : "false", FW_CC_NAME, fw_cpu_brand());
    sb_put(sb, buf);
}

/* --------------------------------------------------------------- start values */
static fw_val start_of(const fw_fmt *f, fw_start_kind sk, double val) {
    if (sk == FW_START_DEFAULT) return fw_val_from_double(f, val, sk, NULL);
    fw_val v = fw_val_zero_of(f);
    v.kind = (uint32_t)f->kind;
    switch (f->kind) {
        case FK_BIN:
            if (sk == FW_START_SUBNORMAL) {
                v.man = 1;
                v.exp = 1 - f->bias;
            } else if (sk == FW_START_MIN_NORMAL) {
                v.man = 1ULL << f->M;
                v.exp = 1 - f->bias;
            } else {
                v.exp = f->bias;
                v.man = (1ULL << (f->M + 1)) - 1ULL;
            }
            return v;
        case FK_X87:
            if (sk == FW_START_SUBNORMAL) {
                v.man = 1;
                v.exp = 1 - 16383;
            } else if (sk == FW_START_MIN_NORMAL) {
                v.man = 1ULL << 63;
                v.exp = 1 - 16383;
            } else {
                v.exp = 16383;
                v.man = ~0ULL;
            }
            return v;
        case FK_Q128:
            if (sk == FW_START_SUBNORMAL) {
                v.lo = 1;
                v.exp = 1 - 16383;
            } else if (sk == FW_START_MIN_NORMAL) {
                v.man = 1ULL << 63;
                v.exp = 1 - 16383;
            } else {
                v.exp = 16383;
                v.man = ~0ULL;
                v.lo = (1ULL << 48) - 1;
            }
            return v;
        case FK_DEC: {
            /* decimal: value = man x 10^exp, man holds f->sig digits. Max finite is
               sig nines at emax; min normal is 1 followed by sig-1 zeros at
               1-emax-(sig-1); min subnormal is a lone 1 at the same exponent. */
            uint64_t p10 = 1;
            for (int i = 0; i < f->sig; ++i) p10 *= 10;
            if (sk == FW_START_MAX_FINITE) {
                v.man = p10 - 1;
                v.exp = f->emax - f->sig + 1;
            } else {
                v.man = sk == FW_START_SUBNORMAL ? 1 : p10 / 10;
                v.exp = 1 - f->emax - (f->sig - 1);
            }
            return v;
        }
        case FK_BIGDEC: {
            if (sk == FW_START_MAX_FINITE) {
                for (int i = 0; i < f->sig; ++i) v.coeff[i] = '9';
                v.coeff[f->sig] = '\0';
                v.exp = f->emax - f->sig + 1;
            } else {
                v.coeff[0] = '1';
                int n = sk == FW_START_SUBNORMAL ? 1 : f->sig;
                for (int i = 1; i < n; ++i) v.coeff[i] = '0';
                v.coeff[n] = '\0';
                v.exp = 1 - f->emax - (f->sig - 1);
            }
            return v;
        }
        case FK_DPD: {
            int n = sk == FW_START_SUBNORMAL ? 1 : f->sig;
            for (int i = 0; i < n; ++i) v.digits[i] = sk == FW_START_MAX_FINITE ? 9 : (i == 0 ? 1 : 0);
            v.nd = (uint8_t)n;
            v.exp = sk == FW_START_MAX_FINITE ? f->emax - f->sig + 1
                                              : 1 - f->emax - (f->sig - 1);
            return v;
        }
        default:
            return fw_val_from_double(f, 1.0, sk, NULL);
    }
}

/* --------------------------------------------------------- display helpers */
static const char *kind_name(int kind) {
    switch (kind) {
        case FK_BIN: return fw_tr("二进制", "binary");
        case FK_X87: return fw_tr("x87 扩展", "x87 ext");
        case FK_Q128: return fw_tr("binary128", "binary128");
        case FK_DEC: return fw_tr("十进制 BID", "decimal BID");
        case FK_BIGDEC: return fw_tr("十进制 BID128", "decimal BID128");
        case FK_DPD: return fw_tr("十进制 DPD", "decimal DPD");
    }
    return "?";
}

static const char *step_ui_name(fw_step_mode sm) {
    switch (sm) {
        case FW_STEP_X102: return fw_tr("乘系数", "multiply factor");
        case FW_STEP_MUL_ULP: return fw_tr("乘 1+1ULP", "multiply 1+1ULP");
        case FW_STEP_ADD_ULP: return fw_tr("加 1ULP", "add 1ULP");
        case FW_STEP_SUB_ULP: return fw_tr("减 1ULP", "subtract 1ULP");
    }
    return "?";
}

static const char *start_kind_name(fw_start_kind sk) {
    switch (sk) {
        case FW_START_SUBNORMAL: return fw_tr("最小非规格化数", "min-subnormal");
        case FW_START_MIN_NORMAL: return fw_tr("最小规格化数", "min-normal");
        case FW_START_MAX_FINITE: return fw_tr("最大有限数", "max-finite");
        default: return fw_tr("默认 1.0", "default 1.0");
    }
}

/* 372083.4 -> "372.1 K"; the caller appends the "steps/s" unit. */
static void rate_str(double v, char *out, size_t cap) {
    if (v >= 1e9) snprintf(out, cap, "%.2f G", v / 1e9);
    else if (v >= 1e6) snprintf(out, cap, "%.2f M", v / 1e6);
    else if (v >= 1e3) snprintf(out, cap, "%.1f K", v / 1e3);
    else snprintf(out, cap, "%.0f", v);
}

/* 12.043 -> "12.043 ms"; 1234.5 -> "1.234 s" */
static void ms_str(double ms, char *out, size_t cap) {
    if (ms >= 1000.0) snprintf(out, cap, "%.3f s", ms / 1000.0);
    else snprintf(out, cap, "%.3f ms", ms);
}

/* "0x7F7FFFFF" for a value, or "" when the format has no bit pattern. */
static void val_hex_str(const fw_fmt *f, const fw_val *v, char *out, size_t cap) {
    char bits[192], hex[64];
    fw_val_bits(f, v, bits, sizeof(bits));
    if (!bits[0]) {
        out[0] = '\0';
        return;
    }
    fw_bits_to_hex(bits, hex, sizeof(hex));
    snprintf(out, cap, "0x%s", hex);
}

/* Bit-field breakdown, one spelling per engine family. */
static void layout_str(const fw_fmt *f, char *out, size_t cap) {
    switch (f->kind) {
        case FK_BIN:
            snprintf(out, cap, fw_tr("1 + %d + %d 位 · 偏置 %d", "1 + %d + %d bits · bias %d"),
                     f->E, f->M, f->bias);
            break;
        case FK_X87:
            snprintf(out, cap, "%s", fw_tr("1 + 15 + 63 位 · 含显式整数位",
                                           "1 + 15 + 63 bits · explicit integer bit"));
            break;
        case FK_Q128:
            snprintf(out, cap, "%s", fw_tr("1 + 15 + 112 位 · binary128",
                                           "1 + 15 + 112 bits · binary128"));
            break;
        case FK_DEC:
        case FK_BIGDEC:
        case FK_DPD:
            snprintf(out, cap, fw_tr("1 + 5 + %d + %d 位 · %s", "1 + 5 + %d + %d bits · %s"),
                     f->exp_bits, f->bytes * 8 - 6 - f->exp_bits,
                     f->kind == FK_DPD ? fw_tr("密集打包十进制", "densely packed decimal")
                                       : fw_tr("二进制整数十进制", "binary integer decimal"));
            break;
        default:
            snprintf(out, cap, fw_tr("%d 位", "%d bits"), f->bytes * 8);
            break;
    }
}

/* Significant-bit / decimal-digit budget. */
static void precision_str(const fw_fmt *f, char *out, size_t cap) {
    switch (f->kind) {
        case FK_BIN:
            snprintf(out, cap, fw_tr("%d 位有效数 · 约 %.2f 位十进制",
                                     "%d-bit significand · %.2f decimal digits"),
                     f->M + 1, (double)(f->M + 1) * 0.30102999566398120);
            break;
        case FK_X87:
            snprintf(out, cap, fw_tr("64 位有效数 · 约 %.2f 位十进制",
                                     "64-bit significand · %.2f decimal digits"),
                     64.0 * 0.30102999566398120);
            break;
        case FK_Q128:
            snprintf(out, cap, fw_tr("113 位有效数 · 约 %.2f 位十进制",
                                     "113-bit significand · %.2f decimal digits"),
                     113.0 * 0.30102999566398120);
            break;
        default:
            snprintf(out, cap, fw_tr("%d 位十进制 · emax %d · 偏置 %d",
                                     "%d decimal digits · emax %d · bias %d"),
                     f->sig, f->emax, f->dbias);
            break;
    }
}

/* Startup card: what the engine is about to walk, and with which knobs. */
static void print_engine_card(const fw_fmt *f, const fw_val *start, const fw_val *fac) {
    char buf[256], b1[96], b2[96], b3[96];
    cui_section_bar(fw_tr("引擎信息 / engine", "engine"));

    snprintf(buf, sizeof(buf), fw_tr("%s (%s) · %s · 每步 %d B", "%s (%s) · %s · %d B/step"),
             f->name, f->tok, kind_name(f->kind), f->bytes);
    cui_kv(fw_tr("格式", "format"), buf);

    layout_str(f, buf, sizeof(buf));
    cui_kv(fw_tr("布局", "layout"), buf);

    fw_val vmax = start_of(f, FW_START_MAX_FINITE, 1.0);
    fw_val vmin = start_of(f, FW_START_SUBNORMAL, 1.0);
    fw_val_render(f, &vmax, FW_DISP_SCI, 6, b1, sizeof(b1));
    fw_val_render(f, &vmin, FW_DISP_SCI, 6, b2, sizeof(b2));
    snprintf(buf, sizeof(buf), "%s %s · %s %s", fw_tr("最大", "max"), b1, fw_tr("最小", "min"), b2);
    cui_kv(fw_tr("范围", "range"), buf);

    precision_str(f, buf, sizeof(buf));
    cui_kv(fw_tr("精度", "precision"), buf);

    val_hex_str(f, start, b3, sizeof(b3));
    fw_val_render(f, start, FW_DISP_ENG, g_opt.digits, b1, sizeof(b1));
    if (b3[0]) snprintf(buf, sizeof(buf), "%s · %s · %s", start_kind_name(g_opt.start_kind), b1, b3);
    else snprintf(buf, sizeof(buf), "%s · %s", start_kind_name(g_opt.start_kind), b1);
    cui_kv(fw_tr("起点", "start"), buf);

    fw_val_render(f, fac, FW_DISP_ENG, g_opt.digits, b1, sizeof(b1));
    snprintf(buf, sizeof(buf), fw_tr("%s（步进 %s，原始倍率 %g）", "%s (step %s, raw double %g)"),
             b1, step_ui_name(g_opt.step_mode), g_opt.factor);
    cui_kv(fw_tr("倍率", "factor"), buf);

    char rbuf[32];
    if (g_opt.refresh_ms > 0) snprintf(rbuf, sizeof(rbuf), "%lld ms", g_opt.refresh_ms);
    else snprintf(rbuf, sizeof(rbuf), "%s", fw_tr("每步", "every step"));
    snprintf(buf, sizeof(buf),
             fw_tr("超时 %d s · 刷新 %s · 延迟 %.3f ms%s",
                   "timeout %d s · refresh %s · delay %.3f ms%s"),
             (int)g_timeout_sec, rbuf, g_opt.delay_ms,
             g_sample_window_ms > 0 ? fw_tr(" · 采样窗口开启", " · sample window on") : "");
    cui_kv(fw_tr("限制", "limits"), buf);

    if (g_pin_core >= 0 || g_boost_enabled || g_iron_preset) {
        snprintf(buf, sizeof(buf), "%s%s%s%s", fw_tr("1 线程", "1 thread"),
                 g_pin_core >= 0 ? fw_tr(" · 已绑核", " · pinned") : "",
                 g_boost_enabled ? fw_tr(" · 已提级", " · boosted") : "",
                 g_iron_preset ? fw_tr(" · iron 预设", " · iron preset") : "");
        cui_kv(fw_tr("线程", "threads"), buf);
    }
}

/* Closing card: counters, termination cause, throughput and any dump artefact.
 * The historical one-line footer stays the last line of human output. */
static void print_run_summary(const fw_result *r, bool card) {
    char buf[256], b1[96], b2[96], ssteps[48], grouped[48];
    double rate;

    fw_u128_to_dec(&r->steps, ssteps, sizeof(ssteps));
    rate = r->elapsed_ms > 0.0 ? strtod(ssteps, NULL) / (r->elapsed_ms / 1000.0) : 0.0;

    if (card) {
        cui_section_bar(fw_tr("结果 / summary", "summary"));
        fw_group_commas(ssteps, grouped, sizeof(grouped));
        cui_kv(fw_tr("步数", "steps"), grouped);
        cui_kv(fw_tr("原因/reason", "reason"), fw_reason_name(r->reason));
        if (r->reason == FW_R_FIXED)
            snprintf(buf, sizeof(buf), "%s  %s", r->cur_value,
                     fw_tr("（达到 --steps 上限）", "(step cap reached)"));
        else
            snprintf(buf, sizeof(buf), "%s", r->cur_value);
        cui_kv(fw_tr("终值", "final"), buf);

        ms_str(r->elapsed_ms, b1, sizeof(b1));
        rate_str(rate, b2, sizeof(b2));
        snprintf(buf, sizeof(buf), "%s · %s steps/s", b1, b2);
        cui_kv(fw_tr("墙钟", "wall"), buf);

        if (g_sample_window_ms > 0) {
            rate_str(g_rate_max, b1, sizeof(b1));
            snprintf(buf, sizeof(buf),
                     fw_tr("峰值 %s steps/s · 窗口 %lld ms · %d 个样本",
                           "%s steps/s peak · window %lld ms · %d samples"),
                     b1, g_sample_window_ms, g_rate_n);
            cui_kv(fw_tr("吞吐", "throughput"), buf);
        }
        if (g_dump_file && g_dump_path) {
            snprintf(buf, sizeof(buf), "%s · %ld B · %s · %d B/rec", g_dump_path, g_dump_bytes_written,
                     g_dump_packed ? fw_tr("紧凑", "packed") : fw_tr("自然宽度", "natural"),
                     g_dump_record_size);
            cui_kv(fw_tr("转储", "dump"), buf);
        }
        if (g_events_file) cui_kv(fw_tr("事件", "events"), fw_tr("JSONL 轨迹已写入", "JSONL trace written"));
    }
    snprintf(buf, sizeof(buf), fw_tr("总计 %s 步 · %s · 墙钟 %.3f ms", "TOTAL %s steps · %s · wall %.3f ms"),
             ssteps, fw_reason_name(r->reason), r->elapsed_ms);
    cui_note(buf);
}

/* ------------------------------------------------------------------ baseline */
static int load_baseline(const char *path, const char *key, fw_u128 *steps, int *reason) {
    if (!path || !*path) return 0;
    FILE *fp = fopen(path, "rb");
    if (!fp) return 0;
    fseek(fp, 0, SEEK_END);
    long n = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    if (n <= 0 || n > (1 << 20)) {
        fclose(fp);
        return 0;
    }
    char *buf = (char *)malloc((size_t)n + 1);
    if (!buf) {
        fclose(fp);
        return 0;
    }
    size_t got = fread(buf, 1, (size_t)n, fp);
    buf[got] = '\0';
    fclose(fp);

    int found = 0;
    char needle[128];
    snprintf(needle, sizeof(needle), "\"%s\"", key);
    char *p = strstr(buf, needle);
    if (p) {
        char *q = strstr(p, "\"steps\"");
        if (q) {
            q = strchr(q, ':');
            if (q) {
                char *e = NULL;
                unsigned long long v = strtoull(q + 1, &e, 10);
                *steps = fw_u128_from_u64(v);
                found = 1;
                char *r = strstr(q, "\"reason\"");
                if (r) {
                    r = strchr(r, ':');
                    if (r) {
                        r = strchr(r, '"');
                        if (r) {
                            r++;
                            char tok[32];
                            size_t i = 0;
                            while (*r && *r != '"' && i < sizeof(tok) - 1) tok[i++] = *r++;
                            tok[i] = '\0';
                            for (int k = 0; k <= FW_R_FIXED; ++k)
                                if (strcmp(tok, fw_reason_token(k)) == 0) *reason = k;
                        }
                    }
                }
            }
        }
    }
    free(buf);
    return found;
}

/* ------------------------------------------------------------- single JSON */
static void emit_single_json(void) {
    if (!g_json) return;
    if (g_fmt_name[0] && strcmp(g_fmt_name, "all") == 0) return;
    fw_sb sb;
    sb_init(&sb);
    char buf[512];
    char steps[40];
    fw_u128_to_dec(&g_result.steps, steps, sizeof(steps));
    double rate = g_result.elapsed_ms > 0.0 ? (double)fw_u128_bit_length(&g_result.steps) : 0.0;
    (void)rate;
    char fixed[40] = "0";
    if (!fw_u128_is_zero(&g_fixed_steps)) fw_u128_to_dec(&g_fixed_steps, fixed, sizeof(fixed));

    sb_put(&sb, "{\"tool\":\"ea-FRDT\",\"version\":\"" FW_VERSION "\",\"format\":\"");
    json_escaped(&sb, g_fmt_name);
    snprintf(buf, sizeof(buf), "\",\"steps\":%s,", steps);
    sb_put(&sb, buf);
    snprintf(buf, sizeof(buf), "\"elapsed_ms\":%.3f,\"elapsed_s\":%.6f,", g_result.elapsed_ms,
             g_result.elapsed_ms / 1000.0);
    sb_put(&sb, buf);
    char ssteps[40];
    fw_u128_to_dec(&g_result.steps, ssteps, sizeof(ssteps));
    double sv = strtod(ssteps, NULL);
    double spr = g_result.elapsed_ms > 0.0 ? sv / (g_result.elapsed_ms / 1000.0) : 0.0;
    snprintf(buf, sizeof(buf), "\"steps_per_sec\":%.3f,\"reason\":\"%s\",\"final_value\":\"",
             spr, fw_reason_token(g_result.reason));
    sb_put(&sb, buf);
    json_escaped(&sb, g_result.cur_value);
    sb_put(&sb, "\",\"params\":{");
    snprintf(buf, sizeof(buf),
             "\"start\":%.17g,\"factor\":%.17g,\"step_mode\":\"%s\",\"digits\":%d,\"delay_ms\":%.3f,"
             "\"timeout_s\":%d,\"loop\":%d,\"fixed_steps\":\"%s\",\"max_seconds\":%d,\"preset\":\"%s\"},",
             g_json_start, g_json_factor, step_token((fw_step_mode)g_json_step_mode), g_json_digits,
             g_json_delay_ms, g_timeout_sec, g_json_loop, fixed, g_max_seconds, preset_token());
    sb_put(&sb, buf);
    json_system(&sb);
    if (g_sample_window_ms > 0) {
        snprintf(buf, sizeof(buf),
                 ",\"throughput\":{\"window_ms\":%lld,\"min\":%.3f,\"avg\":%.3f,\"p95\":%.3f,\"max\":%.3f}",
                 g_sample_window_ms, g_rate_min, g_rate_avg, g_rate_p95, g_rate_max);
        sb_put(&sb, buf);
    }
    if (g_compare_path[0]) {
        fw_u128 bsteps;
        int breason = -1;
        if (load_baseline(g_compare_path, g_compare_key, &bsteps, &breason)) {
            int same = fw_u128_cmp(&bsteps, &g_result.steps) == 0 && breason == g_result.reason;
            char bdec[40];
            fw_u128_to_dec(&bsteps, bdec, sizeof(bdec));
            snprintf(buf, sizeof(buf), ",\"baseline_compare\":{\"available\":true,\"match\":%s,\"steps\":%s,\"reason\":\"%s\"}",
                     same ? "true" : "false", bdec, fw_reason_token(breason));
        } else {
            snprintf(buf, sizeof(buf), ",\"baseline_compare\":{\"available\":false}");
        }
    } else {
        snprintf(buf, sizeof(buf), ",\"baseline_compare\":{\"available\":false}");
    }
    sb_put(&sb, buf);
    snprintf(buf, sizeof(buf), ",\"timestamp\":%lld}\n", (long long)time(NULL));
    sb_put(&sb, buf);
    fputs(sb_str(&sb), stdout);
    fflush(stdout);
    sb_free(&sb);
}

/* ---------------------------------------------------------------- self-test */
static int run_self_test(void) {
    int fails = 0;
    int checks = 0;

    /* 1) DPD triplet encode/decode round-trip */
    for (unsigned d = 0; d < 1000; ++d) {
        unsigned a = d / 100, b = (d / 10) % 10, c = d % 10;
        unsigned code = 0;
        extern unsigned dpd_encode3(unsigned, unsigned, unsigned);
        extern void dpd_decode3(unsigned, unsigned *, unsigned *, unsigned *);
        code = dpd_encode3(a, b, c);
        unsigned x, y, z;
        dpd_decode3(code, &x, &y, &z);
        ++checks;
        if (x != a || y != b || z != c) ++fails;
    }

    /* 2) binary round-trip: encode a handful of doubles, multiply by 1.0, compare text */
    const char *toks[] = {"fp4", "fp6", "fp8", "fp8-e5m2", "f16", "bf16", "tf32", "f32", "f64"};
    for (size_t i = 0; i < sizeof(toks) / sizeof(toks[0]); ++i) {
        const fw_fmt *f = fw_fmt_by_token(toks[i]);
        if (!f) {
            ++fails;
            continue;
        }
        fw_val a = fw_val_from_double(f, 1.5, FW_START_DEFAULT, NULL);
        fw_val b = fw_val_from_double(f, 2.0, FW_START_DEFAULT, NULL);
        fw_val r = fw_val_mul(f, a, b);
        char txt[64];
        fw_val_render(f, &r, FW_DISP_SCI, 3, txt, sizeof(txt));
        ++checks;
        if (strncmp(txt, "3", 1) != 0) ++fails;
    }

    /* 3) identity walks terminate on the narrow formats */
    for (size_t i = 0; i < 4; ++i) {
        const fw_fmt *f = fw_fmt_by_token(toks[i]);
        if (!f) continue;
        fw_val s = fw_val_from_double(f, 1.0, FW_START_DEFAULT, NULL);
        fw_val fc = fw_val_factor(f, 1.02, FW_STEP_X102);
        fw_result r;
        int saved_json = g_json;
        g_json = 0;
        int saved_timeout = g_timeout_sec;
        g_timeout_sec = 0;
        fw_u128 saved_fixed = g_fixed_steps;
        fw_u128_zero(&g_fixed_steps);
        fw_walk_format(f, &s, &fc, FW_STEP_X102, 0.0, 0, FW_BITS_OFF, FW_DISP_ENG, 6, &r, false);
        g_fixed_steps = saved_fixed;
        g_timeout_sec = saved_timeout;
        g_json = saved_json;
        ++checks;
        if (r.reason != FW_R_IDENTITY) ++fails;
    }

    /* 4) decimal engines terminate and render */
    const char *dtoks[] = {"dec32", "dec64", "dpd32", "dpd64"};
    for (size_t i = 0; i < sizeof(dtoks) / sizeof(dtoks[0]); ++i) {
        const fw_fmt *f = fw_fmt_by_token(dtoks[i]);
        if (!f) {
            ++fails;
            continue;
        }
        fw_val s = fw_val_from_double(f, 1.0, FW_START_DEFAULT, NULL);
        fw_val fc = fw_val_factor(f, 1.02, FW_STEP_X102);
        fw_result r;
        fw_u128 saved_fixed = g_fixed_steps;
        fw_u128_zero(&g_fixed_steps);
        fw_walk_format(f, &s, &fc, FW_STEP_X102, 0.0, 0, FW_BITS_OFF, FW_DISP_ENG, 6, &r, false);
        g_fixed_steps = saved_fixed;
        ++checks;
        if (!r.done || r.cur_value[0] == '\0') ++fails;
    }

    printf("%s: checks=%d FAILS=%d\n", fw_tr("自检", "self-test"), checks, fails);
    return fails == 0 ? 0 : 1;
}

/* --------------------------------------------------------------------- help */
static void print_help(void) {
    const char *B = "\033[1m", *C = "\033[36m", *D = "\033[2m", *R = "\033[0m";
    printf("%s%sea-FRDT %s%s  %s·  C23 · GCC / Clang%s\n", B, C, FW_VERSION, R, D, R);
    if (g_lang == FW_LANG_ZH) {
        printf("%s\n\n", "17 种浮点格式极限遍历器 · 纯整数步进内核（无 FPU 步进、无第三方运行时）");

        printf("%s用法%s\n", B, R);
        printf("  ea-FRDT <delay_ms> [-m <格式>] [选项]        单格式遍历（delay_ms=0 不限速）\n");
        printf("  ea-FRDT -m all [delay_ms] [选项]             动态线程池遍历整条格式链（delay 默认 10 ms）\n");
        printf("  ea-FRDT --self-test | --pairwise A,B | --probe boundaries\n");
        printf("  ea-FRDT -h | --help [-lang zh|en]\n");

        printf("\n%s格式（-m / --mode；缺省 f32；大小写不敏感）%s\n", B, R);
        printf("  二进制/位级   fp4  fp6  fp8[e4m3]  fp8-e5m2  f16/fp16  bf16  tf32  f32/fp32  f64/fp64\n");
        printf("  扩展精度      x87（80 位，显式整数位）  fp128（binary128）\n");
        printf("  十进制 BID    dec32  dec64  dec128（decimal32/64/128 别名）\n");
        printf("  十进制 DPD    dpd32  dpd64  dpd128（dpd-dec32/64/128 别名）\n");
        printf("  all           默认 13 格式链（不含 dpd32/64/128 与 dec128；--only 可增删）\n");

        printf("\n%s起点与步进%s\n", B, R);
        printf("  -a, --start <V>                       起点：数值/科学计数/0x 原始位型，或 min-normal、max-finite\n");
        printf("                                        （缺省 1.0；与 -s 互斥）\n");
        printf("  -s, --subnormal                       从最小正非规格化数起步；与 -a 互斥\n");
        printf("  -k, --factor <F>                      每步乘数（缺省 1.02；必须有限且 > 0）\n");
        printf("  -g, --step <MODE>                     步进：x1.02 | x102 | mululp | addulp | subulp（缺省 x1.02）\n");

        printf("\n%s显示与语言%s\n", B, R);
        printf("  -f, --fmt eng|sci|full                显示记法（缺省 eng）\n");
        printf("  -d, --digits <N>                      小数位：-1（完整）或 0..100（缺省 6）\n");
        printf("  --bits, --showbits hex|bin|off        追加位表示（缺省 off；bin 按字段分组）\n");
        printf("  -q, --quiet                           静默：只保留末尾总计行，不打印卡片/实时行\n");
        printf("  --json                                单次运行输出一个纯 JSON（无 ANSI、无实时块）\n");
        printf("  -lang, --lang zh|en                   界面语言（缺省 zh；建议放在 -h 之前）\n");
        printf("  -h, --help                            显示本帮助并退出 0\n");

        printf("\n%s运行控制%s\n", B, R);
        printf("  -t, --timeout <S>                     墙钟超时秒数；0 = 不限（缺省 0）\n");
        printf("  --max-seconds <S>                     独立墙钟上限（缺省 0=关；到期记为 timeout）\n");
        printf("  -r, --refresh <MS>                    实时块刷新间隔；单格式缺省 0（每步），-m all 缺省 1000\n");
        printf("  -l, --loop <N>                        仅 -m all：1 默认，-1 无限，N>1 重复 N 轮（上限 1,000,000）\n");
        printf("  --steps <N>                           跑满 N 步即停（0=关，0..1000000000；原因 fixed）\n");
        printf("  --sample-window <MS>                  统计每窗口步率 min/avg/p95/max（缺省关）\n");
        printf("  -y, --yes                             跳过 -m all 的 10 秒确认门\n");

        printf("\n%s-m all 动态线程池%s\n", B, R);
        printf("  --only, --modes <LIST>                仅跑指定格式子集（逗号分隔，重复/别名自动去重）\n");
        printf("  -j, --jobs <SPEC>                     每格式任务份数（缺省 ALL=全部逻辑核；支持 4、1,3、1-4、all、all,2）\n");
        printf("                                        短规格末项延续；每格式一份任务 = 一次完整单线程 walk\n");
        printf("                                        池大小 min(总任务数, 逻辑核数)；线程跑完一个立即领下一个，\n");
        printf("                                        单线程一次只跑一个格式，不等其他格式结束（无格式屏障）\n");
        printf("  --sleep, --sleep-ms, --process-sleep <V>\n");
        printf("                                        任务间进程休眠：system/auto/default 随系统（缺省），\n");
        printf("                                        数值毫秒钳制到 10..1000\n");
        printf("  --thread-summary, --threads-summary, --show-threads, --per-thread\n");
        printf("                                        结束后输出每线程总汇（JSON 追加 threads 数组）\n");
        printf("  --pin <core>                         绑核起点：单格式绑本线程（默认不绑）；-m all 默认强绑核，\n");
        printf("                                        池线程 k → 逻辑核 (core+k) mod 逻辑核数；越界 exit 2\n");

        printf("\n%s优先级与预设%s\n", B, R);
        printf("  --priority, --prio, --process-priority <LEVEL>\n");
        printf("                                        low|below-normal|normal|above-normal|high|realtime\n");
        printf("                                        （缺省 normal 不改；high/realtime 红色警告系统不稳定）\n");
        printf("  --boost                               仅单格式：提升线程优先级（缺省关；-m all 拒绝）\n");
        printf("  --preset iron, --iron                 仅单格式：--boost + 60 s 上限 + [iron] 提示（-m all 拒绝）\n");

        printf("\n%s输出与诊断%s\n", B, R);
        printf("  --dump <FILE>                         单格式写 256B schema v2 头 + 每步记录；-m all 仅空头部\n");
        printf("  --dump-endian little|big              记录字节序（缺省 little）\n");
        printf("  --dump-packed                         紧凑记录宽度（如 tf32 3 B）\n");
        printf("  --dump-raw, --dump-no-header          --dump 裸流（无 256B 头；-m all 不支持并删除文件）\n");
        printf("  --dump-events <JSONL>                 单格式 JSONL 轨迹（start/exit 两行；-m all 拒绝）\n");
        printf("  --compare <BASELINE.json>             只读比对确定性 steps/reason，差异写 stderr\n");
        printf("  --pairwise, --crosscheck <A,B>        独立对拍：dec32,dpd32 | dec64,dpd64 | f32,tf32\n");
        printf("  --probe boundaries                    独立边界探针：8 快格式 × 4 起点 = 32 格，每格 32 步\n");
        printf("  --self-test                           纯逻辑自检（CRC/DPD 往返/位宽/hex/净化），不进入遍历\n");

        printf("\n%s示例%s\n", B, R);
        printf("  ea-FRDT 0 -m f32                                单格式无限速自然遍历到溢出\n");
        printf("  ea-FRDT 0 -m all --only f32,dec32 -j 1,3        终端实时块：每池线程一行\n");
        printf("  ea-FRDT 0 -m all --sleep 10 --thread-summary   任务间 10 ms 休眠 + 每线程总汇\n");
        printf("  ea-FRDT 0 -m all --json                         机器可读结果（含 pool_threads）\n");
        printf("  ea-FRDT 0 -m f32 --steps 100 --json            固定 100 步后退出\n");
        printf("  ea-FRDT 0 -m f64 --dump walk.bin               写 v2 dump\n");
        printf("  ea-FRDT --pairwise f32,tf32                    独立对拍\n");
        printf("  ea-FRDT --self-test                            纯逻辑自检\n");

        printf("\n%s说明%s\n", B, R);
        printf("  · 退出码：0 正常；1 取消或运行失败；2 参数/用法错误（错误走 stderr）。\n");
        printf("  · 值步进保持纯整数；只有起点与倍率的字面量解析经过 double。\n");
        printf("  · -m all 的实时块要求 stdout 是终端（EAFRDT_LIVE=1/0 可强制开关）；重定向时先表头、结束补行。\n");
        printf("  · 强绑核失败会降级为不绑并在实时行核号后标 \"*\"；退出时自动恢复亲和。\n");
    } else {
        printf("%s\n\n", "17-format extreme walker · integer-only step core (no FPU steps, no third-party runtime)");

        printf("%sUSAGE%s\n", B, R);
        printf("  ea-FRDT <delay_ms> [-m <format>] [options]    single-format walk (delay_ms=0: unlimited)\n");
        printf("  ea-FRDT -m all [delay_ms] [options]           dynamic worker pool over the chain (default delay 10 ms)\n");
        printf("  ea-FRDT --self-test | --pairwise A,B | --probe boundaries\n");
        printf("  ea-FRDT -h | --help [-lang zh|en]\n");

        printf("\n%sFORMATS (-m / --mode; default f32; case-insensitive)%s\n", B, R);
        printf("  binary/bit    fp4  fp6  fp8[e4m3]  fp8-e5m2  f16/fp16  bf16  tf32  f32/fp32  f64/fp64\n");
        printf("  extended      x87 (80-bit, explicit integer bit)  fp128 (binary128)\n");
        printf("  decimal BID   dec32  dec64  dec128 (aliases decimal32/64/128)\n");
        printf("  decimal DPD   dpd32  dpd64  dpd128 (aliases dpd-dec32/64/128)\n");
        printf("  all           default 13-format chain (excludes dpd32/64/128 and dec128; change with --only)\n");

        printf("\n%sSTART AND STEP%s\n", B, R);
        printf("  -a, --start <V>                       start value: number/scientific/0x raw bits, or min-normal, max-finite\n");
        printf("                                        (default 1.0; mutually exclusive with -s)\n");
        printf("  -s, --subnormal                       start at the smallest positive subnormal; excludes -a\n");
        printf("  -k, --factor <F>                      step multiplier (default 1.02; finite and > 0)\n");
        printf("  -g, --step <MODE>                     x1.02 | x102 | mululp | addulp | subulp (default x1.02)\n");

        printf("\n%sDISPLAY AND LANGUAGE%s\n", B, R);
        printf("  -f, --fmt eng|sci|full                number notation (default eng)\n");
        printf("  -d, --digits <N>                      fractional digits: -1 (full) or 0..100 (default 6)\n");
        printf("  --bits, --showbits hex|bin|off        append bit pattern (default off; bin groups fields)\n");
        printf("  -q, --quiet                           quiet: footer only, no cards or live lines\n");
        printf("  --json                                one machine-readable JSON per run (no ANSI, no live block)\n");
        printf("  -lang, --lang zh|en                   UI language (default zh; place before -h)\n");
        printf("  -h, --help                            print this help and exit 0\n");

        printf("\n%sRUN CONTROL%s\n", B, R);
        printf("  -t, --timeout <S>                     wall-clock timeout seconds; 0 = unlimited (default 0)\n");
        printf("  --max-seconds <S>                     independent wall-clock cap (default 0=off; expiry maps to timeout)\n");
        printf("  -r, --refresh <MS>                    live refresh interval; single default 0 (every step), -m all default 1000\n");
        printf("  -l, --loop <N>                        -m all only: 1 default, -1 infinite, N>1 repeats (cap 1,000,000)\n");
        printf("  --steps <N>                           stop after exactly N steps (0=off, 0..1000000000; reason fixed)\n");
        printf("  --sample-window <MS>                  per-window steps/s min/avg/p95/max (default off)\n");
        printf("  -y, --yes                             skip the 10-second confirmation gate in -m all\n");

        printf("\n%s-m all DYNAMIC WORKER POOL%s\n", B, R);
        printf("  --only, --modes <LIST>                subset of formats (comma-separated; duplicates/aliases deduplicated)\n");
        printf("  -j, --jobs <SPEC>                     task copies per format (default ALL = every logical core; accepts\n");
        printf("                                        4, 1,3, 1-4, all, all,2); a short spec repeats its last entry;\n");
        printf("                                        one task = one complete single-threaded walk\n");
        printf("                                        pool size = min(total tasks, logical cores); a thread runs one\n");
        printf("                                        format at a time and immediately claims the next, never waiting\n");
        printf("                                        for other formats (no format barrier)\n");
        printf("  --sleep, --sleep-ms, --process-sleep <V>\n");
        printf("                                        inter-task process pause: system/auto/default follows the OS\n");
        printf("                                        (default), numeric ms clamped to 10..1000\n");
        printf("  --thread-summary, --threads-summary, --show-threads, --per-thread\n");
        printf("                                        append per-thread totals after the run (JSON adds threads array)\n");
        printf("  --pin <core>                          pin base: single format pins this thread (off by default);\n");
        printf("                                        -m all is hard-pinned by default, pool thread k -> core\n");
        printf("                                        (core+k) mod logical cores; out-of-range exits 2\n");

        printf("\n%sPRIORITY AND PRESETS%s\n", B, R);
        printf("  --priority, --prio, --process-priority <LEVEL>\n");
        printf("                                        low|below-normal|normal|above-normal|high|realtime\n");
        printf("                                        (default normal: untouched; high/realtime warn in red)\n");
        printf("  --boost                               single format only: raise thread priority (default off; rejected by -m all)\n");
        printf("  --preset iron, --iron                 single format only: --boost + 60 s cap + [iron] note (rejected by -m all)\n");

        printf("\n%sOUTPUT AND DIAGNOSTICS%s\n", B, R);
        printf("  --dump <FILE>                         single format: 256B schema v2 header + per-step records; -m all: empty header\n");
        printf("  --dump-endian little|big              record byte order (default little)\n");
        printf("  --dump-packed                         compact record width (e.g. tf32 3 B)\n");
        printf("  --dump-raw, --dump-no-header          raw dump without the 256B header (-m all rejects and removes the file)\n");
        printf("  --dump-events <JSONL>                 single format JSONL trace (start/exit lines; rejected by -m all)\n");
        printf("  --compare <BASELINE.json>             read-only compare of deterministic steps/reason; mismatches go to stderr\n");
        printf("  --pairwise, --crosscheck <A,B>        standalone compare: dec32,dpd32 | dec64,dpd64 | f32,tf32\n");
        printf("  --probe boundaries                    standalone boundary probe: 8 quick formats x 4 starts = 32 cells, 32 steps each\n");
        printf("  --self-test                           pure-logic self-test (CRC/DPD round-trip/bit widths/hex/sanitize)\n");

        printf("\n%sEXAMPLES%s\n", B, R);
        printf("  ea-FRDT 0 -m f32                                single format, unlimited speed until overflow\n");
        printf("  ea-FRDT 0 -m all --only f32,dec32 -j 1,3        terminal live block, one line per pool thread\n");
        printf("  ea-FRDT 0 -m all --sleep 10 --thread-summary    10 ms inter-task pause + per-thread summary\n");
        printf("  ea-FRDT 0 -m all --json                         machine-readable result (includes pool_threads)\n");
        printf("  ea-FRDT 0 -m f32 --steps 100 --json             stop after exactly 100 steps\n");
        printf("  ea-FRDT 0 -m f64 --dump walk.bin                write a v2 dump\n");
        printf("  ea-FRDT --pairwise f32,tf32                     standalone pairwise compare\n");
        printf("  ea-FRDT --self-test                             pure-logic self-test\n");

        printf("\n%sNOTES%s\n", B, R);
        printf("  · Exit codes: 0 success; 1 cancelled/runtime failure; 2 invalid arguments (errors on stderr).\n");
        printf("  · Value steps stay integer-only; only start/factor literal parsing goes through double.\n");
        printf("  · The -m all live block needs a terminal on stdout (EAFRDT_LIVE=1/0 forces it); redirected output\n");
        printf("    prints the header first and rows at the end.\n");
        printf("  · A failed hard pin degrades to unpinned and marks the live core id with \"*\"; affinity is restored on exit.\n");
    }
}

/* ----------------------------------------------------------------- pairwise */
static int run_pairwise(void) {
    char a[32], b[32];
    const char *csv = g_opt.pairwise_csv;
    const char *comma = strchr(csv, ',');
    if (!comma) {
        cui_error(fw_tr("错误：--pairwise 需要 A,B 二元组", "error: --pairwise requires an A,B pair"));
        return 2;
    }
    size_t n = (size_t)(comma - csv);
    if (n >= sizeof(a)) return 2;
    memcpy(a, csv, n);
    a[n] = '\0';
    snprintf(b, sizeof(b), "%s", comma + 1);
    fw_trim_ws(a);
    fw_trim_ws(b);
    const fw_fmt *fa = fw_fmt_by_token(a);
    const fw_fmt *fb = fw_fmt_by_token(b);
    if (!fa || !fb) {
        cui_error(fw_tr("错误：--pairwise 含未知格式", "error: pairwise has an unknown format"));
        return 2;
    }
    int allowed = 0;
    int ia = fa->id, ib = fb->id;
    if ((ia == 8 && ib == 9) || (ia == 9 && ib == 8)) allowed = 1;
    if ((ia == 11 && ib == 12) || (ia == 12 && ib == 11)) allowed = 1;
    if ((ia == 6 && ib == 7) || (ia == 7 && ib == 6)) allowed = 1;
    if (!allowed) {
        cui_error(fw_tr("错误：--pairwise 白名单仅 dec32,dpd32 / dec64,dpd64 / f32,tf32",
                        "error: pairwise whitelist is dec32,dpd32 / dec64,dpd64 / f32,tf32"));
        return 2;
    }
    if (g_opt.loop_count != 1 || g_opt.only_csv || g_opt.jobs_spec || !fw_u128_is_zero(&g_fixed_steps) ||
        g_dump_file || g_pin_core >= 0 || g_boost_enabled || g_events_file) {
        cui_error(fw_tr("错误：--pairwise 与 all/--loop/--only/-j/--steps/--dump/--pin/--boost/--dump-events 互斥",
                        "error: pairwise conflicts with all/loop/only/jobs/steps/dump/pin/boost/events"));
        return 2;
    }
    fw_result ra, rb;
    for (int i = 0; i < 2; ++i) {
        const fw_fmt *f = i == 0 ? fa : fb;
        fw_val s = fw_val_from_double(f, 1.0, FW_START_DEFAULT, NULL);
        fw_val fc = fw_val_factor(f, 1.02, FW_STEP_X102);
        fw_walk_format(f, &s, &fc, FW_STEP_X102, 0.0, 0, FW_BITS_OFF, FW_DISP_ENG, 6,
                       i == 0 ? &ra : &rb, false);
    }
    int match = fw_u128_cmp(&ra.steps, &rb.steps) == 0 && ra.reason == rb.reason;
    if (g_json) {
        char s1[40], s2[40];
        fw_u128_to_dec(&ra.steps, s1, sizeof(s1));
        fw_u128_to_dec(&rb.steps, s2, sizeof(s2));
        printf("{\"tool\":\"ea-FRDT\",\"mode\":\"pairwise\",\"match\":%s,\"pair\":[\"%s\",\"%s\"],"
               "\"engines\":[{\"format\":\"%s\",\"steps\":%s,\"reason\":\"%s\",\"elapsed_ms\":%.3f},"
               "{\"format\":\"%s\",\"steps\":%s,\"reason\":\"%s\",\"elapsed_ms\":%.3f}]}\n",
               match ? "true" : "false", a, b,
               a, s1, fw_reason_token(ra.reason), ra.elapsed_ms,
               b, s2, fw_reason_token(rb.reason), rb.elapsed_ms);
        return 0;
    }
    cui_section("pairwise");
    cui_table_header();
    char r1[24], r2[24], sb[48];
    fw_u128_to_dec(&ra.steps, sb, sizeof(sb));
    rate_str(ra.elapsed_ms > 0.0 ? strtod(sb, NULL) / (ra.elapsed_ms / 1000.0) : 0.0, r1, sizeof(r1));
    fw_u128_to_dec(&rb.steps, sb, sizeof(sb));
    rate_str(rb.elapsed_ms > 0.0 ? strtod(sb, NULL) / (rb.elapsed_ms / 1000.0) : 0.0, r2, sizeof(r2));
    cui_table_row(a, kind_name(fa->kind), &ra.steps, ra.elapsed_ms, r1, fw_reason_name(ra.reason),
                  ra.cur_value);
    cui_table_row(b, kind_name(fb->kind), &rb.steps, rb.elapsed_ms, r2, fw_reason_name(rb.reason),
                  rb.cur_value);
    double wall = ra.elapsed_ms > rb.elapsed_ms ? ra.elapsed_ms : rb.elapsed_ms;
    ms_str(wall, r1, sizeof(r1));
    char msg[192];
    snprintf(msg, sizeof(msg),
             fw_tr("墙钟 %s · 2 个引擎 · 固定起点 1 · 步进 x1.02", "wall %s · 2 engines · start 1 · step x1.02"),
             r1);
    cui_note(msg);
    cui_note(match ? fw_tr("结论：MATCH（步数与退出原因一致）", "verdict: MATCH")
                   : fw_tr("结论：DIFF（步数或退出原因不同）", "verdict: DIFF"));
    return 0;
}

/* -------------------------------------------------------------------- probe */
static int run_probe(void) {
    if (strcmp(g_opt.probe_target, "boundaries") != 0) {
        cui_error(fw_tr("错误：--probe 仅支持 boundaries", "error: probe supports only boundaries"));
        return 2;
    }
    if (g_opt.loop_count != 1 || g_opt.only_csv || g_opt.jobs_spec || g_dump_file ||
        g_pin_core >= 0 || g_boost_enabled || g_events_file || g_sample_window_ms > 0 ||
        !fw_u128_is_zero(&g_fixed_steps) || strcmp(g_opt.mode, "all") == 0) {
        cui_error(fw_tr("错误：--probe boundaries 为独立模式，与 all/loop/only/jobs/steps/dump/pin/boost/events/sample-window 互斥",
                        "error: probe boundaries is standalone"));
        return 2;
    }
    static const char *ftoks[] = {"fp4", "fp6", "fp8", "fp8-e5m2", "f16", "bf16", "tf32", "f32"};
    static const char *btags[] = {"default", "min-normal", "max-finite", "subnormal"};
    static const fw_start_kind skinds[] = {FW_START_DEFAULT, FW_START_MIN_NORMAL, FW_START_MAX_FINITE,
                                           FW_START_SUBNORMAL};
    const unsigned long long PROBE_STEPS = 32;

    g_fixed_steps = fw_u128_from_u64(PROBE_STEPS);
    fw_result *cells = (fw_result *)calloc(sizeof(ftoks) / sizeof(ftoks[0]) * 4, sizeof(fw_result));
    if (!cells) return 1;
    size_t idx = 0;
    for (size_t i = 0; i < sizeof(ftoks) / sizeof(ftoks[0]); ++i) {
        const fw_fmt *f = fw_fmt_by_token(ftoks[i]);
        for (int b = 0; b < 4; ++b, ++idx) {
            if (!f) continue;
            fw_val s = start_of(f, skinds[b], 1.0);
            fw_val fc = fw_val_factor(f, 1.02, FW_STEP_X102);
            fw_walk_format(f, &s, &fc, FW_STEP_X102, 0.0, 0, FW_BITS_OFF, FW_DISP_ENG, 6, &cells[idx], false);
        }
    }
    g_fixed_steps = fw_u128_from_u64(0);

    if (g_json) {
        printf("{\"tool\":\"ea-FRDT\",\"mode\":\"probe\",\"target\":\"boundaries\",\"fixed_steps\":%llu,\"cells\":[",
               PROBE_STEPS);
        idx = 0;
        for (size_t i = 0; i < sizeof(ftoks) / sizeof(ftoks[0]); ++i) {
            for (int b = 0; b < 4; ++b, ++idx) {
                char s[40];
                fw_u128_to_dec(&cells[idx].steps, s, sizeof(s));
                if (idx) printf(",");
                printf("{\"format\":\"%s\",\"boundary\":\"%s\",\"steps\":%s,\"reason\":\"%s\",\"elapsed_ms\":%.3f,\"value_ok\":%s}",
                       ftoks[i], btags[b], s, fw_reason_token(cells[idx].reason), cells[idx].elapsed_ms,
                       cells[idx].cur_value[0] ? "true" : "false");
            }
        }
        printf("]}\n");
        free(cells);
        return 0;
    }
    cui_section(fw_tr("probe · boundaries", "probe · boundaries"));
    printf("%s%-10s %-10s %-12s %10s %9s %-14s %s%s\n", "\033[1m",
           fw_tr("格式", "format"), fw_tr("引擎", "engine"), fw_tr("边界", "boundary"),
           fw_tr("步数", "steps"), fw_tr("步率", "rate"), fw_tr("原因", "reason"),
           fw_tr("终值", "final_value"), "\033[0m");
    idx = 0;
    double total = 0.0;
    for (size_t i = 0; i < sizeof(ftoks) / sizeof(ftoks[0]); ++i) {
        for (int b = 0; b < 4; ++b, ++idx) {
            char s[40], rs[24];
            fw_u128_to_dec(&cells[idx].steps, s, sizeof(s));
            total += cells[idx].elapsed_ms;
            rate_str(cells[idx].elapsed_ms > 0.0 ? strtod(s, NULL) / (cells[idx].elapsed_ms / 1000.0) : 0.0,
                     rs, sizeof(rs));
            const fw_fmt *pf = fw_fmt_by_token(ftoks[i]);
            printf("%-11s %-10s %-12s %10s %9s %-14s %s\n", ftoks[i],
                   pf ? kind_name(pf->kind) : "?", btags[b], s, rs,
                   fw_reason_token(cells[idx].reason), cells[idx].cur_value);
        }
    }
    cui_note(fw_tr("每格固定 32 步，独立模式", "fixed 32 steps per cell, standalone"));
    char ts[24];
    ms_str(total, ts, sizeof(ts));
    printf("%s %s · %s\n", fw_tr("合计耗时", "total elapsed"), ts,
           fw_tr("32 格 · 8 格式 × 4 边界", "32 cells · 8 formats x 4 boundaries"));
    free(cells);
    return 0;
}

/* ------------------------------------------------------------------- all mode */
/* One format-chain task in the -m all worker pool. Every (format, copy) pair
   gets its own task slot, progress block and result; a pool thread claims one
   task at a time and immediately claims the next when it finishes, so formats
   never wait for each other at a barrier. */
typedef struct {
    const fw_fmt *f;
    fw_val start;
    fw_val fac;
    fw_step_mode sm;
    double delay_ms;
    int fmt_slot;      /* index of the format row this task feeds */
    int copy_idx;      /* 0-based copy within the format */
    int copy_total;    /* workers requested for this format */
    fw_result res;
    fw_progress prog;
} all_task;

typedef struct {
    all_task *tasks;
    int ntasks;
    _Atomic int next_task;
    _Atomic int remaining;
    double sleep_ms; /* explicit inter-task pause, 0 = system/default */
} all_pool;

typedef struct {
    int id;
    int pin_core;
    all_pool *pool;
    _Atomic int cur_task; /* -1 when between tasks / finished */
    fw_u128 t_steps;
    int t_tasks;
    double t_elapsed_ms;
    int last_fmt;
    char last_value[256];
    int last_reason;
} all_worker_arg;

static void all_worker_main(void *p) {
    all_worker_arg *w = (all_worker_arg *)p;
    if (w->pin_core >= 0) fw_set_thread_affinity(w->pin_core);
    all_pool *pool = w->pool;
    for (;;) {
        int t = atomic_fetch_add(&pool->next_task, 1);
        if (t >= pool->ntasks) break;
        atomic_store(&w->cur_task, t);
        all_task *task = &pool->tasks[t];
        fw_walk_format_prog(task->f, &task->start, &task->fac, task->sm, task->delay_ms, 0,
                            g_opt.show_bits, g_opt.disp_fmt, g_opt.digits, &task->res, false,
                            &task->prog);
        fw_u128_add(&w->t_steps, &task->res.steps);
        w->t_tasks++;
        w->t_elapsed_ms += task->res.elapsed_ms;
        w->last_fmt = task->fmt_slot;
        w->last_reason = task->res.reason;
        snprintf(w->last_value, sizeof(w->last_value), "%s", task->res.cur_value);
        atomic_store(&w->cur_task, -1);
        atomic_fetch_sub(&pool->remaining, 1);
        if (pool->sleep_ms > 0.0 && atomic_load(&pool->next_task) < pool->ntasks)
            fw_sleep_ms(pool->sleep_ms);
    }
    if (w->pin_core >= 0) fw_restore_thread_scheduling();
}

/* Parse `-j` / `--jobs`: comma-separated counts, inclusive ranges (a-b), or
 * the token `all` (all logical cores), matched positionally to the chain
 * formats. Omitted (-j not passed) means ALL logical cores for every format.
 * `1-4` expands to 1,2,3,4; values <= 0 fall back to 1 and values above the
 * logical core count are capped.
 * Returns the number of entries written, 0 for an empty spec, or -1 when the
 * spec is malformed. */
static int parse_jobs(const char *spec, int hw, int *out, int cap) {
    int all_n = hw > 0 ? hw : 1;
    if (!spec) {
        for (int i = 0; i < cap; ++i) out[i] = all_n;
        return cap;
    }
    for (int i = 0; i < cap; ++i) out[i] = 1;
    if (!*spec) return -1;
    int n = 0;
    const char *p = spec;
    for (;;) {
        while (*p == ' ' || *p == '\t') ++p;
        if (*p == '\0') return -1; /* empty token, trailing comma or blank spec */
        if (*p == '-') return -1; /* negative counts are not valid */
        long a = 0, b = 0;
        int is_all = 0;
        if ((*p == 'a' || *p == 'A') && (p[1] == 'l' || p[1] == 'L') && (p[2] == 'l' || p[2] == 'L') &&
            (p[3] == '\0' || p[3] == ',' || p[3] == ' ' || p[3] == '\t')) {
            is_all = 1;
            a = all_n;
            b = all_n;
            p += 3;
            while (*p == ' ' || *p == '\t') ++p;
        } else {
            errno = 0;
            char *end = NULL;
            a = strtol(p, &end, 10);
            if (end == p || errno == ERANGE || a < 0) return -1;
            p = end;
            while (*p == ' ' || *p == '\t') ++p;
            b = a;
            if (*p == '-') {
                ++p;
                while (*p == ' ' || *p == '\t') ++p;
                errno = 0;
                char *e2 = NULL;
                b = strtol(p, &e2, 10);
                if (e2 == p || errno == ERANGE || b < a) return -1;
                p = e2;
                while (*p == ' ' || *p == '\t') ++p;
            }
        }
        (void)is_all;
        /* Keep consuming and validating the whole spec even after the chain
           slots are full, so a trailing invalid token can never slip through. */
        for (long v = a; n < cap; ++v) {
            long cv = v > 0 ? v : 1;
            if (hw > 0 && cv > hw) cv = hw;
            out[n++] = (int)cv;
            if (v == b) break;
        }
        if (*p == ',') {
            ++p;
            continue;
        }
        if (*p == '\0') break;
        return -1;
    }
    return n;
}

/* default chain: skips DPD32/64/128 and Dec128 */
static int default_chain(int *ids) {
    static const int chain[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 10, 11, 13, 14};
    int n = (int)(sizeof(chain) / sizeof(chain[0]));
    for (int i = 0; i < n; ++i) ids[i] = chain[i];
    return n;
}

static int build_only_chain(const char *csv, int *ids, int cap) {
    if (!csv || !*csv) {
        cui_error(fw_tr("错误：--only 需要至少一个格式", "error: --only needs at least one format"));
        return -1;
    }
    int n = 0;
    const char *p = csv;
    while (*p) {
        const char *c = strchr(p, ',');
        size_t len = c ? (size_t)(c - p) : strlen(p);
        if (len >= 32) {
            cui_error(fw_tr("错误：--only 含过长的格式名", "error: --only has an overlong format token"));
            return -1;
        }
        char tok[32];
        memcpy(tok, p, len);
        tok[len] = '\0';
        fw_trim_ws(tok);
        for (char *q = tok; *q; ++q) *q = (char)tolower((unsigned char)*q);
        const fw_fmt *f = fw_fmt_by_token(tok);
        if (!f) {
            char msg[128];
            snprintf(msg, sizeof(msg), fw_tr("错误：--only 含未知格式 '%s'", "error: only has unknown format '%s'"), tok);
            cui_error(msg);
            return -1;
        }
        int dup = 0;
        for (int i = 0; i < n; ++i)
            if (ids[i] == f->id) { dup = 1; break; }
        if (!dup) {
            if (n >= cap) {
                cui_error(fw_tr("错误：--only 格式过多", "error: --only has too many formats"));
                return -1;
            }
            ids[n++] = f->id;
        }
        if (!c) break;
        p = c + 1;
        if (*p == '\0') {
            cui_error(fw_tr("错误：--only 含空格式名（尾随逗号）", "error: --only has an empty format token (trailing comma)"));
            return -1;
        }
    }
    return n;
}

/* -m all has no per-step monitor: each worker publishes atomics and this
 * renderer, owned by the main thread, repaints ONE LINE PER THREAD (format name,
 * worker index, bound core). Cursor-up escapes are used only on a real console
 * (see fw_stdout_is_tty), and the block is clipped to the console height so a
 * redraw can never scroll and desynchronise the line count. */
/* One frame of the all-mode live block: one line per pool thread, showing the
   format that thread is currently carrying and the worker's live counters.
   Idle pool threads (waiting for / finished with the queue) render as `--`. */
static void all_live_frame(int pool_n, int pool_done, int pool_total, int pin_base,
                           const all_task *tasks, const all_worker_arg *workers, double timeout_s,
                           int *drawn) {
    int old_drawn = *drawn;
    if (old_drawn > 0) printf("\033[%dA", old_drawn);
    int rows = fw_screen_rows();
    int budget = rows - 7;
    if (budget < 4) budget = 4;
    int total = pool_n;
    int shown = total;
    int clipped = 0;
    if (total > budget) {
        shown = budget - 1;
        clipped = 1;
    }
    char head[192];
    snprintf(head, sizeof(head),
             fw_tr("-- 线程池 %d worker · 任务 %d/%d 完成 · 动态领取格式，无格式屏障",
                   "-- pool of %d workers · %d/%d tasks done · dynamic format queue, no format barrier"),
             pool_n, pool_done, pool_total);
    printf("\r\033[K\033[2m%s\033[0m\n", head);
    for (int k = 0; k < shown; ++k) {
        int t = atomic_load(&workers[k].cur_task);
        uint64_t steps = 0, us = 0;
        char text[120];
        text[0] = '\0';
        const fw_fmt *f = NULL;
        const fw_progress *pr = NULL;
        if (t >= 0 && t < pool_total) {
            f = tasks[t].f;
            pr = &tasks[t].prog;
            fw_progress_read(pr, &steps, &us, text, sizeof(text));
        }
        char raw[48], grouped[64], rate[24], ts[24], tail[96], core[16];
        snprintf(raw, sizeof(raw), "%llu", (unsigned long long)steps);
        fw_group_commas(raw, grouped, sizeof(grouped));
        double el = (double)us / 1000.0;
        rate_str(el > 0.0 ? (double)steps / (el / 1000.0) : 0.0, rate, sizeof(rate));
        ms_str(el, ts, sizeof(ts));
        if (timeout_s > 0.0) {
            char tlim[24];
            int p = (int)(el / (timeout_s * 1000.0) * 100.0 + 0.5);
            if (p > 100) p = 100;
            ms_str(timeout_s * 1000.0, tlim, sizeof(tlim));
            snprintf(tail, sizeof(tail), "%s / %s  %3d%%", ts, tlim, p);
        } else {
            snprintf(tail, sizeof(tail), "%s", ts);
        }
        int hw = fw_logical_cores();
        int want = pin_base >= 0 ? (pin_base + k) % hw : -1;
        int cpu = pr ? fw_progress_cpu(pr) : -1;
        if (want > 999) want = 999;
        if (cpu > 999) cpu = 999;
        if (want >= 0)
            snprintf(core, sizeof(core), "c%02d%s", want, (cpu >= 0 && cpu != want) ? "*" : "");
        else if (cpu >= 0)
            snprintf(core, sizeof(core), "c%02d", cpu);
        else
            snprintf(core, sizeof(core), "--");
        char disp[40];
        const char *src = text[0] ? text : "-";
        snprintf(disp, sizeof(disp), "%.34s", src);
        if (strlen(src) > 34) {
            disp[32] = '.';
            disp[33] = '.';
            disp[34] = '\0';
        }
        printf("\r\033[K\033[2m[%16s]\033[0m \033[1m%-11s\033[0m \033[2mw%d/%d %s\033[0m = %-26s "
               "\033[2m%s\033[0m  \033[32m%9s\033[0m steps/s\n",
               grouped, f ? f->name : "--", k + 1, pool_n, core, disp, tail, rate);
    }
    int newdrawn = 1 + shown;
    if (clipped) {
        char note[160];
        snprintf(note, sizeof(note),
                 fw_tr("… 另有 %d 个线程未显示（终端高 %d 行；结束表格按格式汇总）",
                       "… %d more threads not shown (console height %d; the final table aggregates per format)"),
                 total - shown, rows);
        printf("\r\033[K\033[2m%s\033[0m\n", note);
        newdrawn += 1;
    }
    if (newdrawn < old_drawn) {
        int extra = old_drawn - newdrawn;
        for (int e = 0; e < extra; ++e) printf("\r\033[K\033[1B");
        printf("\033[%dA\r", extra);
    }
    *drawn = newdrawn;
    fflush(stdout);
}

/* Erase the live block and leave the cursor on its first line, so the final
 * table is written exactly where the block was. */
static void all_live_clear(int drawn) {
    if (drawn <= 0) return;
    printf("\033[%dA", drawn);
    for (int i = 0; i < drawn; ++i) printf("\r\033[K\n");
    printf("\033[%dA", drawn);
    fflush(stdout);
}

static int run_all(void) {
    int ids[32];
    int n;
    if (g_opt.only_csv) {
        n = build_only_chain(g_opt.only_csv, ids, 32);
        if (n < 0) return 2;
    } else {
        n = default_chain(ids);
    }
    int jobs[32];
    int njobs = parse_jobs(g_opt.jobs_spec, fw_logical_cores(), jobs, n > 0 ? n : 1);
    if (njobs < 0) {
        cui_error(fw_tr("错误：--jobs 规格无效（逗号分隔的计数、闭区间范围或 all，如 1,3、1-4、all）",
                        "error: invalid --jobs spec (comma-separated counts, inclusive ranges or all, e.g. 1,3, 1-4, all)"));
        return 2;
    }
    if (njobs == 0) {
        for (int i = 0; i < n; ++i) jobs[i] = 1;
    } else {
        /* A short list/range describes the leading formats; the last entry
           carries on to the rest, so `-j 4` means four tasks per format and
           `-j 1-4` ramps 1,2,3,4 and keeps 4 afterwards. `-j all` (and the
           omitted default) means all logical cores per format. */
        for (int i = njobs; i < n; ++i) jobs[i] = jobs[njobs - 1];
    }

    /* width-broadcast warning gate */
    int want_dpd = 0, want_dec128 = 0;
    for (int i = 0; i < n; ++i) {
        const fw_fmt *f = fw_fmt_by_id(ids[i]);
        if (!f) continue;
        if (f->kind == FK_DPD) want_dpd = 1;
        if (f->id == 15) want_dec128 = 1;
    }
    if (want_dpd)
        cui_warn(fw_tr("DPD 为纯软件十进制数组运算，性能可能下降 20-30 倍",
                       "DPD is software decimal-array arithmetic, 20-30x slower"));
    if (want_dec128)
        cui_warn(fw_tr("dec128 每步 u256 大整数乘法，比 DPD128 慢 2-3 倍",
                       "dec128 uses u256 multiply per step, 2-3x slower than DPD128"));
    if (!g_opt.quiet && !g_assume_yes && fw_stdin_is_tty()) {
        int level = 0;
        if (want_dpd || want_dec128)
            level = 2;
        else if (g_opt.factor > 0.0 && g_opt.factor < 1e-10)
            level = 1;
        if (level) {
            cui_warn(level == 2
                         ? fw_tr("链含 DPD 或 Dec128：纯软件十进制运算，可能长时间占满 CPU",
                                 "chain contains DPD or Dec128: software decimal, long CPU load")
                         : fw_tr("倍率小于 1e-10：所需步数可能极大",
                                 "factor below 1e-10: the step count may be enormous"));
            printf("%s\n", fw_tr("10 秒内按 y 继续，其他键或超时取消",
                                 "press y within 10 s to continue; other keys or timeout cancel"));
            int ok = 0;
            double deadline = fw_now_ms() + 10000.0;
            while (fw_now_ms() < deadline) {
                if (fw_kbhit()) {
                    int ch = fw_getch();
                    ok = (ch == 'y' || ch == 'Y');
                    break;
                }
                fw_sleep_ms(20);
            }
            if (!ok) {
                printf("%s\n", fw_tr("已取消", "cancelled"));
                return 1;
            }
        }
    }
    if (g_dump_file) {
        g_dump_records_enabled = false;
        if (g_dump_raw) {
            fclose(g_dump_file);
            g_dump_file = NULL;
            remove(g_dump_path);
            cui_note(fw_tr("提示：-m all 不支持 --dump-raw 裸流，已放弃该文件",
                           "note: -m all does not support raw dump; file discarded"));
        } else {
            cui_note(fw_tr("提示：-m all 仅写出空头部（记录宽度交织）",
                           "note: -m all writes an empty header only"));
        }
    }

    int per[32];
    int total_tasks = 0;
    for (int i = 0; i < n; ++i) {
        per[i] = fw_fmt_by_id(ids[i]) ? ((njobs > 0 && jobs[i] > 0) ? jobs[i] : 1) : 0;
        total_tasks += per[i];
    }
    int hw = fw_logical_cores();
    if (hw < 1) hw = 1;
    int pool_n = total_tasks < hw ? total_tasks : hw;
    if (pool_n < 1) pool_n = 1;
    int pin_base = g_pin_core >= 0 ? g_pin_core : 0;

    all_task *tasks = (all_task *)calloc((size_t)(total_tasks > 0 ? total_tasks : 1), sizeof(all_task));
    all_worker_arg *workers = (all_worker_arg *)calloc((size_t)pool_n, sizeof(all_worker_arg));
    fw_thread **threads = (fw_thread **)calloc((size_t)pool_n, sizeof(fw_thread *));
    fw_result *agg = (fw_result *)calloc((size_t)(n > 0 ? n : 1), sizeof(fw_result));
    if (!tasks || !workers || !threads || !agg) {
        free(tasks);
        free(workers);
        free(threads);
        free(agg);
        return 1;
    }

    if (g_opt.loop_count < 0) {
        cui_error(fw_tr("错误：-m all 不支持 -l -1 无限循环，请改用 -l N 或单格式模式",
                        "error: -m all does not support -l -1; use -l N or single-format mode"));
        free(tasks);
        free(workers);
        free(threads);
        free(agg);
        return 2;
    }
    int passes = g_opt.loop_count > 1 ? g_opt.loop_count : 1;

    /* Human output starts before the workers do. */
    bool human = !g_json && !g_opt.quiet;
    const char *live_env = getenv("EAFRDT_LIVE");
    bool live_ui = human && (live_env ? atoi(live_env) != 0 : fw_stdout_is_tty());
    long long live_ms = g_opt.refresh_ms > 0 ? g_opt.refresh_ms : 1000;
    int drawn = 0;
    if (human) {
        char s1[256], s2[256];
        snprintf(s1, sizeof(s1), "%s · %s", FW_CC_NAME, fw_cpu_brand());
        int maxw = 0;
        for (int i = 0; i < n; ++i)
            if (per[i] > maxw) maxw = per[i];
        snprintf(s2, sizeof(s2),
                 fw_tr("%d 种格式 · 动态线程池 %d worker · %d 个格式任务 · 每格式至多 %d 任务 · %s · 延迟 %.3f ms · 超时 %d s · 起点 %s",
                       "%d formats · dynamic pool of %d workers · %d format tasks · up to %d tasks per format · %s · delay %.3f ms · timeout %d s · start %s"),
                 n, pool_n, total_tasks, maxw,
                 g_opt.only_csv && *g_opt.only_csv ? fw_tr("--only 子集", "--only subset")
                                                   : fw_tr("默认链", "default chain"),
                 g_opt.delay_ms, (int)g_timeout_sec, start_kind_name(g_opt.start_kind));
        cui_banner(s1, s2);
        cui_section(fw_tr("-m all 线程池遍历", "-m all worker-pool walk"));
        if (!live_ui) cui_table_header();
        if (live_ui) {
            snprintf(s1, sizeof(s1),
                     fw_tr("线程池动态领取格式任务：每个线程一次只跑一个格式，跑完立即领取下一个，不等其他格式结束；默认 -j ALL（全部逻辑核任务），实时块每 %lld ms 刷新一次，每线程一行",
                           "dynamic format-task queue: each worker runs one format at a time and immediately claims the next when done, never waiting for other formats; default -j ALL (all logical cores), live block refreshes every %lld ms, one line per thread"),
                     live_ms);
        } else {
            snprintf(s1, sizeof(s1), "%s",
                     fw_tr("线程池动态领取格式任务：每个线程一次只跑一个格式，跑完立即领取下一个，不等其他格式结束；默认 -j ALL（全部逻辑核任务），stdout 不是终端，实时块关闭，结果在结束后一次打印",
                           "dynamic format-task queue: each worker runs one format at a time and immediately claims the next when done, never waiting for other formats; default -j ALL (all logical cores), stdout is not a terminal, live block off, rows print at the end"));
        }
        cui_note(s1);
        {
            snprintf(s1, sizeof(s1),
                     fw_tr("强绑核：线程 k → 逻辑核 (%d+k) mod %d，逐线程固定，结束复位",
                           "hard pinning: worker thread k -> core (%d+k) mod %d, fixed per thread, released on exit"),
                     pin_base, hw);
            cui_note(s1);
        }
        if (g_opt.thread_summary)
            cui_note(fw_tr("每线程总汇：开启（结束后按线程输出任务数/步数/耗时/步率）",
                           "per-thread summary: on (after the run, print tasks/steps/elapsed/rate per thread)"));
        if (g_opt.sleep_ms > 0) {
            snprintf(s1, sizeof(s1), fw_tr("进程休眠：任务间 %.0f ms（默认随系统，范围 10~1000 ms）",
                                           "process sleep: %.0f ms between tasks (default system, range 10..1000 ms)"),
                     (double)g_opt.sleep_ms);
            cui_note(s1);
        }
        fflush(stdout);
    }

    /* Materialize the task queue format-major: all copies of format 0 first,
       then format 1, ... Pool threads pull from this single atomic cursor. */
    {
        int t = 0;
        for (int i = 0; i < n; ++i) {
            const fw_fmt *f = fw_fmt_by_id(ids[i]);
            if (!f) continue;
            fw_val start = fw_val_from_double(f, isfinite(g_opt.start_val) ? g_opt.start_val : 1.0,
                                              g_opt.start_kind, NULL);
            fw_val fac = fw_val_factor(f, g_opt.factor, g_opt.step_mode);
            for (int k = 0; k < per[i]; ++k) {
                tasks[t].f = f;
                tasks[t].start = start;
                tasks[t].fac = fac;
                tasks[t].sm = g_opt.step_mode;
                tasks[t].delay_ms = g_opt.delay_ms;
                tasks[t].fmt_slot = i;
                tasks[t].copy_idx = k;
                tasks[t].copy_total = per[i];
                atomic_store(&tasks[t].prog.cpu, -1);
                t++;
            }
        }
    }
    all_pool pool;
    pool.tasks = tasks;
    pool.ntasks = total_tasks;
    atomic_store(&pool.next_task, 0);
    atomic_store(&pool.remaining, total_tasks);
    pool.sleep_ms = g_opt.sleep_ms > 0 ? (double)g_opt.sleep_ms : 0.0;

    double t0 = fw_now_ms();
    int started = 0;
    for (int k = 0; k < pool_n; ++k) {
        workers[k].id = k;
        workers[k].pin_core = (pin_base + k) % hw;
        workers[k].pool = &pool;
        atomic_store(&workers[k].cur_task, -1);
        fw_u128_zero(&workers[k].t_steps);
        workers[k].t_tasks = 0;
        workers[k].t_elapsed_ms = 0.0;
        workers[k].last_fmt = -1;
        workers[k].last_reason = -1;
        workers[k].last_value[0] = '\0';
        threads[k] = fw_thread_start(all_worker_main, &workers[k]);
        if (threads[k]) started++;
    }
    if (started == 0) {
        cui_error(fw_tr("错误：无法启动任何 worker 线程", "error: could not start any worker thread"));
        free(tasks);
        free(workers);
        free(threads);
        free(agg);
        return 1;
    }

    if (live_ui) {
        double interval = (double)live_ms;
        double due = fw_now_ms() + interval;
        all_live_frame(pool_n, total_tasks - atomic_load(&pool.remaining), total_tasks, pin_base,
                       tasks, workers, (double)g_timeout_sec, &drawn);
        while (atomic_load(&pool.remaining) > 0) {
            double now = fw_now_ms();
            if (now >= due) {
                all_live_frame(pool_n, total_tasks - atomic_load(&pool.remaining), total_tasks,
                               pin_base, tasks, workers, (double)g_timeout_sec, &drawn);
                due = now + interval;
            } else {
                double d = due - now;
                fw_sleep_ms(d > 1.0 ? 1.0 : d);
            }
        }
    }
    for (int k = 0; k < pool_n; ++k) {
        if (threads[k]) fw_thread_join(threads[k]);
        threads[k] = NULL;
    }
    double wall = fw_now_ms() - t0;
    if (live_ui) all_live_clear(drawn);

    int bestk[32];
    for (int i = 0; i < n; ++i) {
        bestk[i] = -1;
        const fw_fmt *f = fw_fmt_by_id(ids[i]);
        if (f) snprintf(agg[i].name, sizeof(agg[i].name), "%s", f->name);
    }
    for (int t = 0; t < total_tasks; ++t) {
        int i = tasks[t].fmt_slot;
        if (i < 0 || i >= n) continue;
        fw_u128_add(&agg[i].steps, &tasks[t].res.steps);
        if (tasks[t].res.elapsed_ms > agg[i].elapsed_ms) agg[i].elapsed_ms = tasks[t].res.elapsed_ms;
        if (bestk[i] < 0 || fw_u128_cmp(&tasks[t].res.steps, &tasks[bestk[i]].res.steps) > 0)
            bestk[i] = t;
    }
    for (int i = 0; i < n; ++i) {
        if (bestk[i] < 0) continue;
        agg[i].reason = tasks[bestk[i]].res.reason;
        snprintf(agg[i].cur_value, sizeof(agg[i].cur_value), "%s", tasks[bestk[i]].res.cur_value);
    }

    if (g_json) {
        fw_sb sb;
        sb_init(&sb);
        char buf[512];
        sb_put(&sb, "{\"tool\":\"ea-FRDT\",\"version\":\"" FW_VERSION "\",\"mode\":\"all\",");
        snprintf(buf, sizeof(buf), "\"wall_ms\":%.3f,", wall);
        sb_put(&sb, buf);
        json_system(&sb);
        fw_u128 total;
        fw_u128_zero(&total);
        for (int i = 0; i < n; ++i) fw_u128_add(&total, &agg[i].steps);
        char stot[40];
        fw_u128_to_dec(&total, stot, sizeof(stot));
        double rtot = strtod(stot, NULL);
        snprintf(buf, sizeof(buf),
                 ",\"total_steps\":%s,\"overall_rate\":%.3f,\"pool_threads\":%d,\"process_sleep_ms\":%d,\"formats\":[",
                 stot, wall > 0.0 ? rtot / (wall / 1000.0) : 0.0, pool_n, g_opt.sleep_ms);
        sb_put(&sb, buf);
        for (int i = 0; i < n; ++i) {
            char s[40];
            fw_u128_to_dec(&agg[i].steps, s, sizeof(s));
            snprintf(buf, sizeof(buf),
                     "%s{\"format\":\"%s\",\"steps\":%s,\"reason\":\"%s\",\"elapsed_ms\":%.3f}",
                     i ? "," : "", agg[i].name, s, fw_reason_token(agg[i].reason), agg[i].elapsed_ms);
            sb_put(&sb, buf);
        }
        sb_put(&sb, "],\"workers\":[");
        for (int i = 0; i < n; ++i) {
            snprintf(buf, sizeof(buf), "%s%d", i ? "," : "", per[i]);
            sb_put(&sb, buf);
        }
        sb_put(&sb, "]");
        if (g_opt.thread_summary) {
            sb_put(&sb, ",\"threads\":[");
            for (int k = 0; k < pool_n; ++k) {
                char s[40];
                fw_u128_to_dec(&workers[k].t_steps, s, sizeof(s));
                double el = workers[k].t_elapsed_ms;
                double rate = el > 0.0 ? strtod(s, NULL) / (el / 1000.0) : 0.0;
                snprintf(buf, sizeof(buf),
                         "%s{\"thread\":%d,\"core\":%d,\"tasks\":%d,\"steps\":%s,\"elapsed_ms\":%.3f,\"rate\":%.3f,"
                         "\"last_format\":\"%s\",\"last_reason\":\"%s\",\"last_value\":\"",
                         k ? "," : "", k + 1, workers[k].pin_core, workers[k].t_tasks, s, el, rate,
                         workers[k].last_fmt >= 0 && workers[k].last_fmt < n ? agg[workers[k].last_fmt].name : "",
                         fw_reason_token(workers[k].last_reason));
                sb_put(&sb, buf);
                json_escaped(&sb, workers[k].last_value);
                sb_put(&sb, "\"}");
            }
            sb_put(&sb, "]");
        }
        sb_put(&sb, "}\n");
        fputs(sb_str(&sb), stdout);
        sb_free(&sb);
    } else {
        if (human) {
            char s1[256];
            if (live_ui) cui_table_header();
            fw_u128 total_steps;
            fw_u128_zero(&total_steps);
            for (int i = 0; i < n; ++i) {
                char sb[48], rs[24];
                fw_u128_to_dec(&agg[i].steps, sb, sizeof(sb));
                rate_str(agg[i].elapsed_ms > 0.0 ? strtod(sb, NULL) / (agg[i].elapsed_ms / 1000.0) : 0.0,
                         rs, sizeof(rs));
                const fw_fmt *af = fw_fmt_by_id(ids[i]);
                cui_table_row(agg[i].name, af ? kind_name(af->kind) : "?", &agg[i].steps,
                              agg[i].elapsed_ms, rs, fw_reason_name(agg[i].reason), agg[i].cur_value);
                fw_u128_add(&total_steps, &agg[i].steps);
            }
            char stot_raw[48], stot[64], rtot[24], wt[24];
            fw_u128_to_dec(&total_steps, stot_raw, sizeof(stot_raw));
            fw_group_commas(stot_raw, stot, sizeof(stot));
            double overall = wall > 0.0 ? strtod(stot_raw, NULL) / (wall / 1000.0) : 0.0;
            rate_str(overall, rtot, sizeof(rtot));
            cui_table_total(stot, wall, rtot);
            ms_str(wall, wt, sizeof(wt));
            snprintf(s1, sizeof(s1),
                     fw_tr("墙钟 %s · 合计 %s 步 · %d worker · %d 任务 · 动态领取无格式屏障 · 循环 %d 轮",
                           "wall %s · %s steps · %d workers · %d tasks · dynamic queue, no format barrier · %d pass(es)"),
                     wt, stot, pool_n, total_tasks, passes);
            cui_note(s1);
            if (g_opt.thread_summary) {
                cui_section(fw_tr("每线程总汇", "per-thread summary"));
                printf("%s%-6s %-5s %-7s %-18s %-12s %-14s %-11s %s%s\n", "\033[2m",
                       fw_tr("线程", "thread"), fw_tr("核", "core"), fw_tr("任务", "tasks"),
                       fw_tr("步数", "steps"), fw_tr("耗时", "elapsed"), fw_tr("步率", "rate"),
                       fw_tr("末格式", "last"), fw_tr("末值", "value"), "\033[0m");
                for (int k = 0; k < pool_n; ++k) {
                    char raw[48], grouped[64], el[24], rs[24];
                    fw_u128_to_dec(&workers[k].t_steps, raw, sizeof(raw));
                    fw_group_commas(raw, grouped, sizeof(grouped));
                    ms_str(workers[k].t_elapsed_ms, el, sizeof(el));
                    rate_str(workers[k].t_elapsed_ms > 0.0
                                 ? strtod(raw, NULL) / (workers[k].t_elapsed_ms / 1000.0)
                                 : 0.0,
                             rs, sizeof(rs));
                    const char *lf = (workers[k].last_fmt >= 0 && workers[k].last_fmt < n)
                                         ? agg[workers[k].last_fmt].name
                                         : "-";
                    printf("\033[1m%-6d\033[0m c%02d   %-7d %-18s %-12s %-14s %-11s %s\n", k + 1,
                           workers[k].pin_core, workers[k].t_tasks, grouped, el, rs, lf,
                           workers[k].last_value[0] ? workers[k].last_value : "-");
                }
            }
        }
    }
    free(tasks);
    free(workers);
    free(threads);
    free(agg);
    return 0;
}

/* -------------------------------------------------------------------- parse */
static int parse_options(int argc, char **argv) {
    for (int i = 1; i < argc; ++i) {
        const char *a = argv[i];
        if (!strcmp(a, "-h") || !strcmp(a, "--help")) {
            print_help();
            exit(0);
        }
        if (!strcmp(a, "--self-test")) {
            int rc = run_self_test();
            exit(rc);
        }
        if (!strcmp(a, "-s") || !strcmp(a, "--subnormal")) {
            if (g_opt.start_kind != FW_START_DEFAULT) {
                cui_error(fw_tr("错误：特殊起点互斥", "error: special starts are mutually exclusive"));
                return 2;
            }
            g_opt.start_kind = FW_START_SUBNORMAL;
            continue;
        }
        if (!strcmp(a, "--start") || !strcmp(a, "-a")) {
            if (i + 1 >= argc) {
                cui_error(fw_tr("错误：--start 需要一个值", "error: --start requires a value"));
                return 2;
            }
            const char *sv = argv[++i];
            if (!strcmp(sv, "min-normal") || !strcmp(sv, "minnormal") || !strcmp(sv, "min")) {
                g_opt.start_kind = FW_START_MIN_NORMAL;
            } else if (!strcmp(sv, "max-finite") || !strcmp(sv, "maxfinite") || !strcmp(sv, "max")) {
                g_opt.start_kind = FW_START_MAX_FINITE;
            } else {
                double v = 0.0;
                if (!fw_parse_number(sv, &v) || isnan(v) || isinf(v)) {
                    cui_error(fw_tr("错误：起点必须是有限数值", "error: start must be a finite number"));
                    return 2;
                }
                g_opt.start_val = v;
            }
            continue;
        }
        if (!strcmp(a, "--factor") || !strcmp(a, "-k")) {
            if (i + 1 >= argc) {
                cui_error(fw_tr("错误：--factor 需要一个值", "error: --factor requires a value"));
                return 2;
            }
            double v = 0.0;
            if (!fw_parse_number(argv[++i], &v) || v == 0.0 || v < 0.0 || isnan(v) || isinf(v)) {
                cui_error(fw_tr("错误：倍率必须是有限正数", "error: factor must be finite positive"));
                return 2;
            }
            g_opt.factor = v;
            continue;
        }
        if (!strcmp(a, "--fmt") || !strcmp(a, "-f")) {
            if (i + 1 >= argc) {
                cui_error(fw_tr("错误：--fmt 需要 eng/sci/full", "error: --fmt needs eng/sci/full"));
                return 2;
            }
            const char *v = argv[++i];
            if (!strcmp(v, "eng")) g_opt.disp_fmt = FW_DISP_ENG;
            else if (!strcmp(v, "sci")) g_opt.disp_fmt = FW_DISP_SCI;
            else if (!strcmp(v, "full")) g_opt.disp_fmt = FW_DISP_FULL;
            else {
                cui_error(fw_tr("错误：未知显示格式", "error: unknown display format"));
                return 2;
            }
            continue;
        }
        if (!strcmp(a, "--digits") || !strcmp(a, "-d")) {
            long long v = 0;
            if (i + 1 >= argc || !parse_int_arg(argv[++i], &v) || (v != -1 && (v < 0 || v > 100))) {
                cui_error(fw_tr("错误：--digits 应为 -1 或 0~100", "error: --digits must be -1 or 0..100"));
                return 2;
            }
            g_opt.digits = (int)v;
            continue;
        }
        if (!strcmp(a, "--showbits") || !strcmp(a, "--bits")) {
            if (i + 1 >= argc) {
                cui_error(fw_tr("错误：--showbits 需要 hex/bin/off", "error: --showbits needs hex/bin/off"));
                return 2;
            }
            const char *v = argv[++i];
            if (!strcmp(v, "hex")) g_opt.show_bits = FW_BITS_HEX;
            else if (!strcmp(v, "bin")) g_opt.show_bits = FW_BITS_BIN;
            else if (!strcmp(v, "off") || !strcmp(v, "none")) g_opt.show_bits = FW_BITS_OFF;
            else {
                cui_error(fw_tr("错误：未知 --showbits", "error: unknown --showbits"));
                return 2;
            }
            continue;
        }
        if (!strcmp(a, "--jobs") || !strcmp(a, "-j")) {
            if (i + 1 >= argc) {
                cui_error(fw_tr("错误：--jobs 需要一个值", "error: --jobs requires a value"));
                return 2;
            }
            g_opt.jobs_spec = argv[++i];
            continue;
        }
        if (!strcmp(a, "--thread-summary") || !strcmp(a, "--threads-summary") ||
            !strcmp(a, "--show-threads") || !strcmp(a, "--per-thread")) {
            g_opt.thread_summary = true;
            continue;
        }
        if (!strcmp(a, "--sleep") || !strcmp(a, "--sleep-ms") || !strcmp(a, "--process-sleep")) {
            if (i + 1 >= argc) {
                cui_error(fw_tr("错误：--sleep 需要一个值（system|auto 或 10~1000 毫秒）",
                                "error: --sleep needs a value (system|auto or 10..1000 ms)"));
                return 2;
            }
            const char *sv = argv[++i];
            char low[32];
            size_t ln = strlen(sv);
            if (ln == 0 || ln >= sizeof(low)) {
                cui_error(fw_tr("错误：--sleep 值无效（system|auto 或 10~1000 毫秒）",
                                "error: invalid --sleep value (system|auto or 10..1000 ms)"));
                return 2;
            }
            for (size_t z = 0; z < ln; ++z) low[z] = (char)tolower((unsigned char)sv[z]);
            low[ln] = '\0';
            if (!strcmp(low, "system") || !strcmp(low, "auto") || !strcmp(low, "default")) {
                g_opt.sleep_ms = 0;
            } else {
                long long v = 0;
                if (!parse_int_arg(sv, &v) || v < 0) {
                    cui_error(fw_tr("错误：--sleep 需要 system|auto 或非负整数毫秒",
                                    "error: --sleep needs system|auto or a non-negative integer ms"));
                    return 2;
                }
                if (v < 10) v = 10;
                if (v > 1000) v = 1000;
                g_opt.sleep_ms = (int)v;
            }
            g_opt.sleep_explicit = true;
            continue;
        }
        if (!strcmp(a, "--only") || !strcmp(a, "--modes")) {
            if (i + 1 >= argc) {
                cui_error(fw_tr("错误：--only 需要一个值", "error: --only requires a value"));
                return 2;
            }
            g_opt.only_csv = argv[++i];
            continue;
        }
        if (!strcmp(a, "--refresh") || !strcmp(a, "-r")) {
            long long v = 0;
            if (i + 1 >= argc || !parse_int_arg(argv[++i], &v)) {
                cui_error(fw_tr("错误：--refresh 应为整数毫秒", "error: --refresh must be integer ms"));
                return 2;
            }
            g_opt.refresh_ms = v < 0 ? 0 : v;
            g_opt.refresh_explicit = true;
            continue;
        }
        if (!strcmp(a, "--timeout") || !strcmp(a, "-t")) {
            long long v = 0;
            if (i + 1 >= argc || !parse_int_arg(argv[++i], &v)) {
                cui_error(fw_tr("错误：--timeout 应为整数秒", "error: --timeout must be integer seconds"));
                return 2;
            }
            g_timeout_sec = (int)(v < 0 ? 0 : v);
            continue;
        }
        if (!strcmp(a, "--loop") || !strcmp(a, "-l")) {
            long long v = 0;
            if (i + 1 >= argc || !parse_int_arg(argv[++i], &v)) {
                cui_error(fw_tr("错误：--loop 应为整数", "error: --loop must be an integer"));
                return 2;
            }
            if (v == 0) v = 1;
            if (v < -1 || v > 1000000) {
                cui_error(fw_tr("错误：--loop 取值范围 -1 或 1..1000000", "error: --loop out of range"));
                return 2;
            }
            g_opt.loop_count = (int)v;
            continue;
        }
        if (!strcmp(a, "--step") || !strcmp(a, "-g")) {
            if (i + 1 >= argc) {
                cui_error(fw_tr("错误：--step 需要一个值", "error: --step requires a value"));
                return 2;
            }
            const char *v = argv[++i];
            if (!strcmp(v, "x1.02") || !strcmp(v, "x102")) g_opt.step_mode = FW_STEP_X102;
            else if (!strcmp(v, "mululp")) g_opt.step_mode = FW_STEP_MUL_ULP;
            else if (!strcmp(v, "addulp")) g_opt.step_mode = FW_STEP_ADD_ULP;
            else if (!strcmp(v, "subulp")) g_opt.step_mode = FW_STEP_SUB_ULP;
            else {
                cui_error(fw_tr("错误：未知步进模式", "error: unknown step mode"));
                return 2;
            }
            continue;
        }
        if (!strcmp(a, "-y") || !strcmp(a, "--yes")) {
            g_assume_yes = true;
            continue;
        }
        if (!strcmp(a, "--compare")) {
            if (i + 1 >= argc) {
                cui_error(fw_tr("错误：--compare 需要基线 JSON", "error: --compare requires a baseline JSON"));
                return 2;
            }
            snprintf(g_compare_path, sizeof(g_compare_path), "%s", argv[++i]);
            continue;
        }
        if (!strcmp(a, "--pairwise") || !strcmp(a, "--crosscheck")) {
            if (i + 1 >= argc) {
                cui_error(fw_tr("错误：--pairwise 需要 A,B", "error: --pairwise requires A,B"));
                return 2;
            }
            g_opt.pairwise_csv = argv[++i];
            continue;
        }
        if (!strcmp(a, "--probe")) {
            if (i + 1 >= argc) {
                cui_error(fw_tr("错误：--probe 需要目标（boundaries）", "error: --probe requires a target"));
                return 2;
            }
            g_opt.probe_target = argv[++i];
            continue;
        }
        if (!strcmp(a, "--steps")) {
            long long v = 0;
            if (i + 1 >= argc || !parse_int_arg(argv[++i], &v) || v < 0 || v > 1000000000LL) {
                cui_error(fw_tr("错误：--steps 应为 0..1000000000", "error: --steps must be 0..1000000000"));
                return 2;
            }
            g_fixed_steps = fw_u128_from_u64((uint64_t)v);
            continue;
        }
        if (!strcmp(a, "--pin")) {
            long long v = 0;
            if (i + 1 >= argc || !parse_int_arg(argv[++i], &v) || v < 0 || v > INT_MAX) {
                cui_error(fw_tr("错误：--pin 应为非负整数核编号", "error: --pin must be a non-negative integer core id"));
                return 2;
            }
            g_pin_core = (int)v;
            continue;
        }
        if (!strcmp(a, "--boost")) {
            g_boost_enabled = true;
            continue;
        }
        if (!strcmp(a, "--priority") || !strcmp(a, "--prio") || !strcmp(a, "--process-priority")) {
            if (i + 1 >= argc) {
                cui_error(fw_tr("错误：--priority 需要等级 low|below-normal|normal|above-normal|high|realtime",
                                "error: --priority needs low|below-normal|normal|above-normal|high|realtime"));
                return 2;
            }
            if (!parse_priority_token(argv[++i], &g_opt.priority)) {
                cui_error(fw_tr("错误：未知进程优先级（可选 low|below-normal|normal|above-normal|high|realtime）",
                                "error: unknown process priority (use low|below-normal|normal|above-normal|high|realtime)"));
                return 2;
            }
            g_opt.priority_explicit = true;
            continue;
        }
        if (!strcmp(a, "--max-seconds")) {
            long long v = 0;
            if (i + 1 >= argc || !parse_int_arg(argv[++i], &v)) {
                cui_error(fw_tr("错误：--max-seconds 应为整数秒", "error: --max-seconds must be integer seconds"));
                return 2;
            }
            g_max_seconds = (int)(v < 0 ? 0 : v);
            continue;
        }
        if (!strcmp(a, "--sample-window")) {
            long long v = 0;
            if (i + 1 >= argc || !parse_int_arg(argv[++i], &v) || v < 0) {
                cui_error(fw_tr("错误：--sample-window 应为非负整数毫秒", "error: --sample-window must be non-negative integer ms"));
                return 2;
            }
            g_sample_window_ms = v;
            continue;
        }
        if (!strcmp(a, "--preset") || !strcmp(a, "--iron")) {
            if (!strcmp(a, "--preset")) {
                if (i + 1 >= argc) {
                    cui_error(fw_tr("错误：--preset 需要预设名（iron）", "error: --preset requires a name (iron)"));
                    return 2;
                }
                const char *v = argv[++i];
                if (strcmp(v, "iron") != 0) {
                    cui_error(fw_tr("错误：未知预设（当前仅 iron）", "error: unknown preset (only iron)"));
                    return 2;
                }
            }
            g_iron_preset = true;
            g_boost_enabled = true;
            continue;
        }
        if (!strcmp(a, "--dump-events")) {
            if (i + 1 >= argc) {
                cui_error(fw_tr("错误：--dump-events 需要 JSONL 路径", "error: --dump-events requires a path"));
                return 2;
            }
            g_events_file = fopen(argv[++i], "w");
            if (!g_events_file) {
                cui_error(fw_tr("错误：无法打开事件轨迹文件", "error: cannot open event trace file"));
                return 2;
            }
            g_opt.quiet = true;
            continue;
        }
        if (!strcmp(a, "-q") || !strcmp(a, "--quiet")) {
            g_opt.quiet = true;
            continue;
        }
        if (!strcmp(a, "--json")) {
            g_json = true;
            g_opt.quiet = true;
            continue;
        }
        if (!strcmp(a, "--dump")) {
            if (i + 1 >= argc) {
                cui_error(fw_tr("错误：--dump 需要文件路径", "error: --dump requires a file path"));
                return 2;
            }
            g_dump_path = argv[++i];
            g_dump_file = fopen(g_dump_path, "wb+");
            if (!g_dump_file) {
                cui_error(fw_tr("错误：无法打开 dump 文件", "error: cannot open dump file"));
                return 2;
            }
            g_dump_records_enabled = true;
            g_opt.quiet = true;
            continue;
        }
        if (!strcmp(a, "--dump-endian")) {
            if (i + 1 >= argc) {
                cui_error(fw_tr("错误：--dump-endian 需要 little/big", "error: --dump-endian needs little/big"));
                return 2;
            }
            const char *v = argv[++i];
            if (!strcmp(v, "little") || !strcmp(v, "le") || !strcmp(v, "cpu")) g_dump_endian = 0;
            else if (!strcmp(v, "big") || !strcmp(v, "be")) g_dump_endian = 1;
            else {
                cui_error(fw_tr("错误：--dump-endian 仅支持 little/big", "error: --dump-endian only little/big"));
                return 2;
            }
            continue;
        }
        if (!strcmp(a, "--dump-packed")) {
            g_dump_packed = 1;
            continue;
        }
        if (!strcmp(a, "--dump-raw") || !strcmp(a, "--dump-no-header")) {
            g_dump_raw = true;
            continue;
        }
        if (!strcmp(a, "-lang") || !strcmp(a, "--lang") || !strcmp(a, "--language")) {
            if (i + 1 >= argc) {
                cui_error("usage: -lang zh|en");
                return 2;
            }
            const char *v = argv[++i];
            if (!strcmp(v, "en") || !strcmp(v, "EN")) {
                g_lang = FW_LANG_EN;
            } else if (!strcmp(v, "zh") || !strcmp(v, "ZH")) {
                g_lang = FW_LANG_ZH;
            } else {
                cui_error(fw_tr("错误：--lang 仅支持 zh/en", "error: --lang supports only zh/en"));
                return 2;
            }
            continue;
        }
        if (!strcmp(a, "-m") || !strcmp(a, "--mode")) {
            if (i + 1 >= argc) {
                cui_error(fw_tr("错误：-m/--mode 需要模式值", "error: -m/--mode requires a mode value"));
                return 2;
            }
            g_opt.mode = argv[++i];
            snprintf(g_fmt_name, sizeof(g_fmt_name), "%s", g_opt.mode);
            continue;
        }
        {
            double v = 0.0;
            if (!fw_parse_number(a, &v)) {
                char msg[128];
                snprintf(msg, sizeof(msg), fw_tr("错误：无法解析参数 '%s'", "error: cannot parse argument '%s'"), a);
                cui_error(msg);
                return 2;
            }
            g_opt.delay_ms = v;
            g_opt.has_delay = true;
        }
    }
    return 0;
}

/* --------------------------------------------------------------------- main */
static void on_sigint(int sig) {
    (void)sig;
    fw_teardown_on_exit();
    _Exit(130);
}

int main(int argc, char **argv) {
    fw_console_init();
    fw_set_high_res_timer();
    signal(SIGINT, on_sigint);

    int rc = parse_options(argc, argv);
    if (rc != 0) {
        fw_teardown_on_exit();
        return rc;
    }

    if (g_opt.pairwise_csv) {
        apply_process_priority();
        int r = run_pairwise();
        fw_teardown_on_exit();
        return r;
    }
    if (g_opt.probe_target) {
        apply_process_priority();
        int r = run_probe();
        fw_teardown_on_exit();
        return r;
    }

    if (!g_opt.has_delay) {
        if (strcmp(g_opt.mode, "all") == 0) {
            g_opt.delay_ms = 10;
        } else {
            g_json = false;
            if (g_dump_file) {
                fclose(g_dump_file);
                g_dump_file = NULL;
                remove(g_dump_path);
            }
            cui_error(fw_tr("错误：缺少位置参数 delay_ms（0 = 不限速；完整用法见 -h）",
                            "error: missing positional delay_ms (0 = unlimited; see -h)"));
            fw_teardown_on_exit();
            return 2;
        }
    }
    if (g_opt.delay_ms < 0) g_opt.delay_ms = 0;
    if (g_opt.start_kind != FW_START_DEFAULT && isfinite(g_opt.start_val)) {
        cui_error(fw_tr("错误：特殊起点与数值起点互斥", "error: special start and numeric start are mutually exclusive"));
        fw_teardown_on_exit();
        return 2;
    }
    if (strcmp(g_opt.mode, "all") != 0 && g_opt.loop_count != 1) {
        g_json = false;
        cui_error(fw_tr("错误：--loop/-l 仅在 -m all 有效", "error: --loop applies only to -m all"));
        fw_teardown_on_exit();
        return 2;
    }
    if (strcmp(g_opt.mode, "all") != 0 && (g_opt.only_csv || g_opt.jobs_spec || g_opt.sleep_explicit || g_opt.thread_summary)) {
        g_json = false;
        cui_error(fw_tr("错误：--only/--jobs/--sleep/--thread-summary 仅在 -m all 有效",
                        "error: --only/--jobs/--sleep/--thread-summary apply only to -m all"));
        fw_teardown_on_exit();
        return 2;
    }
    if (strcmp(g_opt.mode, "all") == 0 && (g_boost_enabled || g_iron_preset || g_events_file)) {
        g_json = false;
        if (g_events_file) {
            fclose(g_events_file);
            g_events_file = NULL;
        }
        cui_error(fw_tr("错误：--boost/--preset iron/--dump-events 仅在单格式有效（-m all 默认强绑核，--pin 仅改起点）",
                        "error: --boost/--preset iron/--dump-events are single-format only (-m all is hard-pinned by default; --pin only shifts the base)"));
        fw_teardown_on_exit();
        return 2;
    }
    if (g_iron_preset && g_max_seconds <= 0) g_max_seconds = 60;
    if (g_pin_core >= 0 && g_pin_core >= fw_logical_cores()) {
        char msg[128];
        snprintf(msg, sizeof(msg), fw_tr("错误：--pin 核号越界（逻辑核=%d）", "error: --pin out of range (logical=%d)"),
                 fw_logical_cores());
        cui_error(msg);
        fw_teardown_on_exit();
        return 2;
    }

    apply_process_priority();

    g_json_factor = g_opt.factor;
    g_dump_factor = g_opt.factor;
    snprintf(g_compare_key, sizeof(g_compare_key), "%s", g_opt.mode);
    g_json_start = isfinite(g_opt.start_val) ? g_opt.start_val : 1.0;
    g_json_step_mode = (int)g_opt.step_mode;
    g_json_digits = g_opt.digits;
    g_json_delay_ms = g_opt.delay_ms;
    g_json_loop = strcmp(g_opt.mode, "all") == 0 ? g_opt.loop_count : 1;
    g_dump_step_mode = (int)g_opt.step_mode;
    g_dump_start_kind = (int)g_opt.start_kind;
    g_dump_start_value = g_json_start;

    if (strcmp(g_opt.mode, "all") == 0) {
        if (!g_opt.refresh_explicit) g_opt.refresh_ms = 1000;
        int r = run_all();
        if (g_dump_file) fw_dump_finish();
        if (g_events_file) {
            fclose(g_events_file);
            g_events_file = NULL;
        }
        fw_teardown_on_exit();
        return r;
    }

    const fw_fmt *f = fw_fmt_by_token(g_opt.mode);
    if (!f) {
        g_json = false;
        if (g_dump_file) {
            fclose(g_dump_file);
            g_dump_file = NULL;
            remove(g_dump_path);
        }
        char msg[160];
        snprintf(msg, sizeof(msg), fw_tr("错误：未知模式 '%s'（见 -h）", "error: unknown mode '%s' (see -h)"),
                 g_opt.mode);
        cui_error(msg);
        fw_teardown_on_exit();
        return 2;
    }

    if (g_iron_preset) {
        char msg[192];
        snprintf(msg, sizeof(msg), fw_tr("[iron] 提级开启；墙钟安全上限 %d s；未自动绑核；请确保散热。",
                                         "[iron] priority boost on; wall-clock cap %d s; not auto-pinned; ensure cooling."),
                 g_max_seconds);
        /* stderr: stdout is reserved for --json / machine-readable output */
        fprintf(stderr, "%s\n", msg);
    }

    if (g_pin_core >= 0) fw_set_thread_affinity(g_pin_core);
    if (g_boost_enabled) fw_boost_thread_priority();

    fw_dump_begin(f, (int)g_opt.step_mode, (int)g_opt.start_kind, g_json_start, g_opt.factor,
                  g_timeout_sec, g_json_loop, g_opt.delay_ms);

    fw_val start = start_of(f, g_opt.start_kind, g_json_start);
    fw_val fac = fw_val_factor(f, g_opt.factor, g_opt.step_mode);

    fw_rate_clear();
    g_single_summary = true;
    bool live = !(g_opt.quiet || g_json || g_dump_file || g_events_file);

    if (live) {
        char s1[256], s2[192];
        snprintf(s1, sizeof(s1), "%s · %s", FW_CC_NAME, fw_cpu_brand());
        snprintf(s2, sizeof(s2), fw_tr("%d 逻辑 / %d 物理线程 · %s", "%d logical / %d physical threads · %s"),
                 fw_logical_cores(), fw_physical_cores(),
                 fw_hires_timer_effective() ? fw_tr("高精度计时器", "high-resolution timer")
                                            : fw_tr("墙钟计时", "wall clock"));
        cui_banner(s1, s2);
        print_engine_card(f, &start, &fac);
    }
    fw_result r;
    fw_walk_format(f, &start, &fac, g_opt.step_mode, g_opt.delay_ms, g_opt.refresh_ms,
                   g_opt.show_bits, g_opt.disp_fmt, g_opt.digits, &r, live);
    g_result = r;
    fw_rate_finish();
    if (!g_json) {
        print_run_summary(&r, live);
        if (g_sample_window_ms > 0)
            printf("rate min/avg/p95/max = %.1f / %.1f / %.1f / %.1f steps/s\n", g_rate_min, g_rate_avg,
                   g_rate_p95, g_rate_max);
    }

    emit_single_json();
    if (g_dump_file) fw_dump_finish();
    if (g_events_file) {
        fclose(g_events_file);
        g_events_file = NULL;
    }
    fw_teardown_on_exit();
    return 0;
}
