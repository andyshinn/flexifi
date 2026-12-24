#include "esp_event.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "flexifi.hpp"
#include "nvs_flash.h"

static const char* TAG = "basic";
static flexifi::Flexifi wifi;

extern "C" void app_main() {
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());

    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.max_uri_handlers = 16;    // the portal needs 7
    config.lru_purge_enable = true;  // phones open many connections
    httpd_handle_t server = nullptr;
    ESP_ERROR_CHECK(httpd_start(&server, &config));

    ESP_ERROR_CHECK(
        wifi.begin({.server = server, .hostname = "flexifi", .ap_ssid = "Flexifi-Setup"},
                   {
                       .portal_started =
                           [](const std::string& ssid, const std::string&) {
                               ESP_LOGI(TAG, "join '%s' to set up Wi-Fi", ssid.c_str());
                           },
                       .portal_stopped = [] { ESP_LOGI(TAG, "portal stopped"); },
                       .connected =
                           [](const std::string& ssid, const std::string& ip) {
                               ESP_LOGI(TAG, "connected to '%s' as %s", ssid.c_str(), ip.c_str());
                           },
                       .disconnected = [] { ESP_LOGI(TAG, "disconnected"); },
                       .connect_failed =
                           [](const std::string& ssid) {
                               ESP_LOGW(TAG, "could not connect to '%s'", ssid.c_str());
                           },
                   }));
    ESP_ERROR_CHECK(wifi.start());
}
