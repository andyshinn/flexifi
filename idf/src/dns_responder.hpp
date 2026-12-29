#pragma once

#include "esp_err.h"
#include "esp_netif.h"

struct udp_pcb;

namespace flexifi {

// Answers every A query that arrives on one interface with that interface's address. Runs in the
// lwIP task, so it needs no task or socket of its own.
class DnsResponder {
  public:
    esp_err_t start(esp_netif_t* netif);  // restarts if already running
    void stop();

  private:
    udp_pcb* pcb_ = nullptr;
};

}  // namespace flexifi
