/*
 * Event log: printf that is safe to call from interrupts. See event_log.h.
 */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "pico/stdlib.h"
#include "pico/critical_section.h"
#include "event_log.h"

static critical_section_t lock;
static char     lines[EVENT_LOG_LINES][EVENT_LOG_LINE_LEN];
static uint32_t head;       /* next slot to write (counts up forever, wraps harmlessly) */
static uint32_t tail;       /* next slot to print */
static uint32_t dropped;    /* messages lost because the ring was full */

/* Before main(), after the SDK's runtime setup (see app_state.c) */
__attribute__((constructor))
static void event_log_init(void) {
    critical_section_init(&lock);
}

void event_log(const char *fmt, ...) {
    /* Format outside the lock so interrupts stay off only for the copy */
    char buf[EVENT_LOG_LINE_LEN];
    va_list args;
    va_start(args, fmt);
    vsnprintf(buf, sizeof buf, fmt, args);
    va_end(args);

    critical_section_enter_blocking(&lock);
    if (head - tail >= EVENT_LOG_LINES) {
        dropped++;
    } else {
        memcpy(lines[head % EVENT_LOG_LINES], buf, sizeof buf);
        head++;
    }
    critical_section_exit(&lock);
}

bool event_log_flush(void) {
    char buf[EVENT_LOG_LINE_LEN];
    bool have_line = false;

    critical_section_enter_blocking(&lock);
    uint32_t lost = dropped;
    dropped = 0;
    if (tail != head) {
        memcpy(buf, lines[tail % EVENT_LOG_LINES], sizeof buf);
        tail++;
        have_line = true;
    }
    critical_section_exit(&lock);

    if (lost) printf("[LOG] %lu message(s) dropped (log full)\n", (unsigned long)lost);
    if (have_line) fputs(buf, stdout);
    return have_line || lost;
}
