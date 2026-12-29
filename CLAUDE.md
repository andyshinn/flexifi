# Claude Code Memory - Flexifi Project

This file contains important project information and conventions for Claude Code to remember across sessions.

## Versioning and Release Management

### Version Tagging Convention
- **Use semantic versioning WITHOUT the 'v' prefix**: `1.0.1`, `1.2.0`, etc.
- **NOT**: `v1.0.1` (avoid the 'v' prefix)
- Example: `git tag 1.0.1` instead of `git tag v1.0.1`

### Release Process
One tag releases both versions. `.github/workflows/release.yml` tests it, publishes the Arduino library to
the PlatformIO Registry and the component to the ESP Component Registry, and creates the GitHub release.
Never publish by hand or from a branch.

1. Set the version in every manifest: `python3 tools/check_release.py --set X.X.X`
2. Add a section `## X.X.X - YYYY-MM-DD` to `RELEASE_NOTES.md`, breaking changes first. It becomes the text
   of the GitHub release. A pre-release such as `2.0.0-rc.1` may use the section of `2.0.0`.
3. Update the version in the install commands of the READMEs and `TROUBLESHOOTING.md`. PlatformIO finds a
   pre-release only by its exact version (`Flexifi@2.0.0-rc.1`, not `^`), and `^2.0.0` finds none. Then `python3 tools/check_release.py` and `python3 tools/check_docs.py`
4. Merge to `main` through a pull request, and wait for CI
5. Tag the commit on `main` and push only the tag: `git tag X.X.X && git push origin X.X.X`
6. Approve the `release` environment if it asks for a review
7. If a job fails, fix the cause and choose "Re-run failed jobs": what is already published is skipped.
   A published version can never be replaced. If the code must change, release a new version.

## Build and Development

### Asset Management
- Web assets (HTML/CSS/JS) are embedded in the Arduino library with `tools/embed_assets.py`, by hand; the ESP-IDF component embeds `web/` itself
- Source files are in `web/` directory
- Generated embedded assets are in `arduino/src/generated/`
- To regenerate assets: `uv run --no-project --python 3.13 --with "$(grep '^minify-html==' requirements.txt)" python tools/embed_assets.py`
- CI fails if the generated files are stale

### Packages
- `library.json` (`export`) and `idf_component.yml` (`files`) decide what is published; `tools/check_package.py` checks it
- Arduino: `pio pkg pack`, then `tools/build_arduino_examples.sh <archive>` builds the examples from it
- ESP-IDF: `compote component pack --name flexifi`, then `tools/build_idf_examples.sh esp32 <new folder> <archive>`
- `idf/local/flexifi` lets the ESP-IDF examples use a checkout of any name, because ESP-IDF names a component after its folder

### Test Project Structure
- `arduino/test_project/` contains local development environment
- Uses NeoPixel RGB LED for status indication
- NeoPixel power pin configuration: `NEOPIXEL_POWER_PIN = 2`
- ESP_LOG debugging enabled for comprehensive logging

### Build Commands
- **Build**: `pio run` (from test_project directory)
- **Upload**: `pio run -t upload`
- **Clean build**: `pio run -t clean`

### Configuration Macros
- **FLEXIFI_SCAN_THROTTLE_TIME**: Scan throttling time in milliseconds (default: 5000ms)
- **FLEXIFI_CONNECT_TIMEOUT**: WiFi connection timeout (default: 15000ms)
- **FLEXIFI_PORTAL_TIMEOUT**: Portal auto-shutdown timeout (default: 300000ms)
- **FLEXIFI_DEBUG_LEVEL**: Debug logging level 1-4 (default: 2)

## Hardware Configuration

### NeoPixel Status LED
- Data pin: `NEOPIXEL_PIN = 0`
- Power pin: `NEOPIXEL_POWER_PIN = 2` (must be pulled high)
- Count: `NEOPIXEL_COUNT = 1`
- Colors indicate WiFi and portal states

## Code Conventions

### Logging
- Use `ESP_LOG*` methods instead of `Serial.print*`
- Log levels: `ESP_LOGI`, `ESP_LOGD`, `ESP_LOGW`, `ESP_LOGE`
- Tag format: `static const char* TAG = "ComponentName";`

### Network Management
- WiFi profiles saved with `autoConnect = true` for automatic reconnection
- **Direct-connect auto-connect**: Attempts connection to saved profiles without scanning first
- Scan throttling: `FLEXIFI_SCAN_THROTTLE_TIME` between scans
- WebSocket + HTTP fallback for real-time updates
- Auto-connect retry delay bypassed for first connection attempt
- Scanning only triggered after all direct connections fail

## UI/UX Design Patterns

### Captive Portal Optimization
- Compact layout for macOS captive portal window constraints
- Inline button layout to save vertical space
- Side-by-side form fields (labels left, inputs right)
- Status color coding: yellow (scanning), red (errors), green (success)

### Network Display
- Hide "No networks found" during active scanning
- Show "Scanning..." with spinner during operations
- Disable scan button during active scans
- Manual connection form hidden behind "Enter Manually" toggle
- CSS signal strength indicators with color coding (red → orange → yellow → green)
- **Auto-select workflow**: Clicking network automatically fills SSID and focuses password field

### Signal Strength Visualization
- **CSS-based bars**: 5 bars with percentage heights (20%, 40%, 60%, 80%, 100%)
- **Granular 0-5 scale**: More detailed signal quality representation
- **Realistic RSSI mapping**: Tuned for real-world WiFi signal ranges
  - 5 bars: Green (≥ -30 dBm, exceptional signal)
  - 4 bars: Yellow-Green (≥ -50 dBm, excellent signal)
  - 3 bars: Yellow-Orange (≥ -60 dBm, good signal)
  - 2 bars: Red-Orange (≥ -70 dBm, fair signal)
  - 1 bar: Red (≥ -80 dBm, poor signal)
  - 0 bars: Dim red (< -80 dBm, very poor signal)
- **Color-bar consistency**: Colors always match the number of active bars
- **Enhanced animations**: 
  - Simplified scale-only animation to avoid color conflicts
  - Staggered timing for smooth visual introduction
  - Individual bar delays (0.05s, 0.1s, 0.15s, 0.2s, 0.25s)
- **Opacity system**: Active bars at full opacity, inactive bars at 20% opacity
- **Professional styling**: Rounded corners, proper spacing, transform origins
- **Debug logging**: Console output shows RSSI → Strength → Color mapping

## Known Issues and Debugging

### Network Display Problems
- If networks found on serial but not in web interface:
  1. Check browser console for JavaScript errors
  2. Verify WebSocket connection status
  3. Check `/networks.json` endpoint response
  4. Enable debug logging in `portal.js`

### Common Debug Steps
1. Check ESP_LOG output on serial console
2. Use browser developer tools console
3. Verify WebSocket connection in Network tab
4. Test `/networks.json` endpoint directly

## Development Environment

### Required Dependencies
- PlatformIO for ESP32 development
- `uv` for Python tools (`minify-html`, PlatformIO), with the versions in `requirements.txt`
- ESP-IDF 6.1.1 for the component

### Key Files
- `library.json` - PlatformIO library configuration
- `idf_component.yml` - ESP-IDF component configuration
- `RELEASE_NOTES.md` - Version changelog
- `tools/check_release.py` - Version check and bump
- `.github/workflows/` - CI and release
- `tools/embed_assets.py` - Asset embedding tool

## Architecture Notes

### Component Structure (Arduino)
- `Flexifi` - Main manager class
- `PortalWebServer` - Web server and WebSocket handling
- `StorageManager` - Dual storage (LittleFS + NVS)
- `TemplateManager` - Template system with variable injection
- `FlexifiParameter` - Custom parameter system

### Storage Strategy (Arduino)
- LittleFS for file-based storage with automatic fallback to NVS
- WiFi credentials stored as profiles with priority system
- Custom parameters persisted separately from WiFi settings

Last updated: 2026-12-27