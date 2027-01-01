#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

esp_err_t dns_fwd_start(void);
void dns_fwd_set_upstream(bool online, uint32_t dns_ipv4_host);
bool dns_fwd_online(void);
void dns_fwd_set_ap_ip(uint32_t ap_ip_host);
