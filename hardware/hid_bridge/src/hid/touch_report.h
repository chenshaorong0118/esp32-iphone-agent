#pragma once
// BLE HID multi-touch digitizer report encoding (Report ID 4 in ble_hid.cpp).
// Pure C for host unit tests (hardware/tests/test_touch_report.cpp).
//
// Descriptor layout and lift semantics follow shinplaster/IceScreenTouch (MIT):
//   - Axes are 0..10000 across the portrait screen.
//   - Lifting a finger MUST send Tip=0 at the finger's LAST position, followed by an empty
//     contact-count=0 report; lifting at (0,0) makes iOS jump the finger to the top-left corner.
//   - Works on iOS / iPadOS with Settings > Accessibility > Zoom turned on (1x zoom, no AssistiveTouch).
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define TOUCH_MAX_CONTACTS 5
#define TOUCH_AXIS_MAX 10000
#define TOUCH_ABS_FULL 32767
#define TOUCH_REPORT_LEN (TOUCH_MAX_CONTACTS * 6 + 1)

typedef struct {
  uint8_t id;
  uint16_t x;
  uint16_t y;
  bool tip;
} TouchContact;

static inline uint16_t touch_clamp_axis(long v) {
  if (v <= 0) return 0;
  if (v >= TOUCH_AXIS_MAX) return TOUCH_AXIS_MAX;
  return (uint16_t)v;
}

// Convert firmware `abs` coordinates (0..32767) into digitizer units (0..10000) with rounding.
static inline uint16_t touch_from_abs(long v) {
  if (v <= 0) return 0;
  if (v >= TOUCH_ABS_FULL) return TOUCH_AXIS_MAX;
  return (uint16_t)((v * TOUCH_AXIS_MAX + (TOUCH_ABS_FULL / 2)) / TOUCH_ABS_FULL);
}

// Encode up to TOUCH_MAX_CONTACTS fingers into a 31-byte input report (without the report ID).
static inline void touch_encode_report(const TouchContact *contacts, int count, uint8_t out[TOUCH_REPORT_LEN]) {
  memset(out, 0, TOUCH_REPORT_LEN);
  if (!contacts || count <= 0) return;
  if (count > TOUCH_MAX_CONTACTS) count = TOUCH_MAX_CONTACTS;
  for (int i = 0; i < count; i++) {
    size_t o = (size_t)i * 6;
    uint16_t x = touch_clamp_axis(contacts[i].x);
    uint16_t y = touch_clamp_axis(contacts[i].y);
    out[o + 0] = contacts[i].tip ? 0x01 : 0x00;
    out[o + 1] = contacts[i].id;
    out[o + 2] = (uint8_t)(x & 0xFF);
    out[o + 3] = (uint8_t)(x >> 8);
    out[o + 4] = (uint8_t)(y & 0xFF);
    out[o + 5] = (uint8_t)(y >> 8);
  }
  out[TOUCH_REPORT_LEN - 1] = (uint8_t)count;
}

// Copy active contacts with tip cleared, preserving every finger's last (x, y) for a clean iOS lift.
static inline int touch_lift_contacts(const TouchContact *down, int count, TouchContact *lifted) {
  if (!down || !lifted || count <= 0) return 0;
  if (count > TOUCH_MAX_CONTACTS) count = TOUCH_MAX_CONTACTS;
  for (int i = 0; i < count; i++) {
    lifted[i] = down[i];
    lifted[i].tip = false;
  }
  return count;
}
