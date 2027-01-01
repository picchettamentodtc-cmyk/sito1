#include "firewall.h"

#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <time.h>

#include "diag_log.h"
#include "esp_log.h"
#include "lwip/prot/ip4.h"
#include "nvs.h"

static const char *TAG = "firewall";
static firewall_cfg_t s_cfg;
static char s_alert[64];
static uint32_t s_client_ip[FW_CLIENT_MAX];

typedef struct {
    uint32_t tokens;
    uint32_t last_ms;
} bucket_t;
static bucket_t s_bucket[FW_CLIENT_MAX];

static uint32_t now_ms(void)
{
    return (uint32_t)(xTaskGetTickCount() * portTICK_PERIOD_MS);
}

void firewall_apply_preset(fw_preset_t preset)
{
    s_cfg.preset = preset;
    if (preset == FW_PRESET_OPEN) {
        s_cfg.block_inbound = false;
        s_cfg.isolation = false;
        s_cfg.alert_new = true;
        s_cfg.autoblock_unknown = false;
    } else if (preset == FW_PRESET_STRICT) {
        s_cfg.block_inbound = true;
        s_cfg.isolation = true;
        s_cfg.alert_new = true;
        s_cfg.autoblock_unknown = true;
    } else {
        s_cfg.preset = FW_PRESET_STANDARD;
        s_cfg.block_inbound = true;
        s_cfg.isolation = false;
        s_cfg.alert_new = true;
        s_cfg.autoblock_unknown = false;
    }
}

static void defaults(void)
{
    memset(&s_cfg, 0, sizeof(s_cfg));
    firewall_apply_preset(FW_PRESET_STANDARD);
    for (int i = 0; i < FW_CLIENT_MAX; i++) {
        s_cfg.clients[i].internet = true;
        s_cfg.clients[i].hour_start = 255;
        s_cfg.clients[i].hour_end = 255;
    }
}

esp_err_t firewall_start(void)
{
    defaults();
    nvs_handle_t nvs;
    if (nvs_open("fwcfg", NVS_READONLY, &nvs) == ESP_OK) {
        size_t len = sizeof(s_cfg);
        firewall_cfg_t loaded;
        if (nvs_get_blob(nvs, "cfg", &loaded, &len) == ESP_OK && len == sizeof(loaded)) {
            s_cfg = loaded;
        }
        nvs_close(nvs);
    }
    ESP_LOGI(TAG, "firewall %s", firewall_preset_it(s_cfg.preset));
    diag_log_add("firewall %s", firewall_preset_it(s_cfg.preset));
    return ESP_OK;
}

firewall_cfg_t *firewall_cfg(void)
{
    return &s_cfg;
}

esp_err_t firewall_save(void)
{
    nvs_handle_t nvs;
    esp_err_t err = nvs_open("fwcfg", NVS_READWRITE, &nvs);
    if (err != ESP_OK) {
        return err;
    }
    err = nvs_set_blob(nvs, "cfg", &s_cfg, sizeof(s_cfg));
    if (err == ESP_OK) {
        err = nvs_commit(nvs);
    }
    nvs_close(nvs);
    return err;
}

static fw_client_t *find_client(const uint8_t mac[6], bool create)
{
    for (int i = 0; i < FW_CLIENT_MAX; i++) {
        if (s_cfg.clients[i].used && memcmp(s_cfg.clients[i].mac, mac, 6) == 0) {
            return &s_cfg.clients[i];
        }
    }
    if (!create) {
        return NULL;
    }
    for (int i = 0; i < FW_CLIENT_MAX; i++) {
        if (!s_cfg.clients[i].used) {
            memset(&s_cfg.clients[i], 0, sizeof(s_cfg.clients[i]));
            s_cfg.clients[i].used = true;
            memcpy(s_cfg.clients[i].mac, mac, 6);
            s_cfg.clients[i].internet = true;
            s_cfg.clients[i].hour_start = 255;
            s_cfg.clients[i].hour_end = 255;
            if (s_cfg.client_count < FW_CLIENT_MAX) {
                s_cfg.client_count++;
            }
            return &s_cfg.clients[i];
        }
    }
    return NULL;
}

static int client_index(const fw_client_t *c)
{
    return (int)(c - s_cfg.clients);
}

bool firewall_time_ready(void)
{
    time_t now = time(NULL);
    return now > 1700000000;
}

static bool schedule_allows(const fw_client_t *c)
{
    if (c->hour_start == 255 || c->hour_end == 255) {
        return true;
    }
    if (!firewall_time_ready()) {
        return true;
    }
    time_t now = time(NULL);
    struct tm tm_now;
    localtime_r(&now, &tm_now);
    int hour = tm_now.tm_hour;
    if (c->hour_start == c->hour_end) {
        return true;
    }
    if (c->hour_start < c->hour_end) {
        return hour >= c->hour_start && hour < c->hour_end;
    }
    return hour >= c->hour_start || hour < c->hour_end;
}

static bool rate_allows(int idx, uint16_t kbps, uint16_t len)
{
    if (kbps == 0) {
        return true;
    }
    uint32_t now = now_ms();
    uint32_t elapsed = now - s_bucket[idx].last_ms;
    s_bucket[idx].last_ms = now;
    uint32_t add = (uint32_t)kbps * 125U * elapsed / 1000U; /* kbps -> bytes/s */
    uint32_t cap = (uint32_t)kbps * 250U;
    s_bucket[idx].tokens += add;
    if (s_bucket[idx].tokens > cap) {
        s_bucket[idx].tokens = cap;
    }
    if (s_bucket[idx].tokens < len) {
        return false;
    }
    s_bucket[idx].tokens -= len;
    return true;
}

static bool ip_blocked(uint32_t dst_host, uint16_t port)
{
    for (int i = 0; i < FW_RULE_MAX; i++) {
        fw_rule_t *r = &s_cfg.rules[i];
        if (!r->used) {
            continue;
        }
        if ((dst_host & r->mask) != (r->net & r->mask)) {
            continue;
        }
        if (r->port != 0 && r->port != port) {
            continue;
        }
        r->hits++;
        s_cfg.drop_rule++;
        return true;
    }
    return false;
}

static uint16_t be16(const uint8_t *p)
{
    return (uint16_t)((p[0] << 8) | p[1]);
}

static uint32_t be32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

bool firewall_ap_allow(const uint8_t *frame, uint16_t len)
{
    if (frame == NULL || len < 34) {
        return true;
    }
    if (be16(frame + 12) != 0x0800) {
        return true;
    }
    const uint8_t *ip = frame + 14;
    if ((ip[0] >> 4) != 4) {
        return true;
    }
    uint8_t ihl = (uint8_t)((ip[0] & 0x0F) * 4);
    if (len < 14 + ihl + 4) {
        return true;
    }
    uint32_t src = be32(ip + 12);
    uint32_t dst = be32(ip + 16);
    uint8_t proto = ip[9];
    uint16_t dport = 0;
    if ((proto == 6 || proto == 17) && len >= 14 + ihl + 4) {
        dport = be16(ip + ihl + 2);
    }

    /* Traffico verso lo Stick resta consentito, cosi la pagina admin resta raggiungibile. */
    if ((dst & 0xFFFFFF00) == 0xC0A80400 && dst != 0xC0A80401 && s_cfg.isolation) {
        s_cfg.drop_client++;
        return false;
    }
    if (dst == 0xC0A80401) {
        return true;
    }

    fw_client_t *client = NULL;
    for (int i = 0; i < FW_CLIENT_MAX; i++) {
        if (s_cfg.clients[i].used && s_client_ip[i] == src) {
            client = &s_cfg.clients[i];
            break;
        }
    }
    if (client) {
        if (client->blocked || !client->internet) {
            s_cfg.drop_client++;
            return false;
        }
        if (!schedule_allows(client)) {
            s_cfg.drop_sched++;
            return false;
        }
        if (!rate_allows(client_index(client), client->rate_kbps, len)) {
            s_cfg.drop_rate++;
            return false;
        }
    }
    if (ip_blocked(dst, dport)) {
        return false;
    }
    return true;
}

bool firewall_uplink_allow(const uint8_t *packet, uint16_t len, bool ethernet)
{
    if (!s_cfg.block_inbound || packet == NULL) {
        return true;
    }
    const uint8_t *ip = packet;
    uint16_t ip_len = len;
    if (ethernet) {
        if (len < 34 || be16(packet + 12) != 0x0800) {
            return true;
        }
        ip = packet + 14;
        ip_len = (uint16_t)(len - 14);
    }
    if (ip_len < 20 || (ip[0] >> 4) != 4) {
        return true;
    }
    uint8_t ihl = (uint8_t)((ip[0] & 0x0F) * 4);
    uint8_t proto = ip[9];
    if (proto == 1) {
        return true; /* ICMP di ritorno */
    }
    if ((proto == 6 || proto == 17) && ip_len >= ihl + 4) {
        uint16_t sport = be16(ip + ihl);
        uint16_t dport = be16(ip + ihl + 2);
        if (sport == 53 || sport == 67 || sport == 68 || dport == 68) {
            return true;
        }
        /* Porte inoltrate esplicitamente. */
        for (int i = 0; i < FW_FORWARD_MAX; i++) {
            if (s_cfg.forwards[i].used && s_cfg.forwards[i].proto == proto &&
                s_cfg.forwards[i].ext_port == dport) {
                s_cfg.forwards[i].hits++;
                return true;
            }
        }
        /* TCP non SYN e risposte: lascia passare il ritorno delle connessioni uscenti.
           Il SYN entrante non richiesto viene scartato. */
        if (proto == 6 && ip_len >= ihl + 14) {
            uint8_t flags = ip[ihl + 13];
            bool syn = (flags & 0x02) != 0;
            bool ack = (flags & 0x10) != 0;
            if (!(syn && !ack)) {
                return true;
            }
        } else if (proto == 17) {
            /* Senza tabella conntrack completa, UDP di ritorno resta consentito
               salvo SYN-equivalente: le richieste UDP nuove verso porte non inoltrate
               vengono scartate se la porta destinazione e bassa e non e una risposta DNS/DHCP. */
            if (sport > 1023) {
                return true;
            }
        }
    }
    s_cfg.drop_inbound++;
    return false;
}

void firewall_note_join(const uint8_t mac[6])
{
    fw_client_t *c = find_client(mac, true);
    if (c == NULL) {
        return;
    }
    if (!c->known && s_cfg.alert_new) {
        snprintf(s_alert, sizeof(s_alert), "Nuovo %02X:%02X:%02X", mac[3], mac[4], mac[5]);
        diag_log_add("nuovo dispositivo %02X:%02X:%02X:%02X:%02X:%02X",
                     mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    }
    if (!c->known && s_cfg.autoblock_unknown) {
        c->blocked = true;
        firewall_save();
    } else if (!c->known) {
        c->known = true;
        firewall_save();
    }
}

bool firewall_join_allowed(const uint8_t mac[6])
{
    fw_client_t *c = find_client(mac, false);
    if (c && c->blocked) {
        return false;
    }
    return true;
}

void firewall_set_client_ip(const uint8_t mac[6], uint32_t ip_host)
{
    fw_client_t *c = find_client(mac, true);
    if (c) {
        s_client_ip[client_index(c)] = ip_host;
    }
}

bool firewall_domain_blocked(const char *name)
{
    if (name == NULL || name[0] == '\0') {
        return false;
    }
    for (int i = 0; i < FW_DOMAIN_MAX; i++) {
        if (s_cfg.domains[i][0] == '\0') {
            continue;
        }
        size_t nlen = strlen(name);
        size_t dlen = strlen(s_cfg.domains[i]);
        if (strcasecmp(name, s_cfg.domains[i]) == 0) {
            s_cfg.domain_hits[i]++;
            return true;
        }
        if (nlen > dlen && name[nlen - dlen - 1] == '.' &&
            strcasecmp(name + nlen - dlen, s_cfg.domains[i]) == 0) {
            s_cfg.domain_hits[i]++;
            return true;
        }
    }
    return false;
}

void firewall_apply_forwards(uint32_t uplink_ip_host)
{
    (void)uplink_ip_host;
    /* Le regole effettive vengono applicate da uplink quando conosce l'IP. */
}

const char *firewall_alert(void)
{
    return s_alert;
}

void firewall_clear_alert(void)
{
    s_alert[0] = '\0';
}

const char *firewall_preset_it(fw_preset_t preset)
{
    switch (preset) {
    case FW_PRESET_OPEN:
        return "aperto";
    case FW_PRESET_STRICT:
        return "rigido";
    default:
        return "standard";
    }
}
