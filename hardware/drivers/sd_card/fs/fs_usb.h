/*
 * USB-C storage. One PHY. Host and device do not run together.
 * Host: a stick on the USB-C port. Device: the PC sees the SD card.
 * Neither starts at boot. /fs mount usb starts the host.
 * /fs expose starts device MSC. /fs eject usb stops whichever is up.
 *
 * Pins are the fixed S3 USB PHY (GPIO19 D-, GPIO20 D+). This file does
 * not pick a VBUS switch. The board map does not have one.
 *
 * States (one variable, s_usb in fs_usb.c):
 *   IDLE            PHY is free.
 *   HOST_STARTING   usb_host_install is in progress.
 *   HOST_WAIT       host stack is up, no stick installed.
 *   HOST_MOUNTED    MSC device is installed. Sector ops or /usb are valid.
 *   DEVICE_EXPOSED  TinyUSB device MSC has the SD card.
 * IDLE -> HOST_STARTING -> HOST_WAIT -> HOST_MOUNTED on /fs mount usb.
 * HOST_MOUNTED -> HOST_WAIT when the stick disconnects.
 * HOST_* -> IDLE on eject. IDLE -> DEVICE_EXPOSED on expose.
 * DEVICE_EXPOSED -> IDLE on eject.
 */
#pragma once
#include "fs_block.h"

typedef enum {
    FS_USB_IDLE = 0,
    FS_USB_HOST_STARTING,
    FS_USB_HOST_WAIT,
    FS_USB_HOST_MOUNTED,
    FS_USB_DEVICE_EXPOSED
} fs_usb_state_t;

/* Host path. ctx is the usb disk record in fs_usb.c, not a raw MSC handle. */
void fs_block_from_usb_host(fs_blockdev_t* out, void* msc_handle);

/* Start the host stack if it is down, wait for a stick, mount it.
   Does not run at boot. */
esp_err_t fs_usb_mount(void);

/* Stop host or device. restore_card 1 runs sd_remount after a device expose.
   Shutdown passes 0 so it does not mount the card and then unmount it. */
esp_err_t fs_usb_quiesce(int restore_card);

/* Device path. False if the host stack is not idle, or the MSC class is off. */
bool fs_usb_device_claim(void);
void fs_usb_device_release(void);
fs_usb_state_t fs_usb_state(void);
