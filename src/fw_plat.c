/* fw_plat.c — Windows-first platform layer (POSIX fallback kept for GCC builds). */
#if !defined(_WIN32) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE /* sched_getcpu, pthread_setaffinity_np, CPU_SET */
#endif
#include "fw_plat.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#include <conio.h>
#include <io.h>
#include <intrin.h>
#include <mmsystem.h>
#include <process.h>
#else
#include <cpuid.h>
#include <errno.h>
#include <pthread.h>
#include <sched.h>
#include <sys/ioctl.h>
#include <sys/resource.h>
#include <sys/select.h>
#include <time.h>
#include <unistd.h>
#endif

static bool g_hires = false;
static int g_logical = 0;
static int g_physical = 0;

double fw_now_ms(void) {
#ifdef _WIN32
    static LARGE_INTEGER freq;
    static bool init = false;
    LARGE_INTEGER c;
    if (!init) {
        QueryPerformanceFrequency(&freq);
        init = true;
    }
    QueryPerformanceCounter(&c);
    return (double)c.QuadPart * 1000.0 / (double)freq.QuadPart;
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec / 1e6;
#endif
}

/* Low-latency sleep: the plain OS call overshoots badly (Windows Sleep(1)
 * measured 1.43 ms, Sleep(2) 2.47 ms; POSIX nanosleep follows the 1-4 ms tick).
 * Both paths wait on an absolute deadline: an adaptive wait for the bulk and a
 * short pause-spin for the last fraction of a millisecond. */
#ifdef _WIN32
static _Thread_local HANDLE t_wait_timer = NULL;
static _Thread_local bool t_wait_timer_tried = false;
static bool g_wait_hi = false;    /* a high-resolution waitable timer was created */
static bool g_wait_plain = false; /* only a plain waitable timer was available */

/* A per-thread waitable timer, ideally the Win10 1803+ high-resolution one. */
static HANDLE sleep_timer(void) {
    if (!t_wait_timer_tried) {
        t_wait_timer_tried = true;
        t_wait_timer =
            CreateWaitableTimerExW(NULL, NULL, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
        if (t_wait_timer) {
            g_wait_hi = true;
        } else {
            t_wait_timer = CreateWaitableTimerW(NULL, FALSE, NULL);
            if (t_wait_timer) g_wait_plain = true;
        }
    }
    return t_wait_timer;
}
#endif

void fw_sleep_ms(double ms) {
    if (ms <= 0.0) return;
    const double deadline = fw_now_ms() + ms;
    /* Below ~1.2 ms no OS timer lands near the deadline, so those delays are spun
       outright; longer ones wait until roughly 1 ms out and spin the rest, which
       keeps the CPU burn bounded while staying inside the timer's 1 ms quantum. */
    const bool spin_only = ms < 1.2;
    for (;;) {
        double left = deadline - fw_now_ms();
        if (left <= 0.0) return;
#ifdef _WIN32
        if (!spin_only && left > 1.0) {
            HANDLE h = sleep_timer();
            LARGE_INTEGER due;
            due.QuadPart = -(LONGLONG)((left - 0.9) * 10000.0); /* relative, 100 ns */
            if (h && due.QuadPart < -1 && SetWaitableTimer(h, &due, 0, NULL, NULL, FALSE))
                WaitForSingleObject(h, INFINITE);
            else
                Sleep((DWORD)(left - 1.0));
        } else {
            YieldProcessor();
        }
#else
        if (!spin_only && left > 0.35) {
            struct timespec now_ts, abs_ts;
            clock_gettime(CLOCK_MONOTONIC, &now_ts);
            double target = (double)now_ts.tv_sec * 1e3 + (double)now_ts.tv_nsec / 1e6 + (left - 0.25);
            abs_ts.tv_sec = (time_t)(target / 1000.0);
            abs_ts.tv_nsec = (long)((target - (double)abs_ts.tv_sec * 1000.0) * 1e6);
            if (abs_ts.tv_nsec < 0) abs_ts.tv_nsec = 0;
            clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &abs_ts, NULL);
        } else {
#if defined(__x86_64__) || defined(__i386__)
            __asm__ __volatile__("pause");
#elif defined(__aarch64__)
            __asm__ __volatile__("yield");
#endif
        }
#endif
    }
}

const char *fw_sleep_engine(void) {
#ifdef _WIN32
    if (g_wait_hi) return "WaitableTimer(hi-res)+spin";
    if (g_wait_plain) return "WaitableTimer+spin";
    return g_hires ? "Sleep(1ms)+spin" : "Sleep(15.6ms)+spin";
#else
    return "clock_nanosleep(ABS)+spin";
#endif
}

void fw_set_high_res_timer(void) {
#ifdef _WIN32
    if (timeBeginPeriod(1) == TIMERR_NOERROR) g_hires = true;
    (void)sleep_timer(); /* probe once so the banner reports the real wait engine */
#endif
}

void fw_reset_high_res_timer(void) {
#ifdef _WIN32
    if (g_hires) {
        timeEndPeriod(1);
        g_hires = false;
    }
#endif
}

bool fw_hires_timer_effective(void) { return g_hires; }

int fw_logical_cores(void) {
    if (g_logical > 0) return g_logical;
#ifdef _WIN32
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    g_logical = (int)si.dwNumberOfProcessors;
    g_physical = g_logical;
    DWORD len = 0;
    GetLogicalProcessorInformation(NULL, &len);
    if (len) {
        SYSTEM_LOGICAL_PROCESSOR_INFORMATION *buf = (SYSTEM_LOGICAL_PROCESSOR_INFORMATION *)malloc(len);
        if (buf && GetLogicalProcessorInformation(buf, &len)) {
            int cores = 0;
            DWORD n = len / (DWORD)sizeof(*buf);
            for (DWORD i = 0; i < n; ++i)
                if (buf[i].Relationship == RelationProcessorCore) ++cores;
            if (cores > 0) g_physical = cores;
        }
        free(buf);
    }
#else
    long n = sysconf(_SC_NPROCESSORS_ONLN);
    g_logical = n > 0 ? (int)n : 1;
    g_physical = g_logical;
#endif
    return g_logical;
}

int fw_physical_cores(void) {
    if (g_physical <= 0) fw_logical_cores();
    return g_physical > 0 ? g_physical : fw_logical_cores();
}

/* Visible rows of the console window; the live block is sized against this so a
 * redraw never scrolls (a scrolled block breaks the cursor-up arithmetic). */
int fw_screen_rows(void) {
#ifdef _WIN32
    CONSOLE_SCREEN_BUFFER_INFO csbi;
    if (GetConsoleScreenBufferInfo(GetStdHandle(STD_OUTPUT_HANDLE), &csbi))
        return (int)(csbi.srWindow.Bottom - csbi.srWindow.Top + 1);
    return 25;
#else
    struct winsize ws;
    if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) == 0 && ws.ws_row > 0) return (int)ws.ws_row;
    return 24;
#endif
}

/* The logical CPU this thread is running on right now; -1 when unknown. The live
 * block prints it, so a pin that did not take is visible instead of assumed. */
int fw_current_cpu(void) {
#ifdef _WIN32
    return (int)GetCurrentProcessorNumber();
#else
#if defined(__linux__)
    int c = sched_getcpu();
    return c >= 0 ? c : -1;
#else
    return -1;
#endif
#endif
}

static char g_brand[128] = {0};
const char *fw_cpu_brand(void) {
    if (g_brand[0]) return g_brand;
#if defined(_WIN32) && (defined(__x86_64__) || defined(_M_X64))
    int regs[4] = {0};
    __cpuid(regs, 0x80000000);
    unsigned maxid = (unsigned)regs[0];
    if (maxid >= 0x80000004) {
        for (unsigned i = 0; i < 3; ++i) {
            __cpuid(regs, (int)(0x80000002u + i));
            memcpy(g_brand + i * 16, regs, 16);
        }
        g_brand[48] = '\0';
    }
#elif !defined(_WIN32)
    unsigned int eax = 0, ebx = 0, ecx = 0, edx = 0;
    if (__get_cpuid_max(0x80000000, NULL) >= 0x80000004) {
        for (unsigned i = 0; i < 3; ++i) {
            __get_cpuid(0x80000002u + i, &eax, &ebx, &ecx, &edx);
            memcpy(g_brand + i * 16, &eax, 4);
            memcpy(g_brand + i * 16 + 4, &ebx, 4);
            memcpy(g_brand + i * 16 + 8, &ecx, 4);
            memcpy(g_brand + i * 16 + 12, &edx, 4);
        }
        g_brand[48] = '\0';
    }
#endif
    if (!g_brand[0]) snprintf(g_brand, sizeof(g_brand), "%s", "unknown CPU");
    const char *p = g_brand;
    while (*p == ' ') ++p;
    if (p != g_brand) memmove(g_brand, p, strlen(p) + 1);
    return g_brand;
}

bool fw_affinity_available(void) {
#ifdef _WIN32
    return true;
#else
    /* Linux honours pthread_setaffinity_np; containers/VM guests may refuse it,
       which the caller treats as "could not pin", not as an error. */
    return sysconf(_SC_NPROCESSORS_ONLN) > 0;
#endif
}

bool fw_set_thread_affinity(int core) {
#ifdef _WIN32
    if (core < 0) return false;
    return SetThreadAffinityMask(GetCurrentThread(), (DWORD_PTR)1 << (core & 63)) != 0;
#else
    if (core < 0) return false;
    long n = sysconf(_SC_NPROCESSORS_ONLN);
    if (n > 0 && core >= (int)n) return false;
    cpu_set_t cs;
    CPU_ZERO(&cs);
    CPU_SET(core, &cs);
    /* Best effort: EINVAL/EPERM happens inside containers and restricted VMs. */
    return pthread_setaffinity_np(pthread_self(), sizeof(cs), &cs) == 0;
#endif
}

#ifdef _WIN32
static bool g_priority_applied = false;
#else
static bool g_priority_applied = false; /* SCHED_BATCH and/or a raised nice value */
#endif
void fw_boost_thread_priority(void) {
#ifdef _WIN32
    if (SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL)) g_priority_applied = true;
#else
    /* No root needed: SCHED_BATCH keeps a CPU-bound thread from being charged as
       interactive, then nice(-5) lowers wakeup latency when CAP_SYS_NICE allows. */
    struct sched_param sp;
    memset(&sp, 0, sizeof(sp));
    sp.sched_priority = 0;
    if (pthread_setschedparam(pthread_self(), SCHED_BATCH, &sp) == 0) {
        g_priority_applied = true;
        return;
    }
    errno = 0;
    if (nice(-5) != -1 || errno == 0) g_priority_applied = true;
#endif
}

bool fw_set_process_priority(fw_priority level) {
#ifdef _WIN32
    DWORD cls = NORMAL_PRIORITY_CLASS;
    switch (level) {
        case FW_PRIO_LOW: cls = IDLE_PRIORITY_CLASS; break;
        case FW_PRIO_BELOW_NORMAL: cls = BELOW_NORMAL_PRIORITY_CLASS; break;
        case FW_PRIO_NORMAL: cls = NORMAL_PRIORITY_CLASS; break;
        case FW_PRIO_ABOVE_NORMAL: cls = ABOVE_NORMAL_PRIORITY_CLASS; break;
        case FW_PRIO_HIGH: cls = HIGH_PRIORITY_CLASS; break;
        case FW_PRIO_REALTIME: cls = REALTIME_PRIORITY_CLASS; break;
    }
    return SetPriorityClass(GetCurrentProcess(), cls) != 0;
#else
    if (level == FW_PRIO_REALTIME) {
        struct sched_param sp;
        memset(&sp, 0, sizeof(sp));
        sp.sched_priority = 1;
        return sched_setscheduler(0, SCHED_RR, &sp) == 0;
    }
    int nicev = 0;
    switch (level) {
        case FW_PRIO_LOW: nicev = 19; break;
        case FW_PRIO_BELOW_NORMAL: nicev = 10; break;
        case FW_PRIO_NORMAL: nicev = 0; break;
        case FW_PRIO_ABOVE_NORMAL: nicev = -5; break;
        case FW_PRIO_HIGH: nicev = -10; break;
        default: nicev = 0; break;
    }
    return setpriority(PRIO_PROCESS, 0, nicev) == 0;
#endif
}

void fw_restore_thread_scheduling(void) {
#ifdef _WIN32
    if (g_priority_applied) {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_NORMAL);
        g_priority_applied = false;
    }
    SetThreadAffinityMask(GetCurrentThread(), (DWORD_PTR)-1);
#else
    cpu_set_t cs;
    CPU_ZERO(&cs);
    long n = sysconf(_SC_NPROCESSORS_ONLN);
    for (long i = 0; i < n; ++i) CPU_SET(i, &cs);
    pthread_setaffinity_np(pthread_self(), sizeof(cs), &cs);
    if (g_priority_applied) {
        struct sched_param sp;
        memset(&sp, 0, sizeof(sp));
        pthread_setschedparam(pthread_self(), SCHED_OTHER, &sp);
        errno = 0;
        int restored = nice(0); /* back to the inherited nice value */
        (void)restored;
        g_priority_applied = false;
    }
#endif
}

void fw_teardown_on_exit(void) {
    fw_restore_thread_scheduling();
    fw_reset_high_res_timer();
}

void fw_console_init(void) {
#ifdef _WIN32
    SetConsoleOutputCP(65001);
    HANDLE h = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD mode;
    if (GetConsoleMode(h, &mode)) SetConsoleMode(h, mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING);
#endif
}

bool fw_kbhit(void) {
#ifdef _WIN32
    return _kbhit() != 0;
#else
    fd_set r;
    struct timeval tv = {0, 0};
    FD_ZERO(&r);
    FD_SET(STDIN_FILENO, &r);
    return select(STDIN_FILENO + 1, &r, NULL, NULL, &tv) > 0;
#endif
}

bool fw_stdin_is_tty(void) {
#ifdef _WIN32
    return _isatty(_fileno(stdin)) != 0;
#else
    return isatty(STDIN_FILENO) != 0;
#endif
}

/* The live multi-line block needs a real console: cursor-up escapes written to a
   redirected stdout would corrupt logs, so the renderer checks this first. */
bool fw_stdout_is_tty(void) {
#ifdef _WIN32
    return _isatty(_fileno(stdout)) != 0;
#else
    return isatty(STDOUT_FILENO) != 0;
#endif
}

int fw_getch(void) {
#ifdef _WIN32
    return _getch();
#else
    return getchar();
#endif
}

/* ------------------------------------------------------------------- threads */
struct fw_thread {
    void (*fn)(void *);
    void *arg;
#ifdef _WIN32
    HANDLE handle;
#else
    pthread_t handle;
#endif
};

#ifdef _WIN32
static unsigned __stdcall thread_trampoline(void *p) {
    fw_thread *t = (fw_thread *)p;
    t->fn(t->arg);
    return 0;
}

fw_thread *fw_thread_start(void (*fn)(void *), void *arg) {
    fw_thread *t = (fw_thread *)malloc(sizeof(*t));
    if (!t) return NULL;
    t->fn = fn;
    t->arg = arg;
    t->handle = (HANDLE)_beginthreadex(NULL, 0, thread_trampoline, t, 0, NULL);
    if (!t->handle) {
        free(t);
        return NULL;
    }
    return t;
}

void fw_thread_join(fw_thread *t) {
    if (!t) return;
    WaitForSingleObject(t->handle, INFINITE);
    CloseHandle(t->handle);
    free(t);
}
#else
static void *thread_trampoline(void *p) {
    fw_thread *t = (fw_thread *)p;
    t->fn(t->arg);
    return NULL;
}

fw_thread *fw_thread_start(void (*fn)(void *), void *arg) {
    fw_thread *t = (fw_thread *)malloc(sizeof(*t));
    if (!t) return NULL;
    t->fn = fn;
    t->arg = arg;
    if (pthread_create(&t->handle, NULL, thread_trampoline, t) != 0) {
        free(t);
        return NULL;
    }
    return t;
}

void fw_thread_join(fw_thread *t) {
    if (!t) return;
    pthread_join(t->handle, NULL);
    free(t);
}
#endif
