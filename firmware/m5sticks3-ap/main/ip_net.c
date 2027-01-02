#include "ip_net.h"

#include <stdio.h>
#include <string.h>

#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "firewall.h"
#include "lwip/inet.h"
#include "lwip/sockets.h"
#include "uplink.h"

static const char *TAG = "ip-net";

static app_config_t s_cfg;
static uint32_t s_dns1;
static uint32_t s_dns2;
static char s_public[20] = "n.d.";
static uint32_t s_lease_ip[16];
static uint8_t s_lease_mac[16][6];
static int s_lease_count;

static uint32_t ip_nbo(const char *text)
{
    uint32_t host = 0;
    config_parse_ip(text, &host);
    return htonl(host);
}

esp_err_t ip_net_apply_ap(esp_netif_t *ap, const app_config_t *cfg)
{
    s_cfg = *cfg;
    esp_netif_ip_info_t info = {0};
    info.ip.addr = ip_nbo(cfg->ap_ip);
    info.gw.addr = info.ip.addr;
    info.netmask.addr = ip_nbo(cfg->ap_mask);
    ESP_ERROR_CHECK_WITHOUT_ABORT(esp_netif_dhcps_stop(ap));
    esp_err_t err = esp_netif_set_ip_info(ap, &info);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "IP hotspot non impostato");
        return err;
    }
    /* Il DHCP interno resta spento: lo gestisce il server con prenotazioni. */
    return ESP_OK;
}

static int find_opt(const uint8_t *pkt, int len, uint8_t code, const uint8_t **val, uint8_t *vlen)
{
    int pos = 240;
    while (pos + 1 < len) {
        uint8_t c = pkt[pos++];
        if (c == 0) {
            continue;
        }
        if (c == 255) {
            break;
        }
        if (pos >= len) {
            break;
        }
        uint8_t l = pkt[pos++];
        if (pos + l > len) {
            break;
        }
        if (c == code) {
            *val = pkt + pos;
            *vlen = l;
            return 0;
        }
        pos += l;
    }
    return -1;
}

static uint32_t allocate_ip(const uint8_t mac[6])
{
    uint32_t reserved = 0;
    if (ip_net_reserved_ip(mac, &reserved)) {
        return reserved;
    }
    for (int i = 0; i < s_lease_count; i++) {
        if (memcmp(s_lease_mac[i], mac, 6) == 0) {
            return s_lease_ip[i];
        }
    }
    uint32_t start = 0, end = 0;
    config_parse_ip(s_cfg.dhcp_start, &start);
    config_parse_ip(s_cfg.dhcp_end, &end);
    for (uint32_t ip = start; ip <= end; ip++) {
        bool used = false;
        for (int i = 0; i < s_lease_count; i++) {
            if (s_lease_ip[i] == ip) {
                used = true;
                break;
            }
        }
        for (uint8_t r = 0; r < s_cfg.res_count; r++) {
            uint32_t rip = 0;
            config_parse_ip(s_cfg.res_ip[r], &rip);
            if (rip == ip) {
                used = true;
            }
        }
        if (!used && s_lease_count < 16) {
            memcpy(s_lease_mac[s_lease_count], mac, 6);
            s_lease_ip[s_lease_count] = ip;
            s_lease_count++;
            return ip;
        }
    }
    return 0;
}

bool ip_net_reserved_ip(const uint8_t mac[6], uint32_t *ip_host)
{
    for (uint8_t i = 0; i < s_cfg.res_count; i++) {
        if (memcmp(s_cfg.res_mac[i], mac, 6) == 0) {
            return config_parse_ip(s_cfg.res_ip[i], ip_host);
        }
    }
    return false;
}

static void dhcp_reply(int sock, const uint8_t *req, int req_len, uint8_t type, uint32_t yiaddr_host,
                       const struct sockaddr_in *from)
{
    uint8_t out[300];
    memset(out, 0, sizeof(out));
    out[0] = 2;
    out[1] = 1;
    out[2] = 6;
    memcpy(out + 4, req + 4, 4);
    memcpy(out + 10, req + 10, 2);
    uint32_t yi = htonl(yiaddr_host);
    memcpy(out + 16, &yi, 4);
    uint32_t sip = ip_nbo(s_cfg.ap_ip);
    memcpy(out + 20, &sip, 4);
    memcpy(out + 28, req + 28, 16);
    out[236] = 99;
    out[237] = 130;
    out[238] = 83;
    out[239] = 99;
    int p = 240;
    out[p++] = 53;
    out[p++] = 1;
    out[p++] = type;
    out[p++] = 54;
    out[p++] = 4;
    memcpy(out + p, &sip, 4);
    p += 4;
    out[p++] = 51;
    out[p++] = 4;
    uint32_t lease = htonl((uint32_t)s_cfg.lease_min * 60U);
    memcpy(out + p, &lease, 4);
    p += 4;
    out[p++] = 1;
    out[p++] = 4;
    uint32_t mask = ip_nbo(s_cfg.ap_mask);
    memcpy(out + p, &mask, 4);
    p += 4;
    out[p++] = 3;
    out[p++] = 4;
    memcpy(out + p, &sip, 4);
    p += 4;
    out[p++] = 6;
    out[p++] = 8;
    uint32_t d1 = htonl(s_dns1 ? s_dns1 : ntohl(sip));
    uint32_t d2 = htonl(s_dns2);
    memcpy(out + p, &d1, 4);
    p += 4;
    memcpy(out + p, &d2, 4);
    p += 4;
    out[p++] = 255;

    struct sockaddr_in dst = {
        .sin_family = AF_INET,
        .sin_port = htons(68),
        .sin_addr.s_addr = htonl(INADDR_BROADCAST),
    };
    (void)from;
    (void)req_len;
    sendto(sock, out, p, 0, (struct sockaddr *)&dst, sizeof(dst));
}

static void dhcp_task(void *arg)
{
    (void)arg;
    int sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (sock < 0) {
        vTaskDelete(NULL);
        return;
    }
    int yes = 1;
    setsockopt(sock, SOL_SOCKET, SO_BROADCAST, &yes, sizeof(yes));
    struct sockaddr_in addr = {
        .sin_family = AF_INET,
        .sin_port = htons(67),
        .sin_addr.s_addr = htonl(INADDR_ANY),
    };
    if (bind(sock, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        ESP_LOGE(TAG, "bind DHCP fallito");
        close(sock);
        vTaskDelete(NULL);
        return;
    }
    uint8_t rx[512];
    while (1) {
        struct sockaddr_in from;
        socklen_t slen = sizeof(from);
        int len = recvfrom(sock, rx, sizeof(rx), 0, (struct sockaddr *)&from, &slen);
        if (len < 240 || rx[0] != 1) {
            continue;
        }
        const uint8_t *val = NULL;
        uint8_t vlen = 0;
        if (find_opt(rx, len, 53, &val, &vlen) != 0 || vlen < 1) {
            continue;
        }
        uint8_t type = val[0];
        if (type != 1 && type != 3) {
            continue;
        }
        uint32_t offer = allocate_ip(rx + 28);
        if (offer == 0) {
            continue;
        }
        firewall_set_client_ip(rx + 28, offer);
        dhcp_reply(sock, rx, len, type == 1 ? 2 : 5, offer, &from);
    }
}

esp_err_t ip_net_start_dhcp(const app_config_t *cfg)
{
    s_cfg = *cfg;
    uint32_t ap = 0;
    config_parse_ip(cfg->ap_ip, &ap);
    s_dns1 = ap;
    s_dns2 = 0;
    if (xTaskCreate(dhcp_task, "dhcp", 4096, NULL, 5, NULL) != pdPASS) {
        return ESP_ERR_NO_MEM;
    }
    ESP_LOGI(TAG, "DHCP %s-%s lease %u min", cfg->dhcp_start, cfg->dhcp_end, cfg->lease_min);
    return ESP_OK;
}

void ip_net_set_dns_offer(uint32_t dns1_host, uint32_t dns2_host)
{
    s_dns1 = dns1_host;
    s_dns2 = dns2_host;
}

void ip_net_apply_sta_static(esp_netif_t *sta, const app_config_t *cfg)
{
    if (!cfg->sta_static || sta == NULL) {
        return;
    }
    esp_netif_ip_info_t info = {0};
    info.ip.addr = ip_nbo(cfg->sta_ip);
    info.gw.addr = ip_nbo(cfg->sta_gw);
    info.netmask.addr = ip_nbo(cfg->sta_mask);
    if (info.ip.addr == 0 || info.gw.addr == 0) {
        ESP_LOGW(TAG, "IP statico uplink incompleto");
        return;
    }
    esp_netif_dhcpc_stop(sta);
    if (esp_netif_set_ip_info(sta, &info) != ESP_OK) {
        ESP_LOGE(TAG, "IP statico uplink non impostato");
        return;
    }
    if (config_parse_ip(cfg->sta_dns, NULL)) {
        esp_netif_dns_info_t dns = {0};
        dns.ip.type = ESP_IPADDR_TYPE_V4;
        dns.ip.u_addr.ip4.addr = ip_nbo(cfg->sta_dns);
        esp_netif_set_dns_info(sta, ESP_NETIF_DNS_MAIN, &dns);
    }
    ESP_LOGI(TAG, "uplink con IP statico");
}

static void public_task(void *arg)
{
    (void)arg;
    while (1) {
        if (uplink_online()) {
            esp_http_client_config_t cfg = {
                .url = "http://api.ipify.org",
                .timeout_ms = 4000,
            };
            esp_http_client_handle_t client = esp_http_client_init(&cfg);
            if (client && esp_http_client_open(client, 0) == ESP_OK) {
                esp_http_client_fetch_headers(client);
                char buf[20] = {0};
                int n = esp_http_client_read(client, buf, sizeof(buf) - 1);
                if (n > 6 && n < 16) {
                    buf[n] = '\0';
                    strncpy(s_public, buf, sizeof(s_public) - 1);
                }
                esp_http_client_close(client);
            }
            if (client) {
                esp_http_client_cleanup(client);
            }
        }
        vTaskDelay(pdMS_TO_TICKS(300000));
    }
}

void ip_net_public_start(void)
{
    xTaskCreate(public_task, "pubip", 4096, NULL, 3, NULL);
}

const char *ip_net_public_ip(void)
{
    return s_public;
}

void ip_net_uplink_info(char *ip, char *gw, char *dns, size_t len)
{
    snprintf(ip, len, "n.d.");
    snprintf(gw, len, "n.d.");
    snprintf(dns, len, "n.d.");
    esp_netif_t *netif = NULL;
    netif = uplink_wan_netif();
    if (netif == NULL) {
        return;
    }
    esp_netif_ip_info_t info;
    if (esp_netif_get_ip_info(netif, &info) == ESP_OK) {
        config_format_ip(ntohl(info.ip.addr), ip, len);
        config_format_ip(ntohl(info.gw.addr), gw, len);
    }
    esp_netif_dns_info_t dns_info = {0};
    if (esp_netif_get_dns_info(netif, ESP_NETIF_DNS_MAIN, &dns_info) == ESP_OK &&
        dns_info.ip.type == ESP_IPADDR_TYPE_V4) {
        config_format_ip(ntohl(dns_info.ip.u_addr.ip4.addr), dns, len);
    }
}
