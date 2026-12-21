#pragma once
/* Deep sleep only. Light sleep leaves the apps in RAM and must not call this.
   hibernate non-zero: names are written back after the apps close, so the
   next normal wake reopens them. */
#ifdef __cplusplus
extern "C" {
#endif

void apps_commit_deep(int hibernate);

#ifdef __cplusplus
}
#endif
