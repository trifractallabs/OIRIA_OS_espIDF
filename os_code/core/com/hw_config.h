#pragma once
/*
 * Hardware configurations. The device table has a default criticality.
 * A config overrides it. Rescue only needs a screen and an input.
 * Bench is bare and flags that. Shipping expects the full set.
 */
#include "device_table.h"

typedef enum {
    HW_CFG_RESCUE = 0,   /* serial-only. nothing critical. pretends screen */
    HW_CFG_DEFAULT,      /* bare bench. flag missing, keep going */
    HW_CFG_PRODUCT,      /* shipping watch. sensors and radios expected */
    HW_CFG_COUNT
} hw_config_t;

const char* hw_config_name(hw_config_t c);
/* Known names, or HW_CFG_COUNT when the string is not one of them. */
hw_config_t hw_config_from_name(const char* name);

/* Returns 1 and writes crit if the config names the device. 0 if not. */
int hw_config_crit(hw_config_t cfg, const char* device, device_criticality_t* out);

void hw_config_set(hw_config_t c);
hw_config_t hw_config_get(void);
