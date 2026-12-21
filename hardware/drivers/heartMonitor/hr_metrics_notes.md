December 21, 2026, 15:15 CST
-overall goal: the 16MB build treats the HR storage cap shift as an error
-what specific changes you performed in this update: cap_from_env doubles with `p2 <= (n >> 1)` instead of testing `(p2 << 1)` as a boolean
-why: GCC 14 with -Werror=int-in-bool-context stops the build on `(p2 << 1) &&`. The compare still stops at the largest power of two that fits in hrStorageBytes.
