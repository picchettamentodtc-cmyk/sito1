#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"
#include "esp_netif.h"

esp_err_t traffic_start(esp_netif_t *ap, esp_netif_t *sta);
void traffic_set_ppp(esp_netif_t *ppp);
void traffic_note_client(const uint8_t mac[6], uint32_t ip);
void traffic_client_bytes(const uint8_t mac[6], uint32_t *rx, uint32_t *tx);
uint64_t traffic_session_bytes(void);
uint64_t traffic_total_bytes(void);
void traffic_reset_session(void);
void traffic_reset_total(void);
bool traffic_limit_exceeded(uint32_t limit_mb);
void traffic_poll(void);
