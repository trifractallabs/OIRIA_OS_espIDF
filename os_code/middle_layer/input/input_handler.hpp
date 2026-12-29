#pragma once
#include <cstdint>
#include <vector>
#include <memory>
#include <string>


#include "freertos/FreeRTOS.h"   // Keep FreeRTOS early
#include "freertos/queue.h"

#include "hardware/drivers/encoders/ky040_driver.hpp"
#include "code_stuff/types.h"
#include "os_code/core/rShell/enviroment/env_vars.h"
#include "hardware/drivers/generic/button_driver.hpp"
#include "os_code/middle_layer/input/hid_t.h"
#include "tusb.h"
//#include "os_code/middle_layer/input/inputProscessorTask/ipt_x.hpp"
// Forward declaration
extern QueueHandle_t ProcInputQueTarget;
extern bool usb_hid_enabled;  // ← Changed from 'bool usb_hid_enabled;' to 'extern'

// ===================================================================
// Key definitions 



// ===================================================================
// Enums
enum class KeyAction : uint8_t {
    Tap,
    Press = Tap,     // alias
    Hold,
    Release,         // ← Add this
    Repeat,          // ← Add this
    PositionDelta,
    Unknown
};

enum class HIDInputDeviceType : uint8_t {
    Button,
    Knob,
    Mouse,
    Keyboard,
    Virtual,
    Unknown
};

struct __attribute__((packed)) full_PositionPointer{
    int Xpos; int Ypos; int Zpos;
    bool Xdown; bool Ydown; bool Zdown;
    bool Xdim; bool Ydim; bool Zdim;
};

// ===================================================================
// Input Event
// ===================================================================
struct InputEvent {
    uint16_t           key = 0;
    KeyAction          action = KeyAction::Unknown;
    HIDInputDeviceType source_device_type = HIDInputDeviceType::Unknown;
    int32_t            delta = 0;
    uint32_t           timestamp = 0;
    HIDTarget target;
    int16_t            x = 0;
    int16_t            y = 0;
};







// ===================================================================
// USB HID Functions (defined in input_handler.cpp)
// ===================================================================
#ifdef __cplusplus
extern "C" {
#endif

void boot_hid_usb(bool enable);
void hid_send_key(uint8_t keycode, bool pressed);
void hid_send_mouse(int8_t dx, int8_t dy, uint8_t buttons);
bool is_usb_hid_enabled(void);




//========================device specific fuckshit===================
// Forward declaration for ISR callback used by encoders
//void encoder_isr_notify(void* ctx);
void IRAM_ATTR encoder_isr_notify(void* ctx);

#ifdef __cplusplus
}
#endif

void hid_send_key_with_modifiers(uint8_t keycode, uint8_t modifiers, bool pressed); 
// ===================================================================
// Base Device
class Device {
public:
    virtual ~Device() = default;
    virtual void update() = 0;
    virtual void interact(Device& other) = 0;
    virtual HIDInputDeviceType getType() const = 0;
    virtual const char* getName() const = 0;
    virtual uint32_t getUpdateIntervalMs() const { return 10; }
    virtual bool hasButton() const { return false; }
};

// ButtonDevice class
class ButtonDevice : public Device {
public:
    struct Properties {
        uint16_t press_key = 0;
        bool     send_on_press   = false;  // legacy; hold path uses release/tap
        bool     send_on_release = true;
        uint32_t hold_ms         = 450;    // time before Hold is emitted
        bool     hold_repeat     = false;  // if true, re-send Hold every hold_ms
    };

    Properties props;

    esp_err_t initialize(const button_config_t* cfg);
    ~ButtonDevice() override;

    void update() override;
    void interact(Device& other) override;

    HIDInputDeviceType getType() const override { return HIDInputDeviceType::Button; }
    const char* getName() const override { return "Button"; }
    bool hasButton() const override { return true; }

private:
    button_handle_t btn_handle = nullptr;

    // Hold state (polled from update())
    bool     pressed_ = false;
    bool     hold_sent_ = false;
    uint32_t press_start_ms_ = 0;
    uint32_t last_hold_ms_ = 0;

    void enqueue(KeyAction action);

    static void pressCallback(void* user_ctx, bool pressed);
    static void releaseCallback(void* user_ctx, bool pressed);
};


void register_input_task_for_notifications(TaskHandle_t task);
// KnobDevice class
class KnobDevice : public Device {
public:
    struct Properties {
        uint16_t cw_key  = KEY_DOWN;
        uint16_t ccw_key = KEY_UP;
        float    sensitivity = 1.0f;
        bool     send_delta_instead_of_keys = false;
    };

    Properties props;

private:
    ky040_handle_t ky_handle = nullptr;
    static void twistCallback(void* user_ctx, int delta);

public:
    esp_err_t initialize(const ky040_config_t* cfg);
    ~KnobDevice() override;

    void update() override;
    void interact(Device& other) override;

    HIDInputDeviceType getType() const override { return HIDInputDeviceType::Knob; }
    const char* getName() const override { return "Knob"; }
    bool hasButton() const override { return true; }
};

// DeviceManager class

// Touch device. Polls the CST816 and feeds touch_interact.
class TouchDevice : public Device {
public:
    esp_err_t initialize(void* bus);          // i2c_master_bus_handle_t
    void update() override;
    void interact(Device& other) override { (void)other; }
    HIDInputDeviceType getType() const override { return HIDInputDeviceType::Mouse; }
    const char* getName() const override { return "touch"; }
    uint32_t getUpdateIntervalMs() const override { return 20; }
private:
    struct cst816_dev* dev = nullptr;
    int was_down = 0;
};

class DeviceManager {
    private:
        std::vector<std::unique_ptr<Device>> devices;
    
    public:
        void addDevice(std::unique_ptr<Device> device);
        void updateAll();           // Updates ALL devices (legacy, if needed)
        void updateEncoder();
        void updateTouch();       // Updates only encoder/knob devices
        void updateButtons();       // Updates only button devices
        void removeDevice(const char* name);
        void listDevices();
    
        size_t getDeviceCount() const { return devices.size(); }
        const std::vector<std::unique_ptr<Device>>& getDevices() const { return devices; }
    };





extern DeviceManager gDeviceManager;