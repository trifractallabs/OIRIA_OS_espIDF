#include "app_win.hpp"
#include "hardware/drivers/image/img.h"
#include "hardware/drivers/sd_card/ofv_mode.h"
#include "esp_heap_caps.h"
#include <dirent.h>
#include <sys/stat.h>
#include <cstdio>
#include <cstring>

/* Browse is two columns. Opening a file collapses the names to a
   rail about a tenth of the width. The other nine tenths is the
   picture, or the text with a caret. */

static const int k_cap = 40;
static const int k_rows = 12;
static const int k_name = 20;
static const int k_lines = 40;
static const int k_cols = 48;
static const char k_glyph[] = " abcdefghijklmnopqrstuvwxyz0123456789._-/:";

class FilesApp : public AppBase {
public:
    explicit FilesApp(const ApplicationConfig& cfg) : AppBase(cfg) {}
    void on_start() override;
    void on_stop() override;
    void tick_app(uint32_t) override {}
    void receive_event_input(const void* event) override;

private:
    std::shared_ptr<Window> win;
    std::shared_ptr<Canvas> canvas;
    fb_shape_t* bmp = nullptr;
    ui_widget_t* title = nullptr;
    ui_widget_t* left = nullptr;
    ui_widget_t* right = nullptr;
    ui_widget_t* left_lab[k_rows] = {};
    ui_widget_t* right_lab[k_rows] = {};
    char path[160];
    char title_txt[k_cols];
    char names[k_cap][k_name];
    char left_row[k_rows][k_name];
    char right_row[k_rows][k_name];
    char view_row[k_rows][k_cols];
    char lines[k_lines][k_cols];
    uint8_t isdir[k_cap];
    int n = 0;
    int sel = 0;
    int top = 0;
    int viewing = 0;
    int image = 0;
    int editing = 0;
    int cur = 0;
    int caret = 0;
    int line_n = 0;
    int dirty = 0;
    int rail = 0;
    int view_x = 0;
    int view_w = 0;
    int view_h = 0;

    void load(const char* dir);
    void show();
    void layout();
    void fill_dir_preview(const char* full);
    void fill_file_preview();
    void open_view();
    void close_view();
    int open_text(const char* full);
    int open_image(const char* full);
    void save_text();
    void cycle_glyph(int dir);
    void enter_dir();
    void climb();
    int join_sel(char* out, int cap);
};

static void clip_name(char* dst, int cap, const char* src, int as_dir, int maxch)
{
    int i = 0;
    int s = 0;
    int lim = cap - 1;
    if (maxch > 0 && maxch < lim) lim = maxch;
    if (as_dir && lim > 0) dst[i++] = '/';
    while (src[s] && i < lim) dst[i++] = src[s++];
    dst[i] = 0;
}

static int glyph_at(char c)
{
    const char* p = strchr(k_glyph, c);
    if (!p) return 1;
    return (int)(p - k_glyph);
}

void FilesApp::layout()
{
    int w = win && win->Currentcfg.win_width ? win->Currentcfg.win_width : 240;
    int h = win && win->Currentcfg.win_height ? win->Currentcfg.win_height : 280;
    if (viewing) rail = w / 10;
    else rail = (w - 4) / 2;
    if (rail < 18) rail = 18;
    if (rail > w - 24) rail = w / 2;
    view_x = rail + 2;
    view_w = w - view_x;
    view_h = h - 16;
    if (view_w < 8) view_w = 8;
    if (view_h < 8) view_h = 8;
    if (left) {
        left->x = 0;
        left->w = (int16_t)rail;
    }
    if (right) {
        right->x = (int16_t)view_x;
        right->w = (int16_t)(viewing && image ? 0 : view_w);
        right->visible = !(viewing && image);
    }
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
        clip_name(right_row[i], k_name, e->d_name, dirbit, 0);
        i++;
    }
    closedir(d);
    if (i == 0) snprintf(right_row[i++], k_name, "(empty)");
    for (; i < k_rows; i++) right_row[i][0] = 0;
}

void FilesApp::fill_file_preview()
{
    char full[192];
    FILE* f;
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

int FilesApp::open_text(const char* full)
{
    FILE* f = fopen(full, "r");
    int i = 0;
    if (!f) return 0;
    while (i < k_lines && fgets(lines[i], k_cols, f)) {
        size_t nch = strlen(lines[i]);
        while (nch && (lines[i][nch - 1] == '\n' || lines[i][nch - 1] == '\r'))
            lines[i][--nch] = 0;
        i++;
    }
    fclose(f);
    if (i == 0) {
        lines[0][0] = 0;
        i = 1;
    }
    line_n = i;
    cur = 0;
    caret = 0;
    editing = 0;
    dirty = 0;
    image = 0;
    return 1;
}

void FilesApp::save_text()
{
    char full[192];
    FILE* f;
    int i;
    if (!dirty || !join_sel(full, (int)sizeof full)) return;
    f = fopen(full, "w");
    if (!f) return;
    for (i = 0; i < line_n; i++) fprintf(f, "%s\n", lines[i]);
    fclose(f);
    dirty = 0;
}

int FilesApp::open_image(const char* full)
{
    size_t bytes;
    uint16_t* pix;
    layout();
    bytes = (size_t)view_w * (size_t)view_h * 2;
    pix = (uint16_t*)heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!pix) pix = (uint16_t*)malloc(bytes);
    if (!pix) return 0;
    if (!img_load(full, pix, view_w, view_h)) {
        free(pix);
        return 0;
    }
    if (!bmp) {
        free(pix);
        return 0;
    }
    if (bmp->data) free(bmp->data);
    bmp->data = pix;
    bmp->bounds.x = (uint16_t)view_x;
    bmp->bounds.y = 16;
    bmp->bounds.w = (uint16_t)view_w;
    bmp->bounds.h = (uint16_t)view_h;
    bmp->shown = true;
    image = 1;
    return 1;
}

void FilesApp::close_view()
{
    if (!image) save_text();
    if (bmp) {
        bmp->shown = false;
        if (bmp->data) {
            free(bmp->data);
            bmp->data = nullptr;
        }
    }
    viewing = 0;
    image = 0;
    editing = 0;
}

void FilesApp::open_view()
{
    char full[192];
    OFV_Mode mode;
    uint32_t attrs;
    if (isdir[sel] || !join_sel(full, (int)sizeof full)) return;
    mode = OFV_GetModeFromPath(full);
    attrs = OFV_GetAttrsFromPath(full);
    if (mode == OFV_IMG) {
        viewing = 1;
        if (!open_image(full)) {
            viewing = 0;
            image = 0;
            return;
        }
    } else if (mode == OFV_TXT && (attrs & fsattr_binary) == 0) {
        if (!open_text(full)) return;
        viewing = 1;
    }
}

void FilesApp::cycle_glyph(int dir)
{
    char* s;
    int g, nch, glen;
    if (cur < 0 || cur >= line_n) return;
    s = lines[cur];
    nch = (int)strlen(s);
    if (caret < 0) caret = 0;
    if (caret > nch) caret = nch;
    if (caret >= k_cols - 1) return;
    if (caret == nch) {
        s[caret] = 'a';
        s[caret + 1] = 0;
    }
    glen = (int)strlen(k_glyph);
    g = glyph_at(s[caret]);
    g = (g + dir) % glen;
    if (g < 0) g += glen;
    s[caret] = k_glyph[g];
    dirty = 1;
}

void FilesApp::show()
{
    char full[192];
    const char* leaf;
    int i;
    int name_chars = viewing ? 3 : 0;
    layout();
    if (sel < top) top = sel;
    if (sel >= top + k_rows) top = sel - k_rows + 1;
    if (top < 0) top = 0;
    for (i = 0; i < k_rows; i++) {
        int src = top + i;
        if (src < n) clip_name(left_row[i], k_name, names[src], isdir[src], name_chars);
        else left_row[i][0] = 0;
        if (left_lab[i]) left_lab[i]->text = left_row[i];
    }
    if (left) left->value = sel - top;
    if (viewing && !image) {
        int row;
        for (row = 0; row < k_rows; row++) {
            int src = cur - 0;
            int line = (cur < k_rows / 2 ? 0 : cur - k_rows / 2) + row;
            view_row[row][0] = 0;
            if (line < 0 || line >= line_n) continue;
            if (editing && line == cur) {
                int nch = (int)strlen(lines[line]);
                int p = 0;
                int c;
                for (c = 0; c < nch && p < k_cols - 2; c++) {
                    if (c == caret && p < k_cols - 2) view_row[row][p++] = '[';
                    view_row[row][p++] = lines[line][c];
                    if (c == caret && p < k_cols - 1) view_row[row][p++] = ']';
                }
                if (caret >= nch && p < k_cols - 3) {
                    view_row[row][p++] = '[';
                    view_row[row][p++] = ']';
                }
                view_row[row][p] = 0;
            } else {
                snprintf(view_row[row], k_cols, "%s", lines[line]);
            }
            (void)src;
        }
        for (row = 0; row < k_rows; row++)
            if (right_lab[row]) right_lab[row]->text = view_row[row];
        if (right) right->value = cur < k_rows / 2 ? cur : k_rows / 2;
    } else if (!viewing) {
        if (n == 0) {
            snprintf(right_row[0], k_name, "(empty)");
            for (i = 1; i < k_rows; i++) right_row[i][0] = 0;
        } else if (isdir[sel]) {
            if (join_sel(full, (int)sizeof full)) fill_dir_preview(full);
        } else {
            fill_file_preview();
        }
        for (i = 0; i < k_rows; i++)
            if (right_lab[i]) right_lab[i]->text = right_row[i];
        if (right) right->value = -1;
    }
    leaf = viewing && sel < n ? names[sel] : (strrchr(path, '/') ? strrchr(path, '/') + 1 : path);
    if (viewing && editing) snprintf(title_txt, sizeof title_txt, "edit %s", leaf ? leaf : "");
    else snprintf(title_txt, sizeof title_txt, "%s%s", dirty ? "* " : "", leaf ? leaf : path);
    if (title) title->text = title_txt;
    if (win) win->dirty = true;
}

void FilesApp::enter_dir()
{
    char full[192];
    if (!n || !join_sel(full, (int)sizeof full) || !isdir[sel]) return;
    load(full);
}

void FilesApp::climb()
{
    char* slash;
    if (viewing) {
        close_view();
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
    CanvasCfg cfg;
    s_bounds_16u b;
    int w, h, i;
    win = ship_open(this, "files", 2);
    w = win->Currentcfg.win_width ? win->Currentcfg.win_width : 240;
    h = win->Currentcfg.win_height ? win->Currentcfg.win_height : 280;
    box = ui_w_box(nullptr, w, h);
    title = ui_w_label(box, title_txt);
    ship_label(title, 2, 0, w - 4, 14);
    left = ui_w_list(box, k_rows);
    right = ui_w_list(box, k_rows);
    if (left) {
        left->y = 16;
        left->h = (int16_t)(k_rows * 14);
    }
    if (right) {
        right->y = 16;
        right->h = (int16_t)(k_rows * 14);
    }
    for (i = 0; i < k_rows; i++) {
        left_row[i][0] = 0;
        right_row[i][0] = 0;
        view_row[i][0] = 0;
        left_lab[i] = ui_w_label(left, left_row[i]);
        right_lab[i] = ui_w_label(right, right_row[i]);
    }
    cfg.x = 0;
    cfg.y = 0;
    cfg.width = w;
    cfg.height = h;
    cfg.borderless = true;
    cfg.DrawBG = false;
    canvas = win->AddCanvas(cfg);
    b.x = 0;
    b.y = 16;
    b.w = 8;
    b.h = 8;
    if (canvas) {
        bmp = canvas->AddShape(SHAPE_BITMAP, b, 0, 0);
        if (bmp) bmp->shown = false;
    }
    win->root = box;
    load("/sdcard");
}

void FilesApp::on_stop()
{
    close_view();
    title = nullptr;
    left = nullptr;
    right = nullptr;
    bmp = nullptr;
    canvas.reset();
    ship_close(win);
}

void FilesApp::receive_event_input(const void* event)
{
    const InputEvent* ev = static_cast<const InputEvent*>(event);
    if (!ev || ev->action != KeyAction::Tap) return;
    if (viewing && image) {
        if (ev->key == KEY_BACK || ev->key == KEY_LEFT) climb();
        return;
    }
    if (viewing) {
        if (ev->key == KEY_UP) {
            if (editing) cycle_glyph(-1);
            else if (cur > 0) cur--;
        } else if (ev->key == KEY_DOWN) {
            if (editing) cycle_glyph(1);
            else if (cur + 1 < line_n) cur++;
        } else if (ev->key == KEY_LEFT) {
            if (editing && caret > 0) caret--;
            else if (!editing) {
                climb();
                return;
            }
        } else if (ev->key == KEY_RIGHT) {
            if (editing && caret < k_cols - 2) caret++;
        } else if (ev->key == KEY_ENTER) {
            if (!editing) {
                editing = 1;
                caret = 0;
            } else if (caret < k_cols - 2) {
                caret++;
            }
        } else if (ev->key == KEY_BACK) {
            if (editing) editing = 0;
            else {
                climb();
                return;
            }
        } else {
            return;
        }
        if (caret < 0) caret = 0;
        show();
        return;
    }
    if (ev->key == KEY_UP) {
        if (sel > 0) sel--;
    } else if (ev->key == KEY_DOWN) {
        if (sel + 1 < n) sel++;
    } else if (ev->key == KEY_RIGHT || ev->key == KEY_ENTER) {
        if (n && isdir[sel]) enter_dir();
        else {
            open_view();
            show();
        }
        return;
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
    m.description = "Columns, then a picture or a text edit on most of the screen";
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
