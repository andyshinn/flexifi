// Sockets of page_test.cpp: every request comes in on the setup network.
#pragma once

#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/time.h>

inline int fake_getsockname(int, sockaddr* address, socklen_t*) {
    sockaddr_in local = {};
    local.sin_family = AF_INET;
    local.sin_addr.s_addr = 1;  // as in the fake esp_netif_get_ip_info()
    *reinterpret_cast<sockaddr_in*>(address) = local;
    return 0;
}
#define getsockname fake_getsockname
