#pragma once

#include <mutex>
#include <string>
#include <vector>

#include "dns_responder.hpp"
#include "esp_event.h"
#include "esp_netif.h"
#include "flexifi.hpp"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "network_store.hpp"
#include "parameter_store.hpp"

namespace flexifi {

using ScanDone = std::function<void(esp_err_t, const std::vector<ScanNetwork>&)>;

// What the setup page needs to know. `connect_*` describe the latest connect() call.
struct PortalStatus {
    WifiState wifi;
    std::string ssid;
    std::string ip;
    bool scanning;
    const char* connect_state;  // "none", "connecting", "connected" or "failed"
    const char* reset_state;    // "none", "pending", "done" or "failed"
};

// Public methods run on any task: they read the shared state or post a message. Everything else
// runs on the task started by begin().
class Core {
  public:
    ~Core();
    esp_err_t begin(Options options, Callbacks callbacks);
    esp_err_t start() {
        return post({.event = Event::Start});
    }
    // `parameters` are saved together with the network.
    esp_err_t connect(const std::string& ssid,
                      const std::string& password,
                      ParameterValues parameters = {});
    esp_err_t start_portal() {
        return post({.event = Event::StartPortal});
    }
    esp_err_t stop_portal() {
        return post({.event = Event::StopPortal});
    }
    esp_err_t forget(const std::string& ssid);
    esp_err_t forget_all();
    std::string parameter(const std::string& id) const;
    esp_err_t forget_parameters() {
        return post({.event = Event::ForgetParameters});
    }
    // Reads the app's fields of a /connect body. Returns what is wrong, for the user, or nothing.
    std::string read_parameters(std::string_view body, ParameterValues& values) const;

    esp_err_t scan(ScanDone done);

    bool portal_active() const;
    WifiState state() const;
    std::string ssid() const;
    std::string ip() const;
    std::vector<SavedNetwork> saved_networks() const;

    const Options& options() const {
        return options_;
    }
    PortalStatus portal_status() const;
    std::vector<ScanNetwork> scan_results() const;
    // ESP_ERR_NOT_FINISHED if the last scan was too recent; wait_ms says for how long.
    esp_err_t request_scan(uint32_t& wait_ms);

    uint32_t registered_routes = 0;  // only touched on the HTTP server's task

  private:
    enum class Event : uint8_t {
        Start,
        Connect,
        StartPortal,
        StopPortal,
        Forget,
        ForgetAll,
        ForgetParameters,
        Scan,
        StaDisconnected,
        GotIp,
        LostIp,
        ScanDone,
        ApStarted,
        Quit,
    };
    struct Message {
        Event event;
        uint32_t value = 0;
        char ssid[kMaxSsid + 1] = {};
        char password[kMaxPassword + 1] = {};
    };
    enum class Link : uint8_t { Idle, Stopping, Connecting, Connected };
    struct Attempt {
        Network network;
        uint32_t request = 0;  // connect() call it belongs to; 0: a saved network
        bool save = true;
        ParameterValues parameters = {};  // submitted with it
    };
    // Calls are numbered, so a late result is not taken for that of a newer call.
    struct Requests {
        uint32_t latest = 0;
        uint32_t finished = 0;
        bool ok = false;
        const char* state(const char* pending, const char* success) const {
            return latest == 0 ? "none" : finished != latest ? pending : ok ? success : "failed";
        }
    };

    static void on_event(void* arg, esp_event_base_t base, int32_t id, void* data);
    esp_err_t post(const Message& message, bool from_event = false);
    void run();
    bool handle_messages(TickType_t wait);
    TickType_t ticks_to_deadline() const;
    void check_deadlines();
    void handle(const Message& message);

    void begin_round();
    void try_next_saved();
    void schedule_retry();
    void begin_attempt(Attempt attempt);
    void connect_now();
    void attempt_failed();
    void link_up(uint32_t ip);
    void link_down();
    void release_radio();
    void set_state(WifiState state, const std::string& ssid = {}, const std::string& ip = {});
    void finish_request(Requests& requests, uint32_t request, bool ok);
    void forget_saved(const std::string* ssid, uint32_t request);
    void save_parameters(ParameterValues submitted);
    void forget_saved_parameters();

    void open_portal();
    void close_portal();
    void cancel_linger();
    void run_on_server(void (*work)(Core&));
    void scan_if_possible();
    void collect_scan(bool ok);
    void finish_scan(esp_err_t err, const std::vector<ScanNetwork>& networks = {});
    bool scan_has_waiters() const;
    bool has_saved_networks() const;

    Options options_;
    Callbacks callbacks_;
    esp_netif_t* sta_ = nullptr;
    esp_netif_t* ap_ = nullptr;
    bool wifi_ready_ = false;
    esp_event_handler_instance_t wifi_events_ = nullptr;
    esp_event_handler_instance_t ip_events_ = nullptr;
    QueueHandle_t queue_ = nullptr;
    SemaphoreHandle_t done_ = nullptr;         // given when the task ends
    SemaphoreHandle_t server_done_ = nullptr;  // given after work on the HTTP server's task
    char portal_uri_[32] = {};                 // the DHCP server keeps a pointer to it

    // Only used by the task. Times are in ms; 0 means not set.
    Link link_ = Link::Idle;
    bool radio_busy_ = false;     // a "disconnected" event is still to come
    bool disconnecting_ = false;  // and we asked for it
    Attempt attempt_;
    size_t next_saved_ = 0;
    bool auto_connect_ = false;
    int rounds_before_portal_ = 0;  // 0: do not open it
    uint32_t backoff_ms_ = 0;
    int64_t attempt_deadline_ = 0;
    int64_t retry_at_ = 0;
    int64_t portal_timeout_at_ = 0;
    int64_t close_portal_at_ = 0;  // set by a new connection
    int64_t scan_deadline_ = 0;    // its events could be lost
    bool scan_wanted_ = false;
    bool scan_running_ = false;
    DnsResponder dns_;

    // Shared, guarded by mutex_.
    mutable std::mutex mutex_;
    WifiState state_ = WifiState::Disconnected;
    std::string ssid_;
    std::string ip_;
    std::vector<Network> saved_;
    std::vector<ScanNetwork> scan_results_;
    std::vector<ScanDone> scan_waiters_;
    bool portal_active_ = false;
    bool scanning_ = false;
    int64_t last_scan_ = 0;
    ParameterValues parameters_;  // saved ones
    Requests connects_;
    ParameterValues submitted_;  // with connect() call connects_.latest, until the task takes them
    Requests resets_;
};

// portal_http.cpp. Both run on the HTTP server's task, so no request is in progress.
void register_routes(Core& core);
void unregister_routes(Core& core);

}  // namespace flexifi
