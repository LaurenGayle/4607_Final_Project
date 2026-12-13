/*
 * ARCHIVED - kept for reference only, no longer maintained.
 *
 * The first web server experiment: turns the onboard LED on and off from a page.
 * It is fully replaced by the Demo's web server (Components/webserver/webserver.c,
 * with the page in Components/webserver/frontend/index.html), which also handles
 * requests split across TCP segments, idle timeouts, POST-only actions and large
 * replies. Use WiFi_Test to check the Wi-Fi connection on its own.
 */
#include <stdio.h>
#include <string.h>
#include "pico/stdlib.h"
#include "pico/cyw43_arch.h"
#include "lwip/tcp.h"

/* WIFI_SSID / WIFI_PASSWORD: Components/config/wifi_secrets.h (git-ignored; template: wifi_secrets.example.h) */
#include "wifi_secrets.h"

static bool led_on = false;

static void send_response(struct tcp_pcb *pcb, const char *status, const char *body) {
    char out[384];
    int n = snprintf(out, sizeof(out),
        "HTTP/1.1 %s\r\n"
        "Content-Type: application/json\r\n"
        "Access-Control-Allow-Origin: *\r\n"
        "Access-Control-Allow-Private-Network: true\r\n"
        "Content-Length: %d\r\n"
        "Connection: close\r\n\r\n%s",
        status, (int)strlen(body), body);
    tcp_write(pcb, out, n, TCP_WRITE_FLAG_COPY);
    tcp_output(pcb);
    tcp_close(pcb);
}

static err_t recv_cb(void *arg, struct tcp_pcb *pcb, struct pbuf *p, err_t err) {
    if (!p) { tcp_close(pcb); return ERR_OK; }

    char req[128];
    u16_t n = pbuf_copy_partial(p, req, sizeof(req) - 1, 0);
    req[n] = 0;
    tcp_recved(pcb, p->tot_len);
    pbuf_free(p);

    if (strncmp(req, "OPTIONS", 7) == 0) {
        send_response(pcb, "204 No Content", "");
        return ERR_OK;
    }
    if (strncmp(req, "GET /led/on", 11) == 0)  led_on = true;
    if (strncmp(req, "GET /led/off", 12) == 0) led_on = false;
    cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, led_on);

    char body[64];
    snprintf(body, sizeof(body), "{\"led\":%s,\"uptime_ms\":%lu}",
             led_on ? "true" : "false",
             (unsigned long)to_ms_since_boot(get_absolute_time()));
    send_response(pcb, "200 OK", body);
    return ERR_OK;
}

static err_t accept_cb(void *arg, struct tcp_pcb *newpcb, err_t err) {
    if (err != ERR_OK || !newpcb) return ERR_VAL;
    tcp_recv(newpcb, recv_cb);
    return ERR_OK;
}

int main() {
    stdio_init_all();
    sleep_ms(3000);  // give USB serial time to enumerate

    if (cyw43_arch_init()) { printf("init failed\n"); return 1; }
    cyw43_arch_enable_sta_mode();
    if (cyw43_arch_wifi_connect_timeout_ms(WIFI_SSID, WIFI_PASSWORD, CYW43_AUTH_WPA2_AES_PSK, 30000)) {
                                           //CYW43_AUTH_OPEN, 30000)) {
        printf("Failed to connect\n");
        return 1;
    }
    else{
        printf("connection successful");
        printf("IP: %s\n", ip4addr_ntoa(netif_ip4_addr(netif_default)));
    }

    cyw43_arch_lwip_begin();
    struct tcp_pcb *pcb = tcp_new_ip_type(IPADDR_TYPE_ANY);
    tcp_bind(pcb, IP_ANY_TYPE, 80);
    pcb = tcp_listen_with_backlog(pcb, 4);
    tcp_accept(pcb, accept_cb);
    cyw43_arch_lwip_end();

    while (true){
        printf("IP: %s\n", ip4addr_ntoa(netif_ip4_addr(netif_default)));
        sleep_ms(1000);
    }
}
