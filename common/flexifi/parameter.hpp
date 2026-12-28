#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace flexifi {

enum class FieldType {
    Text,
    Password,
    Number,
    Email,
    Url,
    TextArea,
    Select,
    Checkbox,  // "1" when checked, "0" when not
    Hidden,
};

// An app's own field on the setup page.
struct Parameter {
    std::string id = {};  // form field name, see valid_parameter_id()
    std::string label = {};
    std::string default_value = {};
    FieldType type = FieldType::Text;
    size_t max_length = 40;  // of the value, in bytes; 0: no limit
    bool required = false;
    std::string placeholder = {};
    std::vector<std::string> options = {};  // of a Select
};

// 1 to 32 letters, digits, '_' or '-', and not "ssid" or "password", which the page itself sends.
bool valid_parameter_id(const std::string& id);

// The label and input, as HTML. Never contains the value of a password.
std::string render_parameter(const Parameter& parameter, const std::string& value);

// An empty password field means "unchanged", because the page never shows the saved one.
bool keeps_saved_value(const Parameter& parameter, const std::string& submitted);

// What is wrong with the value, for the user, or an empty string if it is valid.
std::string parameter_error(const Parameter& parameter, const std::string& value);

}  // namespace flexifi
