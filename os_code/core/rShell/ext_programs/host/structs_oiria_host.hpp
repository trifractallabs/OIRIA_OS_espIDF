#pragma once
/*
 * Limits for the ORP host library. One struct. The numbers are the
 * defaults, and the comment on each one is why.
 */
struct oiria_host_limits_t {
    /* Concurrent tasks that can be inside an app call: the app task,
       the compositor, and the input task, with room for a few more. */
    static constexpr int caller_tasks = 8;
    /* Draw and input can run while the app task is already current. */
    static constexpr int caller_depth = 4;
    /* One saved input event per package. A few packages can poll at once. */
    static constexpr int input_slots = 8;
    /* Open files for every package together. */
    static constexpr int files = 8;
    /* Canvas text shape. The window string is the long document. */
    static constexpr int text_bytes = 240;
    /* A blit larger than the panel's long side is refused. */
    static constexpr int bitmap_side = 320;
    /* ESP32-S3 GPIO numbers stop here. */
    static constexpr int gpio_max = 48;
    /* Smaller than this is not a window. */
    static constexpr int win_min = 16;
    /* Used only when the environment has no panel size yet. */
    static constexpr int panel_w = 240;
    static constexpr int panel_h = 280;
    /* set_layer takes a uint8. */
    static constexpr int layer_max = 255;
    /* A package pool is a PSRAM buffer. Four is enough for one app. */
    static constexpr int pools = 4;
    /* Saved on hibernate. Larger than this stays out of the package path. */
    static constexpr int pool_bytes = 4096;
    /* One pipe write. Matches the pool atomic limit. */
    static constexpr int pipe_bytes = 512;
    /* One unread pipe chunk per package, replaced by the next write. */
    static constexpr int stream_slots = 8;
    /* fb_ngon is a regular polygon. More sides than this is not stored. */
    static constexpr int ngon_max = 16;
};
