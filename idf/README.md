# Flexifi for ESP-IDF

A component for ESP-IDF 6.1 or later that keeps a device on Wi-Fi and opens a captive portal when it has
no working network. It does not use the Arduino core or any library outside ESP-IDF. For Arduino, see the
[Arduino library](https://github.com/andyshinn/flexifi/blob/main/arduino/README.md).

It supports ESP32 and ESP32-S3. Only ESP32 is tested on hardware; for ESP32-S3 we only check that it builds.

## Install

```bash
idf.py add-dependency "andyshinn/flexifi^2.0.0-rc.1"
```

Or start from the example:

```bash
idf.py create-project-from-example "andyshinn/flexifi^2.0.0-rc.1:basic"
```

To use a checkout instead, add its `idf/local` folder to your project's `CMakeLists.txt`, before
`project()`. The checkout may have any name.

```cmake
set(EXTRA_COMPONENT_DIRS "/path/to/checkout/idf/local")
```

## Use

[`flexifi.hpp`](https://github.com/andyshinn/flexifi/blob/main/idf/include/flexifi.hpp) describes every
option, method and callback. The
[basic example](https://github.com/andyshinn/flexifi/tree/main/idf/examples/basic) is a complete program.

Initialize NVS, `esp_netif` and the default event loop first. Your HTTP server needs port 80, seven free
slots in `max_uri_handlers`, and `lru_purge_enable = true`. Set `CONFIG_HTTPD_MAX_REQ_HDR_LEN=1024`,
because some browsers send long headers.

What it does:

- Saves up to 10 networks in NVS, each only after it has connected. It tries them by priority, newest
  first when equal, and opens the setup portal if there are none or all fail twice.
- Reconnects after a drop with a growing delay of up to 60 seconds, without opening the portal. While the
  portal is open, it retries saved networks only when nobody has joined the portal.
- Shares your `esp_http_server`. The portal adds its routes and a redirecting 404 handler while it is
  open. When it closes, the 404 handler is back to the default, so install yours again in
  `portal_stopped`.
- Closes the portal 15 seconds after a connection, so the page can show the new address.
  `portal_timeout_ms` applies only while a network is saved; with none, the portal stays open.
- Lists nearby networks with `scan()`, which shares one scan with the portal. Use it instead of
  `esp_wifi_scan_start()`.

## Your own settings

Parameters are extra fields on the setup page:

```cpp
flexifi::Parameter host;
host.id = "mqtt_host";
host.label = "MQTT server";
host.default_value = "mqtt.example.com";
host.required = true;

flexifi::Parameter password;
password.id = "mqtt_password";
password.label = "MQTT password";
password.type = flexifi::FieldType::Password;

flexifi::Options options;
options.server = server;
options.parameters = {host, password};
ESP_ERROR_CHECK(wifi.begin(options, callbacks));

std::string saved_host = wifi.parameter("mqtt_host");  // or the default
```

[`parameter.hpp`](https://github.com/andyshinn/flexifi/blob/main/common/flexifi/parameter.hpp) lists the
field types and the rules for an id.

- The values are saved once the submitted network connects, before the `connected` callback runs. If the
  connection fails, or a value is invalid, nothing changes.
- A password field never contains the saved value. Left empty, it keeps that value.
- `forget_parameters()` erases the saved values. `forget_all()` and the page's reset button erase only the
  networks, so a factory reset needs both methods.

## Pages

`Options::theme` selects a built-in page: `modern`, `classic` or `minimal`.

To send your own page instead, set `Options::page` to a complete HTML page. It is sent unchanged, so it has
no placeholders, and is not copied, so it must outlive the object. It may be compressed with gzip, which
suits a page embedded with `EMBED_FILES`:

```cpp
extern const char page_start[] asm("_binary_setup_html_gz_start");
extern const char page_end[] asm("_binary_setup_html_gz_end");

options.page = {page_start, static_cast<size_t>(page_end - page_start)};
options.page_gzip = true;
```

The page uses the routes in [API.md](https://github.com/andyshinn/flexifi/blob/main/API.md). The
[own_page example](https://github.com/andyshinn/flexifi/tree/main/idf/examples/own_page) is a complete
program.

An app with its own page can leave the built-in ones out of the firmware: disable
`CONFIG_FLEXIFI_BUILTIN_PAGES` in `menuconfig`. `begin()` then fails if `Options::page` is empty.

## Not included

- mDNS
- LittleFS storage
- WebSocket updates: the page asks for the status over HTTP
- Reading networks saved by the Arduino library

## Tests

The host tests need only CMake and a C++20 compiler. From the root of the repository:

```bash
cmake -S idf/test -B build/idf-test && cmake --build build/idf-test && ctest --test-dir build/idf-test --output-on-failure
```
