#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#define FW_RULE_MAX     8
#define FW_DOMAIN_MAX   12
#define FW_CLIENT_MAX   8
#define FW_FORWARD_MAX  4

typedef enum {
    FW_PRESET_OPEN = 0,
    FW_PRESET_STANDARD = 1,
    FW_PRESET_STRICT = 2,
} fw_preset_t;

typedef struct {
    bool used;
    uint32_t net;     /* host order */
    uint32_t mask;
    uint16_t port;    /* 0 = any */
    uint32_t hits;
} fw_rule_t;

typedef struct {
    bool used;
    uint8_t proto;    /* 6 TCP, 17 UDP */
    uint16_t ext_port;
    uint16_t int_port;
    uint32_t client_ip; /* host order */
    uint32_t hits;
} fw_forward_t;

typedef struct {
    bool used;
    uint8_t mac[6];
    bool known;
    bool blocked;
    bool internet;
    uint16_t rate_kbps;
    uint8_t hour_start; /* 255 = always */
    uint8_t hour_end;
} fw_client_t;

typedef struct {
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
    uint8_t forward_count;
    fw_forward_t forwards[FW_FORWARD_MAX];
    uint8_t client_count;
    fw_client_t clients[FW_CLIENT_MAX];
    uint32_t drop_inbound;
    uint32_t drop_rule;
    uint32_t drop_client;
    uint32_t drop_rate;
    uint32_t drop_sched;
} firewall_cfg_t;

esp_err_t firewall_start(void);
firewall_cfg_t *firewall_cfg(void);
esp_err_t firewall_save(void);
void firewall_apply_preset(fw_preset_t preset);
bool firewall_ap_allow(const uint8_t *frame, uint16_t len);
bool firewall_uplink_allow(const uint8_t *packet, uint16_t len, bool ethernet);
void firewall_note_join(const uint8_t mac[6]);
bool firewall_join_allowed(const uint8_t mac[6]);
void firewall_set_client_ip(const uint8_t mac[6], uint32_t ip_host);
bool firewall_domain_blocked(const char *name);
void firewall_apply_forwards(uint32_t uplink_ip_host);
const char *firewall_alert(void);
void firewall_clear_alert(void);
bool firewall_time_ready(void);
const char *firewall_preset_it(fw_preset_t preset);
