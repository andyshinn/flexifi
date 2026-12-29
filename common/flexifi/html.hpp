#pragma once

#include <string>

// Code in common/ is built into both the Arduino library and the ESP-IDF component. Keep it to
// C++11 and the standard library.
namespace flexifi {

std::string html_escape(const std::string& text);

}  // namespace flexifi
