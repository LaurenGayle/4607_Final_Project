#include <stdio.h>
#include "pico/stdlib.h"
#include "pico/cyw43_arch.h"
#include "lwip/netif.h"
#include "lwip/ip4_addr.h"

// printf with a "[seconds.tenths]" timestamp (time since start-up) prefixed
#define LOG(fmt, ...) do { \
        uint32_t _ms = to_ms_since_boot(get_absolute_time()); \
        printf("[%6lu.%lu] " fmt, (unsigned long)(_ms / 1000), (unsigned long)((_ms % 1000) / 100), ##__VA_ARGS__); \
    } while (0)

#define WIFI_SSID "wustl-2.0"   // Open network (no password); device must be registered by MAC

static const char *link_status_str(int status) {
    switch (status) {
        case CYW43_LINK_DOWN:    return "link down";
        case CYW43_LINK_JOIN:    return "joining";
        case CYW43_LINK_NOIP:    return "connected, waiting for IP";
        case CYW43_LINK_UP:      return "connected (link up)";
        case CYW43_LINK_FAIL:    return "connection failed";
        case CYW43_LINK_NONET:   return "no matching SSID found";
        case CYW43_LINK_BADAUTH: return "authentication failure";
        default:                 return "unknown";
    }
}

int main()
{
    stdio_init_all();

    // Initialise the Wi-Fi chip
    if (cyw43_arch_init()) {
        LOG("Wi-Fi init failed\n");
        return -1;
    }

    // Example to turn on the Pico W LED
    cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, 1);

    // Bring up the Wi-Fi interface (station mode) so the MAC is read from the chip's OTP
    cyw43_arch_enable_sta_mode();

    uint8_t mac[6];
    cyw43_wifi_get_mac(&cyw43_state, CYW43_ITF_STA, mac);

    // Start connecting; progress is reported in the loop below
    LOG("Connecting to %s...\n", WIFI_SSID);
    if (cyw43_arch_wifi_connect_async(WIFI_SSID, NULL, CYW43_AUTH_OPEN)) {
        LOG("Failed to start connection\n");
    }

    while (true) {
        LOG("MAC: %02X:%02X:%02X:%02X:%02X:%02X\n",
               mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);

        int status = cyw43_tcpip_link_status(&cyw43_state, CYW43_ITF_STA);
        LOG("Wi-Fi status (%s): %s\n", WIFI_SSID, link_status_str(status));

        if (status == CYW43_LINK_UP) {
            LOG("IP address: %s\n", ip4addr_ntoa(netif_ip4_addr(netif_default)));
        } else if (status == CYW43_LINK_FAIL || status == CYW43_LINK_NONET ||
                   status == CYW43_LINK_BADAUTH || status == CYW43_LINK_DOWN) {
            // Retry the connection
            cyw43_arch_wifi_connect_async(WIFI_SSID, NULL, CYW43_AUTH_OPEN);
        }

        sleep_ms(1000);
    }
}
