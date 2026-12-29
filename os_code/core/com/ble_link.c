#include "ble_link.h"
#include "fs_sync.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/timers.h"
#include <string.h>

static const char *TAG = "ble_link";

/* Phone link. Write 0x0A11 is a command. Notify 0x0A12 is the reply
   and the heartbeat. 53 4C <sec> sets the connection interval.
   NimBLE when that stack is on. Bluedroid when this tree's sdkconfig is. */

#define OIRIA_SVC_UUID  0x0A10
#define OIRIA_CMD_UUID  0x0A11
#define OIRIA_NTF_UUID  0x0A12

#if defined(CONFIG_BT_ENABLED) && defined(CONFIG_BT_NIMBLE_ENABLED)

#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "host/ble_hs.h"
#include "host/ble_att.h"
#include "host/util/util.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"

static uint16_t s_conn = BLE_HS_CONN_HANDLE_NONE;
static uint16_t s_ntf_handle = 0;
static uint8_t  s_sleep_sec = 30;
static TimerHandle_t s_hb_timer = NULL;

static int gap_event(struct ble_gap_event *event, void *arg);
static void start_adv(void);
static void set_conn_params(uint16_t conn, uint8_t sec);

void ble_link_notify(const void *data, size_t n)
{
    const uint8_t *p;
    uint16_t mtu;
    if (!data || n == 0) return;
    if (s_conn == BLE_HS_CONN_HANDLE_NONE || s_ntf_handle == 0) return;
    mtu = ble_att_mtu(s_conn);
    if (mtu < 23) mtu = 23;
    mtu = (uint16_t)(mtu - 3);
    p = (const uint8_t *)data;
    while (n) {
        size_t chunk = n > mtu ? mtu : n;
        struct os_mbuf *om = ble_hs_mbuf_from_flat(p, chunk);
        if (!om) return;
        if (ble_gatts_notify_custom(s_conn, s_ntf_handle, om) != 0) return;
        p += chunk;
        n -= chunk;
    }
}

static void hb_timer_cb(TimerHandle_t t)
{
    (void)t;
    ble_link_heartbeat();
}

void ble_link_heartbeat(void)
{
    ble_link_notify("hb\n", 3);
}

static void set_conn_params(uint16_t conn, uint8_t sec)
{
    uint16_t itvl = (uint16_t)(sec * 800);
    if (itvl < 24) itvl = 24;
    if (itvl > 3200) itvl = 3200;
    struct ble_gap_upd_params p = {
        .itvl_min = itvl,
        .itvl_max = itvl,
        .latency  = 0,
        .supervision_timeout = (uint16_t)(sec * 4 + 20),
    };
    ble_gap_update_params(conn, &p);
}

static void handle_cmd(uint16_t conn, const uint8_t *buf, uint16_t len)
{
    extern bool remote_handle_line(const char *line);
    if (fs_sync_take(buf, len)) return;
    if (len >= 3 && buf[0] == 0x53 && buf[1] == 0x4C) {
        ble_link_set_sleep_window(buf[2]);
        set_conn_params(conn, buf[2]);
        return;
    }
    if (buf[0] == '/') remote_handle_line((const char *)buf);
}

static int cmd_access(uint16_t conn, uint16_t attr,
                      struct ble_gatt_access_ctxt *ctxt, void *arg)
{
    uint16_t len;
    uint8_t buf[128];
    (void)attr; (void)arg;
    if (ctxt->op != BLE_GATT_ACCESS_OP_WRITE_CHR) return BLE_ATT_ERR_UNLIKELY;
    len = OS_MBUF_PKTLEN(ctxt->om);
    if (len > sizeof(buf) - 1) len = sizeof(buf) - 1;
    ble_hs_mbuf_to_flat(ctxt->om, buf, len, NULL);
    buf[len] = 0;
    handle_cmd(conn, buf, len);
    return 0;
}

static const struct ble_gatt_svc_def svcs[] = {
    {
        .type = BLE_GATT_SVC_TYPE_PRIMARY,
        .uuid = BLE_UUID16_DECLARE(OIRIA_SVC_UUID),
        .characteristics = (struct ble_gatt_chr_def[]) {
            {
                .uuid = BLE_UUID16_DECLARE(OIRIA_CMD_UUID),
                .access_cb = cmd_access,
                .flags = BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_NO_RSP,
            },
            {
                .uuid = BLE_UUID16_DECLARE(OIRIA_NTF_UUID),
                .access_cb = cmd_access,
                .val_handle = &s_ntf_handle,
                .flags = BLE_GATT_CHR_F_NOTIFY,
            },
            { 0 }
        },
    },
    { 0 }
};

static void on_sync(void)
{
    start_adv();
}

static void start_adv(void)
{
    struct ble_gap_adv_params ap = {0};
    struct ble_hs_adv_fields f = {0};
    const char *name = "Oiria";
    f.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
    f.name = (uint8_t *)name;
    f.name_len = strlen(name);
    f.name_is_complete = 1;
    ble_gap_adv_set_fields(&f);
    ap.conn_mode = BLE_GAP_CONN_MODE_UND;
    ap.disc_mode = BLE_GAP_DISC_MODE_GEN;
    ble_gap_adv_start(BLE_OWN_ADDR_PUBLIC, NULL, BLE_HS_FOREVER,
                      &ap, gap_event, NULL);
    ESP_LOGI(TAG, "advertising as Oiria");
}

static int gap_event(struct ble_gap_event *event, void *arg)
{
    (void)arg;
    switch (event->type) {
    case BLE_GAP_EVENT_CONNECT:
        if (event->connect.status == 0) {
            s_conn = event->connect.conn_handle;
            ESP_LOGI(TAG, "central connected");
            set_conn_params(s_conn, s_sleep_sec);
            if (!s_hb_timer) {
                s_hb_timer = xTimerCreate("ble_hb", pdMS_TO_TICKS(s_sleep_sec * 1000),
                                          pdTRUE, NULL, hb_timer_cb);
            }
            xTimerChangePeriod(s_hb_timer, pdMS_TO_TICKS(s_sleep_sec * 1000), 0);
            xTimerStart(s_hb_timer, 0);
        } else {
            start_adv();
        }
        break;
    case BLE_GAP_EVENT_DISCONNECT:
        s_conn = BLE_HS_CONN_HANDLE_NONE;
        if (s_hb_timer) xTimerStop(s_hb_timer, 0);
        ESP_LOGI(TAG, "central gone, re-advertising");
        start_adv();
        break;
    case BLE_GAP_EVENT_ADV_COMPLETE:
        start_adv();
        break;
    default:
        break;
    }
    return 0;
}

static void host_task(void *param)
{
    (void)param;
    nimble_port_run();
    nimble_port_freertos_deinit();
}

void ble_link_start(void)
{
    static int up;
    if (up) return;
    up = 1;
    nimble_port_init();
    ble_svc_gap_init();
    ble_svc_gatt_init();
    ble_svc_gap_device_name_set("Oiria");
    ble_gatts_count_cfg(svcs);
    ble_gatts_add_svcs(svcs);
    ble_hs_cfg.sync_cb = on_sync;
    nimble_port_freertos_init(host_task);
    fs_sync_set_out(ble_link_notify);
    ESP_LOGI(TAG, "nimble up");
}

bool ble_link_connected(void)
{
    return s_conn != BLE_HS_CONN_HANDLE_NONE;
}

void ble_link_set_sleep_window(uint8_t seconds)
{
    if (seconds < 1) seconds = 1;
    if (seconds > 60) seconds = 60;
    s_sleep_sec = seconds;
    if (s_hb_timer) {
        xTimerChangePeriod(s_hb_timer, pdMS_TO_TICKS(seconds * 1000), 0);
    }
    ESP_LOGI(TAG, "sleep window %us", seconds);
}

#elif defined(CONFIG_BT_ENABLED) && defined(CONFIG_BT_BLUEDROID_ENABLED)

#include "esp_bt.h"
#include "esp_bt_main.h"
#include "esp_gap_ble_api.h"
#include "esp_gatts_api.h"

/* This sdkconfig has BLE 5 extended advertising, not the 4.2 adv calls.
   The flags below make a legacy connectable advert a phone can see. */
static esp_gatt_if_t s_gatts_if = ESP_GATT_IF_NONE;
static uint16_t s_conn_id;
static uint16_t s_service_handle;
static uint16_t s_cmd_handle;
static uint16_t s_ntf_handle;
static uint16_t s_cccd_handle;
static esp_bd_addr_t s_peer;
static uint16_t s_mtu = 23;
static uint8_t s_sleep_sec = 30;
static uint8_t s_started;
static uint8_t s_connected;
static uint8_t s_notify_on;
static TimerHandle_t s_hb_timer;

static void start_adv(void);
static void set_conn_params(uint8_t sec);

static void hb_timer_cb(TimerHandle_t t)
{
    (void)t;
    ble_link_heartbeat();
}

void ble_link_notify(const void *data, size_t n)
{
    const uint8_t *p;
    uint16_t chunk_max;
    if (!data || n == 0 || !s_connected || !s_notify_on || s_ntf_handle == 0) return;
    chunk_max = s_mtu > 3 ? (uint16_t)(s_mtu - 3) : 20;
    p = (const uint8_t *)data;
    while (n) {
        uint16_t chunk = n > chunk_max ? chunk_max : (uint16_t)n;
        if (esp_ble_gatts_send_indicate(s_gatts_if, s_conn_id, s_ntf_handle,
                                        chunk, (uint8_t *)p, false) != ESP_OK) return;
        p += chunk;
        n -= chunk;
    }
}

void ble_link_heartbeat(void)
{
    ble_link_notify("hb\n", 3);
}

bool ble_link_connected(void)
{
    return s_connected != 0;
}

void ble_link_set_sleep_window(uint8_t seconds)
{
    if (seconds < 1) seconds = 1;
    if (seconds > 60) seconds = 60;
    s_sleep_sec = seconds;
    if (s_hb_timer) xTimerChangePeriod(s_hb_timer, pdMS_TO_TICKS(seconds * 1000), 0);
    ESP_LOGI(TAG, "sleep window %us", seconds);
}

static void set_conn_params(uint8_t sec)
{
    uint16_t itvl = (uint16_t)(sec * 800);
    esp_ble_conn_update_params_t p;
    if (itvl < 24) itvl = 24;
    if (itvl > 3200) itvl = 3200;
    memset(&p, 0, sizeof(p));
    memcpy(p.bda, s_peer, sizeof(p.bda));
    p.min_int = itvl;
    p.max_int = itvl;
    p.latency = 0;
    p.timeout = (uint16_t)(sec * 4 + 20);
    esp_ble_gap_update_conn_params(&p);
}

static void handle_cmd(const uint8_t *buf, uint16_t len)
{
    extern bool remote_handle_line(const char *line);
    if (fs_sync_take(buf, len)) return;
    if (len >= 3 && buf[0] == 0x53 && buf[1] == 0x4C) {
        ble_link_set_sleep_window(buf[2]);
        set_conn_params(buf[2]);
        return;
    }
    if (len && buf[0] == '/') remote_handle_line((const char *)buf);
}

static void arm_timer(void)
{
    if (!s_hb_timer) {
        s_hb_timer = xTimerCreate("ble_hb", pdMS_TO_TICKS(s_sleep_sec * 1000),
                                  pdTRUE, NULL, hb_timer_cb);
    }
    if (!s_hb_timer) return;
    xTimerChangePeriod(s_hb_timer, pdMS_TO_TICKS(s_sleep_sec * 1000), 0);
    xTimerStart(s_hb_timer, 0);
}

static void on_reg(esp_gatt_if_t gatts_if, esp_ble_gatts_cb_param_t *param)
{
    esp_gatt_srvc_id_t id;
    s_gatts_if = gatts_if;
    if (param->reg.status != ESP_GATT_OK) {
        ESP_LOGE(TAG, "gatts register %d", param->reg.status);
        return;
    }
    memset(&id, 0, sizeof(id));
    id.is_primary = true;
    id.id.uuid.len = ESP_UUID_LEN_16;
    id.id.uuid.uuid.uuid16 = OIRIA_SVC_UUID;
    esp_ble_gatts_create_service(gatts_if, &id, 8);
}

static void on_create(esp_ble_gatts_cb_param_t *param)
{
    esp_bt_uuid_t uuid;
    esp_attr_control_t ctrl;
    s_service_handle = param->create.service_handle;
    memset(&uuid, 0, sizeof(uuid));
    uuid.len = ESP_UUID_LEN_16;
    uuid.uuid.uuid16 = OIRIA_CMD_UUID;
    ctrl.auto_rsp = ESP_GATT_AUTO_RSP;
    esp_ble_gatts_add_char(s_service_handle, &uuid, ESP_GATT_PERM_WRITE,
                           ESP_GATT_CHAR_PROP_BIT_WRITE | ESP_GATT_CHAR_PROP_BIT_WRITE_NR,
                           NULL, &ctrl);
}

static void on_add_char(esp_ble_gatts_cb_param_t *param)
{
    esp_bt_uuid_t uuid;
    esp_attr_control_t ctrl;
    if (s_cmd_handle == 0) {
        s_cmd_handle = param->add_char.attr_handle;
        memset(&uuid, 0, sizeof(uuid));
        uuid.len = ESP_UUID_LEN_16;
        uuid.uuid.uuid16 = OIRIA_NTF_UUID;
        ctrl.auto_rsp = ESP_GATT_AUTO_RSP;
        esp_ble_gatts_add_char(s_service_handle, &uuid, ESP_GATT_PERM_READ,
                               ESP_GATT_CHAR_PROP_BIT_NOTIFY, NULL, &ctrl);
        return;
    }
    s_ntf_handle = param->add_char.attr_handle;
    memset(&uuid, 0, sizeof(uuid));
    uuid.len = ESP_UUID_LEN_16;
    uuid.uuid.uuid16 = ESP_GATT_UUID_CHAR_CLIENT_CONFIG;
    ctrl.auto_rsp = ESP_GATT_AUTO_RSP;
    esp_ble_gatts_add_char_descr(s_service_handle, &uuid,
                                 ESP_GATT_PERM_READ | ESP_GATT_PERM_WRITE,
                                 NULL, &ctrl);
}

static void on_add_descr(esp_ble_gatts_cb_param_t *param)
{
    s_cccd_handle = param->add_char_descr.attr_handle;
    esp_ble_gatts_start_service(s_service_handle);
}

static void on_start_svc(esp_ble_gatts_cb_param_t *param)
{
    (void)param;
    start_adv();
}

static void on_connect(esp_ble_gatts_cb_param_t *param)
{
    s_connected = 1;
    s_conn_id = param->connect.conn_id;
    memcpy(s_peer, param->connect.remote_bda, sizeof(s_peer));
    ESP_LOGI(TAG, "central connected");
    set_conn_params(s_sleep_sec);
    arm_timer();
}

static void on_disconnect(esp_ble_gatts_cb_param_t *param)
{
    (void)param;
    s_connected = 0;
    s_notify_on = 0;
    if (s_hb_timer) xTimerStop(s_hb_timer, 0);
    ESP_LOGI(TAG, "central gone, re-advertising");
    start_adv();
}

static void on_write(esp_ble_gatts_cb_param_t *param)
{
    uint8_t buf[128];
    uint16_t len;
    if (param->write.handle == s_cccd_handle && param->write.len >= 2) {
        s_notify_on = (param->write.value[0] & 0x01) ? 1 : 0;
        return;
    }
    if (param->write.handle != s_cmd_handle || param->write.is_prep) return;
    len = param->write.len;
    if (len > sizeof(buf) - 1) len = sizeof(buf) - 1;
    memcpy(buf, param->write.value, len);
    buf[len] = 0;
    handle_cmd(buf, len);
}

static void on_mtu(esp_ble_gatts_cb_param_t *param)
{
    if (param->mtu.mtu >= 23) s_mtu = param->mtu.mtu;
}

static void gatts_cb(esp_gatts_cb_event_t event, esp_gatt_if_t gatts_if,
                     esp_ble_gatts_cb_param_t *param)
{
    if (event == ESP_GATTS_REG_EVT) {
        on_reg(gatts_if, param);
        return;
    }
    if (gatts_if != ESP_GATT_IF_NONE && gatts_if != s_gatts_if) return;
    switch (event) {
    case ESP_GATTS_CREATE_EVT:      on_create(param); break;
    case ESP_GATTS_ADD_CHAR_EVT:    on_add_char(param); break;
    case ESP_GATTS_ADD_CHAR_DESCR_EVT: on_add_descr(param); break;
    case ESP_GATTS_START_EVT:       on_start_svc(param); break;
    case ESP_GATTS_CONNECT_EVT:     on_connect(param); break;
    case ESP_GATTS_DISCONNECT_EVT:  on_disconnect(param); break;
    case ESP_GATTS_WRITE_EVT:       on_write(param); break;
    case ESP_GATTS_MTU_EVT:         on_mtu(param); break;
    default: break;
    }
}

static void start_adv(void)
{
    esp_ble_gap_ext_adv_params_t p;
    memset(&p, 0, sizeof(p));
    p.type = ESP_BLE_GAP_SET_EXT_ADV_PROP_CONNECTABLE
           | ESP_BLE_GAP_SET_EXT_ADV_PROP_SCANNABLE
           | ESP_BLE_GAP_SET_EXT_ADV_PROP_LEGACY;
    /* 100–200 ms. 0.625 ms units. Long enough that the radio is not always on. */
    p.interval_min = 0xA0;
    p.interval_max = 0x140;
    p.channel_map = ADV_CHNL_ALL;
    p.own_addr_type = BLE_ADDR_TYPE_PUBLIC;
    p.filter_policy = ADV_FILTER_ALLOW_SCAN_ANY_CON_ANY;
    p.primary_phy = ESP_BLE_GAP_PHY_1M;
    p.secondary_phy = ESP_BLE_GAP_PHY_1M;
    p.tx_power = EXT_ADV_TX_PWR_NO_PREFERENCE;
    esp_ble_gap_set_device_name("Oiria");
    esp_ble_gap_ext_adv_set_params(0, &p);
}

static void gap_cb(esp_gap_ble_cb_event_t event, esp_ble_gap_cb_param_t *param)
{
    /* Flags, complete name "Oiria", service UUID 0x0A10. Fits a legacy PDU. */
    static const uint8_t raw[] = {
        0x02, 0x01, 0x06,
        0x06, 0x09, 'O', 'i', 'r', 'i', 'a',
        0x03, 0x03, 0x10, 0x0A
    };
    esp_ble_gap_ext_adv_t start;
    if (event == ESP_GAP_BLE_EXT_ADV_SET_PARAMS_COMPLETE_EVT) {
        if (param->ext_adv_set_params.status != ESP_BT_STATUS_SUCCESS) {
            ESP_LOGE(TAG, "adv params %d", param->ext_adv_set_params.status);
            return;
        }
        esp_ble_gap_config_ext_adv_data_raw(0, sizeof(raw), raw);
        return;
    }
    if (event == ESP_GAP_BLE_EXT_ADV_DATA_SET_COMPLETE_EVT) {
        if (param->ext_adv_data_set.status != ESP_BT_STATUS_SUCCESS) {
            ESP_LOGE(TAG, "adv data %d", param->ext_adv_data_set.status);
            return;
        }
        memset(&start, 0, sizeof(start));
        start.instance = 0;
        esp_ble_gap_ext_adv_start(1, &start);
        return;
    }
    if (event == ESP_GAP_BLE_EXT_ADV_START_COMPLETE_EVT) {
        if (param->ext_adv_start.status != ESP_BT_STATUS_SUCCESS)
            ESP_LOGE(TAG, "adv start %d", param->ext_adv_start.status);
        else
            ESP_LOGI(TAG, "advertising as Oiria");
    }
}

void ble_link_start(void)
{
    esp_bt_controller_config_t cfg;
    esp_err_t e;
    if (s_started) return;
    cfg = (esp_bt_controller_config_t)BT_CONTROLLER_INIT_CONFIG_DEFAULT();
    e = esp_bt_controller_init(&cfg);
    if (e != ESP_OK && e != ESP_ERR_INVALID_STATE) {
        ESP_LOGE(TAG, "controller init %s", esp_err_to_name(e));
        return;
    }
    e = esp_bt_controller_enable(ESP_BT_MODE_BLE);
    if (e != ESP_OK && e != ESP_ERR_INVALID_STATE) {
        ESP_LOGE(TAG, "controller enable %s", esp_err_to_name(e));
        return;
    }
    e = esp_bluedroid_init();
    if (e != ESP_OK && e != ESP_ERR_INVALID_STATE) {
        ESP_LOGE(TAG, "bluedroid init %s", esp_err_to_name(e));
        return;
    }
    e = esp_bluedroid_enable();
    if (e != ESP_OK && e != ESP_ERR_INVALID_STATE) {
        ESP_LOGE(TAG, "bluedroid enable %s", esp_err_to_name(e));
        return;
    }
    esp_ble_gatts_register_callback(gatts_cb);
    esp_ble_gap_register_callback(gap_cb);
    esp_ble_gatt_set_local_mtu(185);
    esp_ble_gatts_app_register(0);
    fs_sync_set_out(ble_link_notify);
    s_started = 1;
    ESP_LOGI(TAG, "bluedroid up");
}

#else

void ble_link_start(void)
{
    ESP_LOGW(TAG, "BT not enabled (CONFIG_BT_ENABLED / NIMBLE or BLUEDROID)");
}
bool ble_link_connected(void) { return false; }
void ble_link_set_sleep_window(uint8_t seconds) { (void)seconds; }
void ble_link_heartbeat(void) {}
void ble_link_notify(const void *data, size_t n) { (void)data; (void)n; }

#endif
