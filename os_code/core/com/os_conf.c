#include "os_conf.h"
#include "boot_mode_select.h"
#include "wake_sub.h"
#include "os_code/core/rShell/enviroment/env_vars.h"
#include "esp_log.h"
#include "esp_pm.h"
#include "nvs.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>

static const char* TAG = "os.conf";

extern const uint8_t _binary_os_conf_start[] __attribute__((weak));
extern const uint8_t _binary_os_conf_end[]   __attribute__((weak));

static os_conf_extras_t s_ex = {
    OS_POWER_NORMAL, false, OS_RC_PROTO_NONE, OS_UART_CLIENT, false, BOOT_ROLE_SOLO
};

const os_conf_extras_t* os_conf_get(void) { return &s_ex; }

static void trim(char* s)
{
    char* end;
    char* p;
    if (!s) return;
    end = s + strlen(s);
    while (end > s && isspace((unsigned char)end[-1])) *--end = 0;
    p = s;
    while (*p && isspace((unsigned char)*p)) ++p;
    if (p != s) memmove(s, p, strlen(p) + 1);
}

static int truthy(const char* v)
{
    if (!v || !v[0]) return 0;
    if (v[0] == '1' || v[0] == 'y' || v[0] == 'Y' || v[0] == 't' || v[0] == 'T') return 1;
    if (!strcasecmp(v, "true") || !strcasecmp(v, "yes") || !strcasecmp(v, "on")) return 1;
    return 0;
}

static int clamp_i(int v, int lo, int hi)
{
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

typedef enum {
    CK_NONE = 0,
    CK_HR_STORAGE, CK_FPS, CK_FRAME_THROTTLE, CK_USE_THROTTLE,
    CK_BRIGHTNESS, CK_DIM_W, CK_DIM_H, CK_GAMMA,
    CK_HEADLESS, CK_DEBUG, CK_SAFE, CK_CPU_MHZ, CK_CPU_SCALE,
    CK_POWER, CK_BOOT_ROLE, CK_REMOTE, CK_RC_PROTO, CK_UART_ROLE
} conf_key_t;

static conf_key_t key_id(const char* key)
{
    static const struct { const char* name; conf_key_t id; } map[] = {
        {"hrStorageBytes", CK_HR_STORAGE}, {"fpsTarget", CK_FPS},
        {"framethrottle_target", CK_FRAME_THROTTLE}, {"UseFrameThrottle", CK_USE_THROTTLE},
        {"brightness", CK_BRIGHTNESS}, {"screen_dim_w", CK_DIM_W}, {"screen_dim_h", CK_DIM_H},
        {"screenGamma", CK_GAMMA}, {"headless", CK_HEADLESS}, {"debugMode", CK_DEBUG},
        {"safeMode", CK_SAFE}, {"cpuMhzTarget", CK_CPU_MHZ}, {"enableCpuScaling", CK_CPU_SCALE},
        {"powerMode", CK_POWER}, {"bootRole", CK_BOOT_ROLE}, {"isRemoteControl", CK_REMOTE},
        {"remoteControlProtocol", CK_RC_PROTO}, {"uartLinkRole", CK_UART_ROLE},
    };
    for (size_t i = 0; i < sizeof(map) / sizeof(map[0]); ++i)
        if (!strcmp(key, map[i].name)) return map[i].id;
    return CK_NONE;
}

static void apply_key(const char* key, const char* val)
{
    int v;
    if (!key || !val) return;
    switch (key_id(key)) {
    case CK_HR_STORAGE:
        v = atoi(val);
        if (v >= 64 && v <= 1024) v_env.hrStorageBytes = (uint16_t)v;
        break;
    case CK_FPS:
        v = atoi(val);
        if (v > 0 && v <= 240) v_env.fpsTarget = (uint16_t)v;
        break;
    case CK_FRAME_THROTTLE:
        v = atoi(val);
        if (v > 0 && v <= 240) v_env.framethrottle_target = (uint16_t)v;
        break;
    case CK_USE_THROTTLE: v_env.UseFrameThrottle = truthy(val); break;
    case CK_BRIGHTNESS:   v_env.brightness = (uint8_t)clamp_i(atoi(val), 0, 100); break;
    case CK_DIM_W:
        v = atoi(val);
        if (v > 0 && v <= 1024) v_env.screen_dim_w = (uint16_t)v;
        break;
    case CK_DIM_H:
        v = atoi(val);
        if (v > 0 && v <= 1024) v_env.screen_dim_h = (uint16_t)v;
        break;
    case CK_GAMMA: v_env.screenGamma = (float)atof(val); break;
    case CK_HEADLESS: v_env.headless = truthy(val); break;
    case CK_DEBUG:    v_env.debugMode = truthy(val); break;
    case CK_SAFE:     v_env.safeMode = truthy(val); break;
    case CK_CPU_MHZ:
        v = atoi(val);
        if (v >= 40 && v <= 240) v_env.cpuMhzTarget = (uint16_t)v;
        break;
    case CK_CPU_SCALE: v_env.enableCpuScaling = truthy(val); break;
    case CK_POWER:
        if (!strcasecmp(val, "deep_sleep"))      s_ex.power_mode = OS_POWER_DEEP_SLEEP;
        else if (!strcasecmp(val, "stay_awake")) s_ex.power_mode = OS_POWER_STAY_AWAKE;
        else                                     s_ex.power_mode = OS_POWER_NORMAL;
        break;
    case CK_BOOT_ROLE:
        s_ex.boot_role_set = true;
        if (!strcasecmp(val, "tyrant"))      s_ex.boot_role = BOOT_ROLE_TYRANT;
        else if (!strcasecmp(val, "puppet")) s_ex.boot_role = BOOT_ROLE_PUPPET;
        else                                 s_ex.boot_role = BOOT_ROLE_SOLO;
        break;
    case CK_REMOTE: s_ex.is_remote_control = truthy(val); break;
    case CK_RC_PROTO:
        if (!strcasecmp(val, "rsdom"))         s_ex.rc_proto = OS_RC_PROTO_RSDOM;
        else if (!strcasecmp(val, "uart_raw")) s_ex.rc_proto = OS_RC_PROTO_UART_RAW;
        else                                   s_ex.rc_proto = OS_RC_PROTO_NONE;
        break;
    case CK_UART_ROLE:
        if (!strcasecmp(val, "server"))      s_ex.uart_link = OS_UART_SERVER;
        else if (!strcasecmp(val, "puppet")) s_ex.uart_link = OS_UART_PUPPET;
        else                                 s_ex.uart_link = OS_UART_CLIENT;
        break;
    default:
        ESP_LOGD(TAG, "unknown key '%s'", key);
        break;
    }
}

static int parse_text(const char* text)
{
    char line[192];
    const char* p = text;
    int applied = 0;
    if (!text) return 0;
    while (*p) {
        size_t n = 0;
        char* hash;
        char* eq;
        char* key;
        char* val;
        while (*p && *p != '\n' && *p != '\r' && n + 1 < sizeof(line))
            line[n++] = *p++;
        line[n] = 0;
        while (*p == '\n' || *p == '\r') ++p;
        trim(line);
        if (line[0] == 0 || line[0] == '#') continue;
        hash = strchr(line, '#');
        if (hash) {
            *hash = 0;
            trim(line);
            if (line[0] == 0) continue;
        }
        eq = strchr(line, '=');
        if (!eq) continue;
        *eq = 0;
        key = line;
        val = eq + 1;
        trim(key);
        trim(val);
        n = strlen(val);
        if (n >= 2 && ((val[0] == '"' && val[n - 1] == '"') ||
                       (val[0] == '\'' && val[n - 1] == '\''))) {
            val[n - 1] = 0;
            ++val;
        }
        if (key[0] == 0) continue;
        apply_key(key, val);
        ++applied;
    }
    ESP_LOGI(TAG, "applied %d key(s)", applied);
    return applied;
}

/* The file's bootRole is stored for the next boot only when this boot
   did not already pick a mode. A menu or /bootseq choice wins. */
static void settle_role(void)
{
    nvs_handle_t h;
    esp_err_t e;
    if (boot_role_was_chosen()) {
        if (s_ex.boot_role_set)
            ESP_LOGI(TAG, "bootRole in file ignored; mode was chosen this boot");
        s_ex.boot_role_set = false;
        return;
    }
    if (!s_ex.boot_role_set) return;
    if (nvs_open("rshell", NVS_READWRITE, &h) != ESP_OK) {
        ESP_LOGW(TAG, "NVS open failed (boot_role not stored)");
        return;
    }
    e = nvs_set_u8(h, "boot_role", (uint8_t)s_ex.boot_role);
    if (e == ESP_OK) e = nvs_commit(h);
    nvs_close(h);
    if (e == ESP_OK)
        ESP_LOGI(TAG, "NVS boot_role = %s", boot_role_name(s_ex.boot_role));
    else
        ESP_LOGW(TAG, "NVS write boot_role failed (%s)", esp_err_to_name(e));
}

bool os_conf_load(const char* sd_path)
{
    FILE* f;
    if (!sd_path) sd_path = "/sdcard/conf/os.conf";
    f = fopen(sd_path, "rb");
    if (f) {
        long sz;
        fseek(f, 0, SEEK_END);
        sz = ftell(f);
        fseek(f, 0, SEEK_SET);
        if (sz > 0 && sz < 16384) {
            char* buf = (char*)malloc((size_t)sz + 1);
            if (buf) {
                size_t n = fread(buf, 1, (size_t)sz, f);
                int ok;
                buf[n] = 0;
                fclose(f);
                ok = parse_text(buf);
                free(buf);
                if (ok) {
                    ESP_LOGI(TAG, "loaded from %s", sd_path);
                    settle_role();
                    return true;
                }
            } else {
                fclose(f);
            }
        } else {
            fclose(f);
        }
    }
    if (&_binary_os_conf_end[0] > &_binary_os_conf_start[0]) {
        size_t n = (size_t)(_binary_os_conf_end - _binary_os_conf_start);
        char* buf = (char*)malloc(n + 1);
        if (buf) {
            int ok;
            memcpy(buf, _binary_os_conf_start, n);
            buf[n] = 0;
            ok = parse_text(buf);
            free(buf);
            if (ok) {
                ESP_LOGI(TAG, "loaded embedded (%u bytes)", (unsigned)n);
                settle_role();
                return true;
            }
        }
    }
    ESP_LOGW(TAG, "no file (SD or embed) — using EnvConfig defaults");
    return false;
}

void os_conf_apply_power(void)
{
    esp_pm_config_t pm = {
        .max_freq_mhz = v_env.cpuMhzMax ? v_env.cpuMhzMax : 240,
        .min_freq_mhz = v_env.cpuMhzMin ? v_env.cpuMhzMin : 80,
        .light_sleep_enable = false
    };
    if (s_ex.power_mode == OS_POWER_DEEP_SLEEP) {
        ESP_LOGI(TAG, "powerMode=deep_sleep (idle policy owns sleep entry)");
    } else if (s_ex.power_mode == OS_POWER_STAY_AWAKE) {
        wake_request_stay(1);
        ESP_LOGI(TAG, "powerMode=stay_awake");
    } else {
        ESP_LOGI(TAG, "powerMode=normal");
    }
    if (v_env.cpuMhzTarget >= 40 && v_env.cpuMhzTarget <= 240)
        pm.max_freq_mhz = v_env.cpuMhzTarget;
    if (esp_pm_configure(&pm) != ESP_OK)
        ESP_LOGW(TAG, "esp_pm_configure failed");
}
