#pragma once

#include <string>
#include <string_view>

namespace flexifi {

// Quoted JSON string. Bytes that are not valid UTF-8 become U+FFFD.
std::string json_string(std::string_view text);

bool valid_utf8(std::string_view text);

// For logs: replaces control characters, which could imitate other traffic on a serial port.
std::string printable(std::string_view text);

enum class FormField { Found, Missing, Malformed };

// Reads one field of an application/x-www-form-urlencoded body. Sets `value` only if found.
FormField form_field(std::string_view body, std::string_view name, std::string& value);

}  // namespace flexifi
