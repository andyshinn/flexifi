#include "network_store.hpp"

#include <algorithm>
#include <cstring>

#include "esp_log.h"
#include "nvs.h"

namespace flexifi {
namespace {

const char* TAG = "flexifi";
const char* kKey = "networks";

struct Record {
    uint8_t ssid_len;
    uint8_t password_len;
    uint8_t priority;
    char ssid[kMaxSsid];
    char password[kMaxPassword];
};

}  // namespace

bool valid_credentials(const std::string& ssid, const std::string& password) {
    return !ssid.empty() && ssid.size() <= kMaxSsid && ssid.find('\0') == std::string::npos &&
           (password.empty() || (password.size() >= 8 && password.size() <= kMaxPassword)) &&
           password.find('\0') == std::string::npos;
}

void upsert(std::vector<Network>& networks, const std::string& ssid, const std::string& password) {
    Network network{.ssid = ssid, .password = password};
    auto known = std::find_if(networks.begin(), networks.end(), [&](const Network& n) {
        return n.ssid == ssid;
    });
    if (known != networks.end()) {
        network.priority = known->priority;
        networks.erase(known);
    }
    auto position = std::find_if(networks.begin(), networks.end(), [&](const Network& n) {
        return n.priority <= network.priority;
    });
    networks.insert(position, std::move(network));
    if (networks.size() > kMaxNetworks)
        networks.pop_back();
}

std::vector<Network> load_networks() {
    std::vector<Network> networks;
    nvs_handle_t nvs;
    if (nvs_open(kNvsNamespace, NVS_READONLY, &nvs) != ESP_OK)
        return networks;

    size_t size = 0;
    std::vector<Record> records;
    if (nvs_get_blob(nvs, kKey, nullptr, &size) == ESP_OK && size % sizeof(Record) == 0 &&
        size <= kMaxNetworks * sizeof(Record)) {
        records.resize(size / sizeof(Record));
        if (nvs_get_blob(nvs, kKey, records.data(), &size) != ESP_OK)
            records.clear();
    }
    nvs_close(nvs);

    for (const Record& r : records) {
        if (r.ssid_len > kMaxSsid || r.password_len > kMaxPassword)
            continue;
        Network network{.ssid = std::string(r.ssid, r.ssid_len),
                        .password = std::string(r.password, r.password_len),
                        .priority = r.priority};
        if (valid_credentials(network.ssid, network.password)) {
            networks.push_back(std::move(network));
        }
    }
    std::stable_sort(networks.begin(), networks.end(), [](const Network& a, const Network& b) {
        return a.priority > b.priority;
    });
    return networks;
}

esp_err_t store_networks(const std::vector<Network>& networks) {
    std::vector<Record> records(networks.size());
    for (size_t i = 0; i < networks.size(); i++) {
        const Network& n = networks[i];
        Record& r = records[i];
        r.ssid_len = n.ssid.size();
        r.password_len = n.password.size();
        r.priority = n.priority;
        memcpy(r.ssid, n.ssid.data(), n.ssid.size());
        memcpy(r.password, n.password.data(), n.password.size());
    }

    const esp_err_t err = write_blob(kKey, records.data(), records.size() * sizeof(Record));
    if (err != ESP_OK)
        ESP_LOGE(TAG, "saving networks failed: %s", esp_err_to_name(err));
    return err;
}

esp_err_t write_blob(const char* key, const void* data, size_t size) {
    nvs_handle_t nvs;
    esp_err_t err = nvs_open(kNvsNamespace, NVS_READWRITE, &nvs);
    if (err != ESP_OK)
        return err;
    if (size == 0) {
        err = nvs_erase_key(nvs, key);
        if (err == ESP_ERR_NVS_NOT_FOUND)
            err = ESP_OK;
    } else {
        err = nvs_set_blob(nvs, key, data, size);
    }
    if (err == ESP_OK)
        err = nvs_commit(nvs);
    nvs_close(nvs);
    return err;
}

}  // namespace flexifi
