#include "ble_transfer.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include "config_store.h"
#include "event_log.h"
#include "raw_can_ring.h"
#include "rtc_pcf85063.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "host/ble_hs.h"
#include "host/ble_uuid.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "os/os_mbuf.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"

#define CMD_MAX 96
#define NO_CONN 0xffff
static const char *TAG = "ble_xfer";
static uint16_t s_conn = NO_CONN, s_data_handle;
static bool s_subscribed, s_authorized, s_live;
static uint8_t s_own_addr_type;
static QueueHandle_t s_commands;
static app_config_t s_config;

/* UUIDs shown in canonical order: 63000001/02/03-4d45-5945-4144-41534c4f4753 */
static const ble_uuid128_t SVC_UUID = BLE_UUID128_INIT(0x53,0x47,0x4f,0x4c,0x53,0x41,0x44,0x41,0x45,0x59,0x45,0x4d,0x01,0x00,0x00,0x63);
static const ble_uuid128_t CMD_UUID = BLE_UUID128_INIT(0x53,0x47,0x4f,0x4c,0x53,0x41,0x44,0x41,0x45,0x59,0x45,0x4d,0x02,0x00,0x00,0x63);
static const ble_uuid128_t DATA_UUID = BLE_UUID128_INIT(0x53,0x47,0x4f,0x4c,0x53,0x41,0x44,0x41,0x45,0x59,0x45,0x4d,0x03,0x00,0x00,0x63);

static int notify_packet(const void *data, size_t len)
{
    if (s_conn == NO_CONN || !s_subscribed) return BLE_HS_ENOTCONN;
    uint16_t max_len = ble_att_mtu(s_conn) - 3;
    if (len > max_len) len = max_len;
    struct os_mbuf *om = ble_hs_mbuf_from_flat(data, len);
    return om ? ble_gatts_notify_custom(s_conn, s_data_handle, om) : BLE_HS_ENOMEM;
}

static void notify_text(uint8_t type, const char *text)
{
    size_t len = strlen(text), offset = 0;
    uint16_t mtu_payload = s_conn == NO_CONN ? 20 : ble_att_mtu(s_conn) - 3;
    if (mtu_payload < 2) return;
    while (offset < len) {
        uint8_t packet[244]; packet[0] = type;
        size_t n = len - offset;
        if (n > mtu_payload - 1) n = mtu_payload - 1;
        memcpy(packet + 1, text + offset, n);
        notify_packet(packet, n + 1);
        offset += n;
        vTaskDelay(pdMS_TO_TICKS(12));
    }
}

static int gatt_access(uint16_t conn, uint16_t attr,
                       struct ble_gatt_access_ctxt *ctxt, void *arg)
{
    (void)attr; (void)arg;
    if (ctxt->op != BLE_GATT_ACCESS_OP_WRITE_CHR) return BLE_ATT_ERR_UNLIKELY;
    char cmd[CMD_MAX]; uint16_t len = 0;
    int rc = ble_hs_mbuf_to_flat(ctxt->om, cmd, sizeof(cmd) - 1, &len);
    if (rc) return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
    cmd[len] = 0;
    s_conn = conn;
    return xQueueSend(s_commands, cmd, 0) == pdTRUE ? 0 : BLE_ATT_ERR_INSUFFICIENT_RES;
}

static const struct ble_gatt_svc_def services[] = {{
    .type = BLE_GATT_SVC_TYPE_PRIMARY,
    .uuid = &SVC_UUID.u,
    .characteristics = (struct ble_gatt_chr_def[]) {
        {.uuid = &CMD_UUID.u, .access_cb = gatt_access, .flags = BLE_GATT_CHR_F_WRITE},
        {.uuid = &DATA_UUID.u, .access_cb = gatt_access, .val_handle = &s_data_handle,
         .flags = BLE_GATT_CHR_F_NOTIFY},
        {0}
    },
}, {0}};

static void advertise(void);

static int gap_event(struct ble_gap_event *event, void *arg)
{
    (void)arg;
    switch (event->type) {
    case BLE_GAP_EVENT_CONNECT:
        if (event->connect.status == 0) s_conn = event->connect.conn_handle;
        else advertise();
        return 0;
    case BLE_GAP_EVENT_DISCONNECT:
        s_conn = NO_CONN; s_subscribed = false; s_authorized = false; s_live = false;
        advertise(); return 0;
    case BLE_GAP_EVENT_SUBSCRIBE:
        if (event->subscribe.attr_handle == s_data_handle)
            s_subscribed = event->subscribe.cur_notify;
        return 0;
    case BLE_GAP_EVENT_MTU:
        ESP_LOGI(TAG, "MTU %u", event->mtu.value); return 0;
    default: return 0;
    }
}

static void advertise(void)
{
    struct ble_hs_adv_fields f = {0};
    f.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
    f.uuids128 = (ble_uuid128_t *)&SVC_UUID; f.num_uuids128 = 1; f.uuids128_is_complete = 1;
    int rc = ble_gap_adv_set_fields(&f);
    if (rc) { ESP_LOGE(TAG, "adv fields failed: %d", rc); return; }

    struct ble_hs_adv_fields rsp = {0};
    const char *name = ble_svc_gap_device_name();
    rsp.name = (uint8_t *)name; rsp.name_len = strlen(name); rsp.name_is_complete = 1;
    rc = ble_gap_adv_rsp_set_fields(&rsp);
    if (rc) { ESP_LOGE(TAG, "scan response failed: %d", rc); return; }
    struct ble_gap_adv_params p = {.conn_mode = BLE_GAP_CONN_MODE_UND,
                                   .disc_mode = BLE_GAP_DISC_MODE_GEN};
    rc = ble_gap_adv_start(s_own_addr_type, NULL, BLE_HS_FOREVER, &p, gap_event, NULL);
    if (rc) ESP_LOGE(TAG, "advertise failed: %d", rc);
    else ESP_LOGI(TAG, "Advertising as Mobileye-Interpreter");
}

static void on_sync(void)
{
    ble_hs_id_infer_auto(0, &s_own_addr_type);
    advertise();
}

static void host_task(void *arg)
{
    (void)arg; nimble_port_run(); nimble_port_freertos_deinit();
}

static bool parse_time(const char *text, struct tm *t)
{
    int y, mo, d, h, mi, s;
    if (sscanf(text, "%d-%d-%d %d:%d:%d", &y, &mo, &d, &h, &mi, &s) != 6) return false;
    *t = (struct tm){.tm_year = y - 1900, .tm_mon = mo - 1, .tm_mday = d,
                     .tm_hour = h, .tm_min = mi, .tm_sec = s, .tm_isdst = 0};
    mktime(t);
    return y >= 2024 && mo >= 1 && mo <= 12 && d >= 1 && d <= 31;
}

static void send_file(const char *name, size_t offset)
{
    uint8_t packet[244];
    while (true) {
        uint16_t mtu = ble_att_mtu(s_conn) - 3;
        size_t max_data = mtu > 5 ? mtu - 5 : 0;
        if (max_data > sizeof(packet) - 5) max_data = sizeof(packet) - 5;
        int n = event_log_read(name, offset, packet + 5, max_data);
        if (n <= 0) break;
        packet[0] = 2;
        packet[1] = (uint8_t)offset; packet[2] = (uint8_t)(offset >> 8);
        packet[3] = (uint8_t)(offset >> 16); packet[4] = (uint8_t)(offset >> 24);
        if (notify_packet(packet, n + 5)) break;
        offset += n;
        vTaskDelay(pdMS_TO_TICKS(20));
    }
    notify_text(1, "GET END\n");
}

static void send_raw(void)
{
    mobileye_can_frame_t frames[128];
    size_t n = raw_can_ring_snapshot(frames, 128);
    for (size_t i = 0; i < n; ++i) {
        uint8_t p[22] = {3};
        memcpy(p + 1, &frames[i].timestamp_ms, 8);
        memcpy(p + 9, &frames[i].id, 4);
        p[13] = frames[i].dlc; memcpy(p + 14, frames[i].data, 8);
        if (notify_packet(p, sizeof(p))) break;
        vTaskDelay(pdMS_TO_TICKS(12));
    }
    notify_text(1, "RAW END\n");
}

static void command_task(void *arg)
{
    (void)arg; char cmd[CMD_MAX];
    while (xQueueReceive(s_commands, cmd, portMAX_DELAY)) {
        char *end = strpbrk(cmd, "\r\n"); if (end) *end = 0;
        if (!strncmp(cmd, "AUTH ", 5)) {
            s_authorized = strtoul(cmd + 5, NULL, 10) == s_config.ble_pin;
            notify_text(1, s_authorized ? "OK AUTH\n" : "ERR AUTH\n");
            continue;
        }
        if (!s_authorized) { notify_text(1, "ERR AUTH REQUIRED\n"); continue; }
        if (!strcmp(cmd, "INFO")) {
            char out[128]; snprintf(out, sizeof(out), "vehicle=%s profile=%s raw=%u retention=%u\n",
                s_config.vehicle_id, s_config.profile == RULE_PROFILE_V1 ? "V1" : "V37A",
                (unsigned)raw_can_ring_count(), s_config.retention_days);
            notify_text(1, out);
        } else if (!strcmp(cmd, "LIST")) {
            char list[512] = {0}; event_log_list(list, sizeof(list)); notify_text(1, list[0] ? list : "EMPTY\n");
        } else if (!strncmp(cmd, "GET ", 4)) {
            char name[65]; unsigned offset = 0;
            if (sscanf(cmd + 4, "%64s %u", name, &offset) >= 1) send_file(name, offset);
            else notify_text(1, "ERR GET\n");
        } else if (!strcmp(cmd, "RAW")) {
            send_raw();
        } else if (!strcmp(cmd, "LIVE ON")) {
            s_live = true; notify_text(1, "OK LIVE ON\n");
        } else if (!strcmp(cmd, "LIVE OFF")) {
            s_live = false; notify_text(1, "OK LIVE OFF\n");
        } else if (!strncmp(cmd, "SET VEHICLE ", 12)) {
            if (config_store_set_vehicle(cmd + 12) == ESP_OK &&
                event_log_set_vehicle(cmd + 12) == ESP_OK) {
                snprintf(s_config.vehicle_id, sizeof(s_config.vehicle_id), "%.23s", cmd + 12);
                notify_text(1, "OK VEHICLE\n");
            } else notify_text(1, "ERR VEHICLE\n");
        } else if (!strncmp(cmd, "SET PROFILE ", 12)) {
            rule_profile_t p = !strcmp(cmd + 12, "V1") ? RULE_PROFILE_V1 :
                               !strcmp(cmd + 12, "V37A") ? RULE_PROFILE_V37A : 0;
            if (p && config_store_set_profile(p) == ESP_OK) notify_text(1, "OK REBOOT REQUIRED\n");
            else notify_text(1, "ERR PROFILE\n");
        } else if (!strncmp(cmd, "TIME ", 5)) {
            struct tm t;
            if (parse_time(cmd + 5, &t) && rtc_pcf85063_set(&t) == ESP_OK && rtc_pcf85063_sync_system() == ESP_OK)
                notify_text(1, "OK TIME\n");
            else notify_text(1, "ERR TIME\n");
        } else notify_text(1, "ERR COMMAND\n");
    }
}

esp_err_t ble_transfer_init(const app_config_t *config)
{
    if (!config) return ESP_ERR_INVALID_ARG;
    s_config = *config;
    s_commands = xQueueCreate(8, CMD_MAX);
    if (!s_commands) return ESP_ERR_NO_MEM;
    ESP_ERROR_CHECK(nimble_port_init());
    ble_svc_gap_init(); ble_svc_gatt_init();
    ble_svc_gap_device_name_set("Mobileye-Interpreter");
    ble_hs_cfg.sync_cb = on_sync;
    ble_hs_cfg.sm_bonding = 1; ble_hs_cfg.sm_sc = 1;
    ble_hs_cfg.sm_io_cap = BLE_HS_IO_NO_INPUT_OUTPUT;
    ESP_ERROR_CHECK(ble_gatts_count_cfg(services));
    ESP_ERROR_CHECK(ble_gatts_add_svcs(services));
    xTaskCreate(command_task, "ble_cmd", 6144, NULL, 5, NULL);
    nimble_port_freertos_init(host_task);
    return ESP_OK;
}

void ble_transfer_publish_live(const char *data, size_t length)
{
    if (!s_live || !s_authorized || !data || !length) return;
    char text[192]; if (length >= sizeof(text)) length = sizeof(text) - 1;
    memcpy(text, data, length); text[length] = 0; notify_text(4, text);
}
