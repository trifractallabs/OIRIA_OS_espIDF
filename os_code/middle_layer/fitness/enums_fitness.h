#pragma once
/* Fitness session. This is a state machine, not a mode dispatch.
   IDLE is no session. ACTIVE counts time and steps. PAUSED freezes both.
   ERROR means the heart-rate session would not start. The next start
   leaves ERROR the same way it leaves IDLE.
   IDLE -> ACTIVE on start. ACTIVE -> PAUSED on pause. PAUSED -> ACTIVE
   on resume. ACTIVE or PAUSED -> IDLE on stop (totals kept) or discard
   (totals dropped). */

typedef enum {
    FIT_IDLE = 0,
    FIT_ACTIVE,
    FIT_PAUSED,
    FIT_ERROR,
    FIT_STATE_COUNT
} fitness_state_t;

typedef enum {
    FIT_WALK = 0,
    FIT_RUN,
    FIT_CYCLE,
    FIT_STRENGTH,
    FIT_OTHER,
    FIT_KIND_COUNT
} fitness_kind_t;
