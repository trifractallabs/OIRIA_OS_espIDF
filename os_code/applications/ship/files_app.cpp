#include "app_win.hpp"
#include <dirent.h>
#include <sys/stat.h>
#include <cstdio>
#include <cstring>

/* Two text columns, the way Strata keeps a path in view.
   The left column is the directory. The right column is the
   selection: the next folder, or the start of a text file.
   Right enters a folder. Left climbs. A file scrolls in place. */

static const int k_cap = 40;
static const int k_rows = 12;
static const int k_name = 20;

class FilesApp : public AppBase {
public:
    explicit FilesApp(const ApplicationConfig& cfg) : AppBase(cfg) {}
    void on_start() override;
    void on_stop() override;
    void tick_app(uint32_t) override {}
    void receive_event_input(const void* event) override;

private:
    std::shared_ptr<Window> win;
    ui_widget_t* title = nullptr;
    ui_widget_t* left = nullptr;
    ui_widget_t* right = nullptr;
    ui_widget_t* left_lab[k_rows] = {};
    ui_widget_t* right_lab[k_rows] = {};
    char path[160];
    char title_txt[k_name];
    char names[k_cap][k_name];
    char left_row[k_rows][k_name];
    char right_row[k_rows][k_name];
    uint8_t isdir[k_cap];
    int n = 0;
    int sel = 0;
    int top = 0;
    int file_off = 0;
    int in_file = 0;

    void load(const char* dir);
    void show();
    void fill_file();
    void fill_dir_preview(const char* full);
    void enter_sel();
    void climb();
    int join_sel(char* out, int cap);
};

static void clip_name(char* dst, int cap, const char* src, int as_dir)
{
    int i = 0;
    int s = 0;
    if (as_dir && cap > 1) dst[i++] = '/';
    while (src[s] && i < cap - 1) dst[i++] = src[s++];
    dst[i] = 0;
}

void FilesApp::load(const char* dir)
{
    DIR* d;
    struct dirent* e;
    int i, j;
    snprintf(path, sizeof path, "%s", dir);
    n = 0;
    sel = 0;
    top = 0;
    file_off = 0;
    in_file = 0;
    d = opendir(path);
    if (!d) {
        show();
        return;
    }
    while ((e = readdir(d)) != nullptr && n < k_cap) {
        char full[192];
        struct stat st;
        if (e->d_name[0] == '.') continue;
        snprintf(names[n], sizeof names[n], "%s", e->d_name);
        snprintf(full, sizeof full, "%s/%s", path, e->d_name);
        isdir[n] = (stat(full, &st) == 0 && S_ISDIR(st.st_mode)) ? 1 : 0;
        n++;
    }
    closedir(d);
    for (i = 0; i < n; i++) {
        for (j = i + 1; j < n; j++) {
            int swap = isdir[j] > isdir[i];
            if (isdir[j] == isdir[i] && strcmp(names[j], names[i]) < 0) swap = 1;
            if (!swap) continue;
            char tmp[k_name];
            uint8_t bit = isdir[i];
            memcpy(tmp, names[i], k_name);
            memcpy(names[i], names[j], k_name);
            memcpy(names[j], tmp, k_name);
            isdir[i] = isdir[j];
            isdir[j] = bit;
        }
    }
    show();
}

int FilesApp::join_sel(char* out, int cap)
{
    if (sel < 0 || sel >= n) return 0;
    snprintf(out, (size_t)cap, "%s/%s", path, names[sel]);
    return 1;
}

void FilesApp::fill_dir_preview(const char* full)
{
    DIR* d = opendir(full);
    struct dirent* e;
    int i = 0;
    if (!d) {
        snprintf(right_row[0], k_name, "(closed)");
        for (i = 1; i < k_rows; i++) right_row[i][0] = 0;
        return;
    }
    while ((e = readdir(d)) != nullptr && i < k_rows) {
        struct stat st;
        char child[192];
        int dirbit;
        if (e->d_name[0] == '.') continue;
        snprintf(child, sizeof child, "%s/%s", full, e->d_name);
        dirbit = (stat(child, &st) == 0 && S_ISDIR(st.st_mode));
        clip_name(right_row[i], k_name, e->d_name, dirbit);
        i++;
    }
    closedir(d);
    if (i == 0) snprintf(right_row[i++], k_name, "(empty)");
    for (; i < k_rows; i++) right_row[i][0] = 0;
}

void FilesApp::fill_file()
{
    char full[192];
    FILE* f;
    int skip = file_off;
    int row = 0;
    int col = 0;
    int c;
    int saw_bin = 0;
    if (!join_sel(full, (int)sizeof full)) return;
    f = fopen(full, "r");
    if (!f) {
        snprintf(right_row[0], k_name, "cannot read");
        for (row = 1; row < k_rows; row++) right_row[row][0] = 0;
        return;
    }
    while (skip > 0 && (c = fgetc(f)) != EOF) {
        if (c == '\n') skip--;
    }
    while (row < k_rows && (c = fgetc(f)) != EOF) {
        if (c == '\n') {
            right_row[row][col] = 0;
            row++;
            col = 0;
            continue;
        }
        if (c == '\r' || c == '\t') c = ' ';
        if (c < 32 || c > 126) {
            saw_bin = 1;
            break;
        }
        if (col < k_name - 1) right_row[row][col++] = (char)c;
    }
    if (col && row < k_rows) right_row[row++][col] = 0;
    fclose(f);
    if (saw_bin && row == 0) snprintf(right_row[row++], k_name, "(binary)");
    for (; row < k_rows; row++) right_row[row][0] = 0;
}

void FilesApp::show()
{
    char full[192];
    const char* leaf;
    int i;
    if (sel < top) top = sel;
    if (sel >= top + k_rows) top = sel - k_rows + 1;
    if (top < 0) top = 0;
    for (i = 0; i < k_rows; i++) {
        int src = top + i;
        if (src < n) clip_name(left_row[i], k_name, names[src], isdir[src]);
        else left_row[i][0] = 0;
        if (left_lab[i]) left_lab[i]->text = left_row[i];
        if (right_lab[i]) right_lab[i]->text = right_row[i];
    }
    if (left) left->value = in_file ? -1 : (sel - top);
    if (n == 0) {
        snprintf(right_row[0], k_name, "(empty)");
        for (i = 1; i < k_rows; i++) right_row[i][0] = 0;
    } else if (isdir[sel]) {
        if (join_sel(full, (int)sizeof full)) fill_dir_preview(full);
    } else {
        fill_file();
    }
    if (right) right->value = in_file ? 0 : -1;
    leaf = strrchr(path, '/');
    snprintf(title_txt, sizeof title_txt, "%s", (leaf && leaf[1]) ? leaf + 1 : path);
    if (title) title->text = title_txt;
    if (win) win->dirty = true;
}

void FilesApp::enter_sel()
{
    char full[192];
    if (!n || !join_sel(full, (int)sizeof full)) return;
    if (isdir[sel]) {
        load(full);
        return;
    }
    in_file = 1;
    show();
}

void FilesApp::climb()
{
    char* slash;
    if (in_file) {
        in_file = 0;
        file_off = 0;
        show();
        return;
    }
    slash = strrchr(path, '/');
    if (!slash || slash == path) return;
    *slash = 0;
    load(path);
}

void FilesApp::on_start()
{
    ui_widget_t* box;
    int w, half, i;
    win = ship_open(this, "files", 2);
    w = win->Currentcfg.win_width ? win->Currentcfg.win_width : 240;
    half = (w - 4) / 2;
    box = ui_w_box(nullptr, w, win->Currentcfg.win_height);
    title = ui_w_label(box, title_txt);
    ship_label(title, 2, 0, w - 4, 14);
    left = ui_w_list(box, k_rows);
    right = ui_w_list(box, k_rows);
    if (left) {
        left->x = 0;
        left->y = 16;
        left->w = (int16_t)half;
        left->h = (int16_t)(k_rows * 14);
    }
    if (right) {
        right->x = (int16_t)(half + 4);
        right->y = 16;
        right->w = (int16_t)half;
        right->h = (int16_t)(k_rows * 14);
    }
    for (i = 0; i < k_rows; i++) {
        left_row[i][0] = 0;
        right_row[i][0] = 0;
        left_lab[i] = ui_w_label(left, left_row[i]);
        right_lab[i] = ui_w_label(right, right_row[i]);
    }
    win->root = box;
    load("/sdcard");
}

void FilesApp::on_stop()
{
    title = nullptr;
    left = nullptr;
    right = nullptr;
    ship_close(win);
}

void FilesApp::receive_event_input(const void* event)
{
    const InputEvent* ev = static_cast<const InputEvent*>(event);
    if (!ev || ev->action != KeyAction::Tap) return;
    if (ev->key == KEY_UP) {
        if (in_file) {
            if (file_off > 0) file_off--;
        } else if (sel > 0) {
            sel--;
            file_off = 0;
        }
    } else if (ev->key == KEY_DOWN) {
        if (in_file) file_off++;
        else if (sel + 1 < n) {
            sel++;
            file_off = 0;
        }
    } else if (ev->key == KEY_RIGHT || ev->key == KEY_ENTER) {
        if (!in_file) enter_sel();
        else file_off += k_rows;
    } else if (ev->key == KEY_LEFT || ev->key == KEY_BACK) {
        climb();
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
    m.description = "Two columns: the folder, and what is selected";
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
