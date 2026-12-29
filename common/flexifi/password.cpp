#include "flexifi/password.hpp"

namespace flexifi {

std::string random_password(size_t length, uint32_t (*random)()) {
    static const char kAlphabet[] = "abcdefghjkmnpqrstuvwxyzABCDEFGHJKLMNPQRSTUVWXYZ23456789";
    std::string password;
    for (size_t i = 0; i < length; i++) {
        password += kAlphabet[random() % (sizeof(kAlphabet) - 1)];
    }
    return password;
}

}  // namespace flexifi
