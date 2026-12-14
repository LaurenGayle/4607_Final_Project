/*
 * Web server: serves the control page and the /status, /mode and /pixels routes.
 *
 * Every callback here runs in lwIP's low-priority IRQ on core 0, so it never
 * writes `mode` (it posts requests, see app_state.h), touches the canvas only
 * through the locked app_state functions, and logs with event_log, not printf.
 *
 * Routes (HTTP/1.1, one request per connection, "Connection: close"):
 *   GET  /, /index.html   the control page (frontend/index.html, compiled in)
 *   GET  /status          {"mode","volume","volume_max","bt_connected","playing","title","version","uptime_ms"}
 *   POST /mode            next LED matrix mode (like the Mode button); replies like /status
 *   POST /volume          body "up", "down" or a number 0..VOLUME_MAX; replies like /status
 *   POST /playpause       play/pause the connected phone (AVRCP); 409 if none; replies like /status
 *   GET  /pixels          {"mode","version","pixels":"RRGGBB..."}  all pixels, row by row
 *   POST /pixels/set      body "IIRRGGBB..." (II = pixel index, 2 hex digits; at most
 *                         PIXELS_PER_REQUEST groups), switches to mode 1.
 *                         Replies {"ok":true,"set":n,"version":V}
 *   POST /pixels/reset    creeper face again, switches to mode 1; replies like GET /pixels
 * Actions are POST-only (a GET gets 405), and a POST from another website (its
 * Origin header doesn't match Host) gets 403, so other pages can't drive the speaker.
 *
 * Pixel i = row * LED_WIDTH + col, row 0 = top (as the page shows it). "version" is
 * pixel_canvas_version: it goes up by one per change, so a page that sees it jump by
 * more than its own edits knows someone else drew and refetches.
 *
 * Each connection gets a slot (conn_t) that collects the request until the headers
 * and Content-Length bytes of body have arrived (they can come in several TCP
 * segments), then streams the reply in pieces as the send buffer frees up, so a
 * reply may be bigger than TCP_SND_BUF. A connection that makes no progress for
 * IDLE_TIMEOUT_POLLS polls is aborted, so idle clients can't use up the slots.
 */

/* The app picks the CYW43 arch library (see components.cmake). This component
 * needs one with lwIP, e.g. pico_cyw43_arch_lwip_threadsafe_background. */
#if !defined(CYW43_LWIP) || !CYW43_LWIP
#error "components_webserver needs lwIP: link a pico_cyw43_arch_lwip_* library in the app's CMakeLists.txt"
#endif

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "pico/stdlib.h"
#include "pico/cyw43_arch.h"
#include "lwip/tcp.h"
#include "config.h"
#include "app_state.h"
#include "event_log.h"
#include "webserver.h"
#include "index_html.h"   // generated from frontend/index.html by components.cmake

#define WEBSERVER_PORT      80
#define WEBSERVER_BACKLOG   4      /* connections waiting to be accepted */
#define CONN_MAX            MEMP_NUM_TCP_PCB   /* one slot per TCP connection lwIP can hold */
#define REQ_MAX             2048   /* request headers + body; browsers send ~0.5-1 KB of headers */
#define POLL_INTERVAL       4      /* tcp_poll units of 500 ms: every 2 s */
#define IDLE_TIMEOUT_POLLS  2      /* abort after 2 polls (~4 s) with no progress */
#define PIXELS_PER_REQUEST  64     /* must match BATCH in frontend/index.html */

/* The page's JavaScript constants, copied out of index.html by components.cmake.
 * If one of these fails, change the page or the firmware so they agree again. */
static_assert(INDEX_HTML_BATCH == PIXELS_PER_REQUEST,
              "BATCH in frontend/index.html must equal PIXELS_PER_REQUEST in webserver.c");
static_assert(INDEX_HTML_GRID_SIZE == LED_WIDTH && INDEX_HTML_GRID_SIZE == LED_HEIGHT,
              "N in frontend/index.html must equal LED_WIDTH and LED_HEIGHT (config.h)");
static_assert(INDEX_HTML_NUM_MODES == NUM_MODES,
              "NUM_MODES in frontend/index.html must equal NUM_MODES (config.h)");

/* ====================================================================== */
/* Connections                                                            */
/* ====================================================================== */

typedef enum { CONN_FREE, CONN_READING, CONN_SENDING } conn_state_t;

typedef struct {
    conn_state_t     state;
    struct tcp_pcb  *pcb;           /* pcb struct holds info on TCP state */
    uint8_t          idle_polls;   /* polls since the last progress */
    uint16_t         len;          /* bytes of request received */
    char             req[REQ_MAX]; /* request, NUL-terminated */
    /* Reply body still being streamed. Must stay valid until sent: only
     * used for data that never changes (the page in flash). */
    const char      *body;
    size_t           body_len, body_sent;
} conn_t;

/* Static: no malloc in an IRQ. lwIP runs one callback at a time, so no locking. */
static conn_t conns[CONN_MAX];

static conn_t *conn_alloc(struct tcp_pcb *pcb) {
    for (int i = 0; i < CONN_MAX; i++) {
        if (conns[i].state == CONN_FREE) {
            conn_t *c = &conns[i];
            c->state = CONN_READING;
            c->pcb = pcb;
            c->idle_polls = 0;
            c->len = 0;
            c->req[0] = '\0';
            c->body = NULL;
            c->body_len = c->body_sent = 0;
            return c;
        }
    }
    return NULL;
}

/* Detaches our callbacks so lwIP never calls us about this pcb again */
static void conn_detach(conn_t *c) {
    tcp_arg(c->pcb, NULL);
    tcp_recv(c->pcb, NULL);
    tcp_sent(c->pcb, NULL);
    tcp_poll(c->pcb, NULL, 0);
    tcp_err(c->pcb, NULL);
    c->state = CONN_FREE;
    c->pcb = NULL;
}

/* Drops the connection at once (RST). Callers inside an lwIP callback must
 * then return ERR_ABRT. */
static err_t conn_abort(conn_t *c) {
    struct tcp_pcb *pcb = c->pcb;
    conn_detach(c);
    tcp_abort(pcb);
    return ERR_ABRT;
}

/* Graceful close: lwIP still sends anything already queued, then FIN.
 * Returns ERR_OK, or ERR_ABRT if closing failed and the connection was aborted. */
static err_t conn_close(conn_t *c) {
    struct tcp_pcb *pcb = c->pcb;
    conn_detach(c);
    if (tcp_close(pcb) != ERR_OK) {    /* out of memory for the FIN */
        tcp_abort(pcb);
        return ERR_ABRT;
    }
    return ERR_OK;
}

/* ====================================================================== */
/* Sending                                                                */
/* ====================================================================== */

/* Queues as much of the streamed body as the send buffer takes; closes the
 * connection once all of it is queued. Called again from sent_cb / poll_cb. */
static err_t conn_send_more(conn_t *c) {
    while (c->body_sent < c->body_len) {
        size_t chunk = c->body_len - c->body_sent;
        u16_t space = tcp_sndbuf(c->pcb);
        if (space == 0) break;                         /* wait for sent_cb */
        if (chunk > space) chunk = space;
        bool more = c->body_sent + chunk < c->body_len;
        err_t e = tcp_write(c->pcb, c->body + c->body_sent, (u16_t)chunk,
                            more ? TCP_WRITE_FLAG_MORE : 0);   /* not copied: stays valid */
        if (e == ERR_MEM) break;                       /* queue full: wait for sent_cb */
        if (e != ERR_OK) {
            event_log("webserver: tcp_write failed (%d)\n", e);
            return conn_abort(c);
        }
        c->body_sent += chunk;
    }
    tcp_output(c->pcb);
    if (c->body_sent >= c->body_len) return conn_close(c);
    return ERR_OK;
}

/* Sends a reply. copy = true: the body is copied into lwIP now (any buffer,
 * must be small). copy = false: streamed from where it is (must never change).
 * extra_headers is "" or full lines ending in "\r\n". */
static err_t send_reply(conn_t *c, const char *status, const char *content_type,
                        const char *extra_headers,
                        const char *body, size_t body_len, bool copy) {
    char header[256];
    int n = snprintf(header, sizeof header,
        "HTTP/1.1 %s\r\n"
        "Content-Type: %s\r\n"
        "Content-Length: %u\r\n"
        "%s"
        "Connection: close\r\n\r\n",
        status, content_type, (unsigned)body_len, extra_headers);

    c->state = CONN_SENDING;
    err_t e = tcp_write(c->pcb, header, (u16_t)n,
                        TCP_WRITE_FLAG_COPY | (body_len ? TCP_WRITE_FLAG_MORE : 0));
    if (e == ERR_OK && copy && body_len) {
        e = tcp_write(c->pcb, body, (u16_t)body_len, TCP_WRITE_FLAG_COPY);
        body_len = 0;                                  /* all queued */
    }
    if (e != ERR_OK) {
        /* Aborting beats sending a header with no body: the browser sees a
         * failed request instead of waiting for content that never comes */
        event_log("webserver: tcp_write failed (%d) sending %s\n", e, status);
        return conn_abort(c);
    }
    c->body = body;
    c->body_len = body_len;
    c->body_sent = 0;
    return conn_send_more(c);
}

static err_t send_json(conn_t *c, const char *status, const char *body) {
    return send_reply(c, status, "application/json", "", body, strlen(body), true);
}

/* ====================================================================== */
/* Request parsing                                                        */
/* ====================================================================== */

static char lower(char ch) { return (ch >= 'A' && ch <= 'Z') ? (char)(ch - 'A' + 'a') : ch; }

/* Copies the value of header `name` (case-insensitive) into out, or returns
 * false if the request has no such header. head = request, head_end = "\r\n\r\n". */
static bool header_value(const char *head, const char *head_end, const char *name,
                         char *out, size_t out_size) {
    size_t name_len = strlen(name);
    const char *line = strstr(head, "\r\n");          /* skip the request line */
    while (line && line < head_end) {
        line += 2;
        size_t k = 0;
        while (k < name_len && lower(line[k]) == lower(name[k])) k++;
        if (k == name_len && line[k] == ':') {
            const char *v = line + k + 1;
            while (*v == ' ' || *v == '\t') v++;
            size_t n = 0;
            while (v[n] && v[n] != '\r' && n + 1 < out_size) { out[n] = v[n]; n++; }
            out[n] = '\0';
            return true;
        }
        line = strstr(line, "\r\n");
    }
    return false;
}

/* A POST must come from our own page: browsers send Origin on cross-site
 * requests, and it must name the same host the request was sent to. */
static bool same_origin(const char *head, const char *head_end) {
    char origin[96], host[96];
    if (!header_value(head, head_end, "Origin", origin, sizeof origin)) {
        return true;                       /* not from a browser page (e.g. curl) */
    }
    if (!header_value(head, head_end, "Host", host, sizeof host)) return false;
    const char *o = origin;
    if (strncmp(o, "http://", 7) == 0) o += 7;
    else if (strncmp(o, "https://", 8) == 0) o += 8;
    return strcmp(o, host) == 0;
}

/* ====================================================================== */
/* Routes                                                                 */
/* ====================================================================== */

static int hex_digit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/* Two hex digits -> 0..255, or -1 if they aren't hex */
static int hex_byte(const char *s) {
    int hi = hex_digit(s[0]), lo = hex_digit(s[1]);
    return (hi < 0 || lo < 0) ? -1 : (hi << 4) | lo;
}

/* Parses "IIRRGGBB" groups until the end (or a space / '&'), then applies them all
 * as one change. Checks everything first, so a bad request changes nothing.
 * Returns the number of pixels set (new version in *version), or -1 if malformed. */
static int pixels_set(const char *s, uint32_t *version) {
    static pixel_update_t updates[PIXELS_PER_REQUEST];   /* static: small IRQ stack */
    int count = 0;
    for (const char *q = s; *q && *q != ' ' && *q != '&' && *q != '\r' && *q != '\n';
         q += 8, count++) {
        for (int k = 0; k < 8; k++) if (hex_digit(q[k]) < 0) return -1;
        if (hex_byte(q) >= LED_WIDTH * LED_HEIGHT || count >= PIXELS_PER_REQUEST) return -1;
        updates[count] = (pixel_update_t){
            .index = (uint8_t)hex_byte(q),
            .r = (uint8_t)hex_byte(q + 2),
            .g = (uint8_t)hex_byte(q + 4),
            .b = (uint8_t)hex_byte(q + 6),
        };
    }
    *version = pixel_canvas_set(updates, count);
    return count;
}

/* Show the canvas: asks the main loop for mode 1, which it (re)draws on its next pass */
static void show_canvas(void) {
    app_state_request_mode(1);
}

static err_t send_pixels(conn_t *c) {
    static char body[64 + LED_WIDTH * LED_HEIGHT * 6];   /* static: small IRQ stack */
    static uint8_t canvas[LED_HEIGHT][LED_WIDTH][3];
    static const char hex[] = "0123456789abcdef";
    uint32_t version = pixel_canvas_copy(canvas);         /* consistent snapshot */
    int n = snprintf(body, sizeof body, "{\"mode\":%d,\"version\":%lu,\"pixels\":\"",
                     app_state_target_mode(), (unsigned long)version);
    for (int row = 0; row < LED_HEIGHT; row++) {
        for (int col = 0; col < LED_WIDTH; col++) {
            for (int ch = 0; ch < 3; ch++) {
                uint8_t v = canvas[row][col][ch];
                body[n++] = hex[v >> 4];
                body[n++] = hex[v & 15];
            }
        }
    }
    body[n++] = '"';
    body[n++] = '}';
    return send_reply(c, "200 OK", "application/json", "", body, (size_t)n, true);
}

/* Writes s as the inside of a JSON string: escapes quotes, backslashes and
 * control characters. out must hold 6 * strlen(s) + 1 bytes. */
static void json_escape(char *out, const char *s) {
    static const char hex[] = "0123456789abcdef";
    for (; *s; s++) {
        unsigned char ch = (unsigned char)*s;
        if (ch == '"' || ch == '\\') {
            *out++ = '\\';
            *out++ = (char)ch;
        } else if (ch < 0x20) {
            *out++ = '\\'; *out++ = 'u'; *out++ = '0'; *out++ = '0';
            *out++ = hex[ch >> 4];
            *out++ = hex[ch & 15];
        } else {
            *out++ = (char)ch;
        }
    }
    *out = '\0';
}

static err_t send_status(conn_t *c) {
    static char title[TITLE_MAX + 1];             /* static: small IRQ stack */
    static char title_json[6 * TITLE_MAX + 1];
    static char body[256 + sizeof title_json];
    app_state_get_title(title, NULL);
    json_escape(title_json, title);
    snprintf(body, sizeof body,
             "{\"mode\":%d,\"volume\":%d,\"volume_max\":%d,\"bt_connected\":%s,"
             "\"playing\":%s,\"title\":\"%s\",\"version\":%lu,\"uptime_ms\":%lu}",
             /* target_*: include requests the main loop hasn't applied yet, so the
              * reply to a button press already shows its effect */
             app_state_target_mode(), app_state_target_volume(), VOLUME_MAX,
             bt_connected ? "true" : "false",
             app_state_target_playing() ? "true" : "false",
             title_json, (unsigned long)pixel_canvas_version,
             (unsigned long)to_ms_since_boot(get_absolute_time()));
    return send_json(c, "200 OK", body);
}

/* 405 reply naming the one method the route accepts ("GET" or "POST") */
static err_t send_method_not_allowed(conn_t *c, const char *allowed) {
    char headers[32], body[48];
    snprintf(headers, sizeof headers, "Allow: %s\r\n", allowed);
    snprintf(body, sizeof body, "{\"error\":\"use %s\"}", allowed);
    return send_reply(c, "405 Method Not Allowed", "application/json", headers,
                      body, strlen(body), true);
}

/* Called once the whole request is in c->req. body is NUL-terminated. */
static err_t route(conn_t *c, const char *method, const char *path,
                   const char *head_end, const char *body) {
    bool get = strcmp(method, "GET") == 0;
    bool post = strcmp(method, "POST") == 0;

    /* ---- Pages and data: GET ---- */
    if (strcmp(path, "/") == 0 || strcmp(path, "/index.html") == 0) {
        if (!get) return send_method_not_allowed(c, "GET");
        /* Not copied: the page is const (in flash); streamed in pieces */
        return send_reply(c, "200 OK", "text/html; charset=utf-8", "",
                          index_html, sizeof index_html, false);
    }
    if (strcmp(path, "/status") == 0) {
        if (!get) return send_method_not_allowed(c, "GET");
        return send_status(c);
    }
    if (strcmp(path, "/pixels") == 0) {
        if (!get) return send_method_not_allowed(c, "GET");
        return send_pixels(c);
    }

    /* ---- Actions: POST, from our own page only ---- */
    bool action = strcmp(path, "/mode") == 0 || strcmp(path, "/pixels/set") == 0 ||
                  strcmp(path, "/pixels/reset") == 0 || strcmp(path, "/volume") == 0 ||
                  strcmp(path, "/playpause") == 0;
    if (!action) return send_json(c, "404 Not Found", "{\"error\":\"not found\"}");
    if (!post) return send_method_not_allowed(c, "POST");
    if (!same_origin(c->req, head_end)) {
        return send_json(c, "403 Forbidden", "{\"error\":\"cross-site request\"}");
    }

    if (strcmp(path, "/mode") == 0) {
        /* The main loop applies it on its next pass; the reply already shows
         * the new mode (app_state_target_mode includes the pending request) */
        app_state_request_next_mode();
        return send_status(c);
    }
    if (strcmp(path, "/volume") == 0) {
        /* Body: "up", "down", or a number VOLUME_MIN..VOLUME_MAX (clamped).
         * Applied by the main loop like the Vol+ / Vol- buttons (also shown on the LCD). */
        if (strcmp(body, "up") == 0) {
            app_state_request_volume_step(+1);
        } else if (strcmp(body, "down") == 0) {
            app_state_request_volume_step(-1);
        } else {
            char *end;
            long v = strtol(body, &end, 10);
            if (end == body || *end != '\0') {
                return send_json(c, "400 Bad Request",
                                 "{\"error\":\"body must be up, down or a number\"}");
            }
            app_state_request_volume((int)(v < -1000 ? -1000 : v > 1000 ? 1000 : v));
        }
        return send_status(c);
    }
    if (strcmp(path, "/playpause") == 0) {
        if (!bt_connected) {
            return send_json(c, "409 Conflict", "{\"error\":\"no Bluetooth device connected\"}");
        }
        app_state_request_play_pause();             /* the main loop sends it over AVRCP */
        return send_status(c);
    }
    if (strcmp(path, "/pixels/set") == 0) {
        uint32_t version;
        int count = pixels_set(body, &version);
        if (count < 0) return send_json(c, "400 Bad Request", "{\"error\":\"bad pixel data\"}");
        show_canvas();
        char reply[64];
        snprintf(reply, sizeof reply, "{\"ok\":true,\"set\":%d,\"version\":%lu}",
                 count, (unsigned long)version);
        return send_json(c, "200 OK", reply);
    }
    /* /pixels/reset */
    pixel_canvas_reset();
    show_canvas();
    return send_pixels(c);
}

/* Copies the next space-separated word of *s into out (at most out_size - 1
 * characters) and moves *s past it. Returns false if the word is empty or too long. */
static bool next_word(const char **s, char *out, size_t out_size) {
    size_t n = 0;
    while (**s && **s != ' ' && **s != '\r') {
        if (n + 1 >= out_size) return false;
        out[n++] = *(*s)++;
    }
    out[n] = '\0';
    while (**s == ' ') (*s)++;
    return n > 0;
}

/* Handles the request once it is complete; returns ERR_OK to keep waiting */
static err_t try_handle_request(conn_t *c) {
    char *head_end = strstr(c->req, "\r\n\r\n");
    if (!head_end) {
        if (c->len >= REQ_MAX - 1) {
            return send_json(c, "431 Request Header Fields Too Large", "{\"error\":\"headers too large\"}");
        }
        return ERR_OK;                                 /* headers not all here yet */
    }
    size_t head_len = (size_t)(head_end - c->req) + 4;

    size_t body_len = 0;
    char value[16];
    if (header_value(c->req, head_end, "Content-Length", value, sizeof value)) {
        body_len = strtoul(value, NULL, 10);
    }
    if (head_len + body_len > REQ_MAX - 1) {
        return send_json(c, "413 Content Too Large", "{\"error\":\"request too large\"}");
    }
    if (c->len < head_len + body_len) return ERR_OK;   /* body not all here yet */

    char *body = c->req + head_len;
    body[body_len] = '\0';

    /* Request line: METHOD SP PATH[?query] SP VERSION */
    char method[8], path[64];
    const char *s = c->req;
    if (!next_word(&s, method, sizeof method) || !next_word(&s, path, sizeof path)) {
        return send_json(c, "400 Bad Request", "{\"error\":\"bad request line\"}");
    }
    char *query = strchr(path, '?');
    if (query) *query = '\0';                          /* routes ignore the query */
    return route(c, method, path, head_end, body);
}

/* ====================================================================== */
/* lwIP callbacks                                                         */
/* ====================================================================== */

static err_t recv_cb(void *arg, struct tcp_pcb *pcb, struct pbuf *p, err_t err) {
    conn_t *c = arg;
    if (err != ERR_OK) {                    /* lwIP never does this today, but be safe */
        if (p) pbuf_free(p);
        return err;
    }
    if (!c) {                               /* not ours any more: just consume it */
        if (p) { tcp_recved(pcb, p->tot_len); pbuf_free(p); }
        return ERR_OK;
    }
    if (!p) return conn_close(c);           /* the client closed its side */

    tcp_recved(pcb, p->tot_len);
    if (c->state == CONN_READING) {
        u16_t room = (u16_t)(REQ_MAX - 1 - c->len);
        u16_t n = pbuf_copy_partial(p, c->req + c->len, room, 0);
        c->len += n;
        c->req[c->len] = '\0';
        c->idle_polls = 0;
        pbuf_free(p);
        return try_handle_request(c);
    }
    pbuf_free(p);                           /* already replying: ignore extra data */
    return ERR_OK;
}

static err_t sent_cb(void *arg, struct tcp_pcb *pcb, u16_t len) {
    (void)pcb;
    (void)len;
    conn_t *c = arg;
    if (!c || c->state != CONN_SENDING) return ERR_OK;
    c->idle_polls = 0;
    return conn_send_more(c);
}

/* Every POLL_INTERVAL: retry a stalled send, and drop connections that stopped */
static err_t poll_cb(void *arg, struct tcp_pcb *pcb) {
    conn_t *c = arg;
    if (!c) {                               /* orphaned pcb: shouldn't happen */
        tcp_abort(pcb);
        return ERR_ABRT;
    }
    if (++c->idle_polls >= IDLE_TIMEOUT_POLLS) {
        return conn_abort(c);               /* idle or stuck client */
    }
    if (c->state == CONN_SENDING) return conn_send_more(c);
    return ERR_OK;
}

/* lwIP already freed the pcb (reset by the client, or out of memory) */
static void err_cb(void *arg, err_t err) {
    (void)err;
    conn_t *c = arg;
    if (c) {
        c->state = CONN_FREE;
        c->pcb = NULL;
    }
}

static err_t accept_cb(void *arg, struct tcp_pcb *newpcb, err_t err) {
    (void)arg;
    if (err != ERR_OK || !newpcb) return ERR_VAL;

    conn_t *c = conn_alloc(newpcb);
    if (!c) {
        event_log("webserver: no free connection slot, refusing\n");
        tcp_abort(newpcb);
        return ERR_ABRT;
    }
    tcp_arg(newpcb, c);
    tcp_recv(newpcb, recv_cb);
    tcp_sent(newpcb, sent_cb);
    tcp_poll(newpcb, poll_cb, POLL_INTERVAL);
    tcp_err(newpcb, err_cb);
    return ERR_OK;
}

bool webserver_start(void) {
    /* Called from thread context (core 1 today): lwIP itself runs in core 0's IRQ */
    cyw43_arch_lwip_begin();

    struct tcp_pcb *pcb = tcp_new_ip_type(IPADDR_TYPE_ANY);
    if (!pcb) {
        cyw43_arch_lwip_end();
        event_log("webserver: tcp_new failed (out of memory)\n");
        return false;
    }

    err_t e = tcp_bind(pcb, IP_ANY_TYPE, WEBSERVER_PORT);
    if (e != ERR_OK) {
        tcp_close(pcb);             /* never connected, so this only frees it */
        cyw43_arch_lwip_end();
        event_log("webserver: tcp_bind to port %d failed (%d)\n", WEBSERVER_PORT, e);
        return false;
    }

    /* On success this frees pcb and returns a new, smaller listening pcb.
     * On failure it returns NULL and pcb is still ours to free. */
    struct tcp_pcb *listen_pcb = tcp_listen_with_backlog(pcb, WEBSERVER_BACKLOG);
    if (!listen_pcb) {
        tcp_close(pcb);
        cyw43_arch_lwip_end();
        event_log("webserver: tcp_listen failed (out of memory)\n");
        return false;
    }
    tcp_accept(listen_pcb, accept_cb);

    cyw43_arch_lwip_end();
    event_log("webserver: listening on port %d\n", WEBSERVER_PORT);
    return true;
}
