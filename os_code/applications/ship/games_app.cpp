#include "app_win.hpp"
#include <cstdio>
#include <cstring>

/* Three games. Each one is a label the tick rewrites.
   The old ones kept a shared stats file and a canvas of their own.
   A score on the screen is enough, and the window owns the tree. */

class PongApp : public AppBase {
public:
    explicit PongApp(const ApplicationConfig& cfg) : AppBase(cfg) {}
    void on_start() override;
    void on_stop() override;
    void tick_app(uint32_t) override;
    void receive_event_input(const void* event) override;
private:
    std::shared_ptr<Window> win;
    ui_widget_t* body = nullptr;
    char text[64];
    int py = 8;
    int bx = 4, by = 4, vx = 1, vy = 1;
    int score = 0;
    void show();
};

void PongApp::show()
{
    snprintf(text, sizeof text, "score %d\nball %d,%d\npaddle %d", score, bx, by, py);
    if (body) body->text = text;
    if (win) win->dirty = true;
}

void PongApp::on_start()
{
    ui_widget_t* box;
    win = ship_open(this, "pong", 2);
    box = ui_w_box(nullptr, win->Currentcfg.win_width, win->Currentcfg.win_height);
    body = ui_w_label(box, text);
    ship_label(body, 16, 40, 200, 80);
    if (body) body->font = UI_FONT_16;
    win->root = box;
    show();
}
void PongApp::on_stop() { body = nullptr; ship_close(win); }

void PongApp::tick_app(uint32_t)
{
    bx += vx;
    by += vy;
    if (by < 0 || by > 15) vy = -vy;
    if (bx > 15) vx = -vx;
    if (bx < 1) {
        if (by >= py && by <= py + 3) {
            vx = 1;
            score++;
        } else {
            score = 0;
            bx = 8;
        }
    }
    show();
}

void PongApp::receive_event_input(const void* event)
{
    const InputEvent* ev = static_cast<const InputEvent*>(event);
    if (!ev || ev->action != KeyAction::Tap) return;
    if (ev->key == KEY_UP && py > 0) py--;
    else if (ev->key == KEY_DOWN && py < 13) py++;
    else return;
    show();
}

class SnakeApp : public AppBase {
public:
    explicit SnakeApp(const ApplicationConfig& cfg) : AppBase(cfg) {}
    void on_start() override;
    void on_stop() override;
    void tick_app(uint32_t dt) override;
    void receive_event_input(const void* event) override;
private:
    std::shared_ptr<Window> win;
    ui_widget_t* body = nullptr;
    char text[96];
    int bx[32], by[32], len = 3, dx = 1, dy = 0;
    int fx = 4, fy = 4, alive = 1, acc = 0;
    void place();
    void show();
};

void SnakeApp::place()
{
    fx = (fx * 3 + 1) % 8;
    fy = (fy * 5 + 2) % 8;
}

void SnakeApp::show()
{
    snprintf(text, sizeof text, "%s  %d\nhead %d,%d",
             alive ? "snake" : "dead", len, bx[0], by[0]);
    if (body) body->text = text;
    if (win) win->dirty = true;
}

void SnakeApp::on_start()
{
    ui_widget_t* box;
    bx[0] = 2; by[0] = 2; bx[1] = 1; by[1] = 2; bx[2] = 0; by[2] = 2;
    win = ship_open(this, "snake", 2);
    box = ui_w_box(nullptr, win->Currentcfg.win_width, win->Currentcfg.win_height);
    body = ui_w_label(box, text);
    ship_label(body, 16, 48, 200, 40);
    if (body) body->font = UI_FONT_16;
    win->root = box;
    show();
}
void SnakeApp::on_stop() { body = nullptr; ship_close(win); }

void SnakeApp::tick_app(uint32_t dt)
{
    int nx, ny, i;
    if (!alive) return;
    acc += (int)dt;
    if (acc < 300) return;
    acc = 0;
    nx = bx[0] + dx;
    ny = by[0] + dy;
    if (nx < 0 || ny < 0 || nx > 7 || ny > 7) { alive = 0; show(); return; }
    for (i = 0; i < len; i++) {
        if (bx[i] == nx && by[i] == ny) { alive = 0; show(); return; }
    }
    for (i = len; i > 0; i--) {
        if (i < 32) { bx[i] = bx[i - 1]; by[i] = by[i - 1]; }
    }
    bx[0] = nx;
    by[0] = ny;
    if (nx == fx && ny == fy && len < 31) {
        len++;
        place();
    }
    show();
}

void SnakeApp::receive_event_input(const void* event)
{
    const InputEvent* ev = static_cast<const InputEvent*>(event);
    if (!ev || ev->action != KeyAction::Tap) return;
    if (!alive && ev->key == KEY_ENTER) {
        len = 3; dx = 1; dy = 0; alive = 1;
        bx[0] = 2; by[0] = 2;
        show();
        return;
    }
    if (ev->key == KEY_UP && dy == 0) { dx = 0; dy = -1; }
    else if (ev->key == KEY_DOWN && dy == 0) { dx = 0; dy = 1; }
    else if (ev->key == KEY_LEFT && dx == 0) { dx = -1; dy = 0; }
    else if (ev->key == KEY_RIGHT && dx == 0) { dx = 1; dy = 0; }
}

class G2048App : public AppBase {
public:
    explicit G2048App(const ApplicationConfig& cfg) : AppBase(cfg) {}
    void on_start() override;
    void on_stop() override;
    void tick_app(uint32_t) override {}
    void receive_event_input(const void* event) override;
private:
    std::shared_ptr<Window> win;
    ui_widget_t* body = nullptr;
    int g[4][4];
    char text[120];
    void spawn();
    int slide(int d);
    void show();
};

void G2048App::spawn()
{
    int i, n = 0, pick;
    for (i = 0; i < 16; i++) if (!g[i / 4][i % 4]) n++;
    if (!n) return;
    pick = n > 1 ? 1 : 0;
    for (i = 0; i < 16; i++) {
        if (g[i / 4][i % 4]) continue;
        if (pick == 0) { g[i / 4][i % 4] = 2; return; }
        pick--;
    }
}

int G2048App::slide(int d)
{
    int moved = 0, x, y, k;
    int line[4];
    for (y = 0; y < 4; y++) {
        for (x = 0; x < 4; x++) {
            int sx = d == 0 ? x : d == 1 ? 3 - x : d == 2 ? y : y;
            int sy = d == 0 ? y : d == 1 ? y : d == 2 ? x : 3 - x;
            line[x] = g[sy][sx];
        }
        k = 0;
        for (x = 0; x < 4; x++) if (line[x]) line[k++] = line[x];
        for (x = k; x < 4; x++) line[x] = 0;
        for (x = 0; x < 3; x++) {
            if (line[x] && line[x] == line[x + 1]) {
                line[x] *= 2;
                line[x + 1] = 0;
            }
        }
        k = 0;
        for (x = 0; x < 4; x++) if (line[x]) line[k++] = line[x];
        for (x = k; x < 4; x++) line[x] = 0;
        for (x = 0; x < 4; x++) {
            int sx = d == 0 ? x : d == 1 ? 3 - x : d == 2 ? y : y;
            int sy = d == 0 ? y : d == 1 ? y : d == 2 ? x : 3 - x;
            if (g[sy][sx] != line[x]) moved = 1;
            g[sy][sx] = line[x];
        }
    }
    return moved;
}

void G2048App::show()
{
    int y, x, n = 0;
    text[0] = 0;
    for (y = 0; y < 4; y++) {
        for (x = 0; x < 4; x++)
            n += snprintf(text + n, sizeof text - (size_t)n, "%4d", g[y][x]);
        if (n < (int)sizeof text - 1) text[n++] = '\n';
    }
    text[n] = 0;
    if (body) body->text = text;
    if (win) win->dirty = true;
}

void G2048App::on_start()
{
    ui_widget_t* box;
    memset(g, 0, sizeof g);
    spawn();
    spawn();
    win = ship_open(this, "2048", 2);
    box = ui_w_box(nullptr, win->Currentcfg.win_width, win->Currentcfg.win_height);
    body = ui_w_label(box, text);
    ship_label(body, 8, 40, 220, 80);
    win->root = box;
    show();
}
void G2048App::on_stop() { body = nullptr; ship_close(win); }

void G2048App::receive_event_input(const void* event)
{
    const InputEvent* ev = static_cast<const InputEvent*>(event);
    int d = -1;
    if (!ev || ev->action != KeyAction::Tap) return;
    if (ev->key == KEY_LEFT) d = 0;
    else if (ev->key == KEY_RIGHT) d = 1;
    else if (ev->key == KEY_UP) d = 2;
    else if (ev->key == KEY_DOWN) d = 3;
    if (d < 0) return;
    if (slide(d)) spawn();
    show();
}

static void reg(const char* name, const char* title, const char* what,
                const AppManifest::EntryPoint& make)
{
    AppManifest m;
    m.name = name;
    m.display_name = title;
    m.description = what;
    m.capabilities = static_cast<uint32_t>(AppCapability::NEEDS_WINDOW) |
                     static_cast<uint32_t>(AppCapability::TAKES_INPUT);
    m.stack_size_bytes = 8192;
    m.priority = 4;
    m.tick_rate_hz = 8;
    m.create = make;
    appManager::instance().register_app(m);
}

void register_pong()
{
    reg("Pong", "Pong", "One paddle", [](const ApplicationConfig& cfg) {
        return std::static_pointer_cast<AppBase>(std::make_shared<PongApp>(cfg));
    });
}
void register_snake()
{
    reg("Snake", "Snake", "Eight by eight", [](const ApplicationConfig& cfg) {
        return std::static_pointer_cast<AppBase>(std::make_shared<SnakeApp>(cfg));
    });
}
void register_2048()
{
    reg("2048", "2048", "Slide the tiles", [](const ApplicationConfig& cfg) {
        return std::static_pointer_cast<AppBase>(std::make_shared<G2048App>(cfg));
    });
}
