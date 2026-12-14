/*
 * Wi-Fi (station mode): joins a network without blocking. See wifi.h.
 */

/* The link status and IP address come from lwIP's network interface */
#if !defined(CYW43_LWIP) || !CYW43_LWIP
#error "components_wifi needs lwIP: link a pico_cyw43_arch_lwip_* library in the app's CMakeLists.txt"
#endif

#include "pico/stdlib.h"
#include "pico/cyw43_arch.h"
#include "lwip/netif.h"
#include "event_log.h"
#include "wifi.h"

static wifi_state_t state = WIFI_IDLE;
static uint32_t ip_address;

bool wifi_start(const char *ssid, const char *password) {
    cyw43_arch_lwip_begin();
    cyw43_arch_enable_sta_mode();
    uint32_t auth = password ? CYW43_AUTH_WPA2_AES_PSK : CYW43_AUTH_OPEN;
    int err = cyw43_arch_wifi_connect_async(ssid, password, auth);
    cyw43_arch_lwip_end();

    if (err != 0) {
        state = WIFI_FAILED;
        event_log("[WIFI] Could not start connecting to \"%s\" (%d)\n", ssid, err);
        return false;
    }
    state = WIFI_CONNECTING;
    event_log("[WIFI] Connecting to \"%s\"...\n", ssid);
    return true;
}

wifi_state_t wifi_poll(void) {
    if (state != WIFI_CONNECTING) return state;     /* only waiting needs checking */

    /* Reads lwIP's netif state, which the lwIP IRQ on core 0 updates: hold its lock */
    cyw43_arch_lwip_begin();
    int link = cyw43_tcpip_link_status(&cyw43_state, CYW43_ITF_STA);
    uint32_t ip = (link == CYW43_LINK_UP) ? ip4_addr_get_u32(netif_ip4_addr(netif_default)) : 0;
    cyw43_arch_lwip_end();

    if (link == CYW43_LINK_UP) {
        ip_address = ip;
        state = WIFI_CONNECTED;
        event_log("[WIFI] Connected, IP %u.%u.%u.%u\n",
                  (unsigned)(ip & 0xFF), (unsigned)((ip >> 8) & 0xFF),
                  (unsigned)((ip >> 16) & 0xFF), (unsigned)((ip >> 24) & 0xFF));
    } else if (link == CYW43_LINK_FAIL || link == CYW43_LINK_BADAUTH) {
        state = WIFI_FAILED;
        event_log("[WIFI] Connection failed (%s)\n",
                  link == CYW43_LINK_BADAUTH ? "wrong password" : "join failed");
    }
    /* Anything else (joining, no IP yet, network not found yet): keep waiting */
    return state;
}

uint32_t wifi_ip_address(void) {
    return state == WIFI_CONNECTED ? ip_address : 0;
}
