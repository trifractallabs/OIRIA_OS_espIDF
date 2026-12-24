#pragma once
#include <stdbool.h>
#include <stdint.h>

// Start the BLE peripheral. Advertises as "Oiria".
// No-op if CONFIG_BT_ENABLED is off.
void ble_link_start(void);

// True once a central is connected.
bool ble_link_connected(void);

// Ask the link to prefer a long interval and send a heartbeat
// every `seconds`. The CPU may light-sleep between notifies
// if PM light sleep is enabled.
void ble_link_set_sleep_window(uint8_t seconds);
/* One heartbeat notify if a central is connected. No-op if BT is off. */
void ble_link_heartbeat(void);

/* Reply path. The central must have enabled notify. A missing central
   is not an error: the UART reply still stands. Bytes longer than the
   link MTU are sent in pieces. */
void ble_link_notify(const void *data, size_t n);
