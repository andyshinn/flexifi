#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "esp_err.h"
#include "flexifi/parameter.hpp"

namespace flexifi {

inline constexpr size_t kMaxBody = 9999;  // the longest that body_length() accepts

// One entry per declared parameter, in the same order. Without a value: not saved or not submitted.
using ParameterValues = std::vector<std::optional<std::string>>;

// Logs what is wrong with the app's definitions.
bool valid_parameters(const std::vector<Parameter>& parameters);

// Longest body of POST /connect, with every byte of the values percent-encoded.
size_t max_connect_body(const std::vector<Parameter>& parameters);

// What no form field of the setup page can send, so there is no message for the user.
bool well_formed(const Parameter& parameter, std::string_view value);

// Leaves out what is unreadable, not declared or no longer valid. Never fatal.
ParameterValues load_parameters(const std::vector<Parameter>& parameters);
// Replaces everything that was saved, also values of undeclared parameters.
esp_err_t store_parameters(const std::vector<Parameter>& parameters, const ParameterValues& values);

}  // namespace flexifi
