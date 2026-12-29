#include "flexifi.hpp"

#include "core.hpp"

namespace flexifi {

struct Flexifi::Impl : Core {};

Flexifi::Flexifi() : impl_(new Impl) {}
Flexifi::~Flexifi() {
    delete impl_;
}
esp_err_t Flexifi::begin(Options options, Callbacks callbacks) {
    return impl_->begin(std::move(options), std::move(callbacks));
}
esp_err_t Flexifi::start() {
    return impl_->start();
}
esp_err_t Flexifi::connect(const std::string& ssid, const std::string& password) {
    return impl_->connect(ssid, password);
}
esp_err_t Flexifi::start_portal() {
    return impl_->start_portal();
}
esp_err_t Flexifi::stop_portal() {
    return impl_->stop_portal();
}
esp_err_t Flexifi::scan(std::function<void(esp_err_t, const std::vector<ScanNetwork>&)> done) {
    return impl_->scan(std::move(done));
}
bool Flexifi::portal_active() const {
    return impl_->portal_active();
}
WifiState Flexifi::state() const {
    return impl_->state();
}
std::string Flexifi::ssid() const {
    return impl_->ssid();
}
std::string Flexifi::ip() const {
    return impl_->ip();
}
std::vector<SavedNetwork> Flexifi::saved_networks() const {
    return impl_->saved_networks();
}
esp_err_t Flexifi::forget(const std::string& ssid) {
    return impl_->forget(ssid);
}
esp_err_t Flexifi::forget_all() {
    return impl_->forget_all();
}
std::string Flexifi::parameter(const std::string& id) const {
    return impl_->parameter(id);
}
esp_err_t Flexifi::forget_parameters() {
    return impl_->forget_parameters();
}

}  // namespace flexifi
