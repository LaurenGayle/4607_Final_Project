/*
 * Event log: printf that is safe to call from interrupts.
 *
 * With pico_cyw43_arch_threadsafe_background, BTstack and lwIP callbacks run in a
 * low-priority IRQ on core 0. Printing to USB serial from there can block or drop
 * output and delays SBC decoding. event_log() only formats the message into a
 * small ring buffer (no I/O); the main loop prints it later with event_log_flush().
 *
 * Usable from any context (main loop, IRQ, either core). If the ring is full the
 * message is dropped and counted; the count is printed with the next flush.
 */
#ifndef DEMO_EVENT_LOG_H
#define DEMO_EVENT_LOG_H

#include <stdbool.h>

#define EVENT_LOG_LINES     16     /* messages waiting to be printed */
#define EVENT_LOG_LINE_LEN  128    /* longer messages are cut off */

/* Same arguments as printf. Include the "\n". */
void event_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

/* Prints the oldest waiting message (at most one, to keep each main-loop pass short).
 * Call from the main loop only. Returns true if something was printed. */
bool event_log_flush(void);

#endif /* DEMO_EVENT_LOG_H */
