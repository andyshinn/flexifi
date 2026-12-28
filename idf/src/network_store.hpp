#pragma once

#include <string>
#include <vector>

#include "esp_err.h"

namespace flexifi {

// The Arduino library uses other names and formats.
inline constexpr const char* kNvsNamespace = "flexifi_idf";

inline constexpr size_t kMaxSsid = 32;
inline constexpr size_t kMaxPassword = 64;
inline constexpr size_t kMaxNetworks = 10;

struct Network {
    std::string ssid;
    std::string password;
    int priority = 50;
};

// Station credentials the driver can use: an open network, a passphrase, or a 64-digit PSK.
bool valid_credentials(const std::string& ssid, const std::string& password);

// Puts the network first among those of its priority. Keeps the priority of a known network, and
// drops the last entry if the list is too long.
void upsert(std::vector<Network>& networks, const std::string& ssid, const std::string& password);

// Unreadable or invalid entries are skipped, never fatal.
std::vector<Network> load_networks();
esp_err_t store_networks(const std::vector<Network>& networks);

// Erases the key if there is no data.
esp_err_t write_blob(const char* key, const void* data, size_t size);

}  // namespace flexifi
