#pragma once
/*
 * IST8310 magnetometer. I2C 0x0E. Whoami register 0x00 == 0x10.
 * Why: BOM compass. Heading for a watch and for a tool that needs orientation.
 * How: state machine. Probe checks whoami. Read returns x/y/z when ready.
 * Connection: hrs_ist8310.h. Absent is degraded.
 * Probe keeps the device. Read returns x/y/z when the whoami matched.
 */
#include "esp_err.h"
#include "dev_sm.h"
esp_err_t ist8310_probe(void* ctx);
esp_err_t ist8310_read(int16_t* x, int16_t* y, int16_t* z);
dev_sm_t  ist8310_state(void);
