#pragma once
/* Compile-time component versions. A package names major.minor.
   A different major refuses the load. A required minor newer than
   this table refuses. An older or equal minor runs. A deprecated
   row logs a warning and still runs. There is no second version enum. */
#include "esp_err.h"
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t comp_require(const char* name, uint16_t major, uint16_t minor);

#ifdef __cplusplus
}
#endif
