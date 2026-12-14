# WiFi Component

## Description

The WiFi component connects the Pico W to a Wi-Fi network (station mode) without blocking, so Bluetooth audio keeps playing while it connects. Once connected, the Pico's IP address is shown on the LCD and the web server can start.

The network name and password come from `Components/config/wifi_secrets.h`, which is git-ignored. If that file is missing, the build stops with an error telling you to copy `wifi_secrets.example.h`.

Connection states (`wifi_state_t`):

| State | Meaning |
|---|---|
| `WIFI_IDLE` | `wifi_start()` hasn't been called yet. |
| `WIFI_CONNECTING` | Joining the network or waiting for an IP address from DHCP. |
| `WIFI_CONNECTED` | Link is up with an IP address. |
| `WIFI_FAILED` | Gave up: couldn't start, wrong password, or the join failed. |

## Important Functions

| Function | What it does |
|---|---|
| `wifi_start(ssid, password)` | Starts joining the network (WPA2, or an open network if `password` is NULL). Call once, after `cyw43_arch_init()`. Returns false if the connection couldn't be started. |
| `wifi_poll()` | Checks the link and returns the current state. Each change is logged once with `event_log`. Call regularly, for example every 100 ms. |
| `wifi_ip_address()` | The Pico's IPv4 address (lwIP byte order), or 0 if not connected. |

Call these from thread context (main loop or core 1), not from an lwIP or BTstack callback.
