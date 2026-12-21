/*
 * st7789v2.c - ST7789V2 panel driver. Panel only: see st7789v2.h.
 * This file used to hold the framebuffer and drawing code too; those
 * moved to hardware/drivers/lcd/fb. History and reasons: st7789v2_notes.md.
 */
#include "st7789v2.h"

#include <string.h>
#include "esp_log.h"
#include "driver/gpio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "hardware/wiring/wiring.h"
#include "hardware/drivers/lcd/fb/lcd_color.h"
#include "hardware/drivers/lcd/lcd_spi_io/lcd_spi_io.h"
#include "st7789v2_cmds.h"

static const char* TAG = "st7789v2";

/* Panel GRAM is 240 x 320; the glass shows 240 x 280. */
#define ST7789V2_GRAM_W 240
#define ST7789V2_GRAM_H 320
#define ST7789V2_INIT_MAX_PARAMS 14
#define ST7789V2_WINDOW_PARAM_BYTES 4
#define ST7789V2_GPIO_LOW  0
#define ST7789V2_GPIO_HIGH 1
#define ST7789V2_BL_ON     1
/* 80 MHz APB / 2. In spec: TSCYCW min 16 ns allows 62.5 MHz. */
#define ST7789V2_SPI_CLOCK_IN_SPEC_HZ   40000000u
/* APB 80 MHz direct (any request above 60 MHz). ~28 % over spec. */
#define ST7789V2_SPI_CLOCK_OVERCLOCK_HZ 80000000u
#define ST7789V2_HZ_PER_KHZ             1000u

const st7789v2_cfg_t st7789v2_cfg_default = {
    .host          = SPI3_HOST,          /* the LCD has SPI3 to itself; SD is on SPI2 */
    .pin_mosi      = SPI_MOSI,
    .pin_sclk      = SPI_CLK,
    .pin_cs        = SPI_CS_LCD,
    .pin_dc        = LCD_DC,
    .pin_rst       = LCD_RST,
    .pin_bl        = lcd_BL,
    /* ST7789V2 datasheet, 7.4 serial interface timing: write cycle TSCYCW
       min 16 ns -> 62.5 MHz max. The S3 SPI master clock is 80 MHz / n, so
       the fastest in-spec choice is 80 / 2 = 40 MHz. (The old 76 MHz request
       was rounded up to 80 MHz by spi_ll_master_cal_clock: out of spec.) */
    .spi_clock_hz  = ST7789V2_SPI_CLOCK_IN_SPEC_HZ,
    /* Overclock: the S3 SPI source is APB 80 MHz. spi_ll_master_cal_clock()
       only divides it by whole n (80/2, 80/3, ...), except that a request
       above 60 MHz is not divided at all and runs at 80 MHz. So 60 MHz
       cannot be had: asking for 60 gives 40, asking above 60 gives 80.
       80 MHz is 28 % over the 62.5 MHz datasheet limit. Off by default. */
    .spi_overclock_hz = ST7789V2_SPI_CLOCK_OVERCLOCK_HZ,
    .allow_overclock  = false,           /* default: in spec (40 MHz) */
    .spi_mode      = 0,                  /* CPOL 0, CPHA 0 */
    .x_offset      = 0,                  // usually 0 for 240×320 panels centered
    .y_offset      = 20,                 // 320-280 = 40 → 20 top/bottom centering
    /* 4800 B = 10 full rows. Per-transaction setup is ~20 us against
       ~0.96 ms of wire time at 40 MHz, about 2 %. Two buffers = 9.4 KB of
       internal DMA RAM. */
    .staging_bytes = SCREEN_W * sizeof(uint16_t) * 10,
    .staging_count = 2,                  /* ping-pong: gather one while the other is on the wire */
    .byte_order    = ST7789V2_BYTE_ORDER_BIG_ENDIAN,   /* current behavior; LE is untested */
    .madctl        = 0x00,               /* portrait, RGB order, no mirroring */
    .subpixel_order = SUBPIXEL_ORDER_RGB, /* unverified physical stripe order (see structs_st7789v2.h) */
    .reset_low_ms    = 20,               /* datasheet min 10 us; 20 ms as before */
    .reset_wait_ms   = 120,              /* datasheet: 120 ms after reset before SLPOUT */
    .swreset_wait_ms = 150,              /* datasheet min 120 ms after SWRESET; 150 as before */
    .slpout_wait_ms  = 120,              /* datasheet: 120 ms after SLPOUT (5 ms for commands) */
    .invon_wait_ms   = 10,               /* as before */
    .dispon_wait_ms  = 120,              /* as before */
    .clear_color     = 0x0000,           /* black (same in either byte order) */
};

_Static_assert(ST7789V2_BYTE_ORDER_COUNT == 2, "update byte order handling");

static st7789v2_cfg_t s_cfg;
static bool           s_cfg_set = false;
/* Set by st7789v2_set_allow_overclock() (from al_scr). Overrides the cfg field. */
static bool           s_overclock_override_set = false;
static bool           s_overclock_override = false;
static lcd_spi_io_t   s_io;
static dev_sm_t       s_state = DEV_SM_IDLE;

typedef struct {
    uint8_t  cmd;
    uint8_t  n;
    uint8_t  p[ST7789V2_INIT_MAX_PARAMS];
} st7789v2_init_cmd_t;

/* Panel tuning from the old lcd_init_simple(), unchanged. Waveshare's
   sequence for this module differs in VCOM and gamma; see ashtodo.md. */
static const st7789v2_init_cmd_t s_init_tuning[] = {
    { ST7789V2_PORCTRL,   5,  {0x0C, 0x0C, 0x00, 0x33, 0x33} },
    { ST7789V2_GCTRL,     1,  {0x35} },
    { ST7789V2_VCOMS,     1,  {0x1F} },
    { ST7789V2_LCMCTRL,   1,  {0x2C} },
    { ST7789V2_VDVVRHEN,  1,  {0x01} },
    { ST7789V2_VRHS,      1,  {0x12} },
    { ST7789V2_VDVS,      1,  {0x20} },
    { ST7789V2_FRCTRL2,   1,  {0x0F} },
    { ST7789V2_PWCTRL1,   2,  {0xA4, 0xA1} },
    { ST7789V2_PVGAMCTRL, 14, {0xD0, 0x08, 0x11, 0x08, 0x0C, 0x15, 0x39, 0x33,  // positive gamma
                               0x50, 0x36, 0x13, 0x14, 0x29, 0x2D} },
    { ST7789V2_NVGAMCTRL, 14, {0xD0, 0x08, 0x10, 0x08, 0x06, 0x06, 0x39, 0x44,  // negative gamma
                               0x51, 0x0B, 0x16, 0x14, 0x2F, 0x31} },
};

static const st7789v2_cfg_t* cfg(void)
{
    return s_cfg_set ? &s_cfg : &st7789v2_cfg_default;
}

static void delay_ms(uint32_t ms)
{
    /* Round up: pdMS_TO_TICKS rounds down, and at 100 Hz a short wait
       would become no wait at all. */
    TickType_t t = pdMS_TO_TICKS(ms);
    if (ms > 0 && t == 0) t = 1;
    vTaskDelay(t);
}

esp_err_t st7789v2_configure(const st7789v2_cfg_t* c)
{
    if (s_io.open) return ESP_ERR_INVALID_STATE;
    if (c) {
        if ((unsigned)c->byte_order >= ST7789V2_BYTE_ORDER_COUNT) return ESP_ERR_INVALID_ARG;
        if ((unsigned)c->subpixel_order >= SUBPIXEL_ORDER_COUNT) return ESP_ERR_INVALID_ARG;
        s_cfg = *c;
        s_cfg_set = true;
    } else {
        s_cfg_set = false;
    }
    return ESP_OK;
}

const st7789v2_cfg_t* st7789v2_get_cfg(void)
{
    return cfg();
}

dev_sm_t st7789v2_state(void)
{
    return s_state;
}

esp_err_t probe_st7789(void* ctx)
{
    (void)ctx;
    /* The panel cannot answer an ID read. The init state is the answer.
       Not-finished is not absent: the boot probe runs before init. */
    switch (s_state) {
        case DEV_SM_READY:
        case DEV_SM_SLEEP:
            return ESP_OK;
        case DEV_SM_ERROR:
            return ESP_FAIL;
        case DEV_SM_IDLE:
        case DEV_SM_PROBE:
        default:
            return ESP_ERR_NOT_FINISHED;
    }
}

static bool overclock_allowed(void)
{
    return s_overclock_override_set ? s_overclock_override : cfg()->allow_overclock;
}

static uint32_t wanted_clock_hz(void)
{
    const st7789v2_cfg_t* c = cfg();
    return overclock_allowed() ? c->spi_overclock_hz : c->spi_clock_hz;
}

esp_err_t st7789v2_set_allow_overclock(bool allow)
{
    const bool before = overclock_allowed();
    s_overclock_override_set = true;
    s_overclock_override = allow;
    if (!s_io.open || before == overclock_allowed()) return ESP_OK;
    /* Already attached (the SPI boot stage attaches before the screen is
       selected): change the clock on the live device. */
    esp_err_t err = lcd_spi_io_set_clock(&s_io, wanted_clock_hz());
    if (err != ESP_OK) {
        s_overclock_override = before;
        ESP_LOGE(TAG, "overclock %s: %s", allow ? "on" : "off", esp_err_to_name(err));
    }
    return err;
}

bool st7789v2_get_allow_overclock(void)
{
    return overclock_allowed();
}

/* ScreenDriver.get_subpixel_order (al_scr). */
subpixel_order_t st7789v2_get_subpixel_order(void)
{
    return cfg()->subpixel_order;
}

esp_err_t st7789v2_attach(void)
{
    if (s_io.open) return ESP_OK;
    const st7789v2_cfg_t* c = cfg();

    gpio_config_t io = {
        .pin_bit_mask = (1ULL << c->pin_rst) | (1ULL << c->pin_bl),
        .mode = GPIO_MODE_OUTPUT,
    };
    esp_err_t err = gpio_config(&io);
    if (err != ESP_OK) return err;
    gpio_set_level(c->pin_rst, ST7789V2_GPIO_HIGH);

    const lcd_spi_io_cfg_t ioc = {
        .host = c->host,
        .pin_mosi = c->pin_mosi,
        .pin_sclk = c->pin_sclk,
        .pin_cs = c->pin_cs,
        .pin_dc = c->pin_dc,
        .clock_hz = wanted_clock_hz(),
        .spi_mode = c->spi_mode,
        .staging_bytes = c->staging_bytes,
        .staging_count = c->staging_count,
        .init_bus = true,
    };
    err = lcd_spi_io_open(&s_io, &ioc);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "attach: %s", esp_err_to_name(err));
        s_state = DEV_SM_ERROR;
        return err;
    }
    s_state = DEV_SM_PROBE;   /* attached, not initialized */
    return ESP_OK;
}

esp_err_t st7789v2_detach(void)
{
    esp_err_t err = lcd_spi_io_close(&s_io);
    s_state = DEV_SM_IDLE;
    return err;
}

esp_err_t st7789v2_select(void)
{
    switch (cfg()->byte_order) {
        case ST7789V2_BYTE_ORDER_BIG_ENDIAN:    lcd_set_byteswap(true);  return ESP_OK;
        case ST7789V2_BYTE_ORDER_LITTLE_ENDIAN: lcd_set_byteswap(false); return ESP_OK;
        default:
            ESP_LOGE(TAG, "unknown byte order %d", (int)cfg()->byte_order);
            return ESP_ERR_INVALID_ARG;
    }
}

static esp_err_t ramctrl_p2(uint8_t* out)
{
    switch (cfg()->byte_order) {
        case ST7789V2_BYTE_ORDER_BIG_ENDIAN:
            *out = ST7789V2_RAMCTRL_P2_BASE;
            return ESP_OK;
        case ST7789V2_BYTE_ORDER_LITTLE_ENDIAN:
            *out = ST7789V2_RAMCTRL_P2_BASE | ST7789V2_RAMCTRL_P2_LITTLE_ENDIAN;
            return ESP_OK;
        default:
            ESP_LOGE(TAG, "unknown byte order %d", (int)cfg()->byte_order);
            return ESP_ERR_INVALID_ARG;
    }
}

/* CASET + RASET + RAMWR for a GRAM window (inclusive), CS kept low for data. */
static esp_err_t set_window_gram(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1)
{
    uint8_t p[ST7789V2_WINDOW_PARAM_BYTES] = { x0 >> 8, x0 & 0xFF, x1 >> 8, x1 & 0xFF };
    esp_err_t err = lcd_spi_io_cmd(&s_io, ST7789V2_CASET, p, sizeof(p), false);
    if (err != ESP_OK) return err;
    p[0] = y0 >> 8; p[1] = y0 & 0xFF; p[2] = y1 >> 8; p[3] = y1 & 0xFF;
    err = lcd_spi_io_cmd(&s_io, ST7789V2_RASET, p, sizeof(p), false);
    if (err != ESP_OK) return err;
    return lcd_spi_io_cmd(&s_io, ST7789V2_RAMWR, NULL, 0, true);
}

static esp_err_t init_sequence(void)
{
    const st7789v2_cfg_t* c = cfg();
    esp_err_t err;
#define ST_TRY(x) do { err = (x); if (err != ESP_OK) return err; } while (0)
    uint8_t p1 = 0;

    ST_TRY(lcd_spi_io_cmd(&s_io, ST7789V2_SWRESET, NULL, 0, false));      // Software reset
    delay_ms(c->swreset_wait_ms);
    ST_TRY(lcd_spi_io_cmd(&s_io, ST7789V2_SLPOUT, NULL, 0, false));       // Sleep out
    delay_ms(c->slpout_wait_ms);

    p1 = ST7789V2_COLMOD_RGB565;
    ST_TRY(lcd_spi_io_cmd(&s_io, ST7789V2_COLMOD, &p1, 1, false));        // 16-bit color
    ST_TRY(lcd_spi_io_cmd(&s_io, ST7789V2_MADCTL, &c->madctl, 1, false)); // Memory data access control

    uint8_t ram[2] = { ST7789V2_RAMCTRL_P1_MCU, 0 };
    ST_TRY(ramctrl_p2(&ram[1]));
    ST_TRY(lcd_spi_io_cmd(&s_io, ST7789V2_RAMCTRL, ram, sizeof(ram), false));

    for (size_t i = 0; i < sizeof(s_init_tuning) / sizeof(s_init_tuning[0]); ++i) {
        ST_TRY(lcd_spi_io_cmd(&s_io, s_init_tuning[i].cmd, s_init_tuning[i].p,
                              s_init_tuning[i].n, false));
    }

    ST_TRY(lcd_spi_io_cmd(&s_io, ST7789V2_INVON, NULL, 0, false));        // Inversion on
    delay_ms(c->invon_wait_ms);

    /* Clear the whole GRAM before DISPON, so power-up garbage is never shown. */
    ST_TRY(set_window_gram(0, 0, ST7789V2_GRAM_W - 1, ST7789V2_GRAM_H - 1));
    ST_TRY(lcd_spi_io_stream_fill(&s_io, c->clear_color,
                                  (size_t)ST7789V2_GRAM_W * ST7789V2_GRAM_H));

    ST_TRY(lcd_spi_io_cmd(&s_io, ST7789V2_DISPON, NULL, 0, false));       // Display on
    delay_ms(c->dispon_wait_ms);
#undef ST_TRY
    return ESP_OK;
}

esp_err_t st7789v2_init(void)
{
    esp_err_t err = st7789v2_attach();
    if (err != ESP_OK) return err;
    const st7789v2_cfg_t* c = cfg();

    gpio_set_level(c->pin_rst, ST7789V2_GPIO_LOW);
    delay_ms(c->reset_low_ms);
    gpio_set_level(c->pin_rst, ST7789V2_GPIO_HIGH);
    delay_ms(c->reset_wait_ms);

    err = lcd_spi_io_begin(&s_io);
    if (err == ESP_OK) {
        err = init_sequence();
        esp_err_t end = lcd_spi_io_end(&s_io);
        if (err == ESP_OK) err = end;
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "init failed: %s", esp_err_to_name(err));
        s_state = DEV_SM_ERROR;
        return err;
    }
    gpio_set_level(c->pin_bl, ST7789V2_BL_ON);
    s_state = DEV_SM_READY;
    ESP_LOGI(TAG, "ready: SPI %u kHz (asked %u, overclock %s)",
             (unsigned)(lcd_spi_io_actual_hz(&s_io) / ST7789V2_HZ_PER_KHZ),
             (unsigned)(wanted_clock_hz() / ST7789V2_HZ_PER_KHZ),
             overclock_allowed() ? "on" : "off");
    return ESP_OK;
}

esp_err_t st7789v2_send_runs(const uint16_t* front, const fb_run_t* runs, uint16_t n_runs)
{
    if (s_state != DEV_SM_READY) return ESP_ERR_INVALID_STATE;
    if (!front || (n_runs && !runs)) return ESP_ERR_INVALID_ARG;
    const st7789v2_cfg_t* c = cfg();

    esp_err_t err = lcd_spi_io_begin(&s_io);
    if (err != ESP_OK) return err;
    for (uint16_t i = 0; i < n_runs && err == ESP_OK; ++i) {
        const fb_run_t* r = &runs[i];
        if (r->x1 >= SCREEN_W || r->y1 >= SCREEN_H || r->x0 > r->x1 || r->y0 > r->y1) {
            ESP_LOGE(TAG, "bad run %u: %u,%u..%u,%u", i, r->x0, r->y0, r->x1, r->y1);
            err = ESP_ERR_INVALID_ARG;
            break;
        }
        err = set_window_gram(r->x0 + c->x_offset, r->y0 + c->y_offset,
                              r->x1 + c->x_offset, r->y1 + c->y_offset);
        if (err == ESP_OK)
            err = lcd_spi_io_stream_rect(&s_io, front, SCREEN_W, r->x0, r->y0, r->x1, r->y1);
    }
    esp_err_t end = lcd_spi_io_end(&s_io);
    return err != ESP_OK ? err : end;
}//OKAY I RAN this through grok, and i really, really hope that fixes it. 
//oh ai bad!! ai bad!!! ai is gambling!!! yeah?! well i have nothing left, nothing left but gambling
