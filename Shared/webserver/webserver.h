#include <stdio.h>
#include <string.h>
#include "config.h"
#include "app_state.h"
#include "pico/stdlib.h"
#include "pico/cyw43_arch.h"
#include "lwip/tcp.h"

#define WIFI_SSID "iPhone (38)"
#define WIFI_PASSWORD "cerealguy2"

static bool led_on = false;

static void send_response(struct tcp_pcb *pcb, const char *status, const char *body);

static err_t recv_cb(void *arg, struct tcp_pcb *pcb, struct pbuf *p, err_t err);

err_t accept_cb(void *arg, struct tcp_pcb *newpcb, err_t err);
