#include "app_win.hpp"
#include "hardware/drivers/sd_card/fs/fs_http.h"
#include "esp_err.h"
#include <cstdio>
#include <cstring>
#include <cstdlib>

/* A reader for static pages. Scripts, styles, and pictures are skipped.
   A line that is a link can be tapped. A drag scrolls. Swipe does too.
   GitHub Pages and Neocities are ordinary https pages, so they need
   nothing special beyond that. */

static const int k_lines = 72;
static const int k_cols = 40;
static const int k_links = 16;
static const int k_vis = 14;
static const int k_hist = 6;
static const char* k_page = "/sdcard/page.html";
static const char* k_home =
    "<h1>Browser</h1>"
    "<p>Static pages. Scripts are not run.</p>"
    "<p><a href=\"https://neocities.org/\">Neocities</a></p>"
    "<p><a href=\"https://pages.github.com/\">GitHub Pages</a></p>";

class BrowserApp : public AppBase {
public:
    explicit BrowserApp(const ApplicationConfig& cfg) : AppBase(cfg) {}
    void on_start() override;
    void on_stop() override;
    void tick_app(uint32_t) override {}
    void receive_event_input(const void* event) override;

private:
    struct Row {
        char text[k_cols];
        int16_t link;
    };
    std::shared_ptr<Window> win;
    ui_widget_t* title = nullptr;
    ui_widget_t* list = nullptr;
    ui_widget_t* lab[k_vis] = {};
    Row rows[k_lines];
    char hrefs[k_links][160];
    char shown[k_vis][k_cols];
    char title_txt[k_cols];
    char url[180];
    char hist[k_hist][180];
    int nlines = 0;
    int nlinks = 0;
    int scroll = 0;
    int sel = 0;
    int hist_n = 0;
    int anchor_y = 0;
    int last_y = 0;
    int moved = 0;
    int accum = 0;
    int col = 0;
    int link_open = -1;

    void show();
    void status(const char* msg);
    void parse(const char* html, int len);
    void open_url(const char* next, int remember);
    void go_back();
    void follow(int line);
    void scroll_by(int lines);
    int row_at(int y) const;
};

static int is_name(const char* p, const char* end, const char* lit)
{
    while (*lit) {
        if (p >= end) return 0;
        char c = *p;
        if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
        if (c != *lit) return 0;
        ++p;
        ++lit;
    }
    if (p < end) {
        char c = *p;
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'))
            return 0;
    }
    return 1;
}

static const char* find_gt(const char* p, const char* end)
{
    int q = 0;
    while (p < end) {
        if (*p == '"' || *p == '\'') q = !q;
        else if (*p == '>' && !q) return p;
        ++p;
    }
    return end;
}

static int take_href(const char* tag, const char* end, char* out, int cap)
{
    const char* p = tag;
    out[0] = 0;
    while (p + 6 < end) {
        char c = *p;
        if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
        if (c == 'h' && is_name(p, end, "href")) {
            p += 4;
            while (p < end && (*p == ' ' || *p == '\t')) ++p;
            if (p >= end || *p != '=') return 0;
            ++p;
            while (p < end && (*p == ' ' || *p == '\t')) ++p;
            char quote = 0;
            if (p < end && (*p == '"' || *p == '\'')) quote = *p++;
            int n = 0;
            while (p < end && n < cap - 1) {
                if (quote && *p == quote) break;
                if (!quote && (*p == ' ' || *p == '>')) break;
                out[n++] = *p++;
            }
            out[n] = 0;
            return n > 0;
        }
        ++p;
    }
    return 0;
}

void BrowserApp::status(const char* msg)
{
    nlines = 1;
    nlinks = 0;
    scroll = 0;
    sel = 0;
    snprintf(rows[0].text, k_cols, "%s", msg ? msg : "");
    rows[0].link = -1;
    show();
}

void BrowserApp::parse(const char* html, int len)
{
    const char* p = html;
    const char* end = html + len;
    nlines = 0;
    nlinks = 0;
    col = 0;
    link_open = -1;
    memset(rows, 0, sizeof rows);
    for (int i = 0; i < k_lines; i++) rows[i].link = -1;

    auto newline = [this]() {
        if (col <= 0 || nlines >= k_lines) {
            col = 0;
            return;
        }
        rows[nlines].text[col] = 0;
        nlines++;
        col = 0;
    };
    auto add = [this, &newline](char c) {
        if (nlines >= k_lines) return;
        if (c == '\n' || c == '\r' || c == '\t') c = ' ';
        if ((unsigned char)c < 32) return;
        if (c == ' ' && col == 0) return;
        if (col >= k_cols - 1) newline();
        if (nlines >= k_lines) return;
        rows[nlines].text[col++] = c;
    };

    while (p < end && nlines < k_lines) {
        if (*p != '<') {
            if (p + 4 < end && p[0] == '&') {
                if (!strncmp(p, "&", 5)) { add('&'); p += 5; continue; }
                if (!strncmp(p, "<", 4)) { add('<'); p += 4; continue; }
                if (!strncmp(p, ">", 4)) { add('>'); p += 4; continue; }
                if (!strncmp(p, """, 6)) { add('"'); p += 6; continue; }
                if (!strncmp(p, "&nbsp;", 6)) { add(' '); p += 6; continue; }
                if (!strncmp(p, "&#39;", 5)) { add('\''); p += 5; continue; }
            }
            add(*p++);
            continue;
        }
        if (p + 3 < end && p[1] == '!' && p[2] == '-' && p[3] == '-') {
            p += 4;
            while (p + 2 < end && !(p[0] == '-' && p[1] == '-' && p[2] == '>')) ++p;
            if (p + 2 < end) p += 3;
            continue;
        }
        const char* gt = find_gt(p, end);
        int closing = (p + 1 < end && p[1] == '/');
        const char* name = p + (closing ? 2 : 1);
        int skip = is_name(name, end, "script") || is_name(name, end, "style") ||
                   is_name(name, end, "noscript") || is_name(name, end, "svg");
        int block = is_name(name, end, "p") || is_name(name, end, "div") ||
                    is_name(name, end, "br") || is_name(name, end, "h1") ||
                    is_name(name, end, "h2") || is_name(name, end, "h3") ||
                    is_name(name, end, "li") || is_name(name, end, "tr") ||
                    is_name(name, end, "hr");
        int anchor = is_name(name, end, "a");
        int image = is_name(name, end, "img");
        if (!closing && image && nlines < k_lines) {
            static const char* hold[] = {
                "[can't load this",
                "web element!",
                "this chip is",
                "weak!]",
            };
            int k;
            newline();
            for (k = 0; k < 4 && nlines < k_lines; k++) {
                snprintf(rows[nlines].text, k_cols, "%s", hold[k]);
                rows[nlines].link = -1;
                nlines++;
            }
            col = 0;
        }
        if (!closing && anchor) {
            newline();
            char href[160];
            if (take_href(p, gt, href, (int)sizeof href) && nlinks < k_links && nlines < k_lines) {
                snprintf(hrefs[nlinks], sizeof hrefs[nlinks], "%s", href);
                rows[nlines].link = (int16_t)nlinks;
                link_open = nlinks;
                nlinks++;
            }
        }
        if (closing && anchor) {
            newline();
            link_open = -1;
        }
        if (block) newline();
        p = gt < end ? gt + 1 : end;
        if (!closing && skip) {
            const char* stop = is_name(name, end, "script") ? "</script" :
                               is_name(name, end, "style") ? "</style" :
                               is_name(name, end, "svg") ? "</svg" : "</noscript";
            while (p + 8 < end) {
                if (*p == '<' && p + 1 < end && p[1] == '/' && is_name(p + 2, end, stop + 2)) break;
                ++p;
            }
            gt = find_gt(p, end);
            p = gt < end ? gt + 1 : end;
        }
        (void)link_open;
    }
    if (col > 0 && nlines < k_lines) {
        rows[nlines].text[col] = 0;
        nlines++;
    }
    if (nlines == 0) status("empty page");
    scroll = 0;
    sel = 0;
}

static void resolve_url(char* out, int cap, const char* base, const char* href)
{
    const char* scheme;
    const char* path;
    out[0] = 0;
    if (!href || !href[0] || href[0] == '#') return;
    if (!strncmp(href, "javascript:", 11) || !strncmp(href, "data:", 5) ||
        !strncmp(href, "mailto:", 7))
        return;
    if (!strncmp(href, "https://", 8) || !strncmp(href, "http://", 7) ||
        !strncmp(href, "about:", 6)) {
        snprintf(out, (size_t)cap, "%s", href);
    } else if (!strncmp(href, "//", 2)) {
        snprintf(out, (size_t)cap, "https:%s", href);
    } else if (href[0] == '/' && base && (scheme = strstr(base, "://"))) {
        path = strchr(scheme + 3, '/');
        int n = path ? (int)(path - base) : (int)strlen(base);
        if (n >= cap) n = cap - 1;
        memcpy(out, base, (size_t)n);
        out[n] = 0;
        strncat(out, href, (size_t)cap - strlen(out) - 1);
    } else if (base && (scheme = strstr(base, "://"))) {
        path = strchr(scheme + 3, '/');
        const char* slash = path ? strrchr(path, '/') : nullptr;
        int n = slash ? (int)(slash - base + 1) : (int)strlen(base);
        if (!slash && n < cap - 1) {
            memcpy(out, base, (size_t)n);
            out[n++] = '/';
            out[n] = 0;
        } else {
            if (n >= cap) n = cap - 1;
            memcpy(out, base, (size_t)n);
            out[n] = 0;
        }
        strncat(out, href, (size_t)cap - strlen(out) - 1);
    }
    char* hash = strchr(out, '#');
    if (hash) *hash = 0;
}

void BrowserApp::open_url(const char* next, int remember)
{
    char resolved[180];
    FILE* f;
    char* buf;
    int n;
    if (!next || !next[0]) return;
    snprintf(resolved, sizeof resolved, "%s", next);
    if (remember && url[0] && strcmp(url, resolved) && hist_n < k_hist) {
        snprintf(hist[hist_n], sizeof hist[hist_n], "%s", url);
        hist_n++;
    }
    snprintf(url, sizeof url, "%s", resolved);
    if (!strncmp(url, "about:", 6)) {
        parse(k_home, (int)strlen(k_home));
        show();
        return;
    }
    status("loading");
    if (fs_http_get_n(url, k_page, 48 * 1024) != ESP_OK) {
        status("cannot fetch");
        return;
    }
    f = fopen(k_page, "rb");
    if (!f) {
        status("cannot read");
        return;
    }
    buf = (char*)malloc(48 * 1024 + 1);
    if (!buf) {
        fclose(f);
        status("no memory");
        return;
    }
    n = (int)fread(buf, 1, 48 * 1024, f);
    fclose(f);
    buf[n] = 0;
    parse(buf, n);
    free(buf);
    show();
}

void BrowserApp::go_back()
{
    if (hist_n <= 0) {
        if (strncmp(url, "about:", 6)) open_url("about:home", 0);
        return;
    }
    hist_n--;
    open_url(hist[hist_n], 0);
}

void BrowserApp::follow(int line)
{
    char next[180];
    if (line < 0 || line >= nlines) return;
    if (rows[line].link < 0 || rows[line].link >= nlinks) return;
    resolve_url(next, (int)sizeof next, url, hrefs[rows[line].link]);
    if (!next[0]) return;
    open_url(next, 1);
}

void BrowserApp::scroll_by(int lines)
{
    scroll += lines;
    if (scroll < 0) scroll = 0;
    if (nlines > k_vis && scroll > nlines - k_vis) scroll = nlines - k_vis;
    if (nlines <= k_vis) scroll = 0;
    if (sel < scroll) sel = scroll;
    if (sel >= scroll + k_vis) sel = scroll + k_vis - 1;
    if (sel >= nlines) sel = nlines - 1;
    if (sel < 0) sel = 0;
}

int BrowserApp::row_at(int y) const
{
    int top = (win ? win->currentPhysY : 0) + 16;
    if (y < top) return -1;
    return scroll + (y - top) / 14;
}

void BrowserApp::show()
{
    const char* leaf;
    int i;
    leaf = strstr(url, "://");
    leaf = leaf ? leaf + 3 : url;
    snprintf(title_txt, sizeof title_txt, "%s", leaf[0] ? leaf : "home");
    if (title) title->text = title_txt;
    for (i = 0; i < k_vis; i++) {
        int src = scroll + i;
        shown[i][0] = 0;
        if (src < nlines) {
            snprintf(shown[i], k_cols, "%s%s", rows[src].link >= 0 ? "> " : "", rows[src].text);
        }
        if (lab[i]) lab[i]->text = shown[i];
    }
    if (list) list->value = (sel >= scroll && sel < scroll + k_vis) ? sel - scroll : -1;
    if (win) win->dirty = true;
}

void BrowserApp::on_start()
{
    ui_widget_t* box;
    int w, i;
    win = ship_open(this, "browser", 2);
    w = win->Currentcfg.win_width ? win->Currentcfg.win_width : 240;
    box = ui_w_box(nullptr, w, win->Currentcfg.win_height);
    title = ui_w_label(box, title_txt);
    ship_label(title, 2, 0, w - 4, 14);
    list = ui_w_list(box, k_vis);
    if (list) {
        list->x = 0;
        list->y = 16;
        list->w = (int16_t)w;
        list->h = (int16_t)(k_vis * 14);
    }
    for (i = 0; i < k_vis; i++) {
        shown[i][0] = 0;
        lab[i] = ui_w_label(list, shown[i]);
    }
    win->root = box;
    open_url("about:home", 0);
}

void BrowserApp::on_stop()
{
    title = nullptr;
    list = nullptr;
    ship_close(win);
}

void BrowserApp::receive_event_input(const void* event)
{
    const InputEvent* ev = static_cast<const InputEvent*>(event);
    int dy;
    if (!ev) return;
    if (ev->source_device_type == HIDInputDeviceType::Mouse && ev->key == 0) {
        if (ev->action == KeyAction::Tap) {
            anchor_y = ev->y;
            last_y = ev->y;
            moved = 0;
            return;
        }
        if (ev->action == KeyAction::PositionDelta) {
            dy = ev->y - last_y;
            last_y = ev->y;
            if (dy > 6 || dy < -6) moved = 1;
            accum += dy;
            while (accum <= -14) {
                scroll_by(1);
                accum += 14;
            }
            while (accum >= 14) {
                scroll_by(-1);
                accum -= 14;
            }
            show();
            return;
        }
        if (ev->action == KeyAction::Release) {
            if (!moved && (ev->y - anchor_y < 12) && (anchor_y - ev->y < 12)) {
                int line = row_at(ev->y);
                sel = line;
                follow(line);
            }
            return;
        }
    }
    if (ev->action != KeyAction::Tap) return;
    if (ev->key == KEY_DOWN) scroll_by(1);
    else if (ev->key == KEY_UP) scroll_by(-1);
    else if (ev->key == KEY_ENTER) follow(sel);
    else if (ev->key == KEY_BACK) go_back();
    else return;
    show();
}

void register_browser()
{
    AppManifest m;
    m.name = "BrowserApp";
    m.display_name = "Browser";
    m.description = "Read a static page. Tap a link. Drag to scroll.";
    m.capabilities = static_cast<uint32_t>(AppCapability::NEEDS_WINDOW) |
                     static_cast<uint32_t>(AppCapability::TAKES_INPUT) |
                     static_cast<uint32_t>(AppCapability::USES_WIRELESS) |
                     static_cast<uint32_t>(AppCapability::USES_SD_CARD);
    m.stack_size_bytes = 12288;
    m.priority = 4;
    m.tick_rate_hz = 1;
    m.create = [](const ApplicationConfig& cfg) {
        return std::make_shared<BrowserApp>(cfg);
    };
    appManager::instance().register_app(m);
}
