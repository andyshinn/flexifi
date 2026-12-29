#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "esp_err.h"
#include "esp_http_server.h"
#include "flexifi/parameter.hpp"

namespace flexifi {

enum class WifiState : uint8_t { Disconnected, Connecting, Connected };

struct Options {
    // Running server on port 80, owned by the app; it must outlive this object. While active, the
    // portal adds a redirecting 404 handler and seven routes: "/", "/portal", "/scan", "/status",
    // "/networks.json", "/connect" and "/reset". It removes them when it stops.
    // They answer only on the setup network; elsewhere those URLs, and unknown ones, get a 404.
    httpd_handle_t server = nullptr;
    std::string hostname = {};
    std::string ap_ssid = "Flexifi-Setup";
    std::string ap_password = {};    // empty: open network, unless generate_password is set
    bool generate_password = false;  // random on each portal start
    std::string title = "Flexifi Setup";
    std::string theme = "modern";  // modern, classic or minimal
    // The app's own complete page, used instead of a theme and sent unchanged; see API.md. It is
    // not copied, so it must outlive this object. Required if CONFIG_FLEXIFI_BUILTIN_PAGES is off.
    std::string_view page = {};
    bool page_gzip = false;  // the page is gzip-compressed
    // 0: never. Applies only while a network is saved: with none, the portal is the only way in, so
    // it stays open.
    uint32_t portal_timeout_ms = 300000;
    uint32_t connect_timeout_ms = 15000;
    // The app's own fields on the setup page. begin() fails if an ID is invalid or used twice, if a
    // max_length is 0, or if 512 plus `id.size() + 2 + 3 * max_length` of each exceeds 9999.
    std::vector<Parameter> parameters = {};
};

struct SavedNetwork {
    std::string ssid;
    int priority = 50;
};

struct ScanNetwork {
    std::string ssid;
    int8_t rssi;
    bool secured;
};

// Callbacks run on Flexifi's own task, never in an HTTP handler or the event loop, so they may
// call back into Flexifi.
struct Callbacks {
    std::function<void(const std::string& ap_ssid, const std::string& ap_password)> portal_started =
        nullptr;
    std::function<void()> portal_stopped = nullptr;
    std::function<void(const std::string& ssid, const std::string& ip)> connected = nullptr;
    std::function<void()> disconnected = nullptr;
    std::function<void(const std::string& ssid)> connect_failed = nullptr;
};

// One instance per device. The app must first init NVS, esp_netif and the default event loop.
// Methods are safe to call from any task and do not wait for the network.
class Flexifi {
  public:
    Flexifi();
    // Waits for Flexifi's task and the HTTP server. Never destroy it in a Flexifi callback or an
    // HTTP handler: that deadlocks.
    ~Flexifi();
    Flexifi(const Flexifi&) = delete;
    Flexifi& operator=(const Flexifi&) = delete;

    // Initializes Wi-Fi. Does not connect.
    esp_err_t begin(Options options, Callbacks callbacks);

    // Try saved networks by priority, twice; open the portal if there are none or all fail. After a
    // later disconnect, reconnect with backoff and do not open the portal.
    esp_err_t start();

    // Connect, and save the network only once it works. Used by the portal and by Improv.
    // The result arrives through connected or connect_failed.
    esp_err_t connect(const std::string& ssid, const std::string& password);

    esp_err_t start_portal();
    esp_err_t stop_portal();
    bool portal_active() const;

    WifiState state() const;
    std::string ssid() const;
    std::string ip() const;

    // List nearby networks, strongest first, one entry per name and at most 20. Works with the
    // portal open or closed, and joins a scan that is already running. Returns ESP_ERR_NO_MEM if
    // too many calls are waiting. If this returns ESP_OK, `done` runs exactly once on Flexifi's
    // task. It gets ESP_ERR_WIFI_STATE and no networks if a connection attempt is in progress or
    // cancels the scan, or ESP_ERR_TIMEOUT after 15 s without a result. Do not call
    // esp_wifi_scan_start() yourself.
    esp_err_t scan(std::function<void(esp_err_t, const std::vector<ScanNetwork>&)> done);

    // Passwords are never returned.
    std::vector<SavedNetwork> saved_networks() const;
    // Done later on Flexifi's task. If flash cannot be written, the error is logged and the network
    // stays in saved_networks(). An attempt in progress may still connect, but is not saved.
    esp_err_t forget(const std::string& ssid);
    esp_err_t forget_all();

    // The saved value of one of Options::parameters, or its default. Empty if it is not declared.
    // The setup page saves new values once its connection works, just before `connected`.
    std::string parameter(const std::string& id) const;
    // Back to the defaults; the methods above only forget networks. Done later on Flexifi's task.
    // If flash cannot be written, the error is logged and the values stay. An attempt in progress
    // does not save its values.
    esp_err_t forget_parameters();

  private:
    struct Impl;
    Impl* impl_;
};

}  // namespace flexifi
