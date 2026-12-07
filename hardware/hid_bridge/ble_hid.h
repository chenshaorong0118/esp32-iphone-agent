#pragma once
#ifdef HID_TRANSPORT_BLE
#include <Arduino.h>
#include "src/hid/touch_report.h"
class NimBLEServer;

// The Bluetooth pointer mode, chosen before ble_hid_begin (the report map is fixed then):
//   default: relative mouse
//   ble_hid_use_absolute(true): absolute mouse (currently disabled in ptr_mode.h, issue #203)
//   ble_hid_use_touch(true): 5-finger absolute multi-touch digitizer (Report ID 4, requires iOS Zoom = ON)
void ble_hid_use_absolute(bool on);
bool ble_hid_absolute();
void ble_hid_use_touch(bool on);
bool ble_hid_touch();
void ble_hid_begin(NimBLEServer *server);
void ble_hid_disconnected(uint16_t handle);
bool ble_hid_ready();
void ble_hid_poll(bool timedHold);
uint32_t ble_hid_session();
// The HID service's start handle (0 before the server starts), for hiding it from computers (ble_link.cpp).
uint16_t ble_hid_service_handle();
bool ble_hid_allows(int handle);
void ble_hid_claim(uint16_t handle, bool subscribed);
bool ble_hid_command_begin(uint32_t session);
bool ble_hid_command_ok();
// For the `diag` lines: reports sent, failed and sent only after waiting for host buffers, since boot; the longest a
// sent report waited (ms) since the last call.
void ble_hid_diag(uint32_t *sent, uint32_t *failed, uint32_t *waited, uint32_t *max_ms);
// Native multi-touch gestures when ble_hid_touch() is active (coordinates in 0..32767, same scale as `abs`).
void ble_hid_touch_frame(const TouchContact *contacts, int count);
void ble_hid_touch_lift();
void ble_hid_touch_pinch(long cx, long cy, long r1, long r2, int ms, int steps);
void ble_hid_touch_rotate(long cx, long cy, long r, int deg1, int deg2, int ms, int steps);
void ble_hid_touch_two_drag(long x1a, long y1a, long x1b, long y1b,
                            long x2a, long y2a, long x2b, long y2b, int ms, int steps);

// Match the USB HID interface used by the command handler.
class BleHidMouse {
public:
  void begin() {}
  void move(int8_t x, int8_t y, int8_t wheel = 0, int8_t pan = 0);
  void press(uint8_t buttons);
  void release(uint8_t buttons);
  // The absolute mouse's own calls (ble_hid_use_absolute), for `abs`
  void moveTo(long x, long y);
  void glideTo(long x, long y, int step, int ms);
  bool held() const;
};

class BleHidKeyboard : public Print {
public:
  void begin() {}
  void press(uint8_t key);
  void releaseAll();
  size_t write(uint8_t value) override;
};

class BleHidConsumer {
public:
  void begin() {}
  void press(uint16_t usage);
  void release();
};
#endif
