#pragma once

#include <string>
#include <string_view>

namespace flexifi {

std::string html_escape(std::string_view text);

// Quoted JSON string. Bytes that are not valid UTF-8 become U+FFFD.
std::string json_string(std::string_view text);

bool valid_utf8(std::string_view text);

// For logs: replaces control characters, which could imitate other traffic on a serial port.
std::string printable(std::string_view text);

// Reads one field of an application/x-www-form-urlencoded body. False if it is missing or
// malformed.
bool form_field(std::string_view body, std::string_view name, std::string& value);

}  // namespace flexifi
