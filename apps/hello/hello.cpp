#include "oiria_abi.h"

/* C++ subset. No exceptions, no RTTI, no new, no libstdc++.
   The entry is extern "C" so the loader still finds the name entry.
   A global constructor runs before entry. Do not call oiria_* from one. */

namespace hello {

struct Line {
    const char* text;
    int drawn;

    explicit Line(const char* t) : text(t), drawn(0) {}
    ~Line() {}

    void draw()
    {
        oiria_win_text(text);
        drawn = 1;
    }
};

template <typename T>
T keep(T v) { return v; }

}  // namespace hello

static void on_start(void)
{
    hello::Line line(hello::keep<const char*>("hello"));
    oiria_win_open(0, 0);
    line.draw();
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

extern "C" int entry(int argc, char** argv)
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
