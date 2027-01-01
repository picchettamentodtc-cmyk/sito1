#include "ble_app.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_log.h"
#include "esp_system.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "host/ble_gap.h"
#include "host/ble_hs.h"
#include "host/ble_sm.h"
#include "host/util/util.h"
#include "ip_net.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"
#include "uplink.h"

static const char *TAG = "ble-app";

static uint8_t s_own_addr_type;
static char s_status[24] = "avvio";
static char s_passkey[8];
static app_config_t *s_cfg;
static uint16_t s_conn = BLE_HS_CONN_HANDLE_NONE;

void ble_store_config_init(void);

static const ble_uuid16_t s_svc = BLE_UUID16_INIT(0xFFF0);
static const ble_uuid16_t s_chr_status = BLE_UUID16_INIT(0xFFF1);
static const ble_uuid16_t s_chr_uplink = BLE_UUID16_INIT(0xFFF2);
static const ble_uuid16_t s_chr_hotspot = BLE_UUID16_INIT(0xFFF3);
static const ble_uuid16_t s_chr_ip = BLE_UUID16_INIT(0xFFF4);
static const ble_uuid16_t s_chr_apply = BLE_UUID16_INIT(0xFFF5);

static int append_str(struct os_mbuf *om, const char *text)
{
    return os_mbuf_append(om, text, strlen(text)) == 0 ? 0 : BLE_ATT_ERR_INSUFFICIENT_RES;
}

static bool link_ok(uint16_t conn_handle)
{
    if (s_cfg == NULL || !s_cfg->ble_pin_on) {
        return true;
    }
    struct ble_gap_conn_desc desc;
    if (ble_gap_conn_find(conn_handle, &desc) != 0) {
        return false;
    }
    return desc.sec_state.encrypted;
}

static int read_text(struct ble_gatt_access_ctxt *ctxt, char *dst, size_t dst_len)
{
    uint16_t len = OS_MBUF_PKTLEN(ctxt->om);
    if (len == 0 || len >= dst_len) {
        return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
    }
    if (ble_hs_mbuf_to_flat(ctxt->om, dst, dst_len - 1, &len) != 0) {
        return BLE_ATT_ERR_UNLIKELY;
    }
    dst[len] = '\0';
    return 0;
}

static void copy_field(char *dst, size_t dst_len, const char *src)
{
    strncpy(dst, src, dst_len - 1);
    dst[dst_len - 1] = '\0';
}

static bool take_kv(const char *text, const char *key, char *out, size_t out_len)
{
    size_t key_len = strlen(key);
    const char *p = text;
    while (p && *p) {
        if ((p == text || p[-1] == ';' || p[-1] == '\n') && strncmp(p, key, key_len) == 0 && p[key_len] == '=') {
            p += key_len + 1;
            size_t n = 0;
            while (*p && *p != ';' && *p != '\n' && n + 1 < out_len) {
                out[n++] = *p++;
            }
            out[n] = '\0';
            return true;
        }
        p++;
    }
    return false;
}

static int gatt_access(uint16_t conn_handle, uint16_t attr_handle, struct ble_gatt_access_ctxt *ctxt, void *arg)
{
    (void)attr_handle;
    const ble_uuid_t *uuid = ctxt->chr->uuid;
    char buf[192];
    char value[80];

    if (ctxt->op == BLE_GATT_ACCESS_OP_READ_CHR) {
        if (ble_uuid_cmp(uuid, &s_chr_status.u) == 0) {
            char ip[16], gw[16], dns[16];
            ip_net_uplink_info(ip, gw, dns, sizeof(ip));
            snprintf(buf, sizeof(buf), "uplink=%s;ip=%s;gw=%s;dns=%s;clients=%d;ble=%s",
                     uplink_status_it(), ip, gw, dns, uplink_client_count(), s_status);
            return append_str(ctxt->om, buf);
        }
        if (!link_ok(conn_handle)) {
            return BLE_ATT_ERR_INSUFFICIENT_AUTHEN;
        }
        if (ble_uuid_cmp(uuid, &s_chr_uplink.u) == 0) {
            snprintf(buf, sizeof(buf), "ssid=%s;password=%s;static=%d;ip=%s;gw=%s;mask=%s;dns=%s",
                     s_cfg->sta_ssid, s_cfg->sta_pass[0] ? "impostata" : "vuota",
                     s_cfg->sta_static ? 1 : 0, s_cfg->sta_ip, s_cfg->sta_gw, s_cfg->sta_mask, s_cfg->sta_dns);
            return append_str(ctxt->om, buf);
        }
        if (ble_uuid_cmp(uuid, &s_chr_hotspot.u) == 0) {
            snprintf(buf, sizeof(buf), "ssid=%s;password=%s",
                     s_cfg->ap_ssid, s_cfg->ap_pass[0] ? "impostata" : "vuota");
            return append_str(ctxt->om, buf);
        }
        if (ble_uuid_cmp(uuid, &s_chr_ip.u) == 0) {
            snprintf(buf, sizeof(buf), "ap=%s;mask=%s;start=%s;end=%s;lease=%u;dns_mode=%u;dns1=%s;dns2=%s",
                     s_cfg->ap_ip, s_cfg->ap_mask, s_cfg->dhcp_start, s_cfg->dhcp_end,
                     s_cfg->lease_min, s_cfg->dns_mode, s_cfg->dns1, s_cfg->dns2);
            return append_str(ctxt->om, buf);
        }
        return BLE_ATT_ERR_UNLIKELY;
    }

    if (ctxt->op != BLE_GATT_ACCESS_OP_WRITE_CHR) {
        return BLE_ATT_ERR_UNLIKELY;
    }
    if (!link_ok(conn_handle)) {
        return BLE_ATT_ERR_INSUFFICIENT_AUTHEN;
    }
    int rc = read_text(ctxt, buf, sizeof(buf));
    if (rc != 0) {
        return rc;
    }

    if (ble_uuid_cmp(uuid, &s_chr_uplink.u) == 0) {
        if (take_kv(buf, "ssid", value, sizeof(value))) {
            copy_field(s_cfg->sta_ssid, sizeof(s_cfg->sta_ssid), value);
        }
        if (take_kv(buf, "password", value, sizeof(value)) && strcmp(value, "impostata") != 0) {
            copy_field(s_cfg->sta_pass, sizeof(s_cfg->sta_pass), value);
        }
        if (take_kv(buf, "static", value, sizeof(value))) {
            s_cfg->sta_static = value[0] == '1';
        }
        if (take_kv(buf, "ip", value, sizeof(value))) {
            copy_field(s_cfg->sta_ip, sizeof(s_cfg->sta_ip), value);
        }
        if (take_kv(buf, "gw", value, sizeof(value))) {
            copy_field(s_cfg->sta_gw, sizeof(s_cfg->sta_gw), value);
        }
        if (take_kv(buf, "mask", value, sizeof(value))) {
            copy_field(s_cfg->sta_mask, sizeof(s_cfg->sta_mask), value);
        }
        if (take_kv(buf, "dns", value, sizeof(value))) {
            copy_field(s_cfg->sta_dns, sizeof(s_cfg->sta_dns), value);
        }
        return 0;
    }
    if (ble_uuid_cmp(uuid, &s_chr_hotspot.u) == 0) {
        if (take_kv(buf, "ssid", value, sizeof(value)) && value[0]) {
            copy_field(s_cfg->ap_ssid, sizeof(s_cfg->ap_ssid), value);
        }
        if (take_kv(buf, "password", value, sizeof(value)) && strcmp(value, "impostata") != 0) {
            if (strlen(value) < 8) {
                return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
            }
            copy_field(s_cfg->ap_pass, sizeof(s_cfg->ap_pass), value);
        }
        return 0;
    }
    if (ble_uuid_cmp(uuid, &s_chr_ip.u) == 0) {
        if (take_kv(buf, "ap", value, sizeof(value)) && config_parse_ip(value, NULL)) {
            copy_field(s_cfg->ap_ip, sizeof(s_cfg->ap_ip), value);
        }
        if (take_kv(buf, "mask", value, sizeof(value)) && config_parse_ip(value, NULL)) {
            copy_field(s_cfg->ap_mask, sizeof(s_cfg->ap_mask), value);
        }
        if (take_kv(buf, "start", value, sizeof(value)) && config_parse_ip(value, NULL)) {
            copy_field(s_cfg->dhcp_start, sizeof(s_cfg->dhcp_start), value);
        }
        if (take_kv(buf, "end", value, sizeof(value)) && config_parse_ip(value, NULL)) {
            copy_field(s_cfg->dhcp_end, sizeof(s_cfg->dhcp_end), value);
        }
        if (take_kv(buf, "lease", value, sizeof(value))) {
            s_cfg->lease_min = (uint16_t)atoi(value);
        }
        if (take_kv(buf, "dns_mode", value, sizeof(value))) {
            s_cfg->dns_mode = (uint8_t)atoi(value);
        }
        if (take_kv(buf, "dns1", value, sizeof(value))) {
            copy_field(s_cfg->dns1, sizeof(s_cfg->dns1), value);
        }
        if (take_kv(buf, "dns2", value, sizeof(value))) {
            copy_field(s_cfg->dns2, sizeof(s_cfg->dns2), value);
        }
        return 0;
    }
    if (ble_uuid_cmp(uuid, &s_chr_apply.u) == 0) {
        if (config_store_save(s_cfg) != ESP_OK) {
            return BLE_ATT_ERR_UNLIKELY;
        }
        ESP_LOGI(TAG, "configurazione BLE salvata");
        vTaskDelay(pdMS_TO_TICKS(300));
        esp_restart();
        return 0;
    }
    return BLE_ATT_ERR_UNLIKELY;
}

static uint16_t chr_flags(bool writable)
{
    uint16_t flags = BLE_GATT_CHR_F_READ;
    if (writable) {
        flags |= BLE_GATT_CHR_F_WRITE;
    }
    if (s_cfg && s_cfg->ble_pin_on) {
        flags |= BLE_GATT_CHR_F_READ_ENC;
        if (writable) {
            flags |= BLE_GATT_CHR_F_WRITE_ENC;
        }
    }
    return flags;
}

static struct ble_gatt_chr_def s_chrs[6];
static struct ble_gatt_svc_def s_svcs[2];

static void fill_gatt(void)
{
    memset(s_chrs, 0, sizeof(s_chrs));
    s_chrs[0].uuid = &s_chr_status.u;
    s_chrs[0].access_cb = gatt_access;
    s_chrs[0].flags = BLE_GATT_CHR_F_READ;
    s_chrs[1].uuid = &s_chr_uplink.u;
    s_chrs[1].access_cb = gatt_access;
    s_chrs[1].flags = chr_flags(true);
    s_chrs[2].uuid = &s_chr_hotspot.u;
    s_chrs[2].access_cb = gatt_access;
    s_chrs[2].flags = chr_flags(true);
    s_chrs[3].uuid = &s_chr_ip.u;
    s_chrs[3].access_cb = gatt_access;
    s_chrs[3].flags = chr_flags(true);
    s_chrs[4].uuid = &s_chr_apply.u;
    s_chrs[4].access_cb = gatt_access;
    s_chrs[4].flags = chr_flags(true) & (uint16_t)~BLE_GATT_CHR_F_READ;
    s_svcs[0].type = BLE_GATT_SVC_TYPE_PRIMARY;
    s_svcs[0].uuid = &s_svc.u;
    s_svcs[0].characteristics = s_chrs;
}

static int gap_event(struct ble_gap_event *event, void *arg);

static void advertise(void)
{
    struct ble_hs_adv_fields fields;
    struct ble_gap_adv_params adv_params;
    const char *name = (s_cfg && s_cfg->ble_name[0]) ? s_cfg->ble_name : "M5StickS3";
    int rc;

    memset(&fields, 0, sizeof(fields));
    fields.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
    fields.name = (uint8_t *)name;
    fields.name_len = strlen(name);
    fields.name_is_complete = 1;
    rc = ble_gap_adv_set_fields(&fields);
    if (rc != 0) {
        snprintf(s_status, sizeof(s_status), "errore");
        return;
    }
    memset(&adv_params, 0, sizeof(adv_params));
    adv_params.conn_mode = BLE_GAP_CONN_MODE_UND;
    adv_params.disc_mode = BLE_GAP_DISC_MODE_GEN;
    rc = ble_gap_adv_start(s_own_addr_type, NULL, BLE_HS_FOREVER, &adv_params, gap_event, NULL);
    if (rc != 0) {
        snprintf(s_status, sizeof(s_status), "errore");
        return;
    }
    snprintf(s_status, sizeof(s_status), "attivo");
}

static int gap_event(struct ble_gap_event *event, void *arg)
{
    (void)arg;
    switch (event->type) {
    case BLE_GAP_EVENT_CONNECT:
        if (event->connect.status != 0) {
            advertise();
        } else {
            s_conn = event->connect.conn_handle;
            snprintf(s_status, sizeof(s_status), "connesso");
            if (s_cfg && s_cfg->ble_pin_on) {
                ble_gap_security_initiate(s_conn);
            }
        }
        return 0;
    case BLE_GAP_EVENT_DISCONNECT:
        s_conn = BLE_HS_CONN_HANDLE_NONE;
        s_passkey[0] = '\0';
        advertise();
        return 0;
    case BLE_GAP_EVENT_ADV_COMPLETE:
        advertise();
        return 0;
    case BLE_GAP_EVENT_PASSKEY_ACTION: {
        struct ble_sm_io io = {0};
        io.action = event->passkey.params.action;
        if (event->passkey.params.action == BLE_SM_IOACT_DISP) {
            io.passkey = (uint32_t)atoi(s_cfg->ble_pin);
            snprintf(s_passkey, sizeof(s_passkey), "%06lu", (unsigned long)io.passkey);
            snprintf(s_status, sizeof(s_status), "pin");
        } else if (event->passkey.params.action == BLE_SM_IOACT_NUMCMP) {
            io.numcmp_accept = 1;
        }
        ble_sm_inject_io(event->passkey.conn_handle, &io);
        return 0;
    }
    case BLE_GAP_EVENT_ENC_CHANGE:
        if (event->enc_change.status == 0) {
            snprintf(s_status, sizeof(s_status), "associato");
            s_passkey[0] = '\0';
        }
        return 0;
    default:
        return 0;
    }
}

static void on_reset(int reason)
{
    ESP_LOGE(TAG, "nimble reset %d", reason);
    snprintf(s_status, sizeof(s_status), "reset");
}

static void on_sync(void)
{
    if (ble_hs_util_ensure_addr(0) != 0 || ble_hs_id_infer_auto(0, &s_own_addr_type) != 0) {
        snprintf(s_status, sizeof(s_status), "errore");
        return;
    }
    advertise();
}

static void host_task(void *param)
{
    (void)param;
    nimble_port_run();
    nimble_port_freertos_deinit();
}

void ble_app_set_config(app_config_t *cfg)
{
    s_cfg = cfg;
}

esp_err_t ble_app_start(void)
{
    if (s_cfg == NULL || !s_cfg->ble_enabled) {
        snprintf(s_status, sizeof(s_status), "spento");
        return ESP_OK;
    }
    snprintf(s_status, sizeof(s_status), "avvio");
    esp_err_t err = nimble_port_init();
    if (err != ESP_OK) {
        snprintf(s_status, sizeof(s_status), "errore");
        return err;
    }

    ble_hs_cfg.reset_cb = on_reset;
    ble_hs_cfg.sync_cb = on_sync;
    ble_hs_cfg.store_status_cb = ble_store_util_status_rr;
    ble_hs_cfg.sm_bonding = 1;
    ble_hs_cfg.sm_sc = 1;
    ble_hs_cfg.sm_mitm = s_cfg->ble_pin_on ? 1 : 0;
    ble_hs_cfg.sm_io_cap = s_cfg->ble_pin_on ? BLE_SM_IO_CAP_DISP_ONLY : BLE_SM_IO_CAP_NO_IO;
    ble_hs_cfg.sm_our_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    ble_hs_cfg.sm_their_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;

    ble_svc_gap_init();
    ble_svc_gatt_init();
    fill_gatt();
    if (ble_gatts_count_cfg(s_svcs) != 0 || ble_gatts_add_svcs(s_svcs) != 0) {
        snprintf(s_status, sizeof(s_status), "errore");
        return ESP_FAIL;
    }
    ble_svc_gap_device_name_set(s_cfg->ble_name);
    ble_store_config_init();
    nimble_port_freertos_init(host_task);
    return ESP_OK;
}

const char *ble_app_status(void)
{
    return s_status;
}

const char *ble_app_passkey(void)
{
    return s_passkey;
}
