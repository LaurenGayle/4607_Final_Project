#include "webserver.h"
#include "index_html.h"   // generated from frontend/index.html by components.cmake

// Sends the HTTP header, then the body (if any), then closes the connection.
// The body is queued with one tcp_write, so it must fit in the send buffer
// (TCP_SND_BUF in lwipopts.h, about 11 KB).
static void send_response(struct tcp_pcb *pcb, const char *status,
                          const char *content_type,
                          const char *body, size_t body_len) {
    char header[256];
    int n = snprintf(header, sizeof(header),
        "HTTP/1.1 %s\r\n"
        "Content-Type: %s\r\n"
        "Access-Control-Allow-Origin: *\r\n"
        "Access-Control-Allow-Private-Network: true\r\n"
        "Content-Length: %u\r\n"
        "Connection: close\r\n\r\n",
        status, content_type, (unsigned)body_len);
    tcp_write(pcb, header, n, TCP_WRITE_FLAG_COPY | (body_len ? TCP_WRITE_FLAG_MORE : 0));
    if (body_len) {
        if (body_len > tcp_sndbuf(pcb)) {
            printf("webserver: response (%u bytes) larger than send buffer\n", (unsigned)body_len);
        }
        tcp_write(pcb, body, body_len, TCP_WRITE_FLAG_COPY);
    }
    tcp_output(pcb);
    tcp_close(pcb);
}

static void send_json(struct tcp_pcb *pcb, const char *status, const char *body) {
    send_response(pcb, status, "application/json", body, strlen(body));
}

static err_t recv_cb(void *arg, struct tcp_pcb *pcb, struct pbuf *p, err_t err) {
    if (!p) { tcp_close(pcb); return ERR_OK; }

    char req[128];
    u16_t n = pbuf_copy_partial(p, req, sizeof(req) - 1, 0);
    req[n] = 0;
    tcp_recved(pcb, p->tot_len);
    pbuf_free(p);

    if (strncmp(req, "OPTIONS", 7) == 0) {
        send_json(pcb, "204 No Content", "");
        return ERR_OK;
    }

    // The control page itself
    if (strncmp(req, "GET / ", 6) == 0 || strncmp(req, "GET /index.html", 15) == 0) {
        send_response(pcb, "200 OK", "text/html; charset=utf-8",
                      index_html, sizeof(index_html));
        return ERR_OK;
    }

    if (strncmp(req, "GET /led/on", 11) == 0) {
        led_on = true;
    } else if (strncmp(req, "GET /led/off", 12) == 0) {
        led_on = false;
    } else if (strncmp(req, "GET /mode", 9) == 0) {
        mode = (mode % NUM_MODES) + 1;
        led_mode_pending = true;
    } else if (strncmp(req, "GET /status", 11) != 0) {
        // favicon.ico and anything else
        send_json(pcb, "404 Not Found", "{\"error\":\"not found\"}");
        return ERR_OK;
    }
    cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, led_on);

    char body[64];
    snprintf(body, sizeof(body), "{\"led\":%s,\"uptime_ms\":%lu}",
             led_on ? "true" : "false",
             (unsigned long)to_ms_since_boot(get_absolute_time()));
    send_json(pcb, "200 OK", body);
    return ERR_OK;
}

err_t accept_cb(void *arg, struct tcp_pcb *newpcb, err_t err) {
    if (err != ERR_OK || !newpcb) return ERR_VAL;
    tcp_recv(newpcb, recv_cb);
    return ERR_OK;
}
