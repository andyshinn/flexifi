// The parts of ESP-IDF that core.cpp and network_store.cpp use, for host tests. Nothing runs by
// itself: the test owns the clock, handles the queue, and posts the Wi-Fi events.
#pragma once

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <map>
#include <string>
#include <vector>

namespace fake {
inline int64_t now_ms = 1000;
inline int portal_clients = 0;
inline int connects = 0;
inline bool portal_open = false;

// Messages to the HTTP server's task, which only runs while another task waits or in serve().
struct Work {
    int64_t at;
    void (*run)(void*);
    void* arg;
};
inline constexpr int kServerSlots = 6;
inline std::vector<Work> work;
// For the next messages: after how many ms each copy arrives. {} is lost; the default is {0}.
inline std::deque<std::vector<int64_t>> deliveries;
inline int64_t server_busy_until = 0;
inline int server_slots = kServerSlots;  // a lost message never gives its slot back
inline int queued_work = 0;

inline auto next_work() {
    return std::min_element(work.begin(), work.end(), [](const Work& a, const Work& b) {
        return a.at < b.at;
    });
}
// Runs what has arrived by now.
inline void serve() {
    while (now_ms >= server_busy_until && !work.empty() && next_work()->at <= now_ms) {
        const Work next = *next_work();
        work.erase(next_work());
        next.run(next.arg);
        server_slots = std::min(server_slots + 1, kServerSlots);
    }
}
}  // namespace fake

using esp_err_t = int;
inline constexpr esp_err_t ESP_OK = 0, ESP_FAIL = -1, ESP_ERR_NO_MEM = 0x101,
                           ESP_ERR_INVALID_ARG = 0x102, ESP_ERR_INVALID_STATE = 0x103,
                           ESP_ERR_NOT_FOUND = 0x105, ESP_ERR_TIMEOUT = 0x107,
                           ESP_ERR_NOT_FINISHED = 0x10C, ESP_ERR_WIFI_STATE = 0x3006;
inline const char* esp_err_to_name(esp_err_t) {
    return "error";
}
template <typename... Args>
void fake_log(const Args&...) {}
#define ESP_LOGE(...) fake_log(__VA_ARGS__)
#define ESP_LOGW(...) fake_log(__VA_ARGS__)
#define ESP_LOGI(...) fake_log(__VA_ARGS__)
#define ESP_ERROR_CHECK_WITHOUT_ABORT(x) (void)(x)
#define ESP_RETURN_ON_FALSE(condition, error, ...) \
    do {                                           \
        if (!(condition))                          \
            return error;                          \
    } while (0)
#define ESP_RETURN_ON_ERROR(x, ...)  \
    do {                             \
        const esp_err_t error = (x); \
        if (error != ESP_OK)         \
            return error;            \
    } while (0)

inline int64_t esp_timer_get_time() {
    return fake::now_ms * 1000;
}
inline uint32_t esp_random() {
    return 4;
}

// FreeRTOS, with 1 ms ticks
using TickType_t = uint32_t;
using BaseType_t = int;
inline constexpr BaseType_t pdTRUE = 1, pdPASS = 1;
inline constexpr TickType_t portMAX_DELAY = UINT32_MAX;
#define pdMS_TO_TICKS(ms) static_cast<TickType_t>(ms)
struct FakeQueue {
    size_t capacity, item_size;
    std::deque<std::vector<char>> items;
};
using QueueHandle_t = FakeQueue*;
using SemaphoreHandle_t = int*;
inline QueueHandle_t xQueueCreate(size_t capacity, size_t item_size) {
    return new FakeQueue{capacity, item_size, {}};
}
inline void vQueueDelete(QueueHandle_t queue) {
    delete queue;
}
inline size_t uxQueueSpacesAvailable(QueueHandle_t queue) {
    return queue->capacity - queue->items.size();
}
inline BaseType_t xQueueSend(QueueHandle_t queue, const void* item, TickType_t) {
    if (uxQueueSpacesAvailable(queue) == 0)
        return 0;
    const char* bytes = static_cast<const char*>(item);
    queue->items.emplace_back(bytes, bytes + queue->item_size);
    return pdTRUE;
}
inline BaseType_t xQueueReceive(QueueHandle_t queue, void* item, TickType_t) {
    if (queue->items.empty())
        return 0;
    memcpy(item, queue->items.front().data(), queue->item_size);
    queue->items.pop_front();
    return pdTRUE;
}
inline SemaphoreHandle_t xSemaphoreCreateBinary() {
    return new int(0);
}
inline void vSemaphoreDelete(SemaphoreHandle_t semaphore) {
    delete semaphore;
}
inline BaseType_t xSemaphoreGive(SemaphoreHandle_t semaphore) {
    if (*semaphore)
        return 0;
    *semaphore = 1;
    return pdTRUE;
}
inline BaseType_t xSemaphoreTake(SemaphoreHandle_t semaphore, TickType_t ticks) {
    const int64_t end = ticks == portMAX_DELAY ? INT64_MAX : fake::now_ms + ticks;
    while (true) {
        fake::serve();
        if (*semaphore) {
            *semaphore = 0;
            return pdTRUE;
        }
        int64_t next = INT64_MAX;
        if (!fake::work.empty())
            next = std::max(fake::next_work()->at, fake::server_busy_until);
        if (next == INT64_MAX && end == INT64_MAX) {
            printf("a task waits for ever\n");
            exit(1);
        }
        fake::now_ms = std::min(next, end);
        if (next > end)
            return 0;
    }
}
using TaskFunction_t = void (*)(void*);
inline BaseType_t
xTaskCreatePinnedToCore(TaskFunction_t, const char*, uint32_t, void*, int, void*, int) {
    return pdPASS;
}
inline void vTaskDelete(void*) {}
inline void vTaskDelay(TickType_t ticks) {
    fake::now_ms += ticks;
    fake::serve();
}

// Events
using esp_event_base_t = const char*;
using esp_event_handler_instance_t = int*;
using esp_event_handler_t = void (*)(void*, esp_event_base_t, int32_t, void*);
// Compared by address, so every source file must see the same arrays.
inline const char WIFI_EVENT[] = "wifi", IP_EVENT[] = "ip";
inline constexpr int ESP_EVENT_ANY_ID = -1;
enum { WIFI_EVENT_SCAN_DONE, WIFI_EVENT_STA_DISCONNECTED, WIFI_EVENT_AP_START };
enum { IP_EVENT_STA_GOT_IP, IP_EVENT_STA_LOST_IP };
inline esp_err_t esp_event_handler_instance_register(esp_event_base_t,
                                                     int,
                                                     esp_event_handler_t,
                                                     void*,
                                                     esp_event_handler_instance_t*) {
    return ESP_OK;
}
inline void esp_event_handler_instance_unregister(esp_event_base_t,
                                                  int,
                                                  esp_event_handler_instance_t) {}

// Network interfaces
struct esp_netif_t {};
struct esp_ip4_addr_t {
    uint32_t addr;
};
struct esp_netif_ip_info_t {
    esp_ip4_addr_t ip;
};
struct ip_event_got_ip_t {
    esp_netif_ip_info_t ip_info;
};
#define IPSTR "%d"
#define IP2STR(ip) static_cast<int>((ip)->addr)
enum { ESP_NETIF_OP_SET, ESP_NETIF_CAPTIVEPORTAL_URI };
inline esp_netif_t* esp_netif_create_default_wifi_sta() {
    return nullptr;
}
inline esp_netif_t* esp_netif_create_default_wifi_ap() {
    return nullptr;
}
inline void esp_netif_destroy_default_wifi(void*) {}
inline esp_err_t esp_netif_set_hostname(esp_netif_t*, const char*) {
    return ESP_OK;
}
inline esp_err_t esp_netif_get_ip_info(esp_netif_t*, esp_netif_ip_info_t* info) {
    info->ip.addr = 1;
    return ESP_OK;
}
inline esp_err_t esp_netif_dhcps_option(esp_netif_t*, int, int, void*, uint32_t) {
    return ESP_OK;
}
inline char* esp_ip4addr_ntoa(const esp_ip4_addr_t* ip, char* out, int size) {
    snprintf(out, size, "%u", static_cast<unsigned>(ip->addr));
    return out;
}

// Wi-Fi
enum wifi_auth_mode_t { WIFI_AUTH_OPEN, WIFI_AUTH_WPA2_PSK };
enum { WIFI_MODE_STA, WIFI_MODE_APSTA };
enum { WIFI_IF_STA, WIFI_IF_AP };
enum { WIFI_STORAGE_RAM, WIFI_ALL_CHANNEL_SCAN, WIFI_CONNECT_AP_BY_SIGNAL, WPA3_SAE_PWE_BOTH };
inline constexpr uint32_t WIFI_REASON_ROAMING = 207;
struct wifi_init_config_t {};
#define WIFI_INIT_CONFIG_DEFAULT() \
    {                              \
    }
struct wifi_sta_list_t {
    int num;
};
struct wifi_ap_record_t {
    uint8_t ssid[33];
    int8_t rssi;
    wifi_auth_mode_t authmode;
};
struct wifi_event_sta_disconnected_t {
    uint8_t reason;
};
struct wifi_event_sta_scan_done_t {
    uint32_t status;
};
struct wifi_config_t {
    struct {
        uint8_t ssid[32], password[64];
        int scan_method, sort_method, failure_retry_cnt, sae_pwe_h2e;
        struct {
            bool capable;
        } pmf_cfg;
    } sta;
    struct {
        uint8_t ssid[32], password[64];
        uint8_t ssid_len, channel, max_connection;
        wifi_auth_mode_t authmode;
    } ap;
};
inline esp_err_t esp_wifi_init(const wifi_init_config_t*) {
    return ESP_OK;
}
inline esp_err_t esp_wifi_deinit() {
    return ESP_OK;
}
inline esp_err_t esp_wifi_start() {
    return ESP_OK;
}
inline esp_err_t esp_wifi_stop() {
    return ESP_OK;
}
inline esp_err_t esp_wifi_set_storage(int) {
    return ESP_OK;
}
inline esp_err_t esp_wifi_set_mode(int mode) {
    fake::portal_open = mode == WIFI_MODE_APSTA;
    return ESP_OK;
}
inline esp_err_t esp_wifi_set_config(int, wifi_config_t*) {
    return ESP_OK;
}
inline esp_err_t esp_wifi_connect() {
    fake::connects++;
    return ESP_OK;
}
inline esp_err_t esp_wifi_disconnect() {
    return ESP_OK;
}
inline esp_err_t esp_wifi_scan_start(const void*, bool) {
    return ESP_OK;
}
inline esp_err_t esp_wifi_scan_stop() {
    return ESP_OK;
}
inline esp_err_t esp_wifi_scan_get_ap_record(wifi_ap_record_t*) {
    return ESP_FAIL;
}
inline esp_err_t esp_wifi_clear_ap_list() {
    return ESP_OK;
}
inline esp_err_t esp_wifi_ap_get_sta_list(wifi_sta_list_t* list) {
    list->num = fake::portal_clients;
    return ESP_OK;
}

// HTTP server
using httpd_handle_t = void*;
inline esp_err_t httpd_queue_work(httpd_handle_t, void (*work)(void*), void* arg) {
    if (fake::server_slots == 0)
        return ESP_FAIL;
    fake::server_slots--;
    fake::queued_work++;
    std::vector<int64_t> copies = {0};
    if (!fake::deliveries.empty()) {
        copies = fake::deliveries.front();
        fake::deliveries.pop_front();
    }
    for (int64_t delay : copies)
        fake::work.push_back({fake::now_ms + delay, work, arg});
    return ESP_OK;
}

// NVS, which outlives the object under test like a restart. Every namespace is one flat list.
namespace fake {
inline std::map<std::string, std::string> nvs;
inline bool nvs_fails = false;  // writing
}  // namespace fake
using nvs_handle_t = int;
enum { NVS_READONLY, NVS_READWRITE };
inline constexpr esp_err_t ESP_ERR_NVS_NOT_FOUND = 0x1102, ESP_ERR_NVS_KEY_TOO_LONG = 0x1109,
                           ESP_ERR_NVS_INVALID_LENGTH = 0x110C;
inline esp_err_t nvs_open(const char*, int, nvs_handle_t* handle) {
    *handle = 1;
    return ESP_OK;
}
inline esp_err_t nvs_get_blob(nvs_handle_t, const char* key, void* out, size_t* size) {
    const auto entry = fake::nvs.find(key);
    if (entry == fake::nvs.end())
        return ESP_ERR_NVS_NOT_FOUND;
    const size_t room = *size;
    *size = entry->second.size();
    if (!out)
        return ESP_OK;
    if (room < *size)
        return ESP_ERR_NVS_INVALID_LENGTH;
    memcpy(out, entry->second.data(), *size);
    return ESP_OK;
}
inline esp_err_t nvs_set_blob(nvs_handle_t, const char* key, const void* data, size_t size) {
    if (strlen(key) > 15)
        return ESP_ERR_NVS_KEY_TOO_LONG;
    if (fake::nvs_fails)
        return ESP_FAIL;
    fake::nvs[key].assign(static_cast<const char*>(data), size);
    return ESP_OK;
}
inline esp_err_t nvs_erase_key(nvs_handle_t, const char* key) {
    if (fake::nvs_fails)
        return ESP_FAIL;
    return fake::nvs.erase(key) ? ESP_OK : ESP_ERR_NVS_NOT_FOUND;
}
inline esp_err_t nvs_commit(nvs_handle_t) {
    return ESP_OK;
}
inline void nvs_close(nvs_handle_t) {}
