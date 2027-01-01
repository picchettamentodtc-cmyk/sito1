#include "traffic.h"

#include "firewall.h"

#include <string.h>

#include "esp_netif_net_stack.h"
#include "lwip/netif.h"
#include "lwip/pbuf.h"
#include "nvs.h"

#define CLIENT_SLOTS 8

typedef struct {
    bool used;
    uint8_t mac[6];
    uint32_t ip;
    uint32_t rx;
    uint32_t tx;
} client_acct_t;

static client_acct_t s_clients[CLIENT_SLOTS];
static uint64_t s_session;
static uint64_t s_total;
static uint32_t s_since_save;
static struct netif *s_ap;
static struct netif *s_sta;
static struct netif *s_ppp;
static netif_input_fn s_ap_input;
static netif_input_fn s_sta_input;
static netif_input_fn s_ppp_input;
static netif_linkoutput_fn s_ap_out;
static netif_linkoutput_fn s_sta_out;
static netif_linkoutput_fn s_ppp_out;

static client_acct_t *slot_for_ip(uint32_t ip)
{
    if (ip == 0) {
        return NULL;
    }
    for (int i = 0; i < CLIENT_SLOTS; i++) {
        if (s_clients[i].used && s_clients[i].ip == ip) {
            return &s_clients[i];
        }
    }
    return NULL;
}

static uint32_t ipv4_at(const struct pbuf *p, uint16_t off)
{
    uint8_t b[4];
    if (pbuf_copy_partial(p, b, 4, off) != 4) {
        return 0;
    }
    return ((uint32_t)b[0] << 24) | ((uint32_t)b[1] << 16) | ((uint32_t)b[2] << 8) | b[3];
}

static void account_frame(const struct pbuf *p, bool from_client)
{
    if (p == NULL || p->tot_len < 34) {
        return;
    }
    uint8_t eth[14];
    if (pbuf_copy_partial(p, eth, 14, 0) != 14) {
        return;
    }
    if (eth[12] != 0x08 || eth[13] != 0x00) {
        return;
    }
    uint32_t src = ipv4_at(p, 26);
    uint32_t dst = ipv4_at(p, 30);
    client_acct_t *slot = slot_for_ip(from_client ? src : dst);
    if (slot == NULL) {
        return;
    }
    if (from_client) {
        slot->rx += p->tot_len;
    } else {
        slot->tx += p->tot_len;
    }
}

static void account_uplink(const struct pbuf *p)
{
    if (p == NULL) {
        return;
    }
    s_session += p->tot_len;
    s_total += p->tot_len;
    s_since_save += p->tot_len;
}

static err_t ap_input(struct pbuf *p, struct netif *inp)
{
    uint8_t frame[64];
    uint16_t n = p->tot_len < sizeof(frame) ? p->tot_len : sizeof(frame);
    if (pbuf_copy_partial(p, frame, n, 0) == n && !firewall_ap_allow(frame, p->tot_len)) {
        pbuf_free(p);
        return ERR_OK;
    }
    account_frame(p, true);
    return s_ap_input(p, inp);
}

static err_t ap_output(struct netif *nif, struct pbuf *p)
{
    account_frame(p, false);
    return s_ap_out(nif, p);
}

static err_t sta_input(struct pbuf *p, struct netif *inp)
{
    uint8_t frame[64];
    uint16_t n = p->tot_len < sizeof(frame) ? p->tot_len : sizeof(frame);
    if (pbuf_copy_partial(p, frame, n, 0) == n && !firewall_uplink_allow(frame, p->tot_len, true)) {
        pbuf_free(p);
        return ERR_OK;
    }
    account_uplink(p);
    return s_sta_input(p, inp);
}

static err_t sta_output(struct netif *nif, struct pbuf *p)
{
    account_uplink(p);
    return s_sta_out(nif, p);
}

static err_t ppp_input(struct pbuf *p, struct netif *inp)
{
    uint8_t frame[64];
    uint16_t n = p->tot_len < sizeof(frame) ? p->tot_len : sizeof(frame);
    if (pbuf_copy_partial(p, frame, n, 0) == n && !firewall_uplink_allow(frame, p->tot_len, false)) {
        pbuf_free(p);
        return ERR_OK;
    }
    account_uplink(p);
    return s_ppp_input(p, inp);
}

static err_t ppp_output(struct netif *nif, struct pbuf *p)
{
    account_uplink(p);
    return s_ppp_out(nif, p);
}

static void hook_netif(struct netif *nif, netif_input_fn *in_slot, netif_linkoutput_fn *out_slot,
                       netif_input_fn in_fn, netif_linkoutput_fn out_fn)
{
    if (nif == NULL || nif->input == in_fn) {
        return;
    }
    *in_slot = nif->input;
    *out_slot = nif->linkoutput;
    nif->input = in_fn;
    if (nif->linkoutput) {
        nif->linkoutput = out_fn;
    }
}

static void load_total(void)
{
    nvs_handle_t nvs;
    if (nvs_open("modemstat", NVS_READONLY, &nvs) != ESP_OK) {
        return;
    }
    nvs_get_u64(nvs, "total", &s_total);
    nvs_close(nvs);
}

static void save_total(void)
{
    nvs_handle_t nvs;
    if (nvs_open("modemstat", NVS_READWRITE, &nvs) != ESP_OK) {
        return;
    }
    nvs_set_u64(nvs, "total", s_total);
    nvs_commit(nvs);
    nvs_close(nvs);
    s_since_save = 0;
}

esp_err_t traffic_start(esp_netif_t *ap, esp_netif_t *sta)
{
    load_total();
    s_ap = esp_netif_get_netif_impl(ap);
    s_sta = esp_netif_get_netif_impl(sta);
    hook_netif(s_ap, &s_ap_input, &s_ap_out, ap_input, ap_output);
    hook_netif(s_sta, &s_sta_input, &s_sta_out, sta_input, sta_output);
    return ESP_OK;
}

void traffic_set_ppp(esp_netif_t *ppp)
{
    s_ppp = esp_netif_get_netif_impl(ppp);
    hook_netif(s_ppp, &s_ppp_input, &s_ppp_out, ppp_input, ppp_output);
}

void traffic_note_client(const uint8_t mac[6], uint32_t ip)
{
    for (int i = 0; i < CLIENT_SLOTS; i++) {
        if (s_clients[i].used && memcmp(s_clients[i].mac, mac, 6) == 0) {
            s_clients[i].ip = ip;
            return;
        }
    }
    for (int i = 0; i < CLIENT_SLOTS; i++) {
        if (!s_clients[i].used) {
            s_clients[i].used = true;
            memcpy(s_clients[i].mac, mac, 6);
            s_clients[i].ip = ip;
            s_clients[i].rx = 0;
            s_clients[i].tx = 0;
            return;
        }
    }
}

void traffic_client_bytes(const uint8_t mac[6], uint32_t *rx, uint32_t *tx)
{
    if (rx) {
        *rx = 0;
    }
    if (tx) {
        *tx = 0;
    }
    for (int i = 0; i < CLIENT_SLOTS; i++) {
        if (s_clients[i].used && memcmp(s_clients[i].mac, mac, 6) == 0) {
            if (rx) {
                *rx = s_clients[i].rx;
            }
            if (tx) {
                *tx = s_clients[i].tx;
            }
            return;
        }
    }
}

uint64_t traffic_session_bytes(void)
{
    return s_session;
}

uint64_t traffic_total_bytes(void)
{
    return s_total;
}

void traffic_reset_session(void)
{
    s_session = 0;
}

void traffic_reset_total(void)
{
    s_total = 0;
    save_total();
}

bool traffic_limit_exceeded(uint32_t limit_mb)
{
    if (limit_mb == 0) {
        return false;
    }
    return s_total >= ((uint64_t)limit_mb * 1024ULL * 1024ULL);
}

void traffic_poll(void)
{
    if (s_ap == NULL) {
        return;
    }
    hook_netif(s_ap, &s_ap_input, &s_ap_out, ap_input, ap_output);
    hook_netif(s_sta, &s_sta_input, &s_sta_out, sta_input, sta_output);
    if (s_ppp) {
        hook_netif(s_ppp, &s_ppp_input, &s_ppp_out, ppp_input, ppp_output);
    }
    if (s_since_save > 256 * 1024) {
        save_total();
    }
}
