#include "dns_fwd.h"

#include <string.h>

#include "firewall.h"

#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/inet.h"
#include "lwip/sockets.h"

static const char *TAG = "dns-fwd";

#define DNS_PORT           53
#define DNS_MAX_PACKET     512
#define DNS_PENDING_MAX    8
#define DNS_PENDING_MS     2500
#define AP_IP_B0           192
#define AP_IP_B1           168
#define AP_IP_B2           4
#define AP_IP_B3           1

typedef struct {
    bool used;
    uint16_t client_id;
    uint16_t upstream_id;
    struct sockaddr_in client;
    int64_t expire_us;
} dns_pending_t;

static volatile bool s_online;
static volatile uint32_t s_ap_ip = 0xC0A80401;
static volatile uint32_t s_upstream_host;
static dns_pending_t s_pending[DNS_PENDING_MAX];
static uint16_t s_next_id = 1;
static int s_client_sock = -1;
static int s_up_sock = -1;

static int skip_name(const uint8_t *pkt, int len, int pos)
{
    while (pos < len) {
        uint8_t lab = pkt[pos];
        if (lab == 0) {
            return pos + 1;
        }
        if ((lab & 0xC0) == 0xC0) {
            return pos + 2;
        }
        pos += 1 + lab;
    }
    return -1;
}

static void hijack_reply(const uint8_t *rx, int len, uint8_t *tx, int *out_len)
{
    if (len < 12 || len + 16 > DNS_MAX_PACKET) {
        *out_len = 0;
        return;
    }

    int qend = skip_name(rx, len, 12);
    if (qend < 0 || qend + 4 > len) {
        *out_len = 0;
        return;
    }
    uint16_t qtype = (uint16_t)((rx[qend] << 8) | rx[qend + 1]);

    memcpy(tx, rx, (size_t)len);
    tx[2] = 0x81;
    tx[3] = 0x80;
    tx[6] = 0x00;
    tx[7] = 0x00;
    tx[8] = 0x00;
    tx[9] = 0x00;
    tx[10] = 0x00;
    tx[11] = 0x00;

    int out = len;
    if (qtype == 1) {
        tx[6] = 0x00;
        tx[7] = 0x01;
        tx[out++] = 0xC0;
        tx[out++] = 0x0C;
        tx[out++] = 0x00;
        tx[out++] = 0x01;
        tx[out++] = 0x00;
        tx[out++] = 0x01;
        tx[out++] = 0x00;
        tx[out++] = 0x00;
        tx[out++] = 0x00;
        tx[out++] = 0x01; /* TTL 1s: la cache scade appena l'uplink torna */
        tx[out++] = 0x00;
        tx[out++] = 0x04;
        tx[out++] = (uint8_t)((s_ap_ip >> 24) & 0xFF);
        tx[out++] = (uint8_t)((s_ap_ip >> 16) & 0xFF);
        tx[out++] = (uint8_t)((s_ap_ip >> 8) & 0xFF);
        tx[out++] = (uint8_t)(s_ap_ip & 0xFF);
    }
    *out_len = out;
}

static dns_pending_t *pending_alloc(void)
{
    int64_t now = esp_timer_get_time();
    for (int i = 0; i < DNS_PENDING_MAX; i++) {
        if (s_pending[i].used && s_pending[i].expire_us < now) {
            s_pending[i].used = false;
        }
        if (!s_pending[i].used) {
            return &s_pending[i];
        }
    }
    return NULL;
}

static dns_pending_t *pending_find(uint16_t upstream_id)
{
    for (int i = 0; i < DNS_PENDING_MAX; i++) {
        if (s_pending[i].used && s_pending[i].upstream_id == upstream_id) {
            return &s_pending[i];
        }
    }
    return NULL;
}

static void forward_query(const uint8_t *rx, int len, const struct sockaddr_in *client)
{
    if (!s_online || s_upstream_host == 0 || s_up_sock < 0 || len < 12) {
        return;
    }
    dns_pending_t *slot = pending_alloc();
    if (slot == NULL) {
        return;
    }

    uint8_t tx[DNS_MAX_PACKET];
    memcpy(tx, rx, (size_t)len);
    uint16_t client_id = (uint16_t)((rx[0] << 8) | rx[1]);
    uint16_t upstream_id = s_next_id++;
    if (s_next_id == 0) {
        s_next_id = 1;
    }
    tx[0] = (uint8_t)(upstream_id >> 8);
    tx[1] = (uint8_t)(upstream_id & 0xFF);

    struct sockaddr_in up = {
        .sin_family = AF_INET,
        .sin_port = htons(DNS_PORT),
        .sin_addr.s_addr = htonl(s_upstream_host),
    };
    if (sendto(s_up_sock, tx, len, 0, (struct sockaddr *)&up, sizeof(up)) < 0) {
        return;
    }

    slot->used = true;
    slot->client_id = client_id;
    slot->upstream_id = upstream_id;
    slot->client = *client;
    slot->expire_us = esp_timer_get_time() + (int64_t)DNS_PENDING_MS * 1000;
}

static void handle_upstream(void)
{
    uint8_t rx[DNS_MAX_PACKET];
    struct sockaddr_in source;
    socklen_t slen = sizeof(source);
    int len = recvfrom(s_up_sock, rx, sizeof(rx), 0, (struct sockaddr *)&source, &slen);
    if (len < 12) {
        return;
    }
    uint16_t upstream_id = (uint16_t)((rx[0] << 8) | rx[1]);
    dns_pending_t *slot = pending_find(upstream_id);
    if (slot == NULL) {
        return;
    }
    rx[0] = (uint8_t)(slot->client_id >> 8);
    rx[1] = (uint8_t)(slot->client_id & 0xFF);
    sendto(s_client_sock, rx, len, 0, (struct sockaddr *)&slot->client, sizeof(slot->client));
    slot->used = false;
}

void dns_fwd_set_ap_ip(uint32_t ap_ip_host)
{
    if (ap_ip_host) {
        s_ap_ip = ap_ip_host;
    }
}

static bool query_name(const uint8_t *pkt, int len, char *out, size_t out_len)
{
    int pos = 12;
    size_t used = 0;
    out[0] = '\0';
    while (pos < len) {
        uint8_t lab = pkt[pos++];
        if (lab == 0) {
            return used > 0;
        }
        if ((lab & 0xC0) != 0 || pos + lab > len || used + lab + 2 >= out_len) {
            return false;
        }
        if (used) {
            out[used++] = '.';
        }
        memcpy(out + used, pkt + pos, lab);
        used += lab;
        out[used] = '\0';
        pos += lab;
    }
    return false;
}

static void nxdomain_reply(const uint8_t *rx, int len, uint8_t *tx, int *out_len)
{
    if (len < 12 || len > DNS_MAX_PACKET) {
        *out_len = 0;
        return;
    }
    memcpy(tx, rx, (size_t)len);
    tx[2] = 0x81;
    tx[3] = 0x83;
    tx[6] = 0;
    tx[7] = 0;
    tx[8] = 0;
    tx[9] = 0;
    tx[10] = 0;
    tx[11] = 0;
    *out_len = len;
}

static void handle_client(void)
{
    uint8_t rx[DNS_MAX_PACKET];
    uint8_t tx[DNS_MAX_PACKET];
    struct sockaddr_in source;
    socklen_t slen = sizeof(source);
    int len = recvfrom(s_client_sock, rx, sizeof(rx), 0, (struct sockaddr *)&source, &slen);
    if (len < 12) {
        return;
    }

    char qname[96];
    if (query_name(rx, len, qname, sizeof(qname)) && firewall_domain_blocked(qname)) {
        int out = 0;
        nxdomain_reply(rx, len, tx, &out);
        if (out > 0) {
            sendto(s_client_sock, tx, out, 0, (struct sockaddr *)&source, slen);
        }
        return;
    }

    if (s_online && s_upstream_host != 0) {
        forward_query(rx, len, &source);
        return;
    }

    int out = 0;
    hijack_reply(rx, len, tx, &out);
    if (out > 0) {
        sendto(s_client_sock, tx, out, 0, (struct sockaddr *)&source, slen);
    }
}

static void dns_task(void *arg)
{
    (void)arg;
    while (1) {
        fd_set rfds;
        FD_ZERO(&rfds);
        int maxfd = s_client_sock;
        FD_SET(s_client_sock, &rfds);
        if (s_up_sock >= 0) {
            FD_SET(s_up_sock, &rfds);
            if (s_up_sock > maxfd) {
                maxfd = s_up_sock;
            }
        }
        struct timeval tv = {
            .tv_sec = 0,
            .tv_usec = 200000,
        };
        int ready = select(maxfd + 1, &rfds, NULL, NULL, &tv);
        if (ready <= 0) {
            continue;
        }
        if (FD_ISSET(s_client_sock, &rfds)) {
            handle_client();
        }
        if (s_up_sock >= 0 && FD_ISSET(s_up_sock, &rfds)) {
            handle_upstream();
        }
    }
}

esp_err_t dns_fwd_start(void)
{
    s_client_sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    s_up_sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s_client_sock < 0 || s_up_sock < 0) {
        ESP_LOGE(TAG, "socket DNS fallito");
        return ESP_FAIL;
    }

    struct sockaddr_in addr = {
        .sin_family = AF_INET,
        .sin_port = htons(DNS_PORT),
        .sin_addr.s_addr = htonl(INADDR_ANY),
    };
    if (bind(s_client_sock, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        ESP_LOGE(TAG, "bind DNS fallito");
        return ESP_FAIL;
    }

    if (xTaskCreate(dns_task, "dns", 4096, NULL, 5, NULL) != pdPASS) {
        return ESP_ERR_NO_MEM;
    }
    ESP_LOGI(TAG, "DNS clienti su porta 53");
    return ESP_OK;
}

void dns_fwd_set_upstream(bool online, uint32_t dns_ipv4_host)
{
    s_online = online;
    s_upstream_host = dns_ipv4_host;
    if (!online) {
        memset(s_pending, 0, sizeof(s_pending));
    }
    ESP_LOGI(TAG, "DNS %s upstream=%u.%u.%u.%u",
             online ? "inoltro" : "portale",
             (unsigned)((dns_ipv4_host >> 24) & 0xFF),
             (unsigned)((dns_ipv4_host >> 16) & 0xFF),
             (unsigned)((dns_ipv4_host >> 8) & 0xFF),
             (unsigned)(dns_ipv4_host & 0xFF));
}

bool dns_fwd_online(void)
{
    return s_online;
}
