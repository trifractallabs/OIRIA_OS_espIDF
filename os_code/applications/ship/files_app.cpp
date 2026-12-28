#include "app_win.hpp"
#include <dirent.h>
#include <cstdio>
#include <cstring>

/* Directory list. Enter opens a directory or the start of a text file.
   The old viewer had a dial editor on top of the list. This one does not. */

class FilesApp : public AppBase {
public:
    explicit FilesApp(const ApplicationConfig& cfg) : AppBase(cfg) {}
    void on_start() override;
    void on_stop() override;
    void tick_app(uint32_t) override {}
    void receive_event_input(const void* event) override;

private:
    std::shared_ptr<Window> win;
    ui_widget_t* body = nullptr;
    char path[96];
    char text[240];
    char names[8][32];
    int n = 0;
    int sel = 0;
    int viewing = 0;

    void list_dir();
    void show();
    void open_sel();
};

void FilesApp::list_dir()
{
    DIR* d = opendir(path);
    struct dirent* e;
    n = 0;
    sel = 0;
    viewing = 0;
    if (!d) {
        n = 0;
        snprintf(text, sizeof text, "cannot open %s", path);
        if (body) body->text = text;
        if (win) win->dirty = true;
        return;
    }
    while ((e = readdir(d)) != nullptr && n < 8) {
        if (e->d_name[0] == '.') continue;
        snprintf(names[n], sizeof names[n], "%s", e->d_name);
        n++;
    }
    closedir(d);
    show();
}

void FilesApp::show()
{
    int i;
    size_t used = 0;
    text[0] = 0;
    if (viewing) {
        if (body) body->text = text;
        if (win) win->dirty = true;
        return;
    }
    used += (size_t)snprintf(text + used, sizeof text - used, "%s\n", path);
    for (i = 0; i < n && used < sizeof text - 1; i++) {
        used += (size_t)snprintf(text + used, sizeof text - used, "%c %s\n",
                                 i == sel ? '>' : ' ', names[i]);
    }
    if (n == 0) snprintf(text + used, sizeof text - used, "(empty)");
    if (body) body->text = text;
    if (win) win->dirty = true;
}

void FilesApp::open_sel()
{
    char next[96];
    FILE* f;
    size_t got;
    if (sel < 0 || sel >= n) return;
    snprintf(next, sizeof next, "%s/%s", path, names[sel]);
    f = fopen(next, "r");
    if (!f) {
        snprintf(path, sizeof path, "%s", next);
        list_dir();
        return;
    }
    got = fread(text, 1, sizeof text - 1, f);
    text[got] = 0;
    fclose(f);
    viewing = 1;
    show();
}

void FilesApp::on_start()
{
    ui_widget_t* box;
    snprintf(path, sizeof path, "/sdcard");
    win = ship_open(this, "files", 2);
    box = ui_w_box(nullptr, win->Currentcfg.win_width, win->Currentcfg.win_height);
    body = ui_w_label(box, text);
    ship_label(body, 8, 16, 220, 200);
    win->root = box;
    list_dir();
}

void FilesApp::on_stop()
{
    body = nullptr;
    ship_close(win);
}

void FilesApp::receive_event_input(const void* event)
{
    const InputEvent* ev = static_cast<const InputEvent*>(event);
    char* slash;
    if (!ev || ev->action != KeyAction::Tap) return;
    if (viewing) {
        if (ev->key == KEY_BACK) {
            viewing = 0;
            show();
        }
        return;
    }
    if (ev->key == KEY_DOWN && n) sel = (sel + 1) % n;
    else if (ev->key == KEY_UP && n) sel = (sel + n - 1) % n;
    else if (ev->key == KEY_ENTER) open_sel();
    else if (ev->key == KEY_BACK) {
        slash = strrchr(path, '/');
        if (slash && slash != path) {
            *slash = 0;
            list_dir();
        }
        return;
    } else {
        return;
    }
    show();
}

void register_files()
{
    AppManifest m;
    m.name = "FilesApp";
    m.display_name = "Files";
    m.description = "List the card and read a text file";
    m.capabilities = static_cast<uint32_t>(AppCapability::NEEDS_WINDOW) |
                     static_cast<uint32_t>(AppCapability::TAKES_INPUT) |
                     static_cast<uint32_t>(AppCapability::USES_SD_CARD);
    m.stack_size_bytes = 8192;
    m.priority = 4;
    m.tick_rate_hz = 2;
    m.create = [](const ApplicationConfig& cfg) {
        return std::make_shared<FilesApp>(cfg);
    };
    appManager::instance().register_app(m);
}
