#pragma once
/* Exercise session. No screen.
   Steps come from the motion service. Heart rate and SpO2 come from the
   live heart-rate session, which this module starts and stops.
   VO2 is an estimate from heart rate, not a lab measurement. The optical
   sensor supplies the rate. Without a resting rate and a max rate (given,
   or from age), the VO2 fields stay zero. */
#include "structs_fitness.h"
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t fitness_init(void);
esp_err_t fitness_set_cfg(const fitness_cfg_t* cfg);
void fitness_get_cfg(fitness_cfg_t* out);

fitness_state_t fitness_state(void);
const char* fitness_state_name(fitness_state_t s);
const char* fitness_kind_name(fitness_kind_t k);

esp_err_t fitness_start(fitness_kind_t kind);
esp_err_t fitness_pause(void);
esp_err_t fitness_resume(void);
esp_err_t fitness_stop(void);
esp_err_t fitness_discard(void);

void fitness_get(fitness_snap_t* out);

#ifdef __cplusplus
}
#endif
