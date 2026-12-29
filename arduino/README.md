# Flexifi for Arduino

A captive-portal Wi-Fi manager for ESP32 that uses your `AsyncWebServer`. For plain ESP-IDF, see the
[ESP-IDF component](https://github.com/andyshinn/flexifi/blob/main/idf/README.md).

## Install

Flexifi needs PlatformIO. The Arduino IDE is not supported since 2.0.0.

```ini
[env:esp32dev]
platform = espressif32
board = esp32dev
framework = arduino
lib_deps = andyshinn/Flexifi@2.0.0-rc.1
```

This also installs ESPAsyncWebServer, AsyncTCP and ArduinoJson 6. The web pages are part of the library;
there is no build step for them. To use the development version, replace the last line with
`lib_deps = https://github.com/andyshinn/flexifi.git`.

## Use

The [root README](https://github.com/andyshinn/flexifi/blob/main/README.md#arduino) has a short sketch.
In every sketch:

- Call `init()` before anything that reads or writes saved networks. Without it, they are not found.
- Call `loop()` from your `loop()`.
- Start the server yourself with `server.begin()`.
- Save the network yourself, with `addWiFiProfile()` in `onConfigSave()`. Without that, a network chosen in
  the portal is used by `autoConnect()` only if none was saved before.
- `autoConnect()` tries one network, the one with the highest priority. To try another
  one, call `connectToWiFi()` in `onConnectFailed()`.
- Open the portal yourself with `startPortal()`: Flexifi does not do it when a connection fails. It closes
  after 5 minutes, or the time set with `setPortalTimeout()`.

Examples:

- [basic_usage](https://github.com/andyshinn/flexifi/tree/main/arduino/examples/basic_usage): a simple portal
- [advanced_callbacks](https://github.com/andyshinn/flexifi/tree/main/arduino/examples/advanced_callbacks): all events, and your own logic
- [state_machine](https://github.com/andyshinn/flexifi/tree/main/arduino/examples/state_machine): connection handling as a state machine
- [wifi_profiles](https://github.com/andyshinn/flexifi/tree/main/arduino/examples/wifi_profiles): several networks with priorities

## Methods

[`Flexifi.h`](https://github.com/andyshinn/flexifi/blob/main/arduino/src/Flexifi.h) has all of them.

```cpp
// Portal
bool startPortal(const String& apName, const String& apPassword = "");
void stopPortal();
bool isPortalActive() const;
String getGeneratedPassword() const;
void setTemplate(const String& templateName);         // modern (default), classic or minimal
void setCustomTemplate(const String& htmlTemplate);
void setPortalTimeout(unsigned long timeout);         // ms
void setConnectTimeout(unsigned long timeout);        // ms

// Connection
bool autoConnect();                                   // false if it did not start an attempt
bool connectToWiFi(const String& ssid, const String& password);
WiFiState getWiFiState() const;
bool scanNetworks(bool bypassThrottle = false);
String getNetworksJSON() const;

// Saved networks, at most 10
bool addWiFiProfile(const String& ssid, const String& password, int priority = 50);
bool deleteWiFiProfile(const String& ssid);
int getWiFiProfileCount() const;
void clearAllWiFiProfiles();

// Your own settings
void addParameter(const String& id, const String& label, const String& defaultValue = "", int maxLength = 40);
void addParameter(FlexifiParameter* parameter);
String getParameterValue(const String& id) const;
```

Events:

```cpp
portal.onPortalStart([]() {});
portal.onPortalStop([]() {});
portal.onConnectStart([](const String& ssid) {});
portal.onWiFiConnect([](const String& ssid) {});
portal.onConnectFailed([](const String& ssid) {});
portal.onWiFiDisconnect([]() {});
portal.onScanComplete([](int networkCount) {});
portal.onConfigSave([](const String& ssid, const String& password) {});
```

## Your own settings

Parameters are extra fields on the setup page. Add them after `init()`, which makes their saved values
available:

```cpp
#include <FlexifiParameter.h>

portal.init();
portal.addParameter("mqtt_host", "MQTT server", "mqtt.example.com");
portal.addParameter(new FlexifiParameter("mqtt_password", "MQTT password", "", 64, ParameterType::PASSWORD));

String host = portal.getParameterValue("mqtt_host");
```

- Submitted values are checked for type, length and required fields. An invalid one is refused with a
  message on the page.
- A password field never contains the saved value. Left empty, it keeps that value.
- Ids must differ in their first 13 characters: the rest is cut off when a value is saved.

## Portal password

Without a password, the portal is an open network. `Flexifi portal(&server, true)` generates one of 8
letters and digits, without characters that look alike. It is used when `startPortal()` gets no password.
Show it on a display with `getGeneratedPassword()`; with both
[debug flags](#build-flags) at 3, it is also logged every 30 seconds.

## Custom template

```cpp
portal.setCustomTemplate(R"(
<!DOCTYPE html>
<html>
<head><title>{{TITLE}}</title></head>
<body>
    <h1>{{TITLE}}</h1>
    <form method="post" action="/connect">
        <input name="ssid" placeholder="Network" required>
        <input name="password" type="password" placeholder="Password">
        {{CUSTOM_PARAMETERS}}
        <button>Connect</button>
    </form>
</body>
</html>
)");
```

Without a script, the browser shows the JSON answer of `/connect`, and does not send a checkbox that is
not checked. The placeholders are `{{TITLE}}`, `{{STATUS}}`, `{{NETWORKS}}` and `{{CUSTOM_PARAMETERS}}`. The script of the
built-in pages is not available to a custom template, neither as `/portal.js` nor as `{{JS_PORTAL}}`.
Your own `<script>` is removed unless it contains the text `scanNetworks`, such as the name of a function.

## Build flags

A `#define` in the sketch does not reach the library. Set these in `platformio.ini`:

```ini
build_flags =
    -DFLEXIFI_DEBUG_LEVEL=3
    -DCORE_DEBUG_LEVEL=3
```

| Flag | Default | |
| --- | --- | --- |
| `FLEXIFI_DEBUG_LEVEL` | 2 | 0 none, 1 errors, 2 warnings, 3 info, 4 debug |
| `FLEXIFI_CONNECT_TIMEOUT` | 15000 | ms |
| `FLEXIFI_PORTAL_TIMEOUT` | 300000 | ms |
| `FLEXIFI_SCAN_THROTTLE_TIME` | 5000 | ms between scans |
| `FLEXIFI_PASSWORD_LOG_INTERVAL` | 30000 | ms |
| `FLEXIFI_FORCE_LITTLEFS`, `FLEXIFI_FORCE_NVS` | off | storage to try first |
| `FLEXIFI_DISABLE_LITTLEFS`, `FLEXIFI_DISABLE_NVS` | off | leave one storage out |
| `FLEXIFI_DISABLE_WEBSOCKET` | off | the page uses HTTP only |
| `FLEXIFI_MDNS` | off | `http://<name>.local`, see `setMDNSHostname()` |

## HTTP and WebSocket

| Route | |
| --- | --- |
| `GET /`, `GET /portal` | the page |
| `GET /scan` | start a scan |
| `GET /networks.json` | networks found |
| `POST /connect` | form fields `ssid`, `password` and your parameters |
| `GET /status` | state of the portal and the connection |
| `POST /reset` | forget the networks |
| `/ws` | WebSocket |

Other addresses redirect to the page while the portal is open. The WebSocket sends
`{"type": ..., "data": ...}` with the types `scan_complete`, `status_update`, `connect_start`,
`connect_success` and `connect_failed`.

## Problems

See [Troubleshooting](https://github.com/andyshinn/flexifi/blob/main/TROUBLESHOOTING.md).
