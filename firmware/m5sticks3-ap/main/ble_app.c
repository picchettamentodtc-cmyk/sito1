#include "ble_app.h"

#include <stdio.h>
#include <string.h>

#include "config_store.h"
#include "esp_log.h"
#include "esp_wifi.h"
#include "uplink.h"
#include "host/ble_hs.h"
#include "host/util/util.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"

static const char *TAG = "ble-app";
static const char *BLE_NAME = "M5StickS3";

static uint8_t s_own_addr_type;
static char s_status[24] = "avvio";
static const app_config_t *s_cfg;

void ble_app_set_config(const app_config_t *cfg);

void ble_store_config_init(void);

static const ble_uuid16_t s_svc_uuid = BLE_UUID16_INIT(0xFFF0);
static const ble_uuid16_t s_chr_uuid = BLE_UUID16_INIT(0xFFF1);

static int gatt_access_status(uint16_t conn_handle, uint16_t attr_handle,
                              struct ble_gatt_access_ctxt *ctxt, void *arg)
{
    if (ctxt->op != BLE_GATT_ACCESS_OP_READ_CHR) {
        return BLE_ATT_ERR_UNLIKELY;
    }

    wifi_sta_list_t sta_list = {0};
    int clients = 0;
    if (esp_wifi_ap_get_sta_list(&sta_list) == ESP_OK) {
        clients = sta_list.num;
    }

    const char *ssid = (s_cfg && s_cfg->ap_ssid[0]) ? s_cfg->ap_ssid : "M5StickS3-AP";
    char payload[128];
    int n = snprintf(payload, sizeof(payload),
                     "ssid=%s;ip=192.168.4.1;clients=%d;uplink=%s",
                     ssid, clients, uplink_online() ? "online" : "offline");
    int rc = os_mbuf_append(ctxt->om, payload, n);
    return rc == 0 ? 0 : BLE_ATT_ERR_INSUFFICIENT_RES;
}

static const struct ble_gatt_svc_def s_gatt_svcs[] = {
    {
        .type = BLE_GATT_SVC_TYPE_PRIMARY,
        .uuid = &s_svc_uuid.u,
        .characteristics = (struct ble_gatt_chr_def[]) {
            {
                .uuid = &s_chr_uuid.u,
                .access_cb = gatt_access_status,
                .flags = BLE_GATT_CHR_F_READ,
            },
            {0},
        },
    },
    {0},
};

static int gap_event(struct ble_gap_event *event, void *arg);

static void advertise(void)
{
    struct ble_hs_adv_fields fields;
    struct ble_gap_adv_params adv_params;
    int rc;

    memset(&fields, 0, sizeof(fields));
    fields.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
    fields.tx_pwr_lvl_is_present = 1;
    fields.tx_pwr_lvl = BLE_HS_ADV_TX_PWR_LVL_AUTO;
    fields.name = (uint8_t *)BLE_NAME;
    fields.name_len = strlen(BLE_NAME);
    fields.name_is_complete = 1;

    rc = ble_gap_adv_set_fields(&fields);
    if (rc != 0) {
        ESP_LOGE(TAG, "adv fields rc=%d", rc);
        snprintf(s_status, sizeof(s_status), "errore");
        return;
    }

    memset(&adv_params, 0, sizeof(adv_params));
    adv_params.conn_mode = BLE_GAP_CONN_MODE_UND;
    adv_params.disc_mode = BLE_GAP_DISC_MODE_GEN;
    rc = ble_gap_adv_start(s_own_addr_type, NULL, BLE_HS_FOREVER, &adv_params, gap_event, NULL);
    if (rc != 0) {
        ESP_LOGE(TAG, "adv start rc=%d", rc);
        snprintf(s_status, sizeof(s_status), "errore");
        return;
    }
    snprintf(s_status, sizeof(s_status), "attivo");
    ESP_LOGI(TAG, "BLE advertising as %s", BLE_NAME);
}

static int gap_event(struct ble_gap_event *event, void *arg)
{
    switch (event->type) {
    case BLE_GAP_EVENT_CONNECT:
        ESP_LOGI(TAG, "connect status=%d", event->connect.status);
        if (event->connect.status != 0) {
            advertise();
        } else {
            snprintf(s_status, sizeof(s_status), "connesso");
        }
        return 0;
    case BLE_GAP_EVENT_DISCONNECT:
        ESP_LOGI(TAG, "disconnect reason=%d", event->disconnect.reason);
        advertise();
        return 0;
    case BLE_GAP_EVENT_ADV_COMPLETE:
        advertise();
        return 0;
    default:
        return 0;
    }
}

static void on_reset(int reason)
{
    ESP_LOGE(TAG, "nimble reset reason=%d", reason);
    snprintf(s_status, sizeof(s_status), "reset");
}

static void on_sync(void)
{
    int rc = ble_hs_util_ensure_addr(0);
    if (rc != 0) {
        ESP_LOGE(TAG, "ensure addr rc=%d", rc);
        snprintf(s_status, sizeof(s_status), "errore");
        return;
    }
    rc = ble_hs_id_infer_auto(0, &s_own_addr_type);
    if (rc != 0) {
        ESP_LOGE(TAG, "infer addr rc=%d", rc);
        snprintf(s_status, sizeof(s_status), "errore");
        return;
    }
    advertise();
}

static void host_task(void *param)
{
    nimble_port_run();
    nimble_port_freertos_deinit();
}

void ble_app_set_config(const app_config_t *cfg)
{
    s_cfg = cfg;
}

esp_err_t ble_app_start(void)
{
    snprintf(s_status, sizeof(s_status), "avvio");
    esp_err_t err = nimble_port_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "nimble_port_init failed: %s", esp_err_to_name(err));
        snprintf(s_status, sizeof(s_status), "errore");
        return err;
    }

    ble_hs_cfg.reset_cb = on_reset;
    ble_hs_cfg.sync_cb = on_sync;
    ble_hs_cfg.store_status_cb = ble_store_util_status_rr;

    ble_svc_gap_init();
    ble_svc_gatt_init();

    int rc = ble_gatts_count_cfg(s_gatt_svcs);
    if (rc != 0) {
        return ESP_FAIL;
    }
    rc = ble_gatts_add_svcs(s_gatt_svcs);
    if (rc != 0) {
        return ESP_FAIL;
    }
    rc = ble_svc_gap_device_name_set(BLE_NAME);
    if (rc != 0) {
        return ESP_FAIL;
    }

    ble_store_config_init();
    nimble_port_freertos_init(host_task);
    /* Non riscrivere "avvio": on_sync puo gia aver impostato "attivo". */
    return ESP_OK;
}

const char *ble_app_status(void)
{
    return s_status;
}
