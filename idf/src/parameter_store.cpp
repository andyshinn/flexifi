#include "parameter_store.hpp"

#include <algorithm>

#include "esp_log.h"
#include "network_store.hpp"
#include "nvs.h"
#include "text.hpp"

namespace flexifi {
namespace {

const char* TAG = "flexifi";
// One entry for all values: a save is then all or nothing, and IDs can be longer than NVS keys.
// For each value: size of the ID (1 byte, plus kSecret for a password), size of the value (2 bytes,
// low byte first), ID, value.
const char* kKey = "parameters";
constexpr size_t kHeader = 3;
constexpr unsigned char kSecret = 0x80;
constexpr size_t kBaseConnectBody = 512;

std::string read_blob() {
    std::string blob;
    nvs_handle_t nvs;
    if (nvs_open(kNvsNamespace, NVS_READONLY, &nvs) != ESP_OK)
        return blob;
    size_t size = 0;
    // What we write is always shorter than the /connect body it came from.
    if (nvs_get_blob(nvs, kKey, nullptr, &size) == ESP_OK && size <= kMaxBody) {
        blob.resize(size);
        if (nvs_get_blob(nvs, kKey, blob.data(), &size) != ESP_OK)
            blob.clear();
    }
    nvs_close(nvs);
    return blob;
}

}  // namespace

bool valid_parameters(const std::vector<Parameter>& parameters) {
    for (auto p = parameters.begin(); p != parameters.end(); ++p) {
        const char* error = nullptr;
        if (!valid_parameter_id(p->id)) {
            error = "invalid ID";
        } else if (std::any_of(parameters.begin(), p, [&](const Parameter& other) {
                       return other.id == p->id;
                   })) {
            error = "duplicate ID";
        } else if (p->max_length == 0 || p->max_length > kMaxBody) {  // the sum cannot overflow
            error = "max_length is 0 or too large";
        }
        if (error) {
            ESP_LOGE(TAG, "parameter '%s': %s", printable(p->id).c_str(), error);
            return false;
        }
    }
    const size_t body = max_connect_body(parameters);
    if (body > kMaxBody) {
        ESP_LOGE(TAG,
                 "parameters need a request of %u bytes, but %u is the limit: reduce max_length",
                 static_cast<unsigned>(body),
                 static_cast<unsigned>(kMaxBody));
        return false;
    }
    return true;
}

size_t max_connect_body(const std::vector<Parameter>& parameters) {
    size_t size = kBaseConnectBody;
    for (const Parameter& p : parameters)
        size += p.id.size() + 2 + 3 * p.max_length;
    return size;
}

bool well_formed(const Parameter& parameter, std::string_view value) {
    if (parameter.type == FieldType::Checkbox)
        return value == "1" || value == "0";
    return valid_utf8(value) && value.find('\0') == std::string_view::npos;
}

ParameterValues load_parameters(const std::vector<Parameter>& parameters) {
    ParameterValues values(parameters.size());
    if (parameters.empty())
        return values;
    const std::string blob = read_blob();
    std::string_view rest = blob;
    while (rest.size() >= kHeader) {
        const auto byte = [&](size_t at) { return static_cast<unsigned char>(rest[at]); };
        const bool secret = byte(0) & kSecret;
        const size_t id_size = byte(0) & ~kSecret;
        const size_t value_size = byte(1) | byte(2) << 8;
        rest.remove_prefix(kHeader);
        if (id_size + value_size > rest.size())
            break;
        const std::string_view id = rest.substr(0, id_size);
        const std::string value(rest.substr(id_size, value_size));
        rest.remove_prefix(id_size + value_size);

        for (size_t i = 0; i < parameters.size(); i++) {
            const Parameter& p = parameters[i];
            if (p.id != id)
                continue;
            // The page would show a former password if the field now has another type.
            const bool exposed = secret && p.type != FieldType::Password;
            if (!exposed && well_formed(p, value) && parameter_error(p, value).empty()) {
                values[i] = value;
            } else {
                ESP_LOGW(TAG, "saved '%s' is no longer valid, using its default", p.id.c_str());
            }
        }
    }
    return values;
}

esp_err_t store_parameters(const std::vector<Parameter>& parameters,
                           const ParameterValues& values) {
    std::string blob;
    for (size_t i = 0; i < parameters.size(); i++) {
        if (!values[i])
            continue;
        const std::string& id = parameters[i].id;
        const bool secret = parameters[i].type == FieldType::Password;
        blob += static_cast<char>(id.size() | (secret ? kSecret : 0));
        blob += static_cast<char>(values[i]->size() & 0xFF);
        blob += static_cast<char>(values[i]->size() >> 8);
        blob += id;
        blob += *values[i];
    }
    const esp_err_t err = write_blob(kKey, blob.data(), blob.size());
    if (err != ESP_OK)
        ESP_LOGE(TAG, "saving parameters failed: %s", esp_err_to_name(err));
    return err;
}

}  // namespace flexifi
