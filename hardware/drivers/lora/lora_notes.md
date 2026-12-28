December 28, 2026, 15:25 CST
-overall goal: stop the radio probe from driving the panel pins
-what specific changes you performed in this update: `LORA_CS`, `LORA_RST`, `LORA_BUSY`, and `LORA_DIO1` are `GPIO_NUM_NC`. The probe returns not-found, without touching a pin, when any of those is NC or is GPIO 10 through 13.
-why: those four numbers were the panel. The real radio pins are not named. Arming them would fight the display.
