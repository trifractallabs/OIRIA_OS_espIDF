#include "remote_cmds.h"
#include "hardware/drivers/sd_card/fs/fs_manager.h"
#include "app_loader.h"
#include "boot_mode_select.h"
#include "ble_link.h"
#include "fs_sync.h"
#include "driver/uart.h"
#include "esp_log.h"
extern int sensor_tests_run(void);
#include <string.h>
#include <strings.h>
#include <stdio.h>


static const char *TAG = "remote";

static void reply(const char *s)
{
    if (!s) return;
#if defined(CONFIG_ESP_CONSOLE_UART_NUM)
    uart_write_bytes((uart_port_t)CONFIG_ESP_CONSOLE_UART_NUM, s, strlen(s));
#endif
    ble_link_notify(s, strlen(s));
}

// Runtime commands the phone link sends.
// /bootseq ... is handled by the early path; we forward it.
// /sensor accel|temp|hr|spo2 returns a one-line reading or "na".
bool remote_handle_line(const char *line)
{
    if (!line || line[0] != '/') return false;
    if (fs_sync_active() && strncasecmp(line, "/fs push", 8) != 0)
        fs_sync_abort();

    if (strncasecmp(line, "/sensortest", 11) == 0) {
        char b[32];
        snprintf(b, sizeof(b), "sensor tests: %d failed\r\n", sensor_tests_run());
        reply(b);
    } else if (strncasecmp(line, "/bootseq", 8) == 0) {
        boot_role_t r = BOOT_ROLE_SOLO;
        boot_serial_handle_line(line, &r);
        return true;
    }

    if (strncasecmp(line, "/sensor", 7) == 0) {
        const char *p = line + 7;
        while (*p == ' ') p++;

        // Drivers are not globally linked yet. Reply with the
        // shape the phone expects so the path is real.
        if (strncasecmp(p, "accel", 5) == 0) {
            reply("sensor accel x=na y=na z=na\r\n");
        } else if (strncasecmp(p, "temp", 4) == 0) {
            reply("sensor temp c=na\r\n");
        } else if (strncasecmp(p, "hr", 2) == 0) {
            reply("sensor hr bpm=na\r\n");
        } else if (strncasecmp(p, "spo2", 4) == 0) {
            reply("sensor spo2 pct=na\r\n");
        } else {
            reply("err: /sensor accel|temp|hr|spo2\r\n");
        }
        return true;
    }


    if (strncasecmp(line, "/fs", 3) == 0) {
        char buf[1024];
        fs_command(line, buf, sizeof(buf));
        reply(buf);
        return true;
    }

    if (strncasecmp(line, "/app", 4) == 0) {
        char buf[1024];
        app_command(line, buf, sizeof(buf));
        reply(buf);
        return true;
    }

    return false;
}
