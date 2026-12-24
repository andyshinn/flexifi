#include "dns_responder.hpp"

#include <cstring>

#include "esp_netif_net_stack.h"
#include "lwip/ip_addr.h"
#include "lwip/netif.h"
#include "lwip/udp.h"

namespace flexifi {
namespace {

constexpr size_t kHeader = 12;
constexpr size_t kAnswer = 16;
constexpr size_t kMaxQuery = 512;

// Length of the header and first question, or 0 if this is not a query we understand.
size_t question_end(const uint8_t* query, size_t size) {
    const bool is_query = size > kHeader && (query[2] & 0xF8) == 0;  // QR = 0, opcode = 0
    if (!is_query || query[4] != 0 || query[5] != 1)
        return 0;
    size_t at = kHeader;
    while (at < size && query[at] != 0) {
        if (query[at] > 63)
            return 0;
        at += query[at] + 1;
    }
    at += 5;  // root label, type, class
    return at <= size ? at : 0;
}

void on_query(void* arg, udp_pcb* pcb, pbuf* request, const ip_addr_t* from, u16_t port) {
    auto* netif = static_cast<struct netif*>(arg);
    // Safe as a static: lwIP calls this from one task only.
    static uint8_t message[kMaxQuery + kAnswer];
    const size_t size = pbuf_copy_partial(request, message, kMaxQuery, 0);
    pbuf_free(request);

    size_t end = question_end(message, size);
    if (end == 0)
        return;
    const bool wants_ipv4 = message[end - 4] == 0 && message[end - 3] == 1;

    message[2] = 0x84 | (message[2] & 0x01);  // response, authoritative, copy "recursion desired"
    message[3] = 0x80;                        // recursion available, no error
    memset(message + 6, 0, 6);                // no answers yet; drop any extra records
    if (wants_ipv4) {
        message[7] = 1;
        const uint8_t answer[] = {0xC0, kHeader, 0, 1, 0, 1, 0, 0, 0, 10, 0, 4};  // TTL 10 s
        memcpy(message + end, answer, sizeof(answer));
        memcpy(message + end + sizeof(answer), &netif_ip4_addr(netif)->addr, 4);
        end += kAnswer;
    }

    pbuf* reply = pbuf_alloc(PBUF_TRANSPORT, end, PBUF_RAM);
    if (!reply)
        return;
    pbuf_take(reply, message, end);
    udp_sendto_if(pcb, reply, from, port, netif);
    pbuf_free(reply);
}

struct StartArgs {
    struct netif* netif;
    udp_pcb* pcb;
};

esp_err_t start_in_lwip(void* ctx) {
    auto* args = static_cast<StartArgs*>(ctx);
    udp_pcb* pcb = udp_new_ip_type(IPADDR_TYPE_V4);
    if (!pcb)
        return ESP_ERR_NO_MEM;
    udp_bind_netif(pcb, args->netif);
    if (udp_bind(pcb, &args->netif->ip_addr, 53) != ERR_OK) {
        udp_remove(pcb);
        return ESP_FAIL;
    }
    udp_recv(pcb, on_query, args->netif);
    args->pcb = pcb;
    return ESP_OK;
}

esp_err_t stop_in_lwip(void* pcb) {
    udp_remove(static_cast<udp_pcb*>(pcb));
    return ESP_OK;
}

}  // namespace

esp_err_t DnsResponder::start(esp_netif_t* netif) {
    stop();
    StartArgs args{static_cast<struct netif*>(esp_netif_get_netif_impl(netif)), nullptr};
    if (!args.netif)
        return ESP_ERR_INVALID_STATE;
    const esp_err_t err = esp_netif_tcpip_exec(start_in_lwip, &args);
    pcb_ = args.pcb;
    return err;
}

void DnsResponder::stop() {
    if (pcb_)
        esp_netif_tcpip_exec(stop_in_lwip, pcb_);
    pcb_ = nullptr;
}

}  // namespace flexifi
