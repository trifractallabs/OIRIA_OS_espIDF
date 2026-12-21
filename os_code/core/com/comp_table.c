#include "comp_table.h"
#include "esp_log.h"
#include <string.h>

static const char* TAG = "comp";

/* Why these numbers: 1.0 is the ABI the loader checks against today.
   Bump minor when a call is added. Bump major when an old call is removed. */
typedef struct {
    const char* name;
    uint16_t major;
    uint16_t minor;
    int deprecated;
} comp_entry_t;

static const comp_entry_t k_comp[] = {
    { "window_env", 1, 0, 0 },
    { "fb",         1, 0, 0 },
    { "fs",         1, 0, 0 },
    { "wake",       1, 0, 0 },
    { "yap",        1, 0, 0 },
};

_Static_assert(sizeof(k_comp) / sizeof(k_comp[0]) == 5, "component table");

esp_err_t comp_require(const char* name, uint16_t major, uint16_t minor)
{
    const comp_entry_t* e = NULL;
    if (!name || !name[0]) return ESP_ERR_INVALID_ARG;
    for (size_t i = 0; i < sizeof(k_comp) / sizeof(k_comp[0]); ++i) {
        if (strcmp(k_comp[i].name, name) == 0) { e = &k_comp[i]; break; }
    }
    if (!e) {
        ESP_LOGE(TAG, "no component '%s'", name);
        return ESP_ERR_NOT_FOUND;
    }
    if (e->major != major) {
        ESP_LOGE(TAG, "%s wants %u.%u, firmware is %u.%u",
                 name, major, minor, e->major, e->minor);
        return ESP_ERR_NOT_SUPPORTED;
    }
    if (minor > e->minor) {
        ESP_LOGE(TAG, "%s wants minor %u, firmware has %u", name, minor, e->minor);
        return ESP_ERR_INVALID_VERSION;
    }
    if (e->deprecated)
        ESP_LOGW(TAG, "%s %u.%u is deprecated", name, e->major, e->minor);
    return ESP_OK;
}
