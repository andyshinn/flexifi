#include "flexifi.hpp"

#include <cstdio>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

#include "fake_idf.hpp"

// The test takes the place of Core's task, which needs its private members.
#define private public
#include "core.hpp"
#undef private

#include "text.hpp"

static int registered = 0;    // calls
static int unregistered = 0;  // calls

namespace flexifi {
void register_routes(Core& core) {
    registered++;
    core.registered_routes = 1;
}
void unregister_routes(Core& core) {
    unregistered++;
    core.registered_routes = 0;
}
esp_err_t DnsResponder::start(esp_netif_t*) {
    return ESP_OK;
}
void DnsResponder::stop() {}
}  // namespace flexifi

using namespace flexifi;

static int failures = 0;
#define CHECK(x)                                           \
    do {                                                   \
        if (!(x)) {                                        \
            failures++;                                    \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #x); \
        }                                                  \
    } while (0)

struct Device {
    Core core;

    explicit Device(uint32_t portal_timeout_ms = 300000) {
        fake::portal_clients = 0;
        Options options;
        options.server = this;
        options.portal_timeout_ms = portal_timeout_ms;
        CHECK(core.begin(options, {}) == ESP_OK);
        CHECK(core.start() == ESP_OK);
        run();
    }
    ~Device() {
        CHECK(core.post({.event = Core::Event::Quit}) == ESP_OK);
        core.run();
        xSemaphoreGive(core.done_);
    }

    // What Core::run() does, until there is nothing left to do now.
    void run() {
        do {
            Core::Message message;
            if (xQueueReceive(core.queue_, &message, 0) == pdTRUE)
                core.handle(message);
            core.check_deadlines();
            core.scan_if_possible();
        } while (!core.queue_->items.empty());
    }
    void wait(int64_t ms) {
        const int64_t end = fake::now_ms + ms;
        while (core.ticks_to_deadline() <= end - fake::now_ms) {
            fake::now_ms += core.ticks_to_deadline();
            run();
        }
        fake::now_ms = end;
        run();
    }
    void got_ip() {
        ip_event_got_ip_t event{{{5}}};
        Core::on_event(&core, IP_EVENT, IP_EVENT_STA_GOT_IP, &event);
        run();
    }
    void disconnected() {
        wifi_event_sta_disconnected_t event{8};
        Core::on_event(&core, WIFI_EVENT, WIFI_EVENT_STA_DISCONNECTED, &event);
        run();
    }
    void scan_done() {
        wifi_event_sta_scan_done_t event{0};
        Core::on_event(&core, WIFI_EVENT, WIFI_EVENT_SCAN_DONE, &event);
        run();
    }
    void provision() {
        CHECK(core.connect("Home", "password") == ESP_OK);
        run();
        got_ip();
        CHECK(core.state() == WifiState::Connected);
    }
};

static void test_portal_closes_after_provisioning() {
    Device device;
    CHECK(device.core.portal_active());
    device.wait(3600000);
    CHECK(device.core.portal_active());  // the only way in

    device.provision();
    device.wait(14000);
    CHECK(device.core.portal_active());
    device.wait(2000);
    CHECK(!device.core.portal_active());
    CHECK(!fake::portal_open);
}

// The connection drops while the portal lingers, long after the first timeout passed.
static void test_portal_closes_after_early_drop() {
    Device device;
    fake::portal_clients = 1;
    device.wait(400000);
    device.provision();
    device.wait(5000);
    const int connects = fake::connects;
    device.disconnected();

    device.wait(299000);
    CHECK(device.core.portal_active());
    CHECK(fake::connects == connects);  // the client holds off retries
    device.wait(2000);
    CHECK(!device.core.portal_active());
    CHECK(fake::connects == connects + 1);
}

// Another connect() during the linger, which then fails.
static void test_portal_closes_after_replaced_connection() {
    Device device;
    fake::portal_clients = 1;
    device.wait(400000);
    device.provision();
    CHECK(device.core.connect("Other", "password") == ESP_OK);
    device.run();
    device.disconnected();  // from the old network
    device.disconnected();  // the new one failed
    CHECK(device.core.state() == WifiState::Disconnected);
    device.wait(299000);
    CHECK(device.core.portal_active());
    device.wait(2000);
    CHECK(!device.core.portal_active());
}

// Repeated drops must not keep moving the timeout.
static void test_unstable_link_does_not_hold_portal() {
    Device device;
    device.wait(400000);
    device.provision();
    const int64_t start = fake::now_ms;
    while (device.core.portal_active() && fake::now_ms - start < 1000000) {
        device.wait(5000);
        if (device.core.state() == WifiState::Connected)
            device.disconnected();
        else if (device.core.state() == WifiState::Connecting)
            device.got_ip();
    }
    CHECK(fake::now_ms - start <= 320000);
}

static void test_no_timeout_stays_disabled() {
    Device device(0);
    device.provision();
    device.disconnected();
    fake::portal_clients = 1;
    device.wait(3600000);
    CHECK(device.core.portal_active());
}

static void test_scan_waiters_are_bounded() {
    Device device;
    device.scan_done();  // the portal's own
    int accepted = 0;
    int completed = 0;
    esp_err_t last = ESP_OK;
    for (int i = 0; i < 100; i++) {
        last = device.core.scan([&](esp_err_t err, const auto&) {
            CHECK(err == ESP_ERR_TIMEOUT);
            completed++;
        });
        accepted += last == ESP_OK;
        device.run();  // so the queue never fills up
    }
    CHECK(last == ESP_ERR_NO_MEM);
    CHECK(accepted == 8);
    CHECK(completed == 0);
    device.wait(16000);
    CHECK(completed == accepted);

    // There is room again afterwards.
    last = device.core.scan([&](esp_err_t err, const auto&) {
        CHECK(err == ESP_OK);
        completed++;
    });
    CHECK(last == ESP_OK);
    device.run();
    device.scan_done();
    CHECK(completed == accepted + 1);
}

static void reset_server() {
    fake::work.clear();
    fake::deliveries.clear();
    fake::server_busy_until = 0;
    fake::server_slots = fake::kServerSlots;
    fake::queued_work = 0;
    registered = unregistered = 0;
}

static void test_lost_job_is_queued_again() {
    reset_server();
    const int64_t start = fake::now_ms;
    fake::deliveries = {{}, {}};
    {
        Device device;
        CHECK(device.core.portal_active());
        CHECK(registered == 1);
        CHECK(fake::queued_work == 3);
        CHECK(fake::now_ms - start <= 20000);
        fake::deliveries = {{}};
    }
    CHECK(unregistered == 1);
    CHECK(fake::server_slots == fake::kServerSlots - 3);
}

// The first message arrives after the second one did the job.
static void test_late_job_does_nothing() {
    reset_server();
    fake::deliveries = {{60000}};
    Device device;
    CHECK(registered == 1);
    CHECK(fake::work.size() == 1);

    // While the next job waits, which it must not end.
    fake::deliveries = {{120000}, {120000}, {120000}, {120000}, {120000}};
    CHECK(device.core.stop_portal() == ESP_OK);
    device.run();
    CHECK(registered == 1);
    CHECK(unregistered == 1);
    CHECK(device.core.registered_routes == 0);
    fake::now_ms += 600000;
    fake::serve();
    CHECK(fake::work.empty());
    CHECK(registered == 1);
    CHECK(unregistered == 1);
}

static void test_late_job_after_destruction() {
    reset_server();
    fake::deliveries = {{60000}};
    {
        Device device;
        fake::deliveries = {{60000}};
    }
    CHECK(registered == 1);
    CHECK(unregistered == 1);
    CHECK(fake::work.size() == 2);
    {
        // Another object, whose own job is still to come when the old messages arrive.
        fake::deliveries = {{}, {}, {}, {}};
        Device device;
        CHECK(fake::work.empty());
        CHECK(registered == 2);
        CHECK(unregistered == 1);
        CHECK(device.core.registered_routes == 1);
        fake::server_slots = fake::kServerSlots;
        fake::deliveries = {{60000}};
    }
    CHECK(fake::work.size() == 1);
    fake::now_ms += 60000;
    fake::serve();
    CHECK(fake::work.empty());
    CHECK(registered == 2);
    CHECK(unregistered == 2);
}

static void test_repeated_job_runs_once() {
    reset_server();
    fake::deliveries = {{0, 0, 1000}};
    {
        Device device;
        fake::serve();
        CHECK(registered == 1);
        // No token is left over that would end the next wait early.
        CHECK(*device.core.server_done_ == 0);
        fake::deliveries = {{2000, 2000, 3000}};
        CHECK(device.core.stop_portal() == ESP_OK);
        device.run();
        CHECK(unregistered == 1);
    }
    fake::now_ms += 3000;
    fake::serve();
    CHECK(fake::work.empty());
    CHECK(registered == 1);
    CHECK(unregistered == 1);
}

// A slow request holds up the server; the messages must not use up its slots.
static void test_busy_server_is_not_flooded() {
    reset_server();
    fake::server_busy_until = fake::now_ms + 120000;
    Device device;
    CHECK(fake::now_ms == fake::server_busy_until);
    CHECK(registered == 1);
    CHECK(fake::queued_work < fake::kServerSlots);
    fake::serve();
    CHECK(registered == 1);
    CHECK(fake::server_slots == fake::kServerSlots);
}

// All slots are taken, first by others and then by our own messages.
static void test_full_server_queue() {
    reset_server();
    fake::server_slots = 0;
    fake::work.push_back({fake::now_ms + 1000, [](void*) {}, nullptr});
    Device device;
    CHECK(registered == 1);

    fake::server_busy_until = fake::now_ms + 3600000;
    CHECK(device.core.stop_portal() == ESP_OK);
    device.run();
    CHECK(fake::now_ms == fake::server_busy_until);
    CHECK(unregistered == 1);
}

static void test_json_string() {
    const std::string bad = "\xEF\xBF\xBD";
    CHECK(json_string("a\"\\\n\x01") == R"("a\"\\\u000a\u0001")");
    CHECK(json_string("Küche 💡") == "\"Küche 💡\"");
    CHECK(json_string("caf\xE9") == "\"caf" + bad + "\"");
    CHECK(json_string("\xE2\x82") == "\"" + bad + bad + "\"");
    CHECK(json_string("\xED\xA0\x80") == "\"" + bad + bad + bad + "\"");
    CHECK(json_string("\xFF\"") == "\"" + bad + "\\\"\"");
    CHECK(valid_utf8("Küche 💡"));
    CHECK(valid_utf8(""));
    CHECK(!valid_utf8("caf\xE9"));
    CHECK(!valid_utf8("\xC0\xAF"));
    CHECK(!valid_utf8("\xF4\x90\x80\x80"));
}

int main() {
    test_portal_closes_after_provisioning();
    test_portal_closes_after_early_drop();
    test_portal_closes_after_replaced_connection();
    test_unstable_link_does_not_hold_portal();
    test_no_timeout_stays_disabled();
    test_scan_waiters_are_bounded();
    test_lost_job_is_queued_again();
    test_late_job_does_nothing();
    test_late_job_after_destruction();
    test_repeated_job_runs_once();
    test_busy_server_is_not_flooded();
    test_full_server_queue();
    test_json_string();
    printf("%d failed\n", failures);
    return failures != 0;
}
