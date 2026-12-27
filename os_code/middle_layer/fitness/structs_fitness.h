#pragma once
#include "enums_fitness.h"
#include <stdint.h>

/* Defaults live in fitness.c. A zero age, rest rate, or max rate means
   "not given": the max rate falls back to Tanaka, the rest rate to the
   heart-rate profile, and VO2 stays invalid if either is still missing. */
typedef struct {
    uint8_t age_years;
    uint8_t hr_rest;
    uint8_t hr_max;
    uint16_t min_profile_n;   /* profile beats before its mean can be a rest rate */
    uint8_t hr_rest_lo;       /* a rest rate below this is rejected */
    uint8_t hr_rest_hi;
    uint8_t hr_max_lo;
    uint8_t hr_max_hi;
    uint8_t age_lo;           /* Tanaka is for this age span */
    uint8_t age_hi;
    uint8_t tanaka_intercept; /* 208, Tanaka 2001 */
    uint8_t tanaka_slope_x10; /* 7 means 0.7 bpm per year */
    uint8_t vo2_factor_x10;   /* 153 means 15.3, Uth 2004: 15.3 * HRmax/HRrest */
    uint8_t met_x10;          /* 35 means 3.5 ml/kg/min, one MET at rest */
} fitness_cfg_t;

typedef struct {
    fitness_state_t state;
    fitness_kind_t kind;
    uint32_t elapsed_ms;
    uint32_t steps;
    uint8_t hr_min;
    uint8_t hr_max_seen;
    uint8_t hr_avg;
    uint8_t hr_last;
    uint8_t spo2_last;
    uint8_t vo2_ml_kg_min;     /* current estimate. 0 when vo2_valid is 0 */
    uint8_t vo2max_ml_kg_min;  /* person estimate. 0 when vo2max_valid is 0 */
    int vo2_valid;             /* needs a sensor heart rate this session */
    int vo2max_valid;          /* needs age or a given max, and a rest rate */
} fitness_snap_t;
