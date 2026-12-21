/*
 * device_table.h — boot-time device and driver registry
 *
 * Compile-time: what drivers exist and what hardware they talk to.
 * Runtime: what was actually found, status, criticality, rescue path.
 *
 * Critical failure drops into debug/rescue mode. Non-critical is logged
 * and the boot continues.
 *
 * Virtual devices (phone over USB/BT/WiFi, second chip over UART) are
 * registered the same way once their link is up.
 */
#pragma once
#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"
#include "check_stage.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    DEV_CLASS_NONE = 0,
    DEV_CLASS_DISPLAY,      /* panel, backlight */
    DEV_CLASS_INPUT,        /* encoder, button, touch */
    DEV_CLASS_SENSOR,       /* accel, hr, mag, rtc */
    DEV_CLASS_STORAGE,      /* sd, internal flash fs */
    DEV_CLASS_WIRELESS,     /* bt, wifi, lora */
    DEV_CLASS_USB,          /* serial, hid, msc */
    DEV_CLASS_VIRTUAL,      /* phone, second chip, companion */
    DEV_CLASS_POWER,        /* pmic, fuel gauge */
    DEV_CLASS_OTHER
} device_class_t;

typedef enum {
    DEV_CRIT_OPTIONAL = 0,  /* missing is fine */
    DEV_CRIT_DEGRADED,      /* boot continues, feature missing */
    DEV_CRIT_CRITICAL       /* failure → debug/rescue mode */
} device_criticality_t;

typedef enum {
    DEV_STATUS_UNKNOWN = 0,
    DEV_STATUS_PROBE,       /* driver loaded, not yet probed */
    DEV_STATUS_PRESENT,     /* found and ready */
    DEV_STATUS_ABSENT,      /* probed, not there */
    DEV_STATUS_ERROR,       /* found but failed init */
    DEV_STATUS_VIRTUAL      /* link up, not local hardware */
} device_status_t;

/* Compile-time driver entry. One per known driver. */
typedef struct {
    const char*           name;          /* "bma400", "st7789", "cst816" */
    device_class_t        class_;
    device_criticality_t  criticality;
    const char*           does;          /* short: "accel, shake wake" */
    /* Probe function. Returns ESP_OK if present and inited.
       NULL means "register only, no auto-probe". */
    esp_err_t (*probe)(void* ctx);
    void*                 probe_ctx;
} driver_reg_t;

/* Runtime device entry. Filled at boot and after links come up. */
typedef struct {
    const char*           name;
    device_class_t        class_;
    device_criticality_t  criticality;
    device_status_t       status;
    const char*           detail;        /* "addr 0x14", "USB 303A:1001", "BT linked" */
    uint32_t              flags;         /* driver-specific */
} device_entry_t;

#define DEV_TABLE_MAX 32

/* Compile-time list. Points at the generated hardware_auto_regtable. */
extern const driver_reg_t* g_driver_registry;
extern const int           g_hw_auto_registry_count;

/* Runtime table. */
extern device_entry_t     g_device_table[DEV_TABLE_MAX];
extern int                g_device_table_count;

/* Call after NVS, before apps. Probes every driver with a probe fn.
   On critical failure, sets *rescue_needed and does not abort. */
esp_err_t device_table_boot(bool* rescue_needed);

/* Run the probes again. Used after the panel init, which cannot
   have succeeded at the first boot probe. */
void device_table_reprobe(void);

/* Register a device found later (phone, second chip, hotplug). */
int device_table_add(const char* name, device_class_t class_,
                     device_criticality_t crit, device_status_t status,
                     const char* detail);

/* Query. Returns entry or NULL. */
const device_entry_t* device_table_find(const char* name);
int                   device_table_count_class(device_class_t class_);
bool                  device_table_any_critical_failed(void);

/* Debug/rescue: log the table and which criticals failed. */
void device_table_dump(void);


/* App request. An app says "I need this device at this level."
   The registry looks it up in the runtime table and answers.
   States are the answer. No second list of devices. */
typedef struct {
    const char*          name;
    device_criticality_t need;
    check_stage_t        stage;
    check_result_t       result;
    const device_entry_t* found;
} dev_request_t;

/* One request. Stage goes INIT, SEARCH, DONE. Result is separate. */
void device_table_check(dev_request_t* req);

/* A list. Fills degraded[] and critical[] with the names that landed there.
   Returns how many are MISSING or UNKNOWN. */
int device_table_check_all(dev_request_t* reqs, int n,
                           const char** degraded, int* n_degraded,
                           const char** critical, int* n_critical,
                           int max_out);

/* Full table. Walks every runtime entry. Same two lists. */
int device_table_check_full(const char** degraded, int* n_degraded,
                            const char** critical, int* n_critical,
                            int max_out);

#ifdef __cplusplus
}
#endif
