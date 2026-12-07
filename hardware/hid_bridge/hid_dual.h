#pragma once
// --dual-hid: the mouse, keyboard and consumer control the command handler calls, sent to USB or BLE by this
// boot's mode (hid_mode.h). The USB HID interfaces exist in both modes (the descriptor is fixed before setup(),
// see hid_dual.cpp); in BLE mode nothing is sent on them.
#ifdef HID_DUAL
#include <Arduino.h>
#include "ble_hid.h"

void hid_dual_begin();  // after hid_mode_load(), before USB.begin()
// The pointer mode chosen at boot: USB absolute mouse (`hid_abs()`), BLE multi-touch digitizer (`hid_touch()`),
// or relative mouse (neither). Both `hid_abs()` and `hid_touch()` take `abs` commands and report `"abs":1`.
bool hid_abs();
bool hid_touch();
const char *hid_ptr_name();
// Keeps the pointer for the next boot. false when NVS fails.
bool hid_set_abs(bool on);
bool hid_set_touch(bool on);

class DualMouse {
public:
  void begin() {}
  void move(int8_t x, int8_t y, int8_t wheel = 0, int8_t pan = 0);
  void press(uint8_t buttons);
  void release(uint8_t buttons);
  // The absolute mouse's own calls (abs_mouse.h), for `abs` while hid_abs()
  void moveTo(long x, long y);
  void glideTo(long x, long y, int step, int ms);
  bool held() const;
};

class DualKeyboard {
public:
  void begin() {}
  size_t press(uint8_t key);
  void releaseAll();
  size_t write(uint8_t value);
};

class DualConsumer {
public:
  void begin() {}
  void press(uint16_t usage);
  void release();
};
#endif
