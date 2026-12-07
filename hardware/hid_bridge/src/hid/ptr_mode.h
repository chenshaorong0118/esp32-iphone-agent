#pragma once
// The pointer a USB+BLE board boots with, and whether its Bluetooth report map changed (hid_dual.cpp,
// hid_mode.cpp). Pure, for the host tests (hardware/tests/test_ptr_mode.cpp).
#include <stdbool.h>

typedef enum {
  PTR_REL = 0,    // relative mouse (AssistiveTouch + calibration; default in both USB and BLE)
  PTR_ABS = 1,    // absolute mouse (USB only; BLE stays off until issue #203)
  PTR_TOUCH = 2,  // BLE multi-touch digitizer (opt-in; requires Accessibility > Zoom = ON, 1x)
} PtrMode;

// saved: the "abs" key is in NVS (abs: its value). savedTouch / touch: the "touch" key in NVS (BLE opt-in).
// USB: relative unless `ptrmode abs` was saved.
// BLE: relative by default; `ptrmode touch` opts into the multi-touch digitizer. BLE absolute mouse stays off
// (issue #203: an iPhone can lag system gestures or stop taking input under the BLE absolute mouse).
static inline PtrMode ptr_mode_at_boot(bool savedAbs, bool abs, bool savedTouch, bool touch, bool ble) {
  if (ble) return (savedTouch && touch) ? PTR_TOUCH : PTR_REL;
  return (savedAbs && abs) ? PTR_ABS : PTR_REL;
}

// Legacy helper kept for existing callers/tests: true when USB boots into the absolute mouse.
static inline bool ptr_mode_abs_at_boot(bool saved, bool abs, bool ble) {
  return ptr_mode_at_boot(saved, abs, false, false, ble) == PTR_ABS;
}

// BLE mode: the report map the phone last read ("blemap", -1 none) is not this boot's: send Service Changed.
// None yet is the first BLE boot on this firmware: the map is the one the phone paired with, or a `hidmode` switch
// already asks for the indication.
static inline bool ptr_mode_map_changed(int last, int current) {
  return last >= 0 && last != current;
}
