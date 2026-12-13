/*
 * Wi-Fi (station mode): joins a network without blocking.
 *
 *   wifi_start(...)   once, after cyw43_arch_init(): starts connecting
 *   wifi_poll()       regularly (e.g. every 100 ms): checks the link, returns the state
 *
 * Call both from thread context (main loop or core 1), not from an lwIP or BTstack
 * callback: they take the lwIP lock themselves. Needs an lwIP CYW43 arch library in
 * the app (pico_cyw43_arch_lwip_*, see components.cmake).
 */
#ifndef DEMO_WIFI_H
#define DEMO_WIFI_H

#include <stdbool.h>
#include <stdint.h>

/* WIFI_SSID and WIFI_PASSWORD come from Components/config/wifi_secrets.h, which is
 * git-ignored so passwords never get committed. */
#if __has_include("wifi_secrets.h")
#include "wifi_secrets.h"
#else
#error "Components/config/wifi_secrets.h is missing: copy wifi_secrets.example.h to wifi_secrets.h (same folder) and fill in your Wi-Fi network"
#endif

typedef enum {
    WIFI_IDLE,          /* wifi_start() not called yet */
    WIFI_CONNECTING,    /* joining / waiting for an IP address from DHCP */
    WIFI_CONNECTED,     /* link up with an IP address */
    WIFI_FAILED,        /* gave up: couldn't start, wrong password, or the join failed */
} wifi_state_t;

/* Starts joining ssid. password = NULL joins an open network, otherwise WPA2.
 * Returns false (state WIFI_FAILED) if the connection couldn't even be started. */
bool wifi_start(const char *ssid, const char *password);

/* Checks the link and returns the new state. Each change is logged once (event_log).
 * Cheap: call it every pass of a slow loop. */
wifi_state_t wifi_poll(void);

/* The Pico's IPv4 address (lwIP byte order: first octet in the low byte),
 * or 0 if not connected. */
uint32_t wifi_ip_address(void);

#endif /* DEMO_WIFI_H */
