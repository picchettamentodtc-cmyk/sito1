#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"
#include "esp_netif.h"

#define FW_RULE_MAX    8
#define FW_DOMAIN_MAX  12
#define FW_CLIENT_MAX  8
#define FW_LOG_MAX     16

typedef enum {
    FW_PRESET_OPEN = 0,
    FW_PRESET_STANDARD = 1,
    FW_PRESET_STRICT = 2,
} fw_preset_t;

typedef struct {
    bool used;
    uint32_t net;
    uint32_t mask;
    uint16_t port;
    uint32_t hits;
} fw_rule_t;

typedef struct {
    bool used;
    uint8_t mac[6];
    uint16_t aid;
    bool known;
    bool blocked;
    bool internet;
    uint16_t rate_kbps;
    uint8_t hour_start;
    uint8_t hour_end;
    uint32_t ip;
} fw_client_t;

typedef struct {
    bool enabled;
    fw_preset_t preset;
    bool block_inbound;
    bool isolation;
    bool alert_new;
    bool autoblock_unknown;
    uint8_t rule_count;
    fw_rule_t rules[FW_RULE_MAX];
    uint8_t domain_count;
    char domains[FW_DOMAIN_MAX][48];
    uint32_t domain_hits[FW_DOMAIN_MAX];
    uint8_t client_count;
    fw_client_t clients[FW_CLIENT_MAX];
    uint32_t drop_inbound;
    uint32_t drop_rule;
    uint32_t drop_client;
    uint32_t drop_rate;
    uint32_t drop_sched;
    uint32_t drop_dns;
} firewall_cfg_t;

esp_err_t firewall_start(bool enabled);
void firewall_attach(esp_netif_t *ap, esp_netif_t *sta);
void firewall_attach_ppp(esp_netif_t *ppp);
void firewall_poll(void);
firewall_cfg_t *firewall_cfg(void);
esp_err_t firewall_save(void);
void firewall_apply_preset(fw_preset_t preset);
void firewall_note_join(const uint8_t mac[6], uint16_t aid);
bool firewall_join_allowed(const uint8_t mac[6]);
void firewall_set_client_ip(const uint8_t mac[6], uint32_t ip_host);
bool firewall_domain_blocked(const char *name);
bool firewall_active(void);
const char *firewall_alert(void);
void firewall_clear_alert(void);
bool firewall_time_ready(void);
const char *firewall_preset_it(fw_preset_t preset);
size_t firewall_log_copy(char *out, size_t out_len);
bool firewall_parse_mac(const char *text, uint8_t mac[6]);
void firewall_format_mac(const uint8_t mac[6], char *out, size_t out_len);
