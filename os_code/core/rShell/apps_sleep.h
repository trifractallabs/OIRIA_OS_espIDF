#pragma once
/* Deep sleep only. Light sleep leaves the apps in RAM and must not call this.
   hibernate non-zero: names are written back after the apps close, so the
   next normal wake reopens them. */
#ifdef __cplusplus
extern "C" {
#endif

void apps_commit_deep(int hibernate);

/* Light sleep. pause non-zero pauses packages that set SLEEPABLE.
   Zero resumes them. Deep sleep does not use this. */
void apps_pause_sleepable(int pause);

#ifdef __cplusplus
}
#endif
