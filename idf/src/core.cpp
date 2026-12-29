#include "core.hpp"

#include <algorithm>
#include <cstring>
#include <utility>

#include "esp_check.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "flexifi/password.hpp"
#include "sdkconfig.h"
#include "text.hpp"

namespace flexifi {
namespace {

const char* TAG = "flexifi";

constexpr int kQueueLength = 16;
constexpr int kReservedForEvents = 6;
constexpr uint32_t kTaskStack = 6144;  // app callbacks run on it too
// The first scan after a reset sometimes misses a network that is there.
constexpr int kRoundsBeforePortal = 2;
constexpr uint32_t kMinBackoffMs = 1000;
constexpr uint32_t kMaxBackoffMs = 60000;
constexpr uint32_t kPortalInUseRetryMs = 10000;
constexpr uint32_t kPortalLingerMs = 15000;
constexpr uint32_t kDisconnectTimeoutMs = 3000;
constexpr uint32_t kScanIntervalMs = 5000;
constexpr uint32_t kScanTimeoutMs = 15000;
constexpr size_t kMaxScanResults = 20;
constexpr size_t kMaxScanWaiters = 8;

int64_t now_ms() {
    return esp_timer_get_time() / 1000;
}

bool portal_has_clients() {
    wifi_sta_list_t clients;
    return esp_wifi_ap_get_sta_list(&clients) == ESP_OK && clients.num > 0;
}

}  // namespace

// ---------------------------------------------------------------- any task

esp_err_t Core::begin(Options options, Callbacks callbacks) {
    if (queue_)
        return ESP_ERR_INVALID_STATE;
#if !CONFIG_FLEXIFI_BUILTIN_PAGES
    ESP_RETURN_ON_FALSE(!options.page.empty(),
                        ESP_ERR_INVALID_ARG,
                        TAG,
                        "no setup page: set Options::page or enable CONFIG_FLEXIFI_BUILTIN_PAGES");
#endif
    const size_t password_size = options.ap_password.size();
    ESP_RETURN_ON_FALSE(options.server && !options.ap_ssid.empty() &&
                            options.ap_ssid.size() <= kMaxSsid &&
                            (password_size == 0 || (password_size >= 8 && password_size <= 63)),
                        ESP_ERR_INVALID_ARG,
                        TAG,
                        "invalid options");
    if (!valid_parameters(options.parameters))
        return ESP_ERR_INVALID_ARG;
    for (Parameter& p : options.parameters) {
        if (p.type == FieldType::Checkbox) {  // the default may also be "true", "yes" or empty
            Parameter must_be_checked = p;
            must_be_checked.required = true;
            p.default_value = parameter_error(must_be_checked, p.default_value).empty() ? "1" : "0";
        }
    }
    ParameterValues parameters = load_parameters(options.parameters);
    {
        std::lock_guard lock(mutex_);  // parameter() may already be called
        options_ = std::move(options);
        parameters_ = std::move(parameters);
    }
    callbacks_ = std::move(callbacks);
    saved_ = load_networks();

    queue_ = xQueueCreate(kQueueLength, sizeof(Message));
    ESP_RETURN_ON_FALSE(queue_, ESP_ERR_NO_MEM, TAG, "queue");

    sta_ = esp_netif_create_default_wifi_sta();
    ap_ = esp_netif_create_default_wifi_ap();
    if (!options_.hostname.empty()) {
        ESP_ERROR_CHECK_WITHOUT_ABORT(esp_netif_set_hostname(sta_, options_.hostname.c_str()));
    }
    esp_netif_ip_info_t ap_ip;
    ESP_RETURN_ON_ERROR(esp_netif_get_ip_info(ap_, &ap_ip), TAG, "AP address");
    snprintf(portal_uri_, sizeof(portal_uri_), "http://" IPSTR "/", IP2STR(&ap_ip.ip));
    ESP_RETURN_ON_ERROR(esp_netif_dhcps_option(ap_,
                                               ESP_NETIF_OP_SET,
                                               ESP_NETIF_CAPTIVEPORTAL_URI,
                                               portal_uri_,
                                               strlen(portal_uri_)),
                        TAG,
                        "DHCP option 114");

    const wifi_init_config_t wifi = WIFI_INIT_CONFIG_DEFAULT();
    ESP_RETURN_ON_ERROR(esp_wifi_init(&wifi), TAG, "esp_wifi_init");
    wifi_ready_ = true;
    // Registered after the default handlers, so the AP has its address when ours sees AP_START.
    ESP_RETURN_ON_ERROR(esp_event_handler_instance_register(WIFI_EVENT,
                                                            ESP_EVENT_ANY_ID,
                                                            on_event,
                                                            this,
                                                            &wifi_events_),
                        TAG,
                        "events");
    ESP_RETURN_ON_ERROR(esp_event_handler_instance_register(IP_EVENT,
                                                            ESP_EVENT_ANY_ID,
                                                            on_event,
                                                            this,
                                                            &ip_events_),
                        TAG,
                        "events");
    ESP_RETURN_ON_ERROR(esp_wifi_set_storage(WIFI_STORAGE_RAM), TAG, "storage");
    ESP_RETURN_ON_ERROR(esp_wifi_set_mode(WIFI_MODE_STA), TAG, "mode");
    ESP_RETURN_ON_ERROR(esp_wifi_start(), TAG, "esp_wifi_start");

    server_done_ = xSemaphoreCreateBinary();
    ESP_RETURN_ON_FALSE(server_done_, ESP_ERR_NO_MEM, TAG, "semaphore");
    done_ = xSemaphoreCreateBinary();
    ESP_RETURN_ON_FALSE(done_, ESP_ERR_NO_MEM, TAG, "semaphore");
    // Core 0, next to the Wi-Fi and lwIP tasks.
    const BaseType_t created = xTaskCreatePinnedToCore(
        [](void* self) {
            static_cast<Core*>(self)->run();
            xSemaphoreGive(static_cast<Core*>(self)->done_);
            vTaskDelete(nullptr);
        },
        "flexifi",
        kTaskStack,
        this,
        5,
        nullptr,
        0);
    if (created != pdPASS) {
        vSemaphoreDelete(done_);
        done_ = nullptr;
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

Core::~Core() {
    if (wifi_events_) {
        esp_event_handler_instance_unregister(WIFI_EVENT, ESP_EVENT_ANY_ID, wifi_events_);
    }
    if (ip_events_)
        esp_event_handler_instance_unregister(IP_EVENT, ESP_EVENT_ANY_ID, ip_events_);
    if (done_) {
        const Message quit{.event = Event::Quit};
        xQueueSend(queue_, &quit, portMAX_DELAY);
        xSemaphoreTake(done_, portMAX_DELAY);
        vSemaphoreDelete(done_);
    }
    if (server_done_)
        vSemaphoreDelete(server_done_);
    if (wifi_ready_) {
        esp_wifi_stop();
        esp_wifi_deinit();
    }
    if (ap_)
        esp_netif_destroy_default_wifi(ap_);
    if (sta_)
        esp_netif_destroy_default_wifi(sta_);
    if (queue_)
        vQueueDelete(queue_);
}

esp_err_t Core::post(const Message& message, bool from_event) {
    if (!done_ && !from_event)
        return ESP_ERR_INVALID_STATE;
    // Requests are refused before the queue is full: a lost Wi-Fi event would leave us stuck.
    if (!from_event && uxQueueSpacesAvailable(queue_) <= kReservedForEvents)
        return ESP_ERR_NO_MEM;
    if (xQueueSend(queue_, &message, from_event ? pdMS_TO_TICKS(1000) : 0) != pdTRUE) {
        ESP_LOGE(TAG, "queue full, message %d lost", static_cast<int>(message.event));
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

void Core::on_event(void* arg, esp_event_base_t base, int32_t id, void* data) {
    Message message{};
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        message.event = Event::StaDisconnected;
        message.value = static_cast<wifi_event_sta_disconnected_t*>(data)->reason;
        if (message.value == WIFI_REASON_ROAMING)
            return;  // the driver is already reconnecting
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_SCAN_DONE) {
        message.event = Event::ScanDone;
        message.value = static_cast<wifi_event_sta_scan_done_t*>(data)->status;
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_AP_START) {
        message.event = Event::ApStarted;
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        message.event = Event::GotIp;
        message.value = static_cast<ip_event_got_ip_t*>(data)->ip_info.ip.addr;
    } else if (base == IP_EVENT && id == IP_EVENT_STA_LOST_IP) {
        message.event = Event::LostIp;
    } else {
        return;
    }
    static_cast<Core*>(arg)->post(message, true);
}

esp_err_t Core::connect(const std::string& ssid,
                        const std::string& password,
                        ParameterValues parameters) {
    if (!valid_credentials(ssid, password))
        return ESP_ERR_INVALID_ARG;
    Message message{.event = Event::Connect};
    memcpy(message.ssid, ssid.data(), ssid.size());
    memcpy(message.password, password.data(), password.size());
    std::lock_guard lock(mutex_);
    message.value = connects_.latest + 1;
    const esp_err_t err = post(message);
    if (err == ESP_OK) {
        connects_.latest++;
        submitted_ = std::move(parameters);
    }
    return err;
}

esp_err_t Core::forget(const std::string& ssid) {
    {
        std::lock_guard lock(mutex_);
        if (std::none_of(saved_.begin(), saved_.end(), [&](const Network& n) {
                return n.ssid == ssid;
            })) {
            return ESP_ERR_NOT_FOUND;
        }
    }
    Message message{.event = Event::Forget};
    memcpy(message.ssid, ssid.data(), ssid.size());
    return post(message);
}

esp_err_t Core::forget_all() {
    std::lock_guard lock(mutex_);
    const esp_err_t err = post({.event = Event::ForgetAll, .value = resets_.latest + 1});
    if (err == ESP_OK)
        resets_.latest++;
    return err;
}

std::string Core::parameter(const std::string& id) const {
    std::lock_guard lock(mutex_);
    for (size_t i = 0; i < options_.parameters.size(); i++) {
        if (options_.parameters[i].id == id)
            return parameters_[i].value_or(options_.parameters[i].default_value);
    }
    return {};
}

std::string Core::read_parameters(std::string_view body, ParameterValues& values) const {
    const char* invalid = "Invalid request";
    values.assign(options_.parameters.size(), std::nullopt);
    for (size_t i = 0; i < values.size(); i++) {
        const Parameter& p = options_.parameters[i];
        std::string value;
        const FormField field = form_field(body, p.id, value);
        if (field == FormField::Missing)
            continue;
        if (field == FormField::Malformed)
            return invalid;
        // An empty password is only an error if there is none to keep.
        const bool keep = keeps_saved_value(p, value);
        if (keep && !parameter(p.id).empty())
            continue;
        if (!well_formed(p, value))
            return invalid;
        const std::string error = parameter_error(p, value);
        if (!error.empty())
            return error;
        if (!keep)
            values[i] = std::move(value);
    }
    return {};
}

bool Core::portal_active() const {
    std::lock_guard lock(mutex_);
    return portal_active_;
}

WifiState Core::state() const {
    std::lock_guard lock(mutex_);
    return state_;
}

std::string Core::ssid() const {
    std::lock_guard lock(mutex_);
    return ssid_;
}

std::string Core::ip() const {
    std::lock_guard lock(mutex_);
    return ip_;
}

std::vector<SavedNetwork> Core::saved_networks() const {
    std::lock_guard lock(mutex_);
    std::vector<SavedNetwork> networks;
    for (const Network& n : saved_)
        networks.push_back({n.ssid, n.priority});
    return networks;
}

PortalStatus Core::portal_status() const {
    std::lock_guard lock(mutex_);
    return {state_,
            ssid_,
            ip_,
            scanning_,
            connects_.state("connecting", "connected"),
            resets_.state("pending", "done")};
}

std::vector<ScanNetwork> Core::scan_results() const {
    std::lock_guard lock(mutex_);
    return scan_results_;
}

esp_err_t Core::request_scan(uint32_t& wait_ms) {
    std::lock_guard lock(mutex_);
    if (scanning_)
        return ESP_OK;
    const int64_t next = last_scan_ + kScanIntervalMs;
    if (last_scan_ != 0 && now_ms() < next) {
        wait_ms = next - now_ms();
        return ESP_ERR_NOT_FINISHED;
    }
    const esp_err_t err = post({.event = Event::Scan, .value = 1});
    scanning_ = err == ESP_OK;
    return err;
}

esp_err_t Core::scan(ScanDone done) {
    if (!done)
        return ESP_ERR_INVALID_ARG;
    std::lock_guard lock(mutex_);
    // The queue does not limit these: its messages are handled long before the scan ends.
    if (scan_waiters_.size() >= kMaxScanWaiters)
        return ESP_ERR_NO_MEM;
    const esp_err_t err = post({.event = Event::Scan});
    if (err == ESP_OK)
        scan_waiters_.push_back(std::move(done));
    return err;
}

bool Core::scan_has_waiters() const {
    std::lock_guard lock(mutex_);
    return !scan_waiters_.empty();
}

bool Core::has_saved_networks() const {
    std::lock_guard lock(mutex_);
    return !saved_.empty();
}

// ---------------------------------------------------------------- task

// Handles all messages, so that a deadline that passed while the task was held up, for example by a
// busy HTTP server, does not win over an event that came in time. False: the task must end.
bool Core::handle_messages(TickType_t wait) {
    Message message;
    while (xQueueReceive(queue_, &message, wait) == pdTRUE) {
        if (message.event == Event::Quit)
            return false;
        handle(message);
        wait = 0;
    }
    return true;
}

void Core::run() {
    while (handle_messages(ticks_to_deadline())) {
        check_deadlines();
        scan_if_possible();
    }
    close_portal();
    finish_scan(ESP_ERR_INVALID_STATE);
}

TickType_t Core::ticks_to_deadline() const {
    int64_t next = INT64_MAX;
    for (int64_t deadline :
         {attempt_deadline_, retry_at_, portal_timeout_at_, close_portal_at_, scan_deadline_}) {
        if (deadline != 0)
            next = std::min(next, deadline);
    }
    if (next == INT64_MAX)
        return portMAX_DELAY;
    const int64_t wait = std::clamp<int64_t>(next - now_ms(), 0, 60000);
    return pdMS_TO_TICKS(wait) + 1;
}

void Core::check_deadlines() {
    const int64_t now = now_ms();
    if (attempt_deadline_ != 0 && now >= attempt_deadline_) {
        attempt_deadline_ = 0;
        if (link_ == Link::Stopping) {
            radio_busy_ = false;
            disconnecting_ = false;
            connect_now();
        } else {
            if (radio_busy_) {
                ESP_LOGW(TAG,
                         "connecting to '%s' timed out",
                         printable(attempt_.network.ssid).c_str());
            }
            attempt_failed();
        }
    }
    if (scan_deadline_ != 0 && now >= scan_deadline_) {
        ESP_LOGE(TAG, "scan timed out");
        scan_deadline_ = 0;
        if (scan_running_) {
            esp_wifi_scan_stop();
        } else {  // it was waiting for a "disconnected" event
            radio_busy_ = false;
            disconnecting_ = false;
        }
        scan_running_ = false;
        scan_wanted_ = false;
        {
            std::lock_guard lock(mutex_);
            scanning_ = false;
        }
        finish_scan(ESP_ERR_TIMEOUT);
    }
    if (portal_timeout_at_ != 0 && now >= portal_timeout_at_) {
        // With nothing saved, the next saved network comes from a connection, which closes the
        // portal itself or, if it drops too soon, sets a new timeout.
        portal_timeout_at_ = 0;
        if (has_saved_networks())
            close_portal();
    }
    if (close_portal_at_ != 0 && now >= close_portal_at_)
        close_portal();
    if (retry_at_ != 0 && now >= retry_at_) {
        // Trying a network takes the radio off the AP's channel, so do not disturb a user.
        if (portal_active() && portal_has_clients()) {
            retry_at_ = now + kPortalInUseRetryMs;
        } else {
            begin_round();
        }
    }
}

void Core::handle(const Message& message) {
    switch (message.event) {
        case Event::Start:
            auto_connect_ = true;
            backoff_ms_ = kMinBackoffMs;
            rounds_before_portal_ = link_ == Link::Connected ? 0 : kRoundsBeforePortal;
            if (link_ == Link::Idle)
                begin_round();
            break;

        case Event::Connect: {
            const Attempt previous = std::move(attempt_);
            const bool interrupted = link_ == Link::Stopping || link_ == Link::Connecting;
            if (link_ == Link::Connected)
                link_down();
            Attempt attempt{{message.ssid, message.password}, message.value};
            {
                // Otherwise they belong to a newer call, which is already in the queue and will
                // replace this one.
                std::lock_guard lock(mutex_);
                if (message.value == connects_.latest)
                    attempt.parameters = std::move(submitted_);
            }
            begin_attempt(std::move(attempt));
            // Every connect() gets a result, also one that a newer call replaced.
            if (interrupted && previous.request != 0 && callbacks_.connect_failed) {
                callbacks_.connect_failed(previous.network.ssid);
            }
            break;
        }

        case Event::StartPortal:
            open_portal();
            break;
        case Event::StopPortal:
            close_portal();
            break;

        case Event::Forget: {
            const std::string ssid = message.ssid;
            forget_saved(&ssid, 0);
            break;
        }
        case Event::ForgetAll:
            forget_saved(nullptr, message.value);
            break;
        case Event::ForgetParameters:
            forget_saved_parameters();
            break;

        case Event::Scan:
            // A scan() whose scan ended before this message was handled already has its result.
            if (!scan_running_ && (message.value != 0 || scan_has_waiters()))
                scan_wanted_ = true;
            break;
        case Event::ScanDone:
            collect_scan(message.value == 0);
            break;

        case Event::StaDisconnected:
            radio_busy_ = false;
            disconnecting_ = false;
            if (link_ == Link::Stopping) {
                connect_now();
            } else if (link_ == Link::Connecting) {
                ESP_LOGW(TAG,
                         "connecting to '%s' failed, reason %u",
                         printable(attempt_.network.ssid).c_str(),
                         static_cast<unsigned>(message.value));
                attempt_failed();
            } else if (link_ == Link::Connected) {
                ESP_LOGW(TAG, "connection lost, reason %u", static_cast<unsigned>(message.value));
                link_down();
                schedule_retry();
            }
            break;

        case Event::GotIp:
            if (link_ == Link::Connecting || link_ == Link::Connected)
                link_up(message.value);
            break;

        case Event::LostIp:
            if (link_ == Link::Connected)
                release_radio();
            break;

        case Event::ApStarted:
            if (portal_active()) {
                ESP_ERROR_CHECK_WITHOUT_ABORT(dns_.start(ap_));
            }
            break;

        case Event::Quit:
            break;
    }
}

void Core::begin_round() {
    retry_at_ = 0;
    next_saved_ = 0;
    if (!has_saved_networks()) {
        rounds_before_portal_ = 0;
        open_portal();
    } else {
        try_next_saved();
    }
}

void Core::try_next_saved() {
    Attempt attempt;
    {
        std::lock_guard lock(mutex_);
        if (next_saved_ < saved_.size())
            attempt.network = saved_[next_saved_++];
    }
    if (!attempt.network.ssid.empty()) {
        begin_attempt(std::move(attempt));
        return;
    }
    if (rounds_before_portal_ > 0 && --rounds_before_portal_ == 0)
        open_portal();
    schedule_retry();
}

void Core::schedule_retry() {
    if (!auto_connect_)
        return;
    retry_at_ = now_ms() + backoff_ms_;
    backoff_ms_ = std::min(backoff_ms_ * 2, kMaxBackoffMs);
}

void Core::begin_attempt(Attempt attempt) {
    attempt_ = std::move(attempt);
    retry_at_ = 0;
    cancel_linger();
    set_state(WifiState::Connecting, attempt_.network.ssid);
    if (radio_busy_) {
        // Wait for the old connection's "disconnected" event, or it would look like this one
        // failed.
        link_ = Link::Stopping;
        attempt_deadline_ = now_ms() + kDisconnectTimeoutMs;
        release_radio();
    } else {
        connect_now();
    }
}

void Core::connect_now() {
    if (scan_running_) {
        esp_wifi_scan_stop();
        scan_running_ = false;
        scan_deadline_ = 0;
        // scan_if_possible() then reports the error to scan() callers.
        scan_wanted_ = portal_active() || scan_has_waiters();
        std::lock_guard lock(mutex_);
        scanning_ = scan_wanted_;
    }

    const Network& network = attempt_.network;
    ESP_LOGI(TAG, "connecting to '%s'", printable(network.ssid).c_str());
    link_ = Link::Connecting;
    attempt_deadline_ = now_ms() + options_.connect_timeout_ms;

    wifi_config_t config = {};
    memcpy(config.sta.ssid, network.ssid.data(), network.ssid.size());
    memcpy(config.sta.password, network.password.data(), network.password.size());
    // Pick the strongest access point of the network, and retry it once.
    config.sta.scan_method = WIFI_ALL_CHANNEL_SCAN;
    config.sta.sort_method = WIFI_CONNECT_AP_BY_SIGNAL;
    config.sta.failure_retry_cnt = 1;
    config.sta.sae_pwe_h2e = WPA3_SAE_PWE_BOTH;
    config.sta.pmf_cfg.capable = true;

    esp_err_t err = esp_wifi_set_config(WIFI_IF_STA, &config);
    if (err == ESP_OK)
        err = esp_wifi_connect();
    if (err == ESP_OK) {
        radio_busy_ = true;
    } else {
        ESP_LOGE(TAG, "esp_wifi_connect: %s", esp_err_to_name(err));
        // Fail from the main loop: a list of saved networks must not become a recursion.
        attempt_deadline_ = now_ms();
    }
}

void Core::attempt_failed() {
    attempt_deadline_ = 0;
    attempt_.parameters.clear();
    link_ = Link::Idle;
    set_state(WifiState::Disconnected);
    release_radio();

    if (attempt_.request == 0) {
        try_next_saved();
        return;
    }
    finish_request(connects_, attempt_.request, false);
    if (rounds_before_portal_ > 0 || has_saved_networks())
        schedule_retry();
    if (callbacks_.connect_failed)
        callbacks_.connect_failed(attempt_.network.ssid);
}

void Core::link_up(uint32_t ip) {
    char text[16];
    const esp_ip4_addr_t address{ip};
    esp_ip4addr_ntoa(&address, text, sizeof(text));
    const std::string ssid = attempt_.network.ssid;
    set_state(WifiState::Connected, ssid, text);
    if (link_ == Link::Connected)
        return;  // only the address changed

    ESP_LOGI(TAG, "connected to '%s', address %s", printable(ssid).c_str(), text);
    link_ = Link::Connected;
    attempt_deadline_ = 0;
    auto_connect_ = true;
    rounds_before_portal_ = 0;
    backoff_ms_ = kMinBackoffMs;

    // Before the network: with that saved, the setup page may never open again. Forgetting the
    // network in the meantime cancels the whole submission.
    if (attempt_.save)
        save_parameters(std::move(attempt_.parameters));
    attempt_.parameters.clear();
    if (attempt_.request != 0 && attempt_.save) {
        std::vector<Network> networks;
        {
            std::lock_guard lock(mutex_);
            upsert(saved_, ssid, attempt_.network.password);
            networks = saved_;
        }
        if (store_networks(networks) != ESP_OK) {
            ESP_LOGE(TAG, "'%s' is lost at the next restart", printable(ssid).c_str());
        }
    }
    if (attempt_.request != 0)
        finish_request(connects_, attempt_.request, true);
    if (portal_active())
        close_portal_at_ = now_ms() + kPortalLingerMs;
    if (callbacks_.connected)
        callbacks_.connected(ssid, text);
}

void Core::link_down() {
    link_ = Link::Idle;
    cancel_linger();
    set_state(WifiState::Disconnected);
    if (callbacks_.disconnected)
        callbacks_.disconnected();
}

void Core::release_radio() {
    if (!radio_busy_ || disconnecting_)
        return;
    disconnecting_ = true;
    ESP_ERROR_CHECK_WITHOUT_ABORT(esp_wifi_disconnect());
}

void Core::set_state(WifiState state, const std::string& ssid, const std::string& ip) {
    std::lock_guard lock(mutex_);
    state_ = state;
    ssid_ = ssid;
    ip_ = ip;
}

void Core::finish_request(Requests& requests, uint32_t request, bool ok) {
    std::lock_guard lock(mutex_);
    requests.finished = request;
    requests.ok = ok;
}

// Without an ssid, forgets everything.
void Core::forget_saved(const std::string* ssid, uint32_t request) {
    if (!ssid || attempt_.network.ssid == *ssid)
        attempt_.save = false;

    std::vector<Network> networks;
    if (ssid) {
        std::lock_guard lock(mutex_);
        networks = saved_;
        std::erase_if(networks, [&](const Network& n) { return n.ssid == *ssid; });
    }
    // On failure keep the list as it is in flash, so that it shows what is still saved.
    const bool ok = store_networks(networks) == ESP_OK;
    if (ok) {
        std::lock_guard lock(mutex_);
        saved_ = std::move(networks);
    }
    if (request != 0)
        finish_request(resets_, request, ok);
}

void Core::save_parameters(ParameterValues submitted) {
    if (submitted.empty())
        return;
    ParameterValues values;
    {
        std::lock_guard lock(mutex_);
        for (size_t i = 0; i < submitted.size(); i++) {
            if (submitted[i])
                parameters_[i] = std::move(submitted[i]);
        }
        values = parameters_;
    }
    if (store_parameters(options_.parameters, values) != ESP_OK)
        ESP_LOGE(TAG, "new parameter values are lost at the next restart");
}

void Core::forget_saved_parameters() {
    attempt_.parameters.clear();
    // On failure keep the values, as they are still in flash.
    const ParameterValues none(options_.parameters.size());
    if (store_parameters(options_.parameters, none) == ESP_OK) {
        std::lock_guard lock(mutex_);
        parameters_ = none;
    }
}

// ---------------------------------------------------------------- portal

void Core::open_portal() {
    if (portal_active())
        return;

    std::string password = options_.ap_password;
    if (password.empty() && options_.generate_password)
        password = random_password(10, esp_random);
    wifi_config_t config = {};
    memcpy(config.ap.ssid, options_.ap_ssid.data(), options_.ap_ssid.size());
    config.ap.ssid_len = options_.ap_ssid.size();
    memcpy(config.ap.password, password.data(), password.size());
    config.ap.authmode = password.empty() ? WIFI_AUTH_OPEN : WIFI_AUTH_WPA2_PSK;
    config.ap.channel = 1;  // follows the station's channel once that is connected
    config.ap.max_connection = 4;

    // Set first, so an early AP_START event is not ignored.
    {
        std::lock_guard lock(mutex_);
        portal_active_ = true;
        scanning_ = true;
    }
    scan_wanted_ = !scan_running_;

    esp_err_t err = esp_wifi_set_mode(WIFI_MODE_APSTA);
    if (err == ESP_OK)
        err = esp_wifi_set_config(WIFI_IF_AP, &config);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "starting the portal failed: %s", esp_err_to_name(err));
        esp_wifi_set_mode(WIFI_MODE_STA);
        scan_wanted_ = !scan_running_ && scan_has_waiters();
        std::lock_guard lock(mutex_);
        portal_active_ = false;
        scanning_ = scan_running_;
        return;
    }
    run_on_server(register_routes);
    portal_timeout_at_ = options_.portal_timeout_ms ? now_ms() + options_.portal_timeout_ms : 0;
    ESP_LOGI(TAG,
             "portal started: network '%s', %s",
             printable(options_.ap_ssid).c_str(),
             portal_uri_);
    if (callbacks_.portal_started)
        callbacks_.portal_started(options_.ap_ssid, password);
}

void Core::close_portal() {
    if (!portal_active())
        return;
    portal_timeout_at_ = 0;
    close_portal_at_ = 0;
    dns_.stop();
    run_on_server(unregister_routes);
    ESP_ERROR_CHECK_WITHOUT_ABORT(esp_wifi_set_mode(WIFI_MODE_STA));
    scan_wanted_ = !scan_running_ && scan_has_waiters();
    {
        std::lock_guard lock(mutex_);
        portal_active_ = false;
        scanning_ = scan_running_;
        scan_results_ = {};
    }
    if (retry_at_ != 0)
        retry_at_ = now_ms();
    ESP_LOGI(TAG, "portal stopped");
    if (callbacks_.portal_stopped)
        callbacks_.portal_stopped();
}

// The new connection did not last, so the portal stays. Its timeout may have passed while nothing
// was saved, and without one a client on the setup network would hold off retries forever.
void Core::cancel_linger() {
    if (close_portal_at_ == 0)
        return;
    close_portal_at_ = 0;
    if (portal_timeout_at_ == 0 && options_.portal_timeout_ms)
        portal_timeout_at_ = now_ms() + options_.portal_timeout_ms;
}

// esp_http_server does not lock its handler table, so it may only change between requests.
// An accepted message can still be lost, or arrive after a second one that replaced it. So the job
// is static, and a message only carries its number: any but the first to arrive does nothing.
void Core::run_on_server(void (*work)(Core&)) {
    // A lost message may cost the server one of its few (6 by default) message slots for good, and
    // a busy server keeps them all until its request ends. So queue again ever more rarely.
    constexpr uint32_t kFirstRequeueMs = 5000;
    constexpr uint32_t kMaxRequeueMs = 300000;
    static std::mutex mutex;
    static struct {
        uint32_t number;
        Core* core;  // null once the job was started
        void (*work)(Core&);
    } job;

    auto run_job = [](void* number) {
        Core* core;
        void (*work)(Core&);
        {
            std::lock_guard lock(mutex);
            if (!job.core || reinterpret_cast<uintptr_t>(number) != job.number)
                return;
            core = std::exchange(job.core, nullptr);
            work = job.work;
        }
        work(*core);
        // Given once per job, and the wait only ends by taking it: none is left for the next job.
        xSemaphoreGive(core->server_done_);
    };
    void* number;
    {
        std::lock_guard lock(mutex);
        job = {job.number + 1, this, work};
        number = reinterpret_cast<void*>(static_cast<uintptr_t>(job.number));
    }
    bool queued = false;
    uint32_t requeue_ms = kFirstRequeueMs;
    while (true) {
        const bool accepted = httpd_queue_work(options_.server, run_job, number) == ESP_OK;
        queued = queued || accepted;
        // Also after a refusal: an earlier message may still arrive. 50 ms can be less than a tick.
        const TickType_t wait = pdMS_TO_TICKS(queued ? requeue_ms : 50);
        if (xSemaphoreTake(server_done_, std::max<TickType_t>(wait, 1)) == pdTRUE)
            return;
        if (accepted) {
            ESP_LOGW(TAG, "no answer from the HTTP server yet");
            requeue_ms = std::min(requeue_ms * 2, kMaxRequeueMs);
        }
    }
}

void Core::scan_if_possible() {
    if (scan_running_)
        return;
    if (link_ == Link::Stopping || link_ == Link::Connecting) {
        // The portal's scan waits for the attempt to end; scan() callers are told now.
        scan_wanted_ = scan_wanted_ && portal_active();
        scan_deadline_ = 0;
        finish_scan(ESP_ERR_WIFI_STATE);
        return;
    }
    if (!scan_wanted_) {
        scan_deadline_ = 0;
        return;
    }
    if (disconnecting_) {
        if (scan_deadline_ == 0)
            scan_deadline_ = now_ms() + kScanTimeoutMs;
        return;
    }
    scan_wanted_ = false;
    const esp_err_t err = esp_wifi_scan_start(nullptr, false);
    scan_running_ = err == ESP_OK;
    scan_deadline_ = scan_running_ ? now_ms() + kScanTimeoutMs : 0;
    {
        std::lock_guard lock(mutex_);
        scanning_ = scan_running_;
    }
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "scan failed: %s", esp_err_to_name(err));
        finish_scan(err);
    }
}

void Core::collect_scan(bool ok) {
    std::vector<ScanNetwork> networks;
    wifi_ap_record_t record;
    while (scan_running_ && ok && esp_wifi_scan_get_ap_record(&record) == ESP_OK) {
        const char* ssid = reinterpret_cast<const char*>(record.ssid);
        if (ssid[0] == '\0')
            continue;  // hidden
        auto known = std::find_if(networks.begin(), networks.end(), [&](const ScanNetwork& n) {
            return n.ssid == ssid;
        });
        if (known == networks.end()) {
            networks.push_back({ssid, record.rssi, record.authmode != WIFI_AUTH_OPEN});
        } else if (record.rssi > known->rssi) {
            known->rssi = record.rssi;
            known->secured = record.authmode != WIFI_AUTH_OPEN;
        }
    }
    std::sort(networks.begin(), networks.end(), [](const ScanNetwork& a, const ScanNetwork& b) {
        return a.rssi > b.rssi;
    });
    if (networks.size() > kMaxScanResults)
        networks.resize(kMaxScanResults);
    esp_wifi_clear_ap_list();
    if (!scan_running_)
        return;  // stopped by connect_now()

    scan_running_ = false;
    scan_deadline_ = 0;
    ESP_LOGI(TAG, "scan found %u networks", static_cast<unsigned>(networks.size()));
    {
        std::lock_guard lock(mutex_);
        scanning_ = scan_wanted_;
        last_scan_ = now_ms();
        if (ok && portal_active_)
            scan_results_ = networks;
    }
    finish_scan(ok ? ESP_OK : ESP_FAIL, networks);
}

void Core::finish_scan(esp_err_t err, const std::vector<ScanNetwork>& networks) {
    std::vector<ScanDone> waiters;
    {
        std::lock_guard lock(mutex_);
        waiters.swap(scan_waiters_);
    }
    for (const ScanDone& done : waiters)
        done(err, networks);
}

}  // namespace flexifi
