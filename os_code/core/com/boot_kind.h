#pragma once
/* Hibernate list and the wake switch. The reason is wake_reason_t.
   There is no second enum for the same fact. from_light is only
   "this return is not a reset." */
#include "boot_mode_select.h"
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

void boot_note_app(const char* name);
void boot_forget_app(const char* name);

/* NVS copy of the name list. Deep sleep already keeps the RTC copy.
   Call from boot_on_wake. A periodic wake must not write the list. */
void boot_names_load(void);

/* Replace the saved names. hibernate non-zero reopens them on the next
   normal deep boot. Zero keeps the names and does not reopen them. */
void boot_names_commit(const char* const* names, int n, int hibernate);

/* Flip the hibernate flag. Does not replace the names. */
void boot_names_set_flag(int hibernate);

/* Deep sleep that should reopen those apps on a normal wake.
   Does not sleep. The caller enters deep sleep after this. */
void boot_mark_hibernate(void);
void boot_clear_hibernate(void);

int boot_button_held(void);

/* Periodic deep samples and deep-sleeps. It does not return.
   Periodic light runs listeners only, unless the button is held.
   Any other deep or cold wake returns so the caller can enter dplbs.
   A light wake that is not periodic dispatches apps and returns.
   The return value is the wake_reason_t that was acted on. */
wake_reason_t boot_on_wake(int from_light);

/* 1 only after a non-periodic deep boot that was marked hibernate. */
int boot_wants_restore(void);
int boot_app_count(void);
const char* boot_app_name(int i);

#ifdef __cplusplus
}
#endif
