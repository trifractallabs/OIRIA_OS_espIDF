#include "host_syms.h"
#include "oiria_abi.h"
#include "esp_elf.h"
#include "esp_log.h"
#include "os_code/core/com/device_table.h"
#include <errno.h>
#include <string.h>

/*
 * Host symbols an ELF app may call.
 * elf_loader resolves these by name at relocate.
 * oiria_attach is not in this table. It lives in the C++ loader.
 * oiria_attach_app is in the table. The definition is in the loader too.
 */
static const char* TAG = "hostsym";

void oiria_log(const char* msg) {
    ESP_LOGI("app", "%s", msg ? msg : "");
}

int oiria_hw_present(const char* name) {
    const device_entry_t* e = device_table_find(name);
    return e && (e->status == DEV_STATUS_PRESENT || e->status == DEV_STATUS_VIRTUAL);
}

static const struct esp_elfsym s_syms[] = {
#define OIRIA_SYM(name) ESP_ELFSYM_EXPORT(name),
#include "oiria_syms.inc"
#undef OIRIA_SYM
    ESP_ELFSYM_END
};

int host_syms_register(void) {
    int r = esp_elf_register_symbol(s_syms);
    if (r == -EEXIST) return 0;
    if (r != 0) ESP_LOGE(TAG, "symbol register %d", r);
    return r;
}

void* host_sym_find(const char* name) {
    if (!name) return NULL;
    for (int i = 0; s_syms[i].name; ++i)
        if (strcmp(s_syms[i].name, name) == 0) return (void*)s_syms[i].sym;
    return NULL;
}
