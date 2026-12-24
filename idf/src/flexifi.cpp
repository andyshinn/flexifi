#include "flexifi.hpp"

// Stub: compiles only.
namespace flexifi {

struct Flexifi::Impl {};

Flexifi::Flexifi() : impl_(new Impl) {}
Flexifi::~Flexifi() { delete impl_; }
esp_err_t Flexifi::begin(Options, Callbacks) { return ESP_ERR_NOT_SUPPORTED; }
esp_err_t Flexifi::start() { return ESP_ERR_NOT_SUPPORTED; }
esp_err_t Flexifi::connect(const std::string&, const std::string&) { return ESP_ERR_NOT_SUPPORTED; }
esp_err_t Flexifi::start_portal() { return ESP_ERR_NOT_SUPPORTED; }
esp_err_t Flexifi::stop_portal() { return ESP_ERR_NOT_SUPPORTED; }
bool Flexifi::portal_active() const { return false; }
WifiState Flexifi::state() const { return WifiState::Disconnected; }
std::string Flexifi::ssid() const { return {}; }
std::string Flexifi::ip() const { return {}; }
std::vector<SavedNetwork> Flexifi::saved_networks() const { return {}; }
esp_err_t Flexifi::forget(const std::string&) { return ESP_OK; }
esp_err_t Flexifi::forget_all() { return ESP_OK; }

}  // namespace flexifi
