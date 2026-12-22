#ifndef MAIN_OS_CODE_CORE_WINDOW_ENV_MWENV_HPP_
#define MAIN_OS_CODE_CORE_WINDOW_ENV_MWENV_HPP_

#include <stdint.h>
#include <string>
#include <memory>
#include <sstream>
#include <algorithm>
#include <vector>
#include <atomic>
#include <string_view>

#include "esp_err.h"
#include "esp_timer.h"
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "esp_psram.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"

#include "code_stuff/types.h"
#include "hardware/drivers/lcd/fonts/font_basic_types.h"
#include "hardware/drivers/lcd/fonts/font_avr_classics.h"
#include "hardware/drivers/lcd/fb/fb_draw.h"
#include "hardware/drivers/lcd/fb/fb_draw_ptext.hpp"
#include "hardware/drivers/lcd/fb/t_shapes.h"
#include "hardware/drivers/abstraction_layers/al_scr.h"
#include "hardware/drivers/psram_std/psram_std.hpp"
#include "os_code/core/rShell/enviroment/env_vars.h"
#include "os_code/core/window_env/ui/ui_style.h"
#include "os_code/core/window_env/ui/ui_font.h"
#include "os_code/core/window_env/ui/ui_widget.h"

#include "PsramBackgroundTile.hpp"
#include "Canvas.hpp"
#include "wenv_background.hpp"
#include "wenv_compose.hpp"
#include "enums_window_env.h"
#include "structs_window_env.h"

// ---------------------------------------------------------------------------
// Globals shared with the display-push task
// ---------------------------------------------------------------------------

extern volatile bool     g_display_dirty;
extern volatile uint32_t g_last_display_time;
extern TaskHandle_t      core2TaskHandle;

// ---------------------------------------------------------------------------
// Update mode / option flags
// ---------------------------------------------------------------------------

enum e_wenv_updateType {
    manual,
    managed,
    both
};

enum WindowOptionBits : uint16_t {
    WIN_OPT_USE_BORDERGRADIENT   = 1 << 0,
    WIN_OPT_ANIMATED_BORDER      = 1 << 1,
    WIN_OPT_SHOW_TOP_BAR_MENU    = 1 << 2,
    WIN_OPT_ROUNDED_CORNERS      = 1 << 3,
    WIN_OPT_CLIPPED_CORNERS      = 1 << 4,
    WIN_OPT_TRANSPARENCY         = 1 << 5,
    WIN_OPT_INTERIOR_SPECIALFILL = 1 << 6,
    WIN_OPT_CHILDFREE            = 1 << 7,
    WIN_OPT_IS_HEAVY_RENDERING   = 1 << 8,
    WIN_OPT_ALLOW_RAW_VRAM_ACCESS = 1 << 9,
    WIN_OPT_ISMEDIA_WINDOW       = 1 << 10,
};

// ---------------------------------------------------------------------------
// Layers
// ---------------------------------------------------------------------------

// One standard: higher layer draws later and sits on top.
// 255 is reserved for the OS itself. Apps cannot claim it.
constexpr uint8_t OS_LAYER = 255;
constexpr uint8_t FULLSCREEN_LAYER = 254;
/* Layer 0 belongs to the system background surface (WindowManager::set_background).
   The surface is not in the window list, so nothing sorts against it. Windows
   that ask for layer 0 are moved to APP_LAYER_MIN by registerWindow(). */
constexpr uint8_t BACKGROUND_LAYER = 0;
constexpr uint8_t APP_LAYER_MIN    = BACKGROUND_LAYER + 1;

// ---------------------------------------------------------------------------
// Window configuration
// ---------------------------------------------------------------------------

struct WindowCfg {
    uint16_t Posx = 0;
    uint16_t Posy = 0;
    uint16_t Layer = APP_LAYER_MIN;   // 0 is the background surface; see BACKGROUND_LAYER
    uint16_t renderPriority = 0;
    uint16_t win_width  = 64;
    uint16_t win_height = 64;
    uint8_t  win_rotation = 1;          // quadrant 0–3
    bool     AutoAlignment         = false;
    bool     WrapText              = true;
    bool     borderless            = false;
    bool     ShowNameAtTopOfWindow = false;
    uint8_t  TextSizeMult          = 1;
    char     name[32]              = {0};

    uint16_t optionsbitmask        = 0;

    uint16_t BorderColor           = 0xFFFF;
    uint16_t BgColor               = 0x0000;
    uint16_t Bg_secondaryColor     = 0x4040;
    uint16_t WinTextColor          = 0xFFFF;
    BgFillType backgroundType      = BgFillType::Solid;
    float    UpdateRate            = 0.5f;
};

struct WinComp_sizing {
    uint16_t Xpos   = 0;
    uint16_t Ypos   = 0;
    uint16_t Zorder = 0;
    uint16_t Width  = 0;
    uint16_t Height = 0;
    uint8_t  rotation = 0;
};

struct Win_MousePos {
    int scrollOffsetX = 0;
    int scrollOffsetY = 0;
    uint16_t accumDX = 0;
    uint16_t accumDY = 0;
    int ScrollaccumDX = 0;
    int ScrollaccumDY = 0;
    uint32_t lastScrollTime = 0;
};

// Helpers declared here, defined in MWenv.cpp
const char* win_visibility_name(WindowVisibility v);   // logs and returns "invalid" for an unknown state

void CanvasForceParentUpdate(std::shared_ptr<Window> parent);
void clearScreenEveryXCalls(uint16_t x);

// ---------------------------------------------------------------------------
// Window
// ---------------------------------------------------------------------------

class Window : public std::enable_shared_from_this<Window> {
public:
    bool content_dirty = true;
    SemaphoreHandle_t text_mtx = nullptr;

    /* HaltDrawing/ResumeDrawing: window-level freeze. A halted window stays
       visible and hit-testable and is never painted, so its last frame stays
       on screen: the compositor counts it as opaque cover, so the background
       and lower windows do not paint over it either (wenv_compose.hpp).
       Moving or resizing a halted window does not repaint it; resume first.
       They are not used to hide a window. Hiding and the fullscreen suspend
       use the visibility state below. */
    void HaltDrawing();
    void ResumeDrawing();

    /* Visibility. See WindowVisibility in enums_window_env.h for the states.
       hide()/show() are for the window's owner. They do not unregister. */
    void hide();
    void show();
    WindowVisibility get_visibility() const { return visibility_.load(std::memory_order_acquire); }
    bool is_shown() const { return get_visibility() == WIN_VIS_SHOWN; }

    void set_position(uint16_t x, uint16_t y, bool interpolate = false);
    void set_layer(uint8_t layer);
    void claim_os_layer();   /* only the OS may call this */
    void set_size(uint16_t width, uint16_t height);

    /* Written by appManager and read by the compositor task. */
    std::atomic<bool> window_highlighted{false};

    void get_physical_bounds(int& out_x, int& out_y, int& out_w, int& out_h);
    /* get_physical_bounds() as a WenvRect (screen space, clamped). */
    WenvRect screen_rect();

    explicit Window(const WindowCfg& cfg, const std::string& initialContent = "");

    /* No public draw call: the window manager's frame (UpdateAll on the
       compositor task) is the only code that paints windows. Set dirty (or
       call a setter that does) to get repainted. */

    void SetText(const char* newText);
    /* Binds a text block to this window (one UI_W_TEXT, or a child of root).
       The block is copied. Tags in the old content string are not used. */
    esp_err_t SetBlock(const uint8_t* blob, size_t len);
    /* Parses OML and installs one text widget, or one paragraph child per
       <p>. Copies the blocks. Does not bind slots: use fb_oml_parse when
       the slot ids are needed, then text_node_bind on the widget node. */
    esp_err_t SetOml(const char* src, size_t len);
    /* Widget callback: a rect in window-local pixels needs a repaint. */
    void note_widget_damage(int x, int y, int w, int h);
    void SetText(std::string_view text);
    void SetText(const std::string& newText);
    void SetText(const stdpsram::String& newText);

    void AppendText(const std::string& moreText);
    void AppendText(const stdpsram::String& moreText);
    void calculateLogicalDimensions();
    void ClearText();
    void LocalToScreen(int lx, int ly, int& sx, int& sy);

    stdpsram::String content;

    WindowCfg Initialcfg;
    WindowCfg Currentcfg;

    uint16_t logicalW = 0;
    uint16_t logicalH = 0;
    fontdata w_font_info;          // fallback is ui_font(UI_FONT_8)
    fontdata app_font{};           // set by oiria_win_font
    int      app_font_set = 0;
    ui_style_t style;              // real colors, host order
    ui_widget_t* root = nullptr;   // optional widget tree; drawn after text

    std::shared_ptr<PsramBackgroundTile> bgTile;
    BgFillType win_backgroundpattern = BgFillType::Solid;

    std::shared_ptr<Canvas> AddCanvas(const CanvasCfg& cfg);
    void RemoveCanvas();
    std::shared_ptr<Canvas> GetCanvas() const { return m_canvas; }
    void DrawCanvas();

    struct {
        uint16_t Xpos   = 0;
        uint16_t Ypos   = 0;
        uint16_t Zorder = 0;
        uint16_t Width  = 0;
        uint16_t Height = 0;
        uint8_t  rotation = 0;
    } wi_sizing;

    uint16_t win_internal_color_background = 0;
    uint16_t win_internal_color_border     = 0xFFFF;
    uint16_t win_internal_color_text       = 0xFFFF;
    int      win_internal_textsize_mult    = 1;
    uint16_t win_internal_optionsBitmask   = 0;
    float    UpdateTickRate = 0.5f;

    /* Set by any task to ask for a repaint; cleared by the compositor. */
    std::atomic<bool> dirty{true};
    uint64_t lastUpdateTime = 0;
    uint16_t bgPrimaryColor   = 0;
    uint16_t bgSecondaryColor = 0;

    void setupBackgroundTile();

    /* Repaint every frame while set. */
    std::atomic<bool> enable_refresh_override{false};

    /* Physical top-left of the frame being painted (set before any drawing,
       so text, the canvas and widgets use this frame's position). */
    uint16_t currentPhysX = 0;
    uint16_t currentPhysY = 0;

    ~Window();

private:
    friend class WindowManager;   /* sets WIN_VIS_SUSPENDED_BY_FULLSCREEN and the toolbar state */

    /* Writes the state, drops the visible-region cache, and marks the window
       dirty so it repaints when it comes back. Callers pick a legal transition. */
    void set_visibility(WindowVisibility v);

    /* Frame interface, compositor task only (WindowManager::UpdateAll, with
       the window manager lock held):
         begin_frame()  once per frame: geometry, tile bake, blink tick.
                        blink tick. Returns the layer for wenv_compose.
         paint()        draws the whole window; the caller has set the
                        framebuffer clip to the pixels that need it.
         end_frame()    clears dirty after a frame that repainted it. */
    WenvComposeLayer begin_frame(bool force);
    void end_frame();
    ui_widget_t* ensure_text_widget();
    /* Paints every pixel of its rect: opaque cover for the compositor.
       WIN_OPT_TRANSPARENCY and BgFillType::Transparent windows are not. */
    bool is_opaque() const;
    void paint_body();
    void paint_text();
    /* Bake the background tile for this pattern, colors, rotation and
       framebuffer byte order. ESP_OK when the tile can be blitted. */
    esp_err_t prepare_bg_tile();
    esp_err_t rotate_bg_tile(int rot);

protected:
    /* Compositor task only. Toolbar overrides this to add its icons. */
    virtual void paint();

private:

    struct FrameGeom {
        int x = 0, y = 0, w = 0, h = 0;   /* physical rect, clamped like screen_rect() */
        int rot = 0;
        int rawW = 0, rawH = 0;           /* logical size (before rotation) */
        bool redraw = false;              /* repaint asked for this frame */
        bool tile_ok = false;             /* tiled body can be blitted */
    };
    FrameGeom frame_;
    WenvRect content_damage_{};
    bool content_damage_set_ = false;
    bool use_block_ = false;
    uint16_t blink_frames_ = 0;           /* highlight dash blink, per window */
    uint16_t last_logged_x_ = 0xFFFF;     /* position-change log, per window */
    uint16_t last_logged_y_ = 0xFFFF;

    std::atomic<WindowVisibility> visibility_{WIN_VIS_SHOWN};
    std::atomic<bool> drawing_halted{false};
    std::shared_ptr<Canvas> m_canvas;
    bool TenthTick = false;

    BgFillType lastBackgroundPattern = BgFillType::Solid;
    uint16_t   lastPrimaryColor      = 0;
    uint16_t   lastSecondaryColor    = 0;
    /* The baked tile: rotation and byte order it was made for, and its size
       after rotation. bgTileValid is false until the first bake. */
    uint8_t    bgTileRotation        = 0;
    bool       bgTileSwapped         = false;
    bool       bgTileValid           = false;
    uint16_t   bgTileW               = 0;
    uint16_t   bgTileH               = 0;
};

// ---------------------------------------------------------------------------
// WindowAndUpdateInterval helper
// ---------------------------------------------------------------------------

struct WindowAndUpdateInterval {
    std::weak_ptr<Window> windowWeakPtr;
    int UpdateTickRate = 0;

    explicit WindowAndUpdateInterval(std::shared_ptr<Window> Win)
        : windowWeakPtr(Win),
          UpdateTickRate(static_cast<int>(Win->UpdateTickRate * 1000))
    {}

    /* Asks the compositor for a repaint (it was a direct WinDraw() from
       the caller's task, a second framebuffer writer). */
    void updateIfValid() {
        if (auto WinPtr = windowWeakPtr.lock()) {
            WinPtr->dirty = true;
        }
    }
};

// ---------------------------------------------------------------------------
// Toolbar types
// ---------------------------------------------------------------------------

typedef enum {
    TB_BLUETOOTH  = (1 << 0),
    TB_WIFI       = (1 << 1),
    TB_RF         = (1 << 2),
    TB_OPTICAL    = (1 << 3),
    TB_FLASHLIGHT = (1 << 4),
    TB_BATT       = (1 << 5),
    TB_GYRO       = (1 << 6),
    TB_TEMP       = (1 << 7),
    TB_KEYS       = (1 << 8),
    TB_SDCARD     = (1 << 9),
    TB_SILENT     = (1 << 10),
} toolbar_items_t;

/* Thickness of the bar on every edge. 16 px icons, 4 px of pad. */
constexpr int TB_BAR_PX = 24;

typedef struct {
    bool tb_overlay;
    uint8_t tb_update_hz;
    uint8_t tb_rot;          // 0 top, 1 left, 2 bottom, 3 right
    bool showToolbar;
    bool disableTouch;
    bool expandsDownOnTap;
    s_bmp_t* ref_iconptrs[16];
    toolbar_items_t icons_shown;
    uint16_t color;
} toolbarconfig;

extern toolbarconfig g_defaultToolbarConfig;

// Toolbar is a Window. The old free functions remain for now;
// new code should use this so it gets style, clip, and the same draw path.
class Toolbar : public Window {
public:
    explicit Toolbar(const WindowCfg& cfg);
    void set_text(const char* text);
    void set_items(toolbar_items_t items);
    void apply(const toolbarconfig& cfg);
    void paint() override;
    /* Puts the title on the left of a top or bottom bar and the icons
       along the free edge. A side bar is icons only. */
    void layout_bar();
    void DrawToolBar();
private:
    toolbarconfig cfg_;
    ui_widget_t*  title_ = nullptr;
};


// ---------------------------------------------------------------------------
// WindowManager (singleton)
// ---------------------------------------------------------------------------

// Owns the window list, z-order, and the frame (UpdateAll).
// Does not own focus. appManager is the only writer of window_highlighted
// and of the focus raise. UpdateAll samples the focus epoch before drawing
// and acks that sample after, so a mid-frame focus waits for the next frame.
//
// Locking: one recursive mutex (lock_) guards `windows`, vis_cache, fs_state,
// the toolbar state and every window's geometry/layer/visibility. Every
// public method takes it, and so do Window::set_position/set_size/set_layer/
// claim_os_layer/set_visibility. UpdateAll holds it for the whole frame, so
// a frame never sees a half-done add, remove, reorder or move. Recursive
// because the API nests (make_window_fullscreen -> restore_from_fullscreen,
// unregisterWindow -> restore_from_fullscreen, set_layer from inside the
// window manager). Lock order: lock_ before Window::text_mtx; nothing that
// holds text_mtx may call into the window manager.
//
// Framebuffer: only the compositor task paints. core1 binds itself with
// bind_compositor_task(); UpdateAll from any other task only asks for a
// frame (request_frame) and returns.
class WindowManager {
public:
    static WindowManager& getInstance() {
        static WindowManager instance;
        return instance;
    }

    void DebugPrintWindowDOM() const;
    /* One frame. On the bound compositor task it paints; from any other
       task it is request_frame(force). Before a task is bound (boot) the
       caller paints. */
    void UpdateAll(bool force = false,
                   bool ToolbarUpdate = true,
                   bool repositionWindows = true,
                   bool draw_toolbar_ontop = true);
    /* The calling task becomes the only one that paints (core1_createData
       calls this once before its loop). */
    void bind_compositor_task();
    /* Any task: the next frame runs even if nothing is dirty; force also
       skips the frame-rate cap and repaints every window once. */
    void request_frame(bool force);

    /* RAII hold of the window manager lock. For code outside the window
       manager that has to read or change several windows as one step. */
    class Lock {
    public:
        explicit Lock(const WindowManager& wm) : wm_(wm) { wm_.lock(); }
        ~Lock() { wm_.unlock(); }
        Lock(const Lock&) = delete;
        Lock& operator=(const Lock&) = delete;
    private:
        const WindowManager& wm_;
    };
    void lock() const;
    void unlock() const;

    /* Removes null entries only. Hidden and suspended windows are kept:
       only unregisterWindow() removes a live window. */
    bool PruneDeadWindows();
    /* Layer rule: a window at layer 0 (BACKGROUND_LAYER) is moved to
       APP_LAYER_MIN and a warning is logged. Registering an already
       registered window returns false. */
    bool registerWindow(std::shared_ptr<Window> window);
    /* Removes the window from the list. If it is the fullscreen window,
       fullscreen ends first. */
    bool unregisterWindow(std::shared_ptr<Window> window);

    /* System background surface. Covers the whole screen, below all windows,
       never in vis_cache, so window_at() returns nullptr over it. It is not
       a window (see wenv_background.hpp).
       set_background() validates the config and hands it to the compositor
       task, which applies it (tile bake, field grid, curve conversion) at the
       start of the next UpdateAll() frame and repaints the whole screen.
       Any task. Returns ESP_ERR_INVALID_ARG for a bad config (logged). */
    esp_err_t set_background(const BackgroundCfg& cfg);
    /* The last config passed to set_background() (the default until then). */
    BackgroundCfg get_background() const;
    /* Theme for the background roles. Same hand-off as set_background(); the
       field grid is kept, only colors change. Windows keep their own
       ui_style_t and are not changed by this. Any task. */
    esp_err_t set_theme(const ui_style_t& theme);
    ui_style_t get_theme() const;
    /* Paint the background into one rect of the framebuffer, exactly as a
       full repaint would. Compositor task only (UpdateAll or a window's
       paint called from it), because it writes the framebuffer. Inside a
       window's paint it is cut to that window's clip like any other draw. A transparent
       panel calls this for its own rect before drawing its content, and can
       pass a palette from wenv_bg_palette() to tint the background.
       ESP_ERR_INVALID_STATE if there is no framebuffer. */
    esp_err_t draw_background_rect(int16_t x, int16_t y, int16_t w, int16_t h,
                                   const BgPalette* palette_override = nullptr);
    /* Mark a screen rect as exposed: the next frames repaint the background
       there and redraw the windows over it. Any task. */
    void invalidate_background_rect(int16_t x, int16_t y, int16_t w, int16_t h);
    /* Repaint the whole background and mark every window dirty. Used where
       everything changes (fullscreen start/end, new background, new theme). */
    void request_full_redraw();
    /* Exposure of a window that moved or changed size: old rect minus new
       rect becomes background damage. Called by Window::set_position(),
       Window::set_size() and the reposition/clamp code. */
    void invalidate_exposed(const WenvRect& old_rect, const WenvRect& new_rect);

    void ClampWinToArea(s_bounds_16u bounds, std::shared_ptr<Window> target);
    void ClampToArea(s_bounds_16u bounds, std::shared_ptr<Window> window, bool is_universal);

    WindowManager(const WindowManager&) = delete;
    WindowManager& operator=(const WindowManager&) = delete;

    // Toolbar
    void SetToolbarActive(bool on);
    void UpdateToolbar();
    void setToolbarRot(uint8_t new_rot);
    void addToolbarIco(s_bmp_t& icon);
    void RepositionAllWindows();
    void SortWindowsByZOrder();
    void SortWindowsByLayer();

    /* Visible-region cache. Rebuilt on every z-order change.
       Entries are top-to-bottom. A point is claimed by the first
       window whose rect contains it. Anything else is background. */
    struct VisRect {
        int x1, y1, x2, y2;          /* inclusive-exclusive */
        std::shared_ptr<Window> win;
    };
    void rebuild_vis_cache();
    void invalidate_vis_cache();
    std::shared_ptr<Window> window_at(int sx, int sy);

    /* Hit test. Returns the widget id under x,y (0 = none) and the window.
       The id is used later under the lock; the widget pointer is not. */
    uint16_t hit_element(int sx, int sy, std::shared_ptr<Window>* out_win);
    /* Sets focused on that widget and clears it on the rest of the tree. */
    void focus_widget(const std::shared_ptr<Window>& win, uint16_t id);
    /* Press or drag. A slider takes the x. A field takes focus on press.
       Returns 1 if a widget took the point. Holds the lock. */
    int pointer_control(int sx, int sy, int press);
    /* Character to the focused field (widget, else that window's canvas).
       8 or 127 deletes. Returns 1 if a field took it. */
    int field_putc(int ch);
    /* Bring a window to the front. Higher layer draws later. */
    void raise_to_front(std::shared_ptr<Window> win);
    void SetToolbarText(const char* text);
    void DrawToolBar();
    void ResetRepositioning() { windows_repositioned = false; }

    uint16_t GetAvailableWidth();
    uint16_t GetAvailableHeight();
    uint16_t GetToolbarOffset();

    /* Fullscreen is a draw filter. While it is active only the fullscreen
       window is drawn and hit-tested. Every other window stays registered and
       is set to WIN_VIS_SUSPENDED_BY_FULLSCREEN. The window must be
       registered first. Calling it for the current fullscreen window does
       nothing. Calling it for a different window ends the current fullscreen
       first. */
    void make_window_fullscreen(std::shared_ptr<Window> win);
    /* Ends fullscreen for `win`: puts back its layer, position, size and
       border, resumes only the windows that fullscreen suspended, restores
       the toolbar state from before, and repaints everything.
       ESP_ERR_INVALID_ARG for a null window, ESP_ERR_INVALID_STATE when
       `win` is not the fullscreen window (nothing changes then, so an app
       cannot end another app's fullscreen). */
    esp_err_t restore_from_fullscreen(std::shared_ptr<Window> win);
    void ResetTheRepositioning();

private:
    /* Sizes the toolbar window to TB_BAR_PX on the current edge. */
    void place_toolbar();
    /* The fullscreen window's state before make_window_fullscreen(). */
    struct SavedWindowState {
        uint16_t layer = 0;
        uint16_t x = 0;
        uint16_t y = 0;
        uint16_t w = 0;
        uint16_t h = 0;
        bool initial_borderless = false;
        bool current_borderless = false;
    };

    struct FullscreenState {
        bool was_toolbar_active = true;
        uint16_t old_clamped_w = 0;
        uint16_t old_clamped_h = 0;
        uint16_t old_toolbar_offset = 0;
        SavedWindowState saved;
        std::shared_ptr<Window> fullscreen_win = nullptr;
    };
    FullscreenState fs_state;

    /* The one rule for "does this window take part in this frame".
       Used by UpdateAll, rebuild_vis_cache and DebugPrintWindowDOM. */
    bool is_drawable(const std::shared_ptr<Window>& w) const;
    bool is_registered(const std::shared_ptr<Window>& w) const;

    /* Background surface. The compositor task (UpdateAll) owns bg_ and is
       the only code that renders it. Other tasks reach it only through
       bg_req_ (config and theme hand-off) and bg_damage_ (exposed rects),
       both guarded by spinlocks. */
    struct BackgroundRequest {
        mutable portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;   // locked by const getters too
        BackgroundCfg cfg;                 // last requested config
        ui_style_t    theme = ui_style_dark();   // default theme of the OS
        bool          cfg_pending   = false;
        bool          theme_pending = false;
    };
    BackgroundRequest bg_req_;
    WenvBackground    bg_;
    WenvBgDamage      bg_damage_;
    void apply_pending_background();
    /* Paint the background inside the current framebuffer clip, one rect
       per run of the clip mask. */
    esp_err_t paint_background_clip();
    /* Plan and paint one frame (lock held). Returns true if anything was
       painted. */
    bool compose_frame(bool force);

    /* Occlusion planner and the per-frame layer list (reused, no per-frame
       allocation once grown). */
    WenvCompositor compositor_;
    std::vector<WenvComposeLayer> frame_layers_;
    std::vector<std::shared_ptr<Window>> frame_windows_;

    mutable StaticSemaphore_t lock_buf_;
    SemaphoreHandle_t lock_ = nullptr;
    std::atomic<TaskHandle_t> compositor_task_{nullptr};
    std::atomic<bool> frame_requested_{false};
    std::atomic<bool> force_requested_{false};
    WmFrameCfg frame_cfg_ = wm_frame_cfg_default;
    uint32_t last_update_ms_ = 0;

    bool windows_repositioned = false;

    WindowManager();
    ~WindowManager();

    std::vector<std::shared_ptr<Window>> windows;
    std::vector<VisRect> vis_cache;

    toolbarconfig m_toolbarConfig;
    std::shared_ptr<Toolbar> toolbar_win_;
    std::string toolbar_text;
    bool tb_dirty = true;
    uint64_t last_toolbar_update = 0;
};

// Display-push task entry
void launchTHESTUPIDMOTHERFUCKINGPEICEOFSHITDISPLAYPUSHTASKFUCKYOU();

#endif // MAIN_OS_CODE_CORE_WINDOW_ENV_MWENV_HPP_
