/*
 * Web server: serves the control page (frontend/index.html) and the
 * /status, /mode and /pixels routes on port 80.
 *
 * Needs an lwIP CYW43 arch library in the app (pico_cyw43_arch_lwip_*).
 */
#ifndef DEMO_WEBSERVER_H
#define DEMO_WEBSERVER_H

#include <stdbool.h>

/* Starts listening for HTTP connections. Call once, after the Wi-Fi link is up,
 * from thread context (not from an lwIP callback): it takes the lwIP lock itself.
 * Returns false if lwIP ran out of memory or the port is taken (logged with event_log). */
bool webserver_start(void);

#endif /* DEMO_WEBSERVER_H */
