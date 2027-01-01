#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"
#include "esp_netif.h"

#include "config_store.h"

esp_err_t ip_net_apply_ap(esp_netif_t *ap, const app_config_t *cfg);
esp_err_t ip_net_start_dhcp(const app_config_t *cfg);
void ip_net_set_dns_offer(uint32_t dns1_host, uint32_t dns2_host);
void ip_net_apply_sta_static(esp_netif_t *sta, const app_config_t *cfg);
void ip_net_public_start(void);
const char *ip_net_public_ip(void);
void ip_net_uplink_info(char *ip, char *gw, char *dns, size_t len);
bool ip_net_reserved_ip(const uint8_t mac[6], uint32_t *ip_host);
