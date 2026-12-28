# Flexifi

Modern async captive portal WiFi manager for ESP32 that combines the best features from existing libraries while solving their key limitations.

## Claude Assistant

Flexifi was mostly developed with the help of Claude, an AI assistant by Anthropic. It provided a majority of the code and suggestions throughout the development process. This statement is included to acknowledge the role of AI in enhancing the development experience. Check out [CLAUDE.md](CLAUDE.md) for more details on how Claude assisted in the development of Flexifi and [docs/PLAN.md](docs/PLAN.md) for the initial project plan.

## Features

- **AsyncWebServer Integration** - Uses your existing AsyncWebServer instance
- **Dual Communication Protocol** - WebSocket-driven real-time updates with GET/POST fallback
- **Flexible Storage System** - LittleFS primary with NVS fallback
- **Multiple Templates** - Modern, Classic, Minimal, and Custom template support
- **Event-Driven Architecture** - Rich callback system for all portal states
- **Non-blocking Operation** - Fully async design for responsive performance
- **Automatic Password Generation** - Optional secure password generation for captive portal

## Quick Start

### Installation

Using PlatformIO:

```ini
[env:esp32dev]
platform = espressif32
board = esp32dev
framework = arduino
lib_deps =
    esp32async/ESPAsyncWebServer@^3.7.0
    bblanchon/ArduinoJson@^6.21.0
    Flexifi
    # Or for development: https://github.com/andyshinn/flexifi.git
```

**Note**: Web assets are automatically embedded during library installation via the postinstall script.

### Basic Usage

```cpp
#include <WiFi.h>
#include <ESPAsyncWebServer.h>
#include <Flexifi.h>

AsyncWebServer server(80);
Flexifi portal(&server);  // Or portal(&server, true) for password generation

void setup() {
    Serial.begin(115200);

    // Configure callbacks
    portal.onWiFiConnect([](const String& ssid) {
        Serial.printf("Connected to: %s\n", ssid.c_str());
        portal.stopPortal();
    });

    // Try to load saved configuration
    if (!portal.loadConfig()) {
        // No saved config, start portal
        portal.startPortal("MyDevice-Setup");
    }

    server.begin();
}

void loop() {
    portal.loop();
}
```

## Templates

Flexifi includes three built-in responsive templates:

### Modern Template (Default)
- Clean Material Design-inspired interface
- Dark/light mode support
- Animated connection progress
- Mobile-first responsive layout

### Classic Template
- Traditional form-based layout
- Bootstrap-style components
- Broad browser compatibility

### Minimal Template
- Ultra-lightweight design (< 5KB)
- Essential features only
- Perfect for memory-constrained projects

### Custom Templates
```cpp
String customHTML = R"(
<!DOCTYPE html>
<html>
<head><title>{{TITLE}}</title></head>
<body>
    <h1>My Custom Portal</h1>
    <div id="networks">{{NETWORKS}}</div>
    <div id="status">{{STATUS}}</div>
    <script src="/portal.js"></script>
</body>
</html>
)";

portal.setCustomTemplate(customHTML);
```

## Password Generation

Flexifi can automatically generate secure passwords for the captive portal:

```cpp
// Enable password generation in constructor
Flexifi portal(&server, true);

void setup() {
    // Start portal without specifying password - uses generated one
    portal.startPortal("MyDevice-Setup");
    
    // Get generated password for display (e.g., LCD screen)
    String password = portal.getGeneratedPassword();
    Serial.printf("Portal Password: %s\n", password.c_str());
}
```

### Configuration

```cpp
// Customize password logging interval (default: 30 seconds)
#define FLEXIFI_PASSWORD_LOG_INTERVAL 60000  // 60 seconds
```

The generated password:
- Uses 8 alphanumeric characters (0-9, A-Z, a-z)
- Logged periodically to serial output while portal is active
- Available via `getGeneratedPassword()` for external display
- Only used when no password is provided to `startPortal()`

## API Reference

### Core Methods

```cpp
// Portal Management
bool startPortal(const String& apName, const String& apPassword = "");
void stopPortal();
bool isPortalActive();
String getGeneratedPassword();  // Get auto-generated password

// Configuration
void setTemplate(const String& templateName);
void setCustomTemplate(const String& htmlTemplate);
bool saveConfig();
bool loadConfig();
void clearConfig();

// Network Management
void scanNetworks();
bool connectToWiFi(const String& ssid, const String& password);
String getNetworksJSON();
WiFiState getWiFiState();
```

### Event Callbacks

```cpp
// Portal events
portal.onPortalStart([]() { /* Portal started */ });
portal.onPortalStop([]() { /* Portal stopped */ });

// WiFi events
portal.onWiFiConnect([](const String& ssid) { /* Connected */ });
portal.onWiFiDisconnect([]() { /* Disconnected */ });
portal.onConnectStart([](const String& ssid) { /* Connecting... */ });
portal.onConnectFailed([](const String& ssid) { /* Failed */ });

// Scan events
portal.onScanComplete([](int count) { /* Scan done */ });

// Configuration events
portal.onConfigSave([](const String& ssid, const String& password) {
    /* Config saved */
});
```

## Configuration Options

### Compile-time Configuration

```cpp
// Storage configuration
#define FLEXIFI_FORCE_LITTLEFS    // Force LittleFS usage
#define FLEXIFI_FORCE_NVS         // Force NVS usage
#define FLEXIFI_DISABLE_LITTLEFS  // Disable LittleFS support
#define FLEXIFI_DISABLE_NVS       // Disable NVS support

// Feature configuration
#define FLEXIFI_DISABLE_WEBSOCKET // Disable WebSocket support

// Debug configuration
#define FLEXIFI_DEBUG_LEVEL 3     // 0=None, 1=Error, 2=Warn, 3=Info, 4=Debug

// Network configuration
#define FLEXIFI_SCAN_TIMEOUT 10000    // WiFi scan timeout (ms)
#define FLEXIFI_CONNECT_TIMEOUT 15000 // Connection timeout (ms)
#define FLEXIFI_PORTAL_TIMEOUT 300000 // Portal timeout (ms)

// Password generation
#define FLEXIFI_PASSWORD_LOG_INTERVAL 30000 // Password log interval (ms)
```

### Dependency Issues

If you encounter dependency conflicts, specify exact packages:

```ini
[env:esp32dev]
lib_deps =
    esp32async/ESPAsyncWebServer@^3.7.0  # Specify owner to avoid conflicts
    bblanchon/ArduinoJson@^6.21.0        # Official ArduinoJson package
    Flexifi
```

### Runtime Configuration

```cpp
portal.setPortalTimeout(300000);   // 5 minutes
portal.setConnectTimeout(15000);   // 15 seconds
```

## ESP-IDF Component

This repository is also a component for plain ESP-IDF 6.1 or later, on ESP32 and ESP32-S3. It does not
use the Arduino core or any library outside ESP-IDF. The API is in
[`idf/include/flexifi.hpp`](idf/include/flexifi.hpp), and a complete program is in
[`idf/examples/basic`](idf/examples/basic):

```bash
cd idf/examples/basic
idf.py set-target esp32   # or esp32s3
idf.py build flash monitor
```

To use a checkout in your own project, add it to `EXTRA_COMPONENT_DIRS`. The folder must be named
`flexifi`.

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

Your server needs port 80, seven free slots in `max_uri_handlers`, and `lru_purge_enable = true`.
Set `CONFIG_HTTPD_MAX_REQ_HDR_LEN=1024`, because some browsers send long headers.

The host tests in `idf/test` need only CMake and a C++20 compiler; its `CMakeLists.txt` has the command.

Not supported in the ESP-IDF component:

- Custom parameters
- Custom templates (the modern, classic and minimal templates are included)
- mDNS
- LittleFS storage
- WebSocket updates (the page polls over HTTP)
- Networks saved by the Arduino library: they are not read

## WebSocket Communication

Flexifi uses WebSocket for real-time communication with automatic fallback to HTTP.

### Message Format

```json
{
    "type": "scan_complete|connect_start|connect_success|connect_failed|status_update",
    "data": {
        "networks": [...],
        "status": "scanning|connecting|connected|disconnected",
        "message": "Human readable status"
    }
}
```

### REST API Fallback

```
GET  /                  - Portal main page
GET  /scan              - Scan networks (JSON)
POST /connect           - Connect to network
GET  /status            - Connection status
POST /reset             - Reset configuration
GET  /networks.json     - Network list (JSON)
```

## Examples

- **[basic_usage](arduino/examples/basic_usage/)** - Simple portal setup
- **[advanced_callbacks](arduino/examples/advanced_callbacks/)** - Event handling and custom logic
- **[custom_template](arduino/examples/custom_template/)** - Custom UI templates
- **[multi_server](arduino/examples/multi_server/)** - Using with existing web server

## Storage System

Flexifi uses a dual storage system for maximum reliability:

### LittleFS (Primary)
- JSON-formatted credential storage
- Configuration file management
- Automatic partition management

### NVS (Fallback)
- Key-value credential storage
- Namespace isolation
- Flash wear leveling

### Automatic Failover
The library automatically handles storage initialization and failover between systems.

## Troubleshooting

For detailed troubleshooting information, see [TROUBLESHOOTING.md](TROUBLESHOOTING.md).

### Quick Fixes

**Dependency conflicts:**
```ini
lib_deps =
    esp32async/ESPAsyncWebServer@^3.7.0  # Specify exact package
    bblanchon/ArduinoJson@^6.21.0
    Flexifi
```

**Assets not found:**
```bash
python3 tools/embed_assets.py
```

**Enable debug logging:**
```cpp
#define FLEXIFI_DEBUG_LEVEL 4
#include <Flexifi.h>
```

## Contributing

Contributions are welcome! Please see [CONTRIBUTING.md](CONTRIBUTING.md) for guidelines.

## License

MIT License - see [LICENSE](LICENSE) file for details.

## Acknowledgments

Inspired by and improves upon:
- WiFiManager
- NetWizard
- EasyWifi

Built with modern C++ practices and async-first design principles.
