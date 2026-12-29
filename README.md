# Flexifi

Wi-Fi setup for ESP32 through a captive portal. When a device knows no working network, it opens its own;
a phone that joins it gets a page to choose a network and enter the password. Flexifi saves the network
and connects to it from then on. The page can also ask for your own settings, such as a server address.

There are two versions, with the same pages and the same release number:

| | [Arduino library](https://github.com/andyshinn/flexifi/blob/main/arduino/README.md) | [ESP-IDF component](https://github.com/andyshinn/flexifi/blob/main/idf/README.md) |
| --- | --- | --- |
| For | PlatformIO with the Arduino framework | ESP-IDF 6.1 or later, without Arduino |
| Language | C++11 | C++20 |
| Web server | your `AsyncWebServer` | your `esp_http_server` |
| Needs | ESPAsyncWebServer, AsyncTCP, ArduinoJson | nothing outside ESP-IDF |
| Runs in | your `loop()` | its own task |
| Saves in | LittleFS, or NVS | NVS |
| Opens the portal | when your sketch says so | by itself, when no saved network works |
| Page updates | WebSocket, or HTTP | HTTP |
| Own page | HTML template with placeholders | complete page, plain or gzip |
| Own settings | yes | yes |
| mDNS | optional | no |

They do not read each other's saved networks. The Arduino IDE is not supported since 2.0.0.

## Arduino

In `platformio.ini`:

```ini
[env:esp32dev]
platform = espressif32
board = esp32dev
framework = arduino
lib_deps = andyshinn/Flexifi@2.0.0-rc.1
```

```cpp
#include <ESPAsyncWebServer.h>
#include <Flexifi.h>
#include <WiFi.h>

AsyncWebServer server(80);
Flexifi portal(&server);

void setup() {
    portal.onWiFiConnect([](const String& ssid) { portal.stopPortal(); });
    portal.onConfigSave([](const String& ssid, const String& password) {
        portal.clearAllWiFiProfiles();  // keep only the latest network
        portal.addWiFiProfile(ssid, password);
    });
    portal.onConnectFailed([](const String& ssid) { portal.startPortal("MyDevice-Setup"); });
    portal.init();
    if (!portal.autoConnect()) {  // nothing saved yet
        portal.startPortal("MyDevice-Setup");
    }
    server.begin();
}

void loop() {
    portal.loop();
}
```

More in the [Arduino documentation](https://github.com/andyshinn/flexifi/blob/main/arduino/README.md) and
the [examples](https://github.com/andyshinn/flexifi/tree/main/arduino/examples).

## ESP-IDF

```bash
idf.py add-dependency "andyshinn/flexifi^2.0.0-rc.1"
```

Set `CONFIG_HTTPD_MAX_REQ_HDR_LEN=1024` in `sdkconfig.defaults`, because some browsers send long headers.
Once NVS, `esp_netif` and the default event loop are initialized:

```cpp
#include "flexifi.hpp"

static flexifi::Flexifi wifi;

httpd_config_t config = HTTPD_DEFAULT_CONFIG();
config.max_uri_handlers = 16;    // the portal needs 7
config.lru_purge_enable = true;  // phones open many connections
httpd_handle_t server = nullptr;
ESP_ERROR_CHECK(httpd_start(&server, &config));

ESP_ERROR_CHECK(wifi.begin({.server = server, .ap_ssid = "MyDevice-Setup"}, {}));
ESP_ERROR_CHECK(wifi.start());
```

A complete program is in the
[basic example](https://github.com/andyshinn/flexifi/tree/main/idf/examples/basic). More in the
[ESP-IDF documentation](https://github.com/andyshinn/flexifi/blob/main/idf/README.md).

## Links

- [Release notes](https://github.com/andyshinn/flexifi/blob/main/RELEASE_NOTES.md), with what breaks when
  you update from 1.x
- [HTTP interface of the ESP-IDF component](https://github.com/andyshinn/flexifi/blob/main/API.md), for
  your own page
- [Troubleshooting](https://github.com/andyshinn/flexifi/blob/main/TROUBLESHOOTING.md) for the Arduino
  library
- [Issues](https://github.com/andyshinn/flexifi/issues)

Most of Flexifi was written with the help of Claude, an AI assistant by Anthropic.

[MIT license](https://github.com/andyshinn/flexifi/blob/main/LICENSE)
