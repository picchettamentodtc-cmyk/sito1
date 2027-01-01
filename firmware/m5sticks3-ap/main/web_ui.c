#include "web_ui.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ble_app.h"
#include "board.h"
#include "dns_fwd.h"
#include "ip_net.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "modem_app.h"
#include "uplink.h"

static const char *TAG = "web-ui";
static app_config_t *s_cfg;

static int hex_val(char c)
{
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

static void url_decode(char *s)
{
    char *src = s;
    char *dst = s;
    while (*src) {
        if (*src == '+') {
            *dst++ = ' ';
            src++;
        } else if (*src == '%' && hex_val(src[1]) >= 0 && hex_val(src[2]) >= 0) {
            *dst++ = (char)((hex_val(src[1]) << 4) | hex_val(src[2]));
            src += 3;
        } else {
            *dst++ = *src++;
        }
    }
    *dst = '\0';
}

static bool form_get(const char *body, const char *key, char *out, size_t out_len)
{
    size_t key_len = strlen(key);
    const char *p = body;
    out[0] = '\0';
    while (p && *p) {
        if ((p == body || p[-1] == '&') && strncmp(p, key, key_len) == 0 && p[key_len] == '=') {
            p += key_len + 1;
            size_t n = 0;
            while (*p && *p != '&' && n + 1 < out_len) {
                out[n++] = *p++;
            }
            out[n] = '\0';
            url_decode(out);
            return true;
        }
        p = strchr(p, '&');
        if (p) {
            p++;
        }
    }
    return false;
}

static void html_escape(const char *in, char *out, size_t out_len)
{
    size_t n = 0;
    while (*in && n + 1 < out_len) {
        const char *rep = NULL;
        if (*in == '&') {
            rep = "&amp;";
        } else if (*in == '<') {
            rep = "&lt;";
        } else if (*in == '>') {
            rep = "&gt;";
        } else if (*in == '"') {
            rep = "&quot;";
        }
        if (rep) {
            size_t rlen = strlen(rep);
            if (n + rlen >= out_len) {
                break;
            }
            memcpy(out + n, rep, rlen);
            n += rlen;
        } else {
            out[n++] = *in;
        }
        in++;
    }
    out[n] = '\0';
}

static void json_escape(const char *in, char *out, size_t out_len)
{
    size_t n = 0;
    while (*in && n + 2 < out_len) {
        if (*in == '"' || *in == '\\') {
            out[n++] = '\\';
        }
        if ((unsigned char)*in < 0x20) {
            in++;
            continue;
        }
        out[n++] = *in++;
    }
    out[n] = '\0';
}

static bool read_body(httpd_req_t *req, char *buf, size_t buf_len)
{
    if (req->content_len <= 0 || req->content_len >= (int)buf_len) {
        return false;
    }
    int got = 0;
    while (got < req->content_len) {
        int n = httpd_req_recv(req, buf + got, req->content_len - got);
        if (n <= 0) {
            return false;
        }
        got += n;
    }
    buf[got] = '\0';
    return true;
}

static void restart_task(void *arg)
{
    (void)arg;
    vTaskDelay(pdMS_TO_TICKS(800));
    esp_restart();
}

static esp_err_t send_page(httpd_req_t *req)
{
    char ap_ssid[200];
    char sta_ssid[200];
    char apn[400];
    html_escape(s_cfg->ap_ssid, ap_ssid, sizeof(ap_ssid));
    html_escape(s_cfg->sta_ssid, sta_ssid, sizeof(sta_ssid));
    html_escape(s_cfg->apn, apn, sizeof(apn));

    const char *sta_saved = s_cfg->sta_pass[0] ? "Password uplink salvata. Lascia vuoto per non cambiarla."
                                               : "Nessuna password uplink salvata.";
    const char *pin_saved = s_cfg->modem_pin[0] ? "PIN SIM salvato. Lascia vuoto per non cambiarlo."
                                               : "Nessun PIN SIM salvato.";

    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_sendstr_chunk(req,
        "<!DOCTYPE html><html lang='it'><head><meta charset='utf-8'>"
        "<meta name='viewport' content='width=device-width,initial-scale=1'>"
        "<title>Modem M5StickS3</title><style>"
        "body{font-family:sans-serif;background:#101418;color:#eef;margin:0;padding:16px}"
        "main{max-width:520px;margin:auto} h1{font-size:1.35rem;color:#7dffa0}"
        "section{background:#1b232c;border-radius:12px;padding:14px;margin:12px 0}"
        "label{display:block;margin:10px 0 4px;color:#bcd} input,select,button{"
        "width:100%;box-sizing:border-box;padding:10px;border-radius:8px;border:0;font-size:1rem}"
        "button{background:#2f8f57;color:#fff;margin-top:12px} .muted{color:#9ab;font-size:.92rem}"
        ".ok{color:#7dffa0} .warn{color:#fc6} a{color:#8cf} ul{padding-left:18px}"
        "</style></head><body><main><h1>Modem portatile M5StickS3</h1>");

    char chunk[3072];
    snprintf(chunk, sizeof(chunk),
             "<section><strong>Stato</strong><p id='stato' class='muted'>Caricamento...</p>"
             "<p class='muted'>Pagina locale: <a href='http://192.168.4.1/'>http://192.168.4.1/</a></p>"
             "</section><section><strong>Uplink Wi-Fi</strong>"
             "<p class='muted'>Scegli una rete a 2,4 GHz o l'hotspot del telefono. "
             "Senza uplink i client restano sul portale di configurazione.</p>"
             "<button type='button' onclick='scan()'>Cerca reti</button>"
             "<ul id='reti'></ul>"
             "<form method='post' action='/save'>"
             "<label>Nome rete uplink</label>"
             "<input name='sta_ssid' id='sta_ssid' maxlength='32' value=\"%s\">"
             "<label>Password uplink</label>"
             "<input name='sta_pass' type='password' maxlength='64' autocomplete='new-password' "
             "placeholder='Lascia vuoto per non cambiare'>"
             "<p class='muted'>%s</p>"
             "<label><input type='checkbox' name='sta_open' value='1' style='width:auto'> Rete aperta, senza password</label>",
             sta_ssid, sta_saved);
    httpd_resp_sendstr_chunk(req, chunk);

    snprintf(chunk, sizeof(chunk),
             "</section><section><strong>Hotspot</strong>"
             "<label>Nome hotspot</label>"
             "<input name='ap_ssid' maxlength='32' value=\"%s\">"
             "<label>Password hotspot</label>"
             "<input name='ap_pass' type='password' maxlength='64' minlength='8' autocomplete='new-password' "
             "placeholder='Lascia vuoto per non cambiare'>"
             "<p class='muted'>La password salvata non viene mostrata. Minimo 8 caratteri.</p>"
             "</section><section><strong>Modem cellulare</strong>"
             "<label><input type='checkbox' name='modem_en' value='1' style='width:auto' %s> Usa modem esterno se il Wi-Fi non e disponibile</label>"
             "<label>Modello</label><select name='modem_model'>"
             "<option value='generico'%s>Generico AT / PPP</option>"
             "<option value='sim7600'%s>SIM7600</option>"
             "<option value='a7670'%s>A7670 (UART, profilo SIM7600)</option>"
             "<option value='sim800'%s>SIM800</option>"
             "<option value='bg96'%s>Quectel BG96</option>"
             "<option value='sim7000'%s>SIM7000</option>"
             "<option value='sim7070'%s>SIM7070</option>"
             "</select>"
             "<label>APN</label><input name='apn' maxlength='64' value=\"%s\">"
             "<label>PIN SIM</label>"
             "<input name='modem_pin' type='password' maxlength='8' autocomplete='new-password' "
             "placeholder='Lascia vuoto per non cambiare'>"
             "<p class='muted'>%s</p>"
             "<label><input type='checkbox' name='pin_clear' value='1' style='width:auto'> Cancella PIN salvato</label>"
             "</section>",
             ap_ssid,
             s_cfg->modem_enabled ? "checked" : "",
             strcmp(s_cfg->modem_model, "generico") == 0 ? " selected" : "",
             strcmp(s_cfg->modem_model, "sim7600") == 0 ? " selected" : "",
             strcmp(s_cfg->modem_model, "a7670") == 0 ? " selected" : "",
             strcmp(s_cfg->modem_model, "sim800") == 0 ? " selected" : "",
             strcmp(s_cfg->modem_model, "bg96") == 0 ? " selected" : "",
             strcmp(s_cfg->modem_model, "sim7000") == 0 ? " selected" : "",
             strcmp(s_cfg->modem_model, "sim7070") == 0 ? " selected" : "",
             apn, pin_saved);
    httpd_resp_sendstr_chunk(req, chunk);

    char ipinfo[16], gwinfo[16], dnsinfo[16];
    ip_net_uplink_info(ipinfo, gwinfo, dnsinfo, sizeof(ipinfo));
    snprintf(chunk, sizeof(chunk),
             "<section><strong>Indirizzi</strong>"
             "<p class='muted'>Uplink IP %s<br>Gateway %s<br>DNS %s<br>IP pubblico %s</p>"
             "<label>IP hotspot</label><input name='ap_ip' maxlength='15' value='%s'>"
             "<label>Subnet hotspot</label><input name='ap_mask' maxlength='15' value='%s'>"
             "<label>DHCP da</label><input name='dhcp_start' maxlength='15' value='%s'>"
             "<label>DHCP a</label><input name='dhcp_end' maxlength='15' value='%s'>"
             "<label>Lease minuti</label><input name='lease_min' type='number' min='2' max='10080' value='%u'>"
             "<label>DNS client</label><select name='dns_mode'>"
             "<option value='0'%s>Inoltro dallo Stick</option>"
             "<option value='1'%s>DNS dell'uplink</option>"
             "<option value='2'%s>DNS personalizzati</option></select>"
             "<label>DNS 1</label><input name='dns1' maxlength='15' value='%s'>"
             "<label>DNS 2</label><input name='dns2' maxlength='15' value='%s'>"
             "<label><input type='checkbox' name='sta_static' value='1' style='width:auto' %s> IP statico sull'uplink Wi-Fi</label>"
             "<label>IP uplink</label><input name='sta_ip' maxlength='15' value='%s'>"
             "<label>Gateway uplink</label><input name='sta_gw' maxlength='15' value='%s'>"
             "<label>Subnet uplink</label><input name='sta_mask' maxlength='15' value='%s'>"
             "<label>DNS uplink</label><input name='sta_dns' maxlength='15' value='%s'>"
             "<label>Prenotazione MAC</label><input name='res_mac' maxlength='17' placeholder='AA:BB:CC:DD:EE:FF'>"
             "<label>IP prenotato</label><input name='res_ip' maxlength='15' placeholder='192.168.4.10'>"
             "<p class='muted'>Prenotazioni salvate: %u. Una nuova coppia MAC/IP viene aggiunta al salvataggio.</p>"
             "</section><section><strong>Bluetooth</strong>"
             "<p class='muted'>L'ESP32-S3 ha solo BLE. Non puo fare tethering Bluetooth classico.</p>"
             "<label><input type='checkbox' name='ble_en' value='1' style='width:auto' %s> Bluetooth attivo</label>"
             "<label>Nome BLE</label><input name='ble_name' maxlength='24' value='%s'>"
             "<label><input type='checkbox' name='ble_pin_on' value='1' style='width:auto' %s> Richiedi PIN di associazione</label>"
             "<label>PIN BLE a 6 cifre</label><input name='ble_pin' maxlength='6' inputmode='numeric' placeholder='Lascia vuoto per non cambiare'>"
             "<p class='muted'>Da nRF Connect: servizio FFF0. FFF1 stato, FFF2 uplink, FFF3 hotspot, FFF4 IP, FFF5 salva. Le password non si rileggono.</p>"
             "<button type='submit'>Salva e riavvia</button></form></section>",
             ipinfo, gwinfo, dnsinfo, ip_net_public_ip(),
             s_cfg->ap_ip, s_cfg->ap_mask, s_cfg->dhcp_start, s_cfg->dhcp_end, s_cfg->lease_min,
             s_cfg->dns_mode == 0 ? " selected" : "",
             s_cfg->dns_mode == 1 ? " selected" : "",
             s_cfg->dns_mode == 2 ? " selected" : "",
             s_cfg->dns1, s_cfg->dns2,
             s_cfg->sta_static ? "checked" : "",
             s_cfg->sta_ip, s_cfg->sta_gw, s_cfg->sta_mask, s_cfg->sta_dns,
             s_cfg->res_count,
             s_cfg->ble_enabled ? "checked" : "",
             s_cfg->ble_name,
             s_cfg->ble_pin_on ? "checked" : "");
    httpd_resp_sendstr_chunk(req, chunk);

    httpd_resp_sendstr_chunk(req,
        "<script>"
        "async function refresh(){try{const r=await fetch('/status');const j=await r.json();"
        "document.getElementById('stato').innerHTML="
        "'Uplink: <span class=\"ok\">'+j.uplink+'</span><br>Tipo: '+j.kind+"
        "'<br>Segnale Wi-Fi: '+(j.rssi?j.rssi+' dBm':'n.d.')+"
        "'<br>Clienti: '+j.clients+' / 4<br>Batteria: '+(j.battery>=0?j.battery+'%':'n.d.')+"
        "'<br>BLE: '+j.ble+'<br>Modem: '+j.modem+"
        "'<br>IP uplink: '+j.uplink_ip+'<br>Gateway: '+j.gateway+'<br>DNS: '+j.dns_server+"
        "'<br>IP pubblico: '+j.public_ip+"
        "'<br>Internet: '+(j.online?'si':'no, configura un uplink');}catch(e){}}"
        "async function scan(){const ul=document.getElementById('reti');ul.innerHTML='<li>Ricerca...</li>';"
        "try{const r=await fetch('/scan');const j=await r.json();ul.innerHTML='';"
        "if(!j.reti.length){ul.innerHTML='<li>Nessuna rete trovata</li>';return;}"
        "j.reti.forEach(n=>{const li=document.createElement('li');"
        "const b=document.createElement('button');b.type='button';b.textContent=n.ssid+' ('+n.rssi+' dBm, '+n.auth+')';"
        "b.onclick=()=>{document.getElementById('sta_ssid').value=n.ssid;};li.appendChild(b);ul.appendChild(li);});}"
        "catch(e){ul.innerHTML='<li>Ricerca non riuscita</li>';}}"
        "refresh();setInterval(refresh,4000);"
        "</script></main></body></html>");
    return httpd_resp_sendstr_chunk(req, NULL);
}

static esp_err_t root_get_handler(httpd_req_t *req)
{
    return send_page(req);
}

static esp_err_t status_get_handler(httpd_req_t *req)
{
    char uplink[64];
    char kind[32];
    char ble[32];
    char modem[32];
    json_escape(uplink_status_it(), uplink, sizeof(uplink));
    json_escape(uplink_kind_it(), kind, sizeof(kind));
    json_escape(ble_app_status(), ble, sizeof(ble));
    json_escape(modem_app_status(), modem, sizeof(modem));

    char ip[16], gw[16], dns[16];
    ip_net_uplink_info(ip, gw, dns, sizeof(ip));
    char json[640];
    snprintf(json, sizeof(json),
             "{\"online\":%s,\"uplink\":\"%s\",\"kind\":\"%s\",\"rssi\":%d,\"clients\":%d,"
             "\"battery\":%d,\"ble\":\"%s\",\"modem\":\"%s\",\"dns\":\"%s\","
             "\"uplink_ip\":\"%s\",\"gateway\":\"%s\",\"dns_server\":\"%s\",\"public_ip\":\"%s\",\"ap_ip\":\"%s\"}",
             uplink_online() ? "true" : "false", uplink, kind, uplink_wifi_rssi(),
             uplink_client_count(), board_battery_percent(), ble, modem,
             dns_fwd_online() ? "inoltro" : "portale",
             ip, gw, dns, ip_net_public_ip(), s_cfg->ap_ip);
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_send(req, json, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t scan_get_handler(httpd_req_t *req)
{
    uplink_scan_ap_t aps[UPLINK_SCAN_MAX];
    uint16_t count = 0;
    esp_err_t err = uplink_scan(aps, &count);
    httpd_resp_set_type(req, "application/json");
    if (err != ESP_OK) {
        return httpd_resp_sendstr(req, "{\"reti\":[],\"errore\":\"scansione non riuscita\"}");
    }

    httpd_resp_sendstr_chunk(req, "{\"reti\":[");
    for (uint16_t i = 0; i < count; i++) {
        char ssid[80];
        json_escape(aps[i].ssid, ssid, sizeof(ssid));
        if (ssid[0] == '\0') {
            strncpy(ssid, "(nascosta)", sizeof(ssid) - 1);
        }
        char item[160];
        snprintf(item, sizeof(item), "%s{\"ssid\":\"%s\",\"rssi\":%d,\"auth\":\"%s\"}",
                 i ? "," : "", ssid, (int)aps[i].rssi, uplink_auth_it(aps[i].auth));
        httpd_resp_sendstr_chunk(req, item);
    }
    httpd_resp_sendstr_chunk(req, "]}");
    return httpd_resp_sendstr_chunk(req, NULL);
}

static bool copy_if_set(const char *body, const char *key, char *dst, size_t dst_len)
{
    char tmp[80];
    if (!form_get(body, key, tmp, sizeof(tmp))) {
        return false;
    }
    if (tmp[0] == '\0') {
        return false;
    }
    strncpy(dst, tmp, dst_len - 1);
    dst[dst_len - 1] = '\0';
    return true;
}

static esp_err_t save_post_handler(httpd_req_t *req)
{
    char body[2048];
    if (!read_body(req, body, sizeof(body))) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "modulo troppo grande");
        return ESP_FAIL;
    }

    app_config_t next = *s_cfg;
    char value[80];

    if (form_get(body, "ap_ssid", value, sizeof(value)) && value[0] != '\0') {
        strncpy(next.ap_ssid, value, sizeof(next.ap_ssid) - 1);
    }
    if (form_get(body, "ap_pass", value, sizeof(value)) && value[0] != '\0') {
        if (strlen(value) < 8) {
            httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "password hotspot troppo corta");
            return ESP_FAIL;
        }
        strncpy(next.ap_pass, value, sizeof(next.ap_pass) - 1);
    }

    if (form_get(body, "sta_ssid", value, sizeof(value))) {
        strncpy(next.sta_ssid, value, sizeof(next.sta_ssid) - 1);
        next.sta_ssid[sizeof(next.sta_ssid) - 1] = '\0';
    }
    char open_flag[4] = {0};
    form_get(body, "sta_open", open_flag, sizeof(open_flag));
    if (open_flag[0] == '1') {
        next.sta_pass[0] = '\0';
    } else {
        copy_if_set(body, "sta_pass", next.sta_pass, sizeof(next.sta_pass));
    }
    if (next.sta_ssid[0] == '\0') {
        next.sta_pass[0] = '\0';
        next.net_count = 0;
    } else {
        next.net_count = 1;
        strncpy(next.nets[0].ssid, next.sta_ssid, sizeof(next.nets[0].ssid) - 1);
        strncpy(next.nets[0].pass, next.sta_pass, sizeof(next.nets[0].pass) - 1);
        next.nets[0].priority = 1;
    }

    if (form_get(body, "ap_ip", value, sizeof(value)) && config_parse_ip(value, NULL)) {
        strncpy(next.ap_ip, value, sizeof(next.ap_ip) - 1);
    }
    if (form_get(body, "ap_mask", value, sizeof(value)) && config_parse_ip(value, NULL)) {
        strncpy(next.ap_mask, value, sizeof(next.ap_mask) - 1);
    }
    if (form_get(body, "dhcp_start", value, sizeof(value)) && config_parse_ip(value, NULL)) {
        strncpy(next.dhcp_start, value, sizeof(next.dhcp_start) - 1);
    }
    if (form_get(body, "dhcp_end", value, sizeof(value)) && config_parse_ip(value, NULL)) {
        strncpy(next.dhcp_end, value, sizeof(next.dhcp_end) - 1);
    }
    if (form_get(body, "lease_min", value, sizeof(value))) {
        next.lease_min = (uint16_t)atoi(value);
    }
    if (form_get(body, "dns_mode", value, sizeof(value))) {
        next.dns_mode = (uint8_t)atoi(value);
    }
    if (form_get(body, "dns1", value, sizeof(value))) {
        strncpy(next.dns1, value, sizeof(next.dns1) - 1);
    }
    if (form_get(body, "dns2", value, sizeof(value))) {
        strncpy(next.dns2, value, sizeof(next.dns2) - 1);
    }
    char sta_static[4] = {0};
    form_get(body, "sta_static", sta_static, sizeof(sta_static));
    next.sta_static = sta_static[0] == '1';
    if (form_get(body, "sta_ip", value, sizeof(value))) {
        strncpy(next.sta_ip, value, sizeof(next.sta_ip) - 1);
    }
    if (form_get(body, "sta_gw", value, sizeof(value))) {
        strncpy(next.sta_gw, value, sizeof(next.sta_gw) - 1);
    }
    if (form_get(body, "sta_mask", value, sizeof(value))) {
        strncpy(next.sta_mask, value, sizeof(next.sta_mask) - 1);
    }
    if (form_get(body, "sta_dns", value, sizeof(value))) {
        strncpy(next.sta_dns, value, sizeof(next.sta_dns) - 1);
    }
    char res_mac[24] = {0};
    char res_ip[20] = {0};
    form_get(body, "res_mac", res_mac, sizeof(res_mac));
    form_get(body, "res_ip", res_ip, sizeof(res_ip));
    if (res_mac[0] && config_parse_ip(res_ip, NULL) && next.res_count < CFG_RES_MAX) {
        unsigned m[6];
        if (sscanf(res_mac, "%x:%x:%x:%x:%x:%x", &m[0], &m[1], &m[2], &m[3], &m[4], &m[5]) == 6) {
            for (int i = 0; i < 6; i++) {
                next.res_mac[next.res_count][i] = (uint8_t)m[i];
            }
            strncpy(next.res_ip[next.res_count], res_ip, sizeof(next.res_ip[0]) - 1);
            next.res_count++;
        }
    }
    char ble_en[4] = {0};
    char ble_pin_on[4] = {0};
    form_get(body, "ble_en", ble_en, sizeof(ble_en));
    form_get(body, "ble_pin_on", ble_pin_on, sizeof(ble_pin_on));
    next.ble_enabled = ble_en[0] == '1';
    next.ble_pin_on = ble_pin_on[0] == '1';
    if (form_get(body, "ble_name", value, sizeof(value)) && value[0]) {
        strncpy(next.ble_name, value, sizeof(next.ble_name) - 1);
    }
    if (form_get(body, "ble_pin", value, sizeof(value)) && strlen(value) == 6) {
        strncpy(next.ble_pin, value, sizeof(next.ble_pin) - 1);
    }

    if (form_get(body, "apn", value, sizeof(value)) && value[0] != '\0') {
        strncpy(next.apn, value, sizeof(next.apn) - 1);
    }
    if (form_get(body, "modem_model", value, sizeof(value)) && config_model_supported(value)) {
        strncpy(next.modem_model, value, sizeof(next.modem_model) - 1);
    }
    char modem_en[4] = {0};
    form_get(body, "modem_en", modem_en, sizeof(modem_en));
    next.modem_enabled = modem_en[0] == '1';

    char pin_clear[4] = {0};
    form_get(body, "pin_clear", pin_clear, sizeof(pin_clear));
    if (pin_clear[0] == '1') {
        next.modem_pin[0] = '\0';
    } else {
        copy_if_set(body, "modem_pin", next.modem_pin, sizeof(next.modem_pin));
    }

    if (config_store_save(&next) != ESP_OK) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "salvataggio non riuscito");
        return ESP_FAIL;
    }
    *s_cfg = next;

    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_sendstr(req,
                       "<!DOCTYPE html><html lang='it'><head><meta charset='utf-8'>"
                       "<meta name='viewport' content='width=device-width,initial-scale=1'>"
                       "<title>Salvato</title></head><body style='font-family:sans-serif;padding:24px'>"
                       "<h1>Impostazioni salvate</h1>"
                       "<p>Il dispositivo si riavvia. Ricollegati all'hotspot e riapri "
                       "<a href='http://192.168.4.1/'>http://192.168.4.1/</a>.</p>"
                       "</body></html>");
    xTaskCreate(restart_task, "restart", 2048, NULL, 5, NULL);
    ESP_LOGI(TAG, "configurazione salvata, riavvio");
    return ESP_OK;
}

static esp_err_t captive_ok_or_portal(httpd_req_t *req, const char *online_type, const char *online_body)
{
    if (uplink_online()) {
        httpd_resp_set_type(req, online_type);
        return httpd_resp_send(req, online_body, HTTPD_RESP_USE_STRLEN);
    }
    httpd_resp_set_status(req, "302 Found");
    httpd_resp_set_hdr(req, "Location", "http://192.168.4.1/");
    return httpd_resp_send(req, NULL, 0);
}

static esp_err_t generate_204_handler(httpd_req_t *req)
{
    if (uplink_online()) {
        httpd_resp_set_status(req, "204 No Content");
        return httpd_resp_send(req, NULL, 0);
    }
    httpd_resp_set_status(req, "302 Found");
    httpd_resp_set_hdr(req, "Location", "http://192.168.4.1/");
    return httpd_resp_send(req, NULL, 0);
}

static esp_err_t hotspot_handler(httpd_req_t *req)
{
    return captive_ok_or_portal(req, "text/html",
                                "<HTML><HEAD><TITLE>Success</TITLE></HEAD><BODY>Success</BODY></HTML>");
}

static esp_err_t connecttest_handler(httpd_req_t *req)
{
    return captive_ok_or_portal(req, "text/plain", "Microsoft Connect Test");
}

static esp_err_t ncsi_handler(httpd_req_t *req)
{
    return captive_ok_or_portal(req, "text/plain", "Microsoft NCSI");
}

static esp_err_t fallback_handler(httpd_req_t *req, httpd_err_code_t err)
{
    (void)err;
    if (!uplink_online()) {
        httpd_resp_set_status(req, "302 Found");
        httpd_resp_set_hdr(req, "Location", "http://192.168.4.1/");
        return httpd_resp_send(req, NULL, 0);
    }
    httpd_resp_send_err(req, HTTPD_404_NOT_FOUND, "non trovato");
    return ESP_OK;
}

esp_err_t web_ui_start(app_config_t *cfg)
{
    s_cfg = cfg;
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.stack_size = 8192;
    config.max_uri_handlers = 16;
    config.lru_purge_enable = true;
    httpd_handle_t server = NULL;
    if (httpd_start(&server, &config) != ESP_OK) {
        return ESP_FAIL;
    }

    const httpd_uri_t routes[] = {
        {.uri = "/", .method = HTTP_GET, .handler = root_get_handler},
        {.uri = "/status", .method = HTTP_GET, .handler = status_get_handler},
        {.uri = "/scan", .method = HTTP_GET, .handler = scan_get_handler},
        {.uri = "/save", .method = HTTP_POST, .handler = save_post_handler},
        {.uri = "/generate_204", .method = HTTP_GET, .handler = generate_204_handler},
        {.uri = "/gen_204", .method = HTTP_GET, .handler = generate_204_handler},
        {.uri = "/hotspot-detect.html", .method = HTTP_GET, .handler = hotspot_handler},
        {.uri = "/library/test/success.html", .method = HTTP_GET, .handler = hotspot_handler},
        {.uri = "/connecttest.txt", .method = HTTP_GET, .handler = connecttest_handler},
        {.uri = "/ncsi.txt", .method = HTTP_GET, .handler = ncsi_handler},
    };
    for (size_t i = 0; i < sizeof(routes) / sizeof(routes[0]); i++) {
        httpd_register_uri_handler(server, &routes[i]);
    }
    httpd_register_err_handler(server, HTTPD_404_NOT_FOUND, fallback_handler);
    ESP_LOGI(TAG, "pagina di configurazione su http://192.168.4.1/");
    return ESP_OK;
}
