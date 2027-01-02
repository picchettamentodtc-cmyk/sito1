#include "firewall.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>

#include "esp_log.h"
#include "esp_netif_net_stack.h"
#include "esp_netif_sntp.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/netif.h"
#include "lwip/pbuf.h"
#include "nvs.h"
#include "uplink.h"

static const char *TAG = "firewall";
static void poll_task(void *arg);

static firewall_cfg_t s_cfg;
static char s_alert[72];
static char s_log[FW_LOG_MAX][72];
static int s_log_head;
static int s_log_count;
static bool s_started;
static bool s_sntp;

typedef struct {
    uint32_t tokens;
    uint32_t last_ms;
} bucket_t;
static bucket_t s_bucket[FW_CLIENT_MAX];

typedef struct {
    bool used;
    uint8_t proto;
    uint32_t remote_ip;
    uint16_t local_port;
    uint16_t remote_port;
    uint32_t expire_ms;
} flow_t;
static flow_t s_flows[32];

static struct netif *s_ap;
static struct netif *s_sta;
static struct netif *s_ppp;
static netif_input_fn s_ap_in;
static netif_input_fn s_sta_in;
static netif_input_fn s_ppp_in;
static netif_linkoutput_fn s_ap_out;
static netif_linkoutput_fn s_sta_out;
static netif_linkoutput_fn s_ppp_out;

static uint32_t now_ms(void)
{
    return (uint32_t)(xTaskGetTickCount() * portTICK_PERIOD_MS);
}

static void log_add(const char *text)
{
    strncpy(s_log[s_log_head], text, sizeof(s_log[0]) - 1);
    s_log[s_log_head][sizeof(s_log[0]) - 1] = '\0';
    s_log_head = (s_log_head + 1) % FW_LOG_MAX;
    if (s_log_count < FW_LOG_MAX) {
        s_log_count++;
    }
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
    s_cfg.enabled = true;
    firewall_apply_preset(FW_PRESET_STANDARD);
    for (int i = 0; i < FW_CLIENT_MAX; i++) {
        s_cfg.clients[i].internet = true;
        s_cfg.clients[i].hour_start = 255;
        s_cfg.clients[i].hour_end = 255;
    }
}

esp_err_t firewall_start(bool enabled)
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
    s_cfg.enabled = enabled;
    s_started = true;
    setenv("TZ", "CET-1CEST,M3.5.0,M10.5.0/3", 1);
    tzset();
    ESP_LOGI(TAG, "firewall %s, profilo %s", enabled ? "acceso" : "spento", firewall_preset_it(s_cfg.preset));
    log_add(enabled ? "firewall acceso" : "firewall spento");
    xTaskCreate(poll_task, "fw_poll", 3072, NULL, 3, NULL);
    return ESP_OK;
}

static void poll_task(void *arg)
{
    (void)arg;
    while (1) {
        firewall_poll();
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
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

bool firewall_active(void)
{
    return s_started && s_cfg.enabled;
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

static int client_index(const fw_client_t *client)
{
    return (int)(client - s_cfg.clients);
}

bool firewall_time_ready(void)
{
    return time(NULL) > 1700000000;
}

static bool schedule_allows(const fw_client_t *client)
{
    if (client->hour_start == 255 || client->hour_end == 255 || client->hour_start == client->hour_end) {
        return true;
    }
    if (!firewall_time_ready()) {
        return true;
    }
    time_t now = time(NULL);
    struct tm local;
    localtime_r(&now, &local);
    int hour = local.tm_hour;
    if (client->hour_start < client->hour_end) {
        return hour >= client->hour_start && hour < client->hour_end;
    }
    return hour >= client->hour_start || hour < client->hour_end;
}

static bool rate_allows(int idx, uint16_t kbps, uint16_t len)
{
    if (kbps == 0) {
        return true;
    }
    uint32_t now = now_ms();
    uint32_t elapsed = now - s_bucket[idx].last_ms;
    s_bucket[idx].last_ms = now;
    uint32_t add = (uint32_t)kbps * 125U * elapsed / 1000U;
    uint32_t cap = (uint32_t)kbps * 250U;
    if (cap < 1500) {
        cap = 1500;
    }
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

static uint16_t be16(const uint8_t *p)
{
    return (uint16_t)((p[0] << 8) | p[1]);
}

static uint32_t be32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

static bool rule_blocks(uint32_t dst, uint16_t port)
{
    for (int i = 0; i < FW_RULE_MAX; i++) {
        fw_rule_t *rule = &s_cfg.rules[i];
        if (!rule->used) {
            continue;
        }
        if ((dst & rule->mask) != (rule->net & rule->mask)) {
            continue;
        }
        if (rule->port != 0 && rule->port != port) {
            continue;
        }
        rule->hits++;
        s_cfg.drop_rule++;
        return true;
    }
    return false;
}

static void flow_add(uint8_t proto, uint32_t remote_ip, uint16_t local_port, uint16_t remote_port)
{
    uint32_t now = now_ms();
    int free_slot = -1;
    for (int i = 0; i < 32; i++) {
        if (s_flows[i].used && s_flows[i].expire_ms < now) {
            s_flows[i].used = false;
        }
        if (s_flows[i].used && s_flows[i].proto == proto && s_flows[i].remote_ip == remote_ip &&
            s_flows[i].local_port == local_port && s_flows[i].remote_port == remote_port) {
            s_flows[i].expire_ms = now + 120000;
            return;
        }
        if (!s_flows[i].used && free_slot < 0) {
            free_slot = i;
        }
    }
    if (free_slot < 0) {
        free_slot = 0;
    }
    s_flows[free_slot].used = true;
    s_flows[free_slot].proto = proto;
    s_flows[free_slot].remote_ip = remote_ip;
    s_flows[free_slot].local_port = local_port;
    s_flows[free_slot].remote_port = remote_port;
    s_flows[free_slot].expire_ms = now + 120000;
}

static bool flow_match(uint8_t proto, uint32_t remote_ip, uint16_t local_port, uint16_t remote_port)
{
    uint32_t now = now_ms();
    for (int i = 0; i < 32; i++) {
        if (s_flows[i].used && s_flows[i].expire_ms >= now && s_flows[i].proto == proto &&
            s_flows[i].remote_ip == remote_ip && s_flows[i].local_port == local_port &&
            s_flows[i].remote_port == remote_port) {
            s_flows[i].expire_ms = now + 120000;
            return true;
        }
    }
    return false;
}

static bool parse_ip(const uint8_t *packet, uint16_t len, bool ethernet, const uint8_t **ip, uint16_t *ip_len)
{
    if (ethernet) {
        if (len < 34 || be16(packet + 12) != 0x0800) {
            return false;
        }
        *ip = packet + 14;
        *ip_len = (uint16_t)(len - 14);
    } else {
        *ip = packet;
        *ip_len = len;
    }
    return *ip_len >= 20 && ((*ip)[0] >> 4) == 4;
}

static bool ap_allow_frame(const uint8_t *frame, uint16_t len)
{
    if (!firewall_active() || frame == NULL || len < 34 || be16(frame + 12) != 0x0800) {
        return true;
    }
    const uint8_t *ip = frame + 14;
    if ((ip[0] >> 4) != 4) {
        return true;
    }
    uint8_t ihl = (uint8_t)((ip[0] & 0x0F) * 4);
    if (len < (uint16_t)(14 + ihl + 4)) {
        return true;
    }
    uint32_t src = be32(ip + 12);
    uint32_t dst = be32(ip + 16);
    uint8_t proto = ip[9];
    uint16_t sport = 0;
    uint16_t dport = 0;
    if (proto == 6 || proto == 17) {
        sport = be16(ip + ihl);
        dport = be16(ip + ihl + 2);
    }

    fw_client_t *client = find_client(frame + 6, false);
    if (client) {
        client->ip = src;
    }

    bool local_dst = false;
    for (int i = 0; i < FW_CLIENT_MAX; i++) {
        if (s_cfg.clients[i].used && s_cfg.clients[i].ip != 0 && s_cfg.clients[i].ip == dst) {
            local_dst = true;
            break;
        }
    }
    if (s_cfg.isolation && local_dst) {
        s_cfg.drop_client++;
        log_add("isolamento client");
        return false;
    }

    if ((dst & 0xFFFFFF00) == (src & 0xFFFFFF00) && !local_dst) {
        return true;
    }

    if (client) {
        if (client->blocked || !client->internet) {
            s_cfg.drop_client++;
            return false;
        }
        if (!schedule_allows(client)) {
            s_cfg.drop_sched++;
            log_add("fuori orario");
            return false;
        }
        if (!rate_allows(client_index(client), client->rate_kbps, len)) {
            s_cfg.drop_rate++;
            return false;
        }
    }
    if (rule_blocks(dst, dport)) {
        log_add("regola destinazione");
        return false;
    }
    if (proto == 6 || proto == 17) {
        flow_add(proto, dst, sport, dport);
    }
    return true;
}

static bool uplink_allow_packet(const uint8_t *packet, uint16_t len, bool ethernet)
{
    if (!firewall_active() || !s_cfg.block_inbound) {
        return true;
    }
    const uint8_t *ip = NULL;
    uint16_t ip_len = 0;
    if (!parse_ip(packet, len, ethernet, &ip, &ip_len)) {
        return true;
    }
    uint8_t ihl = (uint8_t)((ip[0] & 0x0F) * 4);
    uint8_t proto = ip[9];
    uint32_t src = be32(ip + 12);
    if (proto == 1) {
        return true;
    }
    if ((proto == 6 || proto == 17) && ip_len >= (uint16_t)(ihl + 4)) {
        uint16_t sport = be16(ip + ihl);
        uint16_t dport = be16(ip + ihl + 2);
        if (sport == 53 || sport == 67 || dport == 68) {
            return true;
        }
        if (flow_match(proto, src, dport, sport)) {
            return true;
        }
        if (proto == 6 && ip_len >= (uint16_t)(ihl + 14)) {
            uint8_t flags = ip[ihl + 13];
            bool syn = (flags & 0x02) != 0;
            bool ack = (flags & 0x10) != 0;
            if (!(syn && !ack)) {
                return true;
            }
        }
    }
    s_cfg.drop_inbound++;
    log_add("ingresso uplink bloccato");
    return false;
}

static void note_outbound_ip(const uint8_t *packet, uint16_t len, bool ethernet)
{
    if (!firewall_active()) {
        return;
    }
    const uint8_t *ip = NULL;
    uint16_t ip_len = 0;
    if (!parse_ip(packet, len, ethernet, &ip, &ip_len)) {
        return;
    }
    uint8_t proto = ip[9];
    uint8_t ihl = (uint8_t)((ip[0] & 0x0F) * 4);
    if ((proto == 6 || proto == 17) && ip_len >= (uint16_t)(ihl + 4)) {
        flow_add(proto, be32(ip + 16), be16(ip + ihl), be16(ip + ihl + 2));
    }
}

static bool copy_packet(struct pbuf *p, uint8_t *buf, uint16_t buf_len, uint16_t *out_len)
{
    uint16_t n = p->tot_len < buf_len ? p->tot_len : buf_len;
    if (pbuf_copy_partial(p, buf, n, 0) != n) {
        return false;
    }
    *out_len = p->tot_len;
    return true;
}

static err_t ap_input(struct pbuf *p, struct netif *inp)
{
    uint8_t buf[96];
    uint16_t len = 0;
    if (copy_packet(p, buf, sizeof(buf), &len) && !ap_allow_frame(buf, len)) {
        pbuf_free(p);
        return ERR_OK;
    }
    return s_ap_in(p, inp);
}

static err_t ap_output(struct netif *nif, struct pbuf *p)
{
    uint8_t buf[96];
    uint16_t len = 0;
    if (firewall_active() && copy_packet(p, buf, sizeof(buf), &len) && len >= 34 && be16(buf + 12) == 0x0800) {
        fw_client_t *client = NULL;
        uint32_t dst = be32(buf + 14 + 16);
        for (int i = 0; i < FW_CLIENT_MAX; i++) {
            if (s_cfg.clients[i].used && s_cfg.clients[i].ip == dst) {
                client = &s_cfg.clients[i];
                break;
            }
        }
        if (client && client->rate_kbps && !rate_allows(client_index(client), client->rate_kbps, len)) {
            s_cfg.drop_rate++;
            return ERR_OK;
        }
    }
    return s_ap_out(nif, p);
}

static err_t sta_input(struct pbuf *p, struct netif *inp)
{
    uint8_t buf[96];
    uint16_t len = 0;
    if (copy_packet(p, buf, sizeof(buf), &len) && !uplink_allow_packet(buf, len, true)) {
        pbuf_free(p);
        return ERR_OK;
    }
    return s_sta_in(p, inp);
}

static err_t sta_output(struct netif *nif, struct pbuf *p)
{
    uint8_t buf[96];
    uint16_t len = 0;
    if (copy_packet(p, buf, sizeof(buf), &len)) {
        note_outbound_ip(buf, len, true);
    }
    return s_sta_out(nif, p);
}

static err_t ppp_input(struct pbuf *p, struct netif *inp)
{
    uint8_t buf[96];
    uint16_t len = 0;
    if (copy_packet(p, buf, sizeof(buf), &len) && !uplink_allow_packet(buf, len, false)) {
        pbuf_free(p);
        return ERR_OK;
    }
    return s_ppp_in(p, inp);
}

static err_t ppp_output(struct netif *nif, struct pbuf *p)
{
    uint8_t buf[96];
    uint16_t len = 0;
    if (copy_packet(p, buf, sizeof(buf), &len)) {
        note_outbound_ip(buf, len, false);
    }
    return s_ppp_out(nif, p);
}

static void hook(struct netif *nif, netif_input_fn *in_slot, netif_linkoutput_fn *out_slot,
                 netif_input_fn in_fn, netif_linkoutput_fn out_fn)
{
    if (nif == NULL || nif->input == in_fn) {
        return;
    }
    *in_slot = nif->input;
    if (nif->input) {
        nif->input = in_fn;
    }
    *out_slot = nif->linkoutput;
    if (nif->linkoutput && out_fn) {
        nif->linkoutput = out_fn;
    }
}

void firewall_attach(esp_netif_t *ap, esp_netif_t *sta)
{
    s_ap = esp_netif_get_netif_impl(ap);
    s_sta = esp_netif_get_netif_impl(sta);
    hook(s_ap, &s_ap_in, &s_ap_out, ap_input, ap_output);
    hook(s_sta, &s_sta_in, &s_sta_out, sta_input, sta_output);
}

void firewall_attach_ppp(esp_netif_t *ppp)
{
    s_ppp = esp_netif_get_netif_impl(ppp);
    hook(s_ppp, &s_ppp_in, &s_ppp_out, ppp_input, ppp_output);
}

void firewall_poll(void)
{
    hook(s_ap, &s_ap_in, &s_ap_out, ap_input, ap_output);
    hook(s_sta, &s_sta_in, &s_sta_out, sta_input, sta_output);
    if (s_ppp) {
        hook(s_ppp, &s_ppp_in, &s_ppp_out, ppp_input, ppp_output);
    }
    if (!s_sntp && uplink_online()) {
        esp_sntp_config_t cfg = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
        if (esp_netif_sntp_init(&cfg) == ESP_OK) {
            s_sntp = true;
            log_add("orario NTP avviato");
        }
    }
}

void firewall_note_join(const uint8_t mac[6], uint16_t aid)
{
    if (!s_started) {
        return;
    }
    fw_client_t *client = find_client(mac, true);
    if (client == NULL) {
        return;
    }
    client->aid = aid;
    char mac_text[18];
    firewall_format_mac(mac, mac_text, sizeof(mac_text));
    if (!client->known && s_cfg.alert_new && s_cfg.enabled) {
        snprintf(s_alert, sizeof(s_alert), "Nuovo dispositivo %s", mac_text);
        log_add(s_alert);
    }
    if (s_cfg.enabled && !client->known && s_cfg.autoblock_unknown) {
        client->blocked = true;
    }
    if (!client->known) {
        client->known = true;
        firewall_save();
    }
    if (s_cfg.enabled && client->blocked && aid != 0) {
        esp_wifi_deauth_sta(aid);
    }
}

bool firewall_join_allowed(const uint8_t mac[6])
{
    if (!firewall_active()) {
        return true;
    }
    fw_client_t *client = find_client(mac, false);
    return client == NULL || !client->blocked;
}

void firewall_set_client_ip(const uint8_t mac[6], uint32_t ip_host)
{
    fw_client_t *client = find_client(mac, true);
    if (client) {
        client->ip = ip_host;
    }
}

bool firewall_domain_blocked(const char *name)
{
    if (!firewall_active() || name == NULL || name[0] == '\0') {
        return false;
    }
    for (int i = 0; i < FW_DOMAIN_MAX; i++) {
        if (s_cfg.domains[i][0] == '\0') {
            continue;
        }
        size_t nlen = strlen(name);
        size_t dlen = strlen(s_cfg.domains[i]);
        bool match = strcasecmp(name, s_cfg.domains[i]) == 0;
        if (!match && nlen > dlen && name[nlen - dlen - 1] == '.' &&
            strcasecmp(name + nlen - dlen, s_cfg.domains[i]) == 0) {
            match = true;
        }
        if (match) {
            s_cfg.domain_hits[i]++;
            s_cfg.drop_dns++;
            log_add("dominio bloccato");
            return true;
        }
    }
    return false;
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
    if (preset == FW_PRESET_OPEN) {
        return "aperto";
    }
    if (preset == FW_PRESET_STRICT) {
        return "rigido";
    }
    return "standard";
}

size_t firewall_log_copy(char *out, size_t out_len)
{
    if (out == NULL || out_len == 0) {
        return 0;
    }
    out[0] = '\0';
    size_t used = 0;
    int start = (s_log_head - s_log_count + FW_LOG_MAX) % FW_LOG_MAX;
    for (int i = 0; i < s_log_count; i++) {
        int n = snprintf(out + used, out_len - used, "%s\n", s_log[(start + i) % FW_LOG_MAX]);
        if (n < 0 || (size_t)n >= out_len - used) {
            break;
        }
        used += (size_t)n;
    }
    return used;
}

bool firewall_parse_mac(const char *text, uint8_t mac[6])
{
    unsigned m[6];
    if (text == NULL || sscanf(text, "%x:%x:%x:%x:%x:%x", &m[0], &m[1], &m[2], &m[3], &m[4], &m[5]) != 6) {
        return false;
    }
    for (int i = 0; i < 6; i++) {
        if (m[i] > 255) {
            return false;
        }
        mac[i] = (uint8_t)m[i];
    }
    return true;
}

void firewall_format_mac(const uint8_t mac[6], char *out, size_t out_len)
{
    snprintf(out, out_len, "%02X:%02X:%02X:%02X:%02X:%02X", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
}
