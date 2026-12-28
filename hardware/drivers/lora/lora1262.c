#include "lora1262.h"
#include "hardware/wiring/wiring.h"
#include "esp_log.h"
#include "driver/spi_master.h"
#include "driver/gpio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <string.h>

/*
 * SX1262 on SPI2. SD owns the bus pins. This device has its own CS.
 * Why: a messenger needs send, receive, and a radio that stays in RX.
 * How: BUSY before every command. IRQ is read, not assumed.
 * Connection: hrs_lora.h. Pins in wiring.h.
 */
static const char* TAG = "lora";
static dev_sm_t s = DEV_SM_IDLE;
static spi_device_handle_t s_spi;
static int s_rssi, s_snr;

#define CMD_SET_SLEEP    0x84
#define CMD_SET_STANDBY  0x80
#define CMD_SET_TX       0x83
#define CMD_SET_RX       0x82
#define CMD_SET_FREQ     0x86
#define CMD_SET_PKTTYPE  0x8A
#define CMD_SET_TXPAR    0x8B
#define CMD_SET_BASE     0x8C
#define CMD_SET_MOD      0x8E
#define CMD_SET_PKTPAR   0x8F
#define CMD_WRITE_BUF    0x0E
#define CMD_READ_BUF     0x1E
#define CMD_GET_IRQ      0x12
#define CMD_CLR_IRQ      0x02
#define CMD_GET_RXSTAT   0x13
#define CMD_GET_PKTSTAT  0x15
#define CMD_GET_STATUS   0xC0
#define CMD_TX_CW        0xD1
#define CMD_CALIBRATE    0x89
#define CMD_CAL_IMAGE    0x98
#define CMD_SET_PA       0x95
#define CMD_SET_TCXO     0x97
#define CMD_SET_IRQ      0x08
#define CMD_FALLBACK     0x93

#define IRQ_TX_DONE 0x01
#define IRQ_RX_DONE 0x02

static void wait_busy(void) {
    for (int i = 0; i < 2000; ++i) {
        if (gpio_get_level(LORA_BUSY) == 0) return;
        vTaskDelay(1);
    }
}

static esp_err_t xfer(uint8_t op, const uint8_t* tx, uint8_t* rx, size_t n) {
    wait_busy();
    uint8_t tbuf[272] = { op };
    uint8_t rbuf[272];
    if (tx && n) memcpy(tbuf + 1, tx, n);
    spi_transaction_t tr = { .length = (1 + n) * 8, .tx_buffer = tbuf, .rx_buffer = rbuf };
    esp_err_t e = spi_device_transmit(s_spi, &tr);
    if (e == ESP_OK && rx) memcpy(rx, rbuf, 1 + n);
    return e;
}

static esp_err_t ensure_bus(void) {
    if (s_spi) return ESP_OK;
    spi_bus_config_t bus = {
        .mosi_io_num = SD_MOSI,
        .miso_io_num = SD_MISO,
        .sclk_io_num = SD_SCK,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
    };
    /* Already inited by the SD stage is fine. */
    spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO);
    spi_device_interface_config_t dev = {
        .clock_speed_hz = 2000000,
        .mode = 0,
        .spics_io_num = LORA_CS,
        .queue_size = 1,
    };
    return spi_bus_add_device(SPI2_HOST, &dev, &s_spi);
}

static void set_freq(uint32_t hz) {
    uint64_t f = ((uint64_t)hz << 25) / 32000000ULL;
    uint8_t b[4] = { (uint8_t)(f >> 24), (uint8_t)(f >> 16), (uint8_t)(f >> 8), (uint8_t)f };
    xfer(CMD_SET_FREQ, b, NULL, 4);
}

static int pin_blocked(gpio_num_t p)
{
    /* 10-13 are the panel on this board. NC is not named yet. */
    return p == GPIO_NUM_NC || (p >= 10 && p <= 13);
}

esp_err_t lora1262_probe(void* ctx) {
    (void)ctx;
    if (pin_blocked(LORA_CS) || pin_blocked(LORA_RST) ||
        pin_blocked(LORA_BUSY) || pin_blocked(LORA_DIO1)) {
        ESP_LOGW(TAG, "pins unknown or on the panel; not armed");
        return ESP_ERR_NOT_FOUND;
    }
    s = DEV_SM_PROBE;
    gpio_set_direction(LORA_RST, GPIO_MODE_OUTPUT);
    gpio_set_direction(LORA_CS, GPIO_MODE_OUTPUT);
    gpio_set_direction(LORA_BUSY, GPIO_MODE_INPUT);
    gpio_set_direction(LORA_DIO1, GPIO_MODE_INPUT);
    gpio_set_level(LORA_RST, 0);
    vTaskDelay(pdMS_TO_TICKS(2));
    gpio_set_level(LORA_RST, 1);
    vTaskDelay(pdMS_TO_TICKS(5));
    if (ensure_bus() != ESP_OK) { s = DEV_SM_ERROR; return ESP_ERR_NOT_FOUND; }
    uint8_t rx[2] = {0};
    if (xfer(CMD_GET_STATUS, NULL, rx, 1) != ESP_OK || ((rx[1] >> 4) & 7) == 0) {
        s = DEV_SM_ERROR; return ESP_ERR_NOT_FOUND;
    }
    s = DEV_SM_READY;
    lora1262_config(915000000, 7, 125000);
    ESP_LOGI(TAG, "up, status 0x%02x", rx[1]);
    return ESP_OK;
}

esp_err_t lora1262_set_standby(void) {
    if (s != DEV_SM_READY) return ESP_ERR_INVALID_STATE;
    uint8_t m = 0x00;
    return xfer(CMD_SET_STANDBY, &m, NULL, 1);
}

esp_err_t lora1262_config(uint32_t freq_hz, uint8_t sf, uint32_t bw_hz) {
    if (s != DEV_SM_READY) return ESP_ERR_INVALID_STATE;
    lora1262_set_standby();
    /* NiceRF module has a TCXO. Without this the chip has no clock. */
    uint8_t tcxo[4] = { 0x02, 0x00, 0x64, 0x00 }; /* 1.8 V, 5 ms */
    xfer(CMD_SET_TCXO, tcxo, NULL, 4);
    vTaskDelay(pdMS_TO_TICKS(5));
    uint8_t cal = 0x7F; xfer(CMD_CALIBRATE, &cal, NULL, 1);
    vTaskDelay(pdMS_TO_TICKS(5));
    /* Image cal for 902-928. Datasheet table. */
    uint8_t img[2] = { 0xE1, 0xE9 };
    xfer(CMD_CAL_IMAGE, img, NULL, 2);
    uint8_t lora = 0x01; xfer(CMD_SET_PKTTYPE, &lora, NULL, 1);
    /* SX1262 PA. Without SetPaConfig, SetTxParams does nothing useful. */
    uint8_t pa[4] = { 0x04, 0x07, 0x00, 0x01 };
    xfer(CMD_SET_PA, pa, NULL, 4);
    set_freq(freq_hz);
    uint8_t bw = 0x04; /* 125 kHz */
    if (bw_hz >= 500000) bw = 0x06;
    else if (bw_hz >= 250000) bw = 0x05;
    if (sf < 5) sf = 5;
    if (sf > 12) sf = 12;
    uint8_t mod[4] = { sf, bw, 0x01, 0x00 }; /* sf, bw, cr 4/5, no ldro */
    xfer(CMD_SET_MOD, mod, NULL, 4);
    uint8_t txp[2] = { 0x16, 0x04 }; /* +22 dBm, ramp 200 us */
    xfer(CMD_SET_TXPAR, txp, NULL, 2);
    uint8_t base[2] = { 0x00, 0x00 };
    xfer(CMD_SET_BASE, base, NULL, 2);
    uint8_t pkt[6] = { 0x00, 0x08, 0x00, 0xFF, 0x01, 0x00 }; /* preamble 8, explicit, crc */
    xfer(CMD_SET_PKTPAR, pkt, NULL, 6);
    uint8_t irq[8] = { 0x00, 0x03, 0x00, 0x03, 0x00, 0x00, 0x00, 0x00 };
    xfer(CMD_SET_IRQ, irq, NULL, 8); /* TX done and RX done on DIO1 */
    uint8_t fb = 0x20; xfer(CMD_FALLBACK, &fb, NULL, 1); /* standby RC */
    uint8_t clr[2] = { 0xFF, 0xFF };
    xfer(CMD_CLR_IRQ, clr, NULL, 2);
    return ESP_OK;
}

static esp_err_t load_and_tx(const uint8_t* payload, size_t n)
{
    lora1262_set_standby();
    uint8_t wr[260] = { 0x00 };
    memcpy(wr + 1, payload, n);
    if (xfer(CMD_WRITE_BUF, wr, NULL, 1 + n) != ESP_OK) return ESP_FAIL;
    uint8_t pkt[6] = { 0x00, 0x08, 0x00, (uint8_t)n, 0x01, 0x00 };
    xfer(CMD_SET_PKTPAR, pkt, NULL, 6);
    uint8_t tx[3] = { 0x00, 0x00, 0x00 };
    return xfer(CMD_SET_TX, tx, NULL, 3);
}

esp_err_t lora1262_send_arm(const uint8_t* payload, size_t n)
{
    if (s != DEV_SM_READY || !payload || n == 0 || n > 255) return ESP_ERR_INVALID_ARG;
    return load_and_tx(payload, n);
}

int lora1262_tx_done(void)
{
    uint8_t irq[3] = {0};
    if (s != DEV_SM_READY) return 0;
    xfer(CMD_GET_IRQ, NULL, irq, 2);
    if (!(irq[2] & IRQ_TX_DONE)) return 0;
    uint8_t clr[2] = { 0xFF, 0xFF };
    xfer(CMD_CLR_IRQ, clr, NULL, 2);
    return 1;
}

esp_err_t lora1262_send(const uint8_t* payload, size_t n) {
    if (s != DEV_SM_READY || !payload || n == 0 || n > 255) return ESP_ERR_INVALID_ARG;
    if (load_and_tx(payload, n) != ESP_OK) return ESP_FAIL;
    for (int i = 0; i < 200; ++i) {
        if (lora1262_tx_done()) return ESP_OK;
        vTaskDelay(pdMS_TO_TICKS(5));
    }
    return ESP_ERR_TIMEOUT;
}

static esp_err_t read_packet(uint8_t* buf, size_t cap, size_t* got) {
    uint8_t st[3] = {0};
    xfer(CMD_GET_RXSTAT, NULL, st, 2);
    uint8_t len = st[2];
    uint8_t off = st[1];
    if (len > cap) len = (uint8_t)cap;
    uint8_t rd[260] = { off, 0x00 };
    uint8_t rx[260];
    if (xfer(CMD_READ_BUF, rd, rx, 2 + len) != ESP_OK) return ESP_FAIL;
    memcpy(buf, rx + 3, len); /* opcode, offset, status, data */
    if (got) *got = len;
    uint8_t ps[4] = {0};
    xfer(CMD_GET_PKTSTAT, NULL, ps, 3);
    s_rssi = -ps[2] / 2;
    s_snr = (int8_t)ps[3] / 4;
    uint8_t clr[2] = { 0xFF, 0xFF };
    xfer(CMD_CLR_IRQ, clr, NULL, 2);
    return ESP_OK;
}

esp_err_t lora1262_recv(uint8_t* buf, size_t cap, size_t* got, uint32_t timeout_ms) {
    if (s != DEV_SM_READY || !buf) return ESP_ERR_INVALID_ARG;
    if (got) *got = 0;
    uint8_t rx[3] = { 0xFF, 0xFF, 0xFF }; /* no timeout */
    xfer(CMD_SET_RX, rx, NULL, 3);
    uint32_t waited = 0;
    while (waited < timeout_ms) {
        uint8_t irq[3] = {0};
        xfer(CMD_GET_IRQ, NULL, irq, 2);
        if (irq[2] & IRQ_RX_DONE) return read_packet(buf, cap, got);
        vTaskDelay(pdMS_TO_TICKS(10));
        waited += 10;
    }
    return ESP_ERR_TIMEOUT;
}

esp_err_t lora1262_rx_continuous(void) {
    if (s != DEV_SM_READY) return ESP_ERR_INVALID_STATE;
    uint8_t rx[3] = { 0xFF, 0xFF, 0xFF };
    return xfer(CMD_SET_RX, rx, NULL, 3);
}

esp_err_t lora1262_poll(uint8_t* buf, size_t cap, size_t* got) {
    if (s != DEV_SM_READY || !buf) return ESP_ERR_INVALID_ARG;
    uint8_t irq[3] = {0};
    xfer(CMD_GET_IRQ, NULL, irq, 2);
    if (!(irq[2] & IRQ_RX_DONE)) { if (got) *got = 0; return ESP_ERR_NOT_FOUND; }
    return read_packet(buf, cap, got);
}

esp_err_t lora1262_tx_continuous(void) {
    if (s != DEV_SM_READY) return ESP_ERR_INVALID_STATE;
    lora1262_set_standby();
    return xfer(CMD_TX_CW, NULL, NULL, 0);
}

int lora1262_rssi(void) { return s_rssi; }
int lora1262_snr(void) { return s_snr; }
dev_sm_t lora1262_state(void) { return s; }
