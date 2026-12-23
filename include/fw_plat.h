/* fw_plat.h — platform layer: monotonic clock, cores, affinity, threads. */
#ifndef FW_PLAT_H
#define FW_PLAT_H

#include <stdbool.h>
#include <stdint.h>

double fw_now_ms(void);
void fw_sleep_ms(double ms);
const char *fw_sleep_engine(void); /* short description of the wait strategy */

int fw_logical_cores(void);
int fw_physical_cores(void);
const char *fw_cpu_brand(void);
bool fw_hires_timer_effective(void);
bool fw_affinity_available(void);
int fw_screen_rows(void);  /* visible console rows, 24/25 when unknown */
int fw_current_cpu(void);  /* logical CPU this thread runs on, -1 when unknown */

bool fw_set_thread_affinity(int core);
void fw_boost_thread_priority(void);
void fw_restore_thread_scheduling(void);
/* Process-wide priority level (Windows process priority class / POSIX nice +
   SCHED_RR for realtime). Returns false when the OS denies the change. */
typedef enum {
    FW_PRIO_LOW = 0,
    FW_PRIO_BELOW_NORMAL,
    FW_PRIO_NORMAL,
    FW_PRIO_ABOVE_NORMAL,
    FW_PRIO_HIGH,
    FW_PRIO_REALTIME
} fw_priority;
bool fw_set_process_priority(fw_priority level);
void fw_set_high_res_timer(void);
void fw_reset_high_res_timer(void);
void fw_teardown_on_exit(void);
void fw_console_init(void);
bool fw_kbhit(void);
int fw_getch(void);
/* true when stdin is an interactive terminal (gates must not block scripts) */
bool fw_stdin_is_tty(void);
/* true when stdout is a terminal (live multi-line block is console-only) */
bool fw_stdout_is_tty(void);

/* minimal thread abstraction (Win32 / pthreads) */
typedef struct fw_thread fw_thread;
fw_thread *fw_thread_start(void (*fn)(void *), void *arg);
void fw_thread_join(fw_thread *t);

#endif /* FW_PLAT_H */
