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

// What the task does when the object is destroyed.
static void stop_task(Core& core) {
    CHECK(core.post({.event = Core::Event::Quit}) == ESP_OK);
    core.run();
    xSemaphoreGive(core.done_);
}

struct Device {
    Core core;

    explicit Device(uint32_t portal_timeout_ms = 300000,
                    std::vector<Parameter> parameters = {},
                    Callbacks callbacks = {}) {
        fake::portal_clients = 0;
        Options options;
        options.server = this;
        options.portal_timeout_ms = portal_timeout_ms;
        options.parameters = std::move(parameters);
        CHECK(core.begin(options, std::move(callbacks)) == ESP_OK);
        CHECK(core.start() == ESP_OK);
        run();
    }
    ~Device() {
        stop_task(core);
    }

    // What Core::run() does, until there is nothing left to do now.
    void run() {
        do {
            core.handle_messages(0);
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

static void test_event_during_a_held_up_portal() {
    reset_server();
    Device device;
    CHECK(device.core.stop_portal() == ESP_OK);
    device.run();
    CHECK(device.core.connect("Home", "password") == ESP_OK);
    device.run();
    CHECK(device.core.state() == WifiState::Connecting);

    // Opening the portal takes longer than the attempt may, but the address came in time.
    fake::server_busy_until = fake::now_ms + 60000;
    ip_event_got_ip_t event{{{5}}};
    CHECK(device.core.start_portal() == ESP_OK);
    Core::on_event(&device.core, IP_EVENT, IP_EVENT_STA_GOT_IP, &event);
    device.run();
    CHECK(fake::now_ms >= fake::server_busy_until);
    CHECK(device.core.state() == WifiState::Connected);
    CHECK(device.core.saved_networks().size() == 1);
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

static Parameter field(const char* id, FieldType type, const char* default_value = "") {
    Parameter p;
    p.id = id;
    p.label = id;
    p.type = type;
    p.default_value = default_value;
    return p;
}

static const std::vector<Parameter> kFields = {
    field("mqtt_server_address", FieldType::Text, "broker"),
    field("mqtt_server_password", FieldType::Password),
    field("port", FieldType::Number, "1883"),
    field("tls", FieldType::Checkbox, "yes"),
};

// What POST /connect does after ssid and password. Returns the message for the user.
static std::string submit(Device& device, const char* body, const char* ssid = "Home") {
    ParameterValues values;
    const std::string error = device.core.read_parameters(body, values);
    if (error.empty())
        CHECK(device.core.connect(ssid, "password", std::move(values)) == ESP_OK);
    return error;
}

static void test_parameters_are_saved_on_success() {
    std::string seen;
    {
        Core* core = nullptr;
        Callbacks callbacks;
        callbacks.connected = [&](const auto&, const auto&) {
            seen = core->parameter("mqtt_server_address");
        };
        Device device(300000, kFields, callbacks);
        core = &device.core;
        CHECK(device.core.parameter("mqtt_server_address") == "broker");
        CHECK(device.core.parameter("tls") == "1");
        CHECK(device.core.parameter("unknown").empty());

        CHECK(submit(device, "mqtt_server_address=a%26b+c&mqtt_server_password=secret&tls=0") == "");
        device.run();
        CHECK(device.core.parameter("mqtt_server_address") == "broker");
        CHECK(!fake::nvs.contains("parameters"));
        device.got_ip();
        CHECK(seen == "a&b c");
    }
    {
        Device device(300000, kFields);
        CHECK(device.core.parameter("mqtt_server_address") == "a&b c");
        CHECK(device.core.parameter("mqtt_server_password") == "secret");
        CHECK(device.core.parameter("port") == "1883");
        CHECK(device.core.parameter("tls") == "0");

        // Missing fields and an empty password keep the values, an empty text does not.
        CHECK(submit(device, "mqtt_server_address=&mqtt_server_password=&other=1") == "");
        device.run();
        device.disconnected();  // of the saved network
        device.got_ip();
    }
    Device device(300000, kFields);
    CHECK(device.core.parameter("mqtt_server_address").empty());
    CHECK(device.core.parameter("mqtt_server_password") == "secret");
    CHECK(device.core.parameter("tls") == "0");
}

static void test_parameters_of_a_failed_attempt() {
    Device device(300000, kFields);
    CHECK(submit(device, "port=1") == "");
    device.run();
    device.disconnected();
    CHECK(device.core.state() == WifiState::Disconnected);
    CHECK(submit(device, "port=2") == "");
    device.run();
    device.wait(16000);  // no answer at all
    CHECK(device.core.state() == WifiState::Disconnected);
    device.disconnected();
    device.provision();  // without parameters, like Improv
    CHECK(device.core.parameter("port") == "1883");
    CHECK(!fake::nvs.contains("parameters"));
}

static void test_parameters_of_a_replaced_request() {
    Device device(300000, kFields);
    // Both are in the queue before the first is handled.
    CHECK(submit(device, "port=1&tls=0", "One") == "");
    CHECK(submit(device, "port=2", "Two") == "");
    device.run();
    CHECK(device.core.attempt_.network.ssid == "Two");
    // The second is replaced while it connects.
    CHECK(submit(device, "mqtt_server_address=x", "Three") == "");
    device.run();
    device.got_ip();  // too late, of "Two"
    CHECK(device.core.state() == WifiState::Connecting);
    device.disconnected();
    device.got_ip();
    CHECK(device.core.ssid() == "Three");
    CHECK(device.core.parameter("mqtt_server_address") == "x");
    CHECK(device.core.parameter("port") == "1883");
    CHECK(device.core.parameter("tls") == "1");

    // A connect() of the app replaces it too.
    CHECK(submit(device, "port=3") == "");
    CHECK(device.core.connect("Home", "password") == ESP_OK);
    device.run();
    device.disconnected();
    device.got_ip();
    CHECK(device.core.state() == WifiState::Connected);
    CHECK(device.core.parameter("port") == "1883");
}

static void test_refused_request_keeps_the_queued_values() {
    Device device(300000, kFields);
    CHECK(submit(device, "port=1") == "");
    while (device.core.start_portal() == ESP_OK) {
    }
    ParameterValues values;
    CHECK(device.core.read_parameters("port=2", values) == "");
    CHECK(device.core.connect("Home", "password", values) == ESP_ERR_NO_MEM);
    device.run();
    device.got_ip();
    CHECK(device.core.parameter("port") == "1");
}

static void test_invalid_parameters() {
    Device device(300000, kFields);
    const int connects = fake::connects;
    CHECK(submit(device, "tls=0&port=x") == "port must be a number");
    for (const char* body : {"port=%4", "port", "mqtt_server_address=%00", "port=1%00",
                             "mqtt_server_address=caf%E9", "mqtt_server_password=%FF", "tls=2",
                             "tls=", "tls=on"}) {
        CHECK(submit(device, body) == "Invalid request");
    }
    const std::string text(40, 'x');
    CHECK(submit(device, ("mqtt_server_address=" + text).c_str()) == "");
    CHECK(submit(device, ("mqtt_server_address=x" + text).c_str()) ==
          "mqtt_server_address is too long");
    CHECK(fake::connects == connects);
    CHECK(!fake::nvs.contains("parameters"));

    // A required password may only be left empty if there is one to keep.
    std::vector<Parameter> fields = {field("token", FieldType::Password)};
    fields[0].required = true;
    Device other(300000, fields);
    CHECK(submit(other, "token=") == "token is required");
    CHECK(submit(other, "token=t") == "");
    other.run();
    other.got_ip();
    CHECK(submit(other, "token=") == "");
}

static void test_reset_keeps_parameters() {
    Device device(300000, kFields);
    CHECK(submit(device, "port=1") == "");
    device.run();
    device.got_ip();
    CHECK(device.core.forget_all() == ESP_OK);
    device.run();
    CHECK(device.core.saved_networks().empty());
    CHECK(device.core.parameter("port") == "1");

    // A reset during an attempt cancels all it would have saved.
    CHECK(submit(device, "port=2") == "");
    device.run();
    device.disconnected();
    CHECK(device.core.forget_all() == ESP_OK);
    device.run();
    device.got_ip();
    CHECK(device.core.saved_networks().empty());
    CHECK(device.core.parameter("port") == "1");

    // A submission after the reset is not affected.
    CHECK(device.core.forget_all() == ESP_OK);
    CHECK(submit(device, "port=3") == "");
    device.run();
    device.disconnected();
    device.got_ip();
    CHECK(device.core.saved_networks().size() == 1);
    CHECK(device.core.parameter("port") == "3");
}

static void test_forget_parameters() {
    {
        Device device(300000, kFields);
        CHECK(submit(device, "port=1") == "");
        device.run();
        device.got_ip();
        fake::nvs_fails = true;
        CHECK(device.core.forget_parameters() == ESP_OK);
        device.run();
        CHECK(device.core.parameter("port") == "1");
        fake::nvs_fails = false;

        CHECK(submit(device, "port=2") == "");
        device.run();
        device.disconnected();
        CHECK(device.core.forget_parameters() == ESP_OK);
        device.run();
        CHECK(!fake::nvs.contains("parameters"));
        device.got_ip();
        CHECK(device.core.saved_networks().size() == 1);
        CHECK(device.core.parameter("port") == "1883");
    }
    Device device(300000, kFields);
    CHECK(device.core.parameter("port") == "1883");
    CHECK(device.core.saved_networks().size() == 1);
}

static void test_changed_definitions() {
    {
        Device device(300000, kFields);
        CHECK(submit(device, "mqtt_server_address=x&port=1&tls=0") == "");
        device.run();
        device.got_ip();
    }
    const std::string saved = fake::nvs["parameters"];
    {
        // Another order and other types; "port" is not declared.
        Device device(300000,
                      {field("tls", FieldType::Number, "7"),
                       field("new", FieldType::Text, "n"),
                       field("mqtt_server_address", FieldType::Checkbox)});
        CHECK(device.core.parameter("tls") == "0");
        CHECK(device.core.parameter("new") == "n");
        CHECK(device.core.parameter("mqtt_server_address") == "0");
        CHECK(device.core.parameter("port").empty());
    }
    {
        Device device(300000, kFields);  // back to the first firmware
        CHECK(device.core.parameter("mqtt_server_address") == "x");
        CHECK(device.core.parameter("port") == "1");
    }

    // A former password must not appear on the page.
    ParameterValues secret(1);
    secret[0] = "secret";
    CHECK(store_parameters({field("token", FieldType::Password)}, secret) == ESP_OK);
    CHECK(load_parameters({field("token", FieldType::Password)})[0] == "secret");
    CHECK(!load_parameters({field("token", FieldType::Text)})[0]);

    // Damaged data, cut short at every length.
    for (size_t size = 0; size < saved.size(); size++) {
        fake::nvs["parameters"] = saved.substr(0, size);
        const ParameterValues values = load_parameters(kFields);
        CHECK(values.size() == kFields.size());
        CHECK(!values[3]);
    }
    fake::nvs["parameters"] = std::string(100, '\xFF');
    CHECK(!load_parameters(kFields)[0]);
    fake::nvs["parameters"] = std::string(kMaxBody + 1, '\0');
    CHECK(!load_parameters(kFields)[0]);
}

static void test_definitions() {
    const auto accepts = [](std::vector<Parameter> parameters) {
        Core core;
        Options options;
        options.server = &core;
        options.parameters = std::move(parameters);
        const bool ok = core.begin(options, {}) == ESP_OK;
        if (ok)
            stop_task(core);
        return ok;
    };
    CHECK(accepts({}));
    CHECK(accepts(kFields));
    CHECK(!accepts({field("ssid", FieldType::Text)}));
    CHECK(!accepts({field("a b", FieldType::Text)}));
    CHECK(!accepts({field("a", FieldType::Text), field("a", FieldType::Number)}));
    Parameter p = field("abcd", FieldType::TextArea);
    p.max_length = 0;
    CHECK(!accepts({p}));
    p.max_length = SIZE_MAX / 3 + 1;
    CHECK(!accepts({p}));
    p.max_length = (9999 - 512 - 6) / 3;
    CHECK(max_connect_body({p}) <= 9999);
    CHECK(accepts({p}));
    p.max_length++;
    CHECK(!accepts({p}));
}

static void test_form_field() {
    std::string value = "old";
    CHECK(form_field("a=1&b=%41&b=2", "b", value) == FormField::Found && value == "A");
    CHECK(form_field("a=1&bb=2", "b", value) == FormField::Missing);
    CHECK(form_field("", "b", value) == FormField::Missing);
    CHECK(form_field("a=1&b=%4", "b", value) == FormField::Malformed);
    CHECK(form_field("b", "b", value) == FormField::Malformed);
    CHECK(value == "A");
    CHECK(form_field("b=", "b", value) == FormField::Found && value.empty());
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
    for (const auto test : {test_portal_closes_after_provisioning,
                            test_portal_closes_after_early_drop,
                            test_portal_closes_after_replaced_connection,
                            test_unstable_link_does_not_hold_portal,
                            test_no_timeout_stays_disabled,
                            test_scan_waiters_are_bounded,
                            test_lost_job_is_queued_again,
                            test_event_during_a_held_up_portal,
                            test_late_job_does_nothing,
                            test_late_job_after_destruction,
                            test_repeated_job_runs_once,
                            test_busy_server_is_not_flooded,
                            test_full_server_queue,
                            test_parameters_are_saved_on_success,
                            test_parameters_of_a_failed_attempt,
                            test_parameters_of_a_replaced_request,
                            test_refused_request_keeps_the_queued_values,
                            test_invalid_parameters,
                            test_reset_keeps_parameters,
                            test_forget_parameters,
                            test_changed_definitions,
                            test_definitions,
                            test_form_field,
                            test_json_string}) {
        fake::nvs.clear();
        test();
    }
    printf("%d failed\n", failures);
    return failures != 0;
}
