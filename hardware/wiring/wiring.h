#ifndef WIRING_H
#define WIRING_H
//conf for wiring
#pragma once
//device chip, esp32-s3
//http://wiki.fluidnc.com/en/hardware/ESP32-S3_Pin_Reference

//orange wire cs yellow wire clk

#define lcd_BL   GPIO_NUM_1




#define SPI_SCK   GPIO_NUM_12 
/*/may aslo be called clk*/
#define SPI_CLK GPIO_NUM_12 
/*/UGH*/


//spi- in/out

#define SPI_MOSI  GPIO_NUM_11
//aster out slave in
#define SPI_DIN GPIO_NUM_11


#define SPI_MISO  GPIO_NUM_13
//master in slave out (miso means output from "slave" device. "slave device" is older terminology for data output device)
//this device provides data out to microcontroller


#define BUZZER_PIN GPIO_NUM_2


//spi needs seperate cs for each chip 
//#define SPI_CS_NFC GPIO_NUM_10 
//PN532
#define SPI_CS_LCD GPIO_NUM_10
//#define SPI_CS_RADIO //cc1101 chipset 
#define SPI_CS_SD GPIO_NUM_6 
//generic sdcard on g6


#define LED_PIN GPIO_NUM_48
//i2c pins
//hardware known connected: MAX30102 HR/SpO2, BMA400 accelerometer (0x14/0x15)
//ic2 is on 8 and 9 but defined elsewhere
//if i read the data right these are also acessable by the ulp co-proscessor
// I2C config — choose free GPIOs that don't conflict with your SPI/encoders/LCD
//#define I2C_PORT        I2C_NUM_1     // or I2C_NUM_1 if port 0 is used elsewhere
#define I2C_FREQ_HZ 100000       // 

// BMA400 INT1 pin for shake-to-wake. Set to the real GPIO when board wiring is known.
// #define BMA400_INT1_PIN GPIO_NUM_XX

//other pins
//#define IRQ 16 //notify from input devices
#define SD_MISO GPIO_NUM_16 
#define spi2_in_sd GPIO_NUM_16

#define SD_MOSI GPIO_NUM_15
#define spi2_out_sd GPIO_NUM_15

#define LCD_DC GPIO_NUM_4
#define LCD_RST GPIO_NUM_5
#define LCD_BACKLIGHT GPIO_NUM_1 
//#define NFC_RST_PIN GPIO_NUM_15 
//uhhhhhhhhhhh
#define SD_SCK GPIO_NUM_17

// LCD is on SPI3_HOST (MOSI 11, CLK 12, CS 10), its own bus; the SD card is on SPI2_HOST.
// Pins and clock live in st7789v2_cfg_default (hardware/drivers/lcd/st7789v2/st7789v2.c).

// Separate bus for SD:


#define NEOPIXEL_PIN GPIO_NUM_48 

//warning undefined
#define IR_IO_Pin GPIO_NUM_46

//you may be wondering why i'm abstracting this. keep wondering. 

#define million 1000000

/*
void StartSPI() {
  //SPI.begin(SPI_SCK, SPI_MISO, SPI_MOSI);
  spiBus.begin(SPI_SCK, SPI_MISO, SPI_MOSI);
}*/

//msc hardware configurations
//todo: change that, the new screen is a lcd with bigger dims and 80mhz support i think0

#define SCREEN_W 240
#define SCREEN_H 280
#define X_OFFSET 0
#define Y_OFFSET 20
#define CHUNK_SIZE 4096 //lol
 //max the esp can reliably handle hardware wise is roughly 4kib, but this should be lowered a bit to make it safer



#define SPI_FREQUENCY 40*million 
#define SPI_FREQUENCY_LCD 80*million //unused. the LCD clock is st7789v2_cfg_default.spi_clock_hz (40 MHz; 80 MHz is over the ST7789V2's 62.5 MHz limit)
 //used for spi burst mode things 

//custom hal. bloat is BAD (shocker) but this is arduino ide so we have to take off the baby shoes because pio is evil makefile hell
#define FGPIO_HIGH(pin) REG_WRITE(GPIO_OUT_W1TS_REG, BIT(pin))
#define FGPIO_LOW(pin)  REG_WRITE(GPIO_OUT_W1TC_REG, BIT(pin))
//hardware testing subsection


// American CRT mono RCA (crt_rm). D0/D1 are the jack. WR and D2-D7 stay open.
// GPIO 3, 26, 27, 28, 38, 39, 40, 41, 47. Do not reuse while crt_rm is inited.

//x axis,sel
#define ENCODER0_CLK_PIN GPIO_NUM_42
#define ENCODER0_DT_PIN  GPIO_NUM_14
#define ENCODER0_SW_PIN  GPIO_NUM_7

//y axis, back

#define ENCODER1_CLK_PIN GPIO_NUM_21
#define ENCODER1_DT_PIN  GPIO_NUM_13
#define ENCODER1_SW_PIN  GPIO_NUM_18

//we need to ensure the encoders are on input-only pins, so we don't use ouput only pins

//periphrials
//#define PWR_NFC 45 //this gipo can't be used on boot, which is why i got ts right here for nfc which will only be powered after boot. also we don't have the hardware for that rn but whateves

#define IR_INPUT_PIN GPIO_NUM_46 
//input-only and must be used only after boot - it is a strapping pin primarily used for boot mode configuration and enabling/disabling ROM messages during booting

//some warnings:

//usb hardware occupies gipo 19 and 20









#endif

/* LoRa1262 shares SPI2 with the card. CS, RST, BUSY, and DIO1 are not
   named. GPIO 10-13 are the panel. NC means the probe does not touch them. */
#define LORA_CS   GPIO_NUM_NC
#define LORA_RST  GPIO_NUM_NC
#define LORA_BUSY GPIO_NUM_NC
#define LORA_DIO1 GPIO_NUM_NC

/* Next spin. TP4056 CE is active low. MAX17048 is the gauge.
   Buzzer is a GPIO. Set to the real pins when the board is revised. */
#define CHARGE_CE   GPIO_NUM_NC
#define CHARGE_BEEP GPIO_NUM_NC
#define GAUGE_ALERT GPIO_NUM_NC
