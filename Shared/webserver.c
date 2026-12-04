#include "webserver.h"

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
    if (strncmp(req, "GET /mode", 9) == 0) {
        mode = (mode % NUM_MODES) + 1;
        led_mode_pending = true;
    }
    cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, led_on);

    char body[64];
    snprintf(body, sizeof(body), "{\"led\":%s,\"uptime_ms\":%lu}",
             led_on ? "true" : "false",
             (unsigned long)to_ms_since_boot(get_absolute_time()));
    send_response(pcb, "200 OK", body);
    return ERR_OK;
}

err_t accept_cb(void *arg, struct tcp_pcb *newpcb, err_t err) {
    if (err != ERR_OK || !newpcb) return ERR_VAL;
    tcp_recv(newpcb, recv_cb);
    return ERR_OK;
}
