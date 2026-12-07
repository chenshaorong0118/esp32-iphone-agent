// BLE HID multi-touch digitizer report encoding (hid_bridge/src/hid/touch_report.h).
#include <assert.h>
#include <stdio.h>
#include "../hid_bridge/src/hid/touch_report.h"

static uint16_t u16le(const uint8_t *p) { return (uint16_t)p[0] | ((uint16_t)p[1] << 8); }

int main() {
  // abs (0..32767) -> digitizer (0..10000) clamping and midpoint rounding
  assert(touch_from_abs(-50) == 0);
  assert(touch_from_abs(0) == 0);
  assert(touch_from_abs(16384) == 5000);
  assert(touch_from_abs(32767) == 10000);
  assert(touch_from_abs(99999) == 10000);

  // Empty report is all zeros
  uint8_t report[TOUCH_REPORT_LEN];
  touch_encode_report(nullptr, 0, report);
  for (size_t i = 0; i < sizeof(report); i++) assert(report[i] == 0);

  // 2-finger pinch frame encodes little-endian X/Y and contact count = 2
  TouchContact pinch[2] = {
    {0, 2500, 5000, true},
    {1, 7500, 5000, true},
  };
  touch_encode_report(pinch, 2, report);
  assert(report[0] == 1 && report[1] == 0 && u16le(report + 2) == 2500 && u16le(report + 4) == 5000);
  assert(report[6] == 1 && report[7] == 1 && u16le(report + 8) == 7500 && u16le(report + 10) == 5000);
  assert(report[12] == 0 && report[18] == 0 && report[24] == 0);
  assert(report[TOUCH_REPORT_LEN - 1] == 2);

  // Lift preserves each finger's last position with tip = 0 (never resets to 0,0)
  TouchContact lifted[TOUCH_MAX_CONTACTS];
  int n = touch_lift_contacts(pinch, 2, lifted);
  assert(n == 2);
  touch_encode_report(lifted, n, report);
  assert(report[0] == 0 && report[1] == 0 && u16le(report + 2) == 2500 && u16le(report + 4) == 5000);
  assert(report[6] == 0 && report[7] == 1 && u16le(report + 8) == 7500 && u16le(report + 10) == 5000);
  assert(report[TOUCH_REPORT_LEN - 1] == 2);

  // 5 simultaneous contacts clamped at TOUCH_MAX_CONTACTS and AXIS_MAX
  TouchContact five[6] = {
    {0, 1000, 2000, true}, {1, 3000, 4000, true}, {2, 5000, 5000, true},
    {3, 7000, 6000, true}, {4, 15000, 9999, true}, {5, 100, 100, true},
  };
  touch_encode_report(five, 6, report);
  assert(report[TOUCH_REPORT_LEN - 1] == TOUCH_MAX_CONTACTS);
  assert(report[4 * 6 + 0] == 1 && report[4 * 6 + 1] == 4);
  assert(u16le(report + 4 * 6 + 2) == TOUCH_AXIS_MAX && u16le(report + 4 * 6 + 4) == 9999);

  puts("touch_report: scaling, 5-finger encoding, and last-position lift OK");
  return 0;
}
