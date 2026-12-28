#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace flexifi {

// Letters and digits that are hard to confuse on a small display. `random` returns 32 random bits,
// such as esp_random.
std::string random_password(size_t length, uint32_t (*random)());

}  // namespace flexifi
