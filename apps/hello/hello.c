#include "oiria_abi.h"

/* Needs NEEDS_WINDOW. on_input runs only if the package also sets TAKES_INPUT. */

static void on_start(void)
{
    oiria_win_open(0, 0);
    oiria_win_text("hello");
}

static void on_tick(uint32_t dt_ms)
{
    (void)dt_ms;
}

static void on_input(uint16_t key, uint8_t action, uint8_t source, int32_t delta)
{
    (void)key;
    (void)action;
    (void)source;
    (void)delta;
}

int entry(int argc, char **argv)
{
    static const oiria_app_ops ops = {
        on_start,
        0,
        on_tick,
        on_input,
        0
    };
    (void)argc;
    (void)argv;
    return oiria_attach_app(&ops);
}
