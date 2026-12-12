/* fw_plat.c — Windows-first platform layer (POSIX fallback kept for GCC builds). */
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
#include <process.h>
#else
#include <cpuid.h>
#include <pthread.h>
#include <sched.h>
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

void fw_sleep_ms(double ms) {
    if (ms <= 0.0) return;
#ifdef _WIN32
    Sleep((DWORD)(ms + 0.5));
#else
    struct timespec ts;
    ts.tv_sec = (time_t)(ms / 1000.0);
    ts.tv_nsec = (long)((ms - (double)ts.tv_sec * 1000.0) * 1e6);
    nanosleep(&ts, NULL);
#endif
}

void fw_set_high_res_timer(void) {
#ifdef _WIN32
    if (timeBeginPeriod(1) == TIMERR_NOERROR) g_hires = true;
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
    return false;
#endif
}

bool fw_set_thread_affinity(int core) {
#ifdef _WIN32
    if (core < 0) return false;
    return SetThreadAffinityMask(GetCurrentThread(), (DWORD_PTR)1 << (core & 63)) != 0;
#else
    (void)core;
    return false;
#endif
}

#ifdef _WIN32
static bool g_priority_applied = false;
#endif
void fw_boost_thread_priority(void) {
#ifdef _WIN32
    if (SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL)) g_priority_applied = true;
#endif
}

void fw_restore_thread_scheduling(void) {
#ifdef _WIN32
    if (g_priority_applied) {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_NORMAL);
        g_priority_applied = false;
    }
    SetThreadAffinityMask(GetCurrentThread(), (DWORD_PTR)-1);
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
