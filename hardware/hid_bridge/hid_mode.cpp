#ifdef HID_DUAL
#include "hid_mode.h"
#include <Preferences.h>
#include "src/hid/ptr_mode.h"

static bool bleMode, changed;

void hid_mode_load() {
  Preferences p;
  p.begin("hid", false);
  bleMode = p.getBool("ble", false);  // a board that never chose: USB, as the standard firmware
  changed = p.getBool("changed", false);
  if (changed) p.putBool("changed", false);
  // The pointer built at boot (hid_dual.cpp, before setup). Saved as the USB choice only in USB mode: BLE
  // mode uses relative or opt-in multi-touch digitizer (ptr_mode.h), never affecting USB's saved abs setting.
  bool abs = hid_abs_boot();
  bool touch = hid_touch_boot();
  if (!bleMode && !p.isKey("abs")) p.putBool("abs", abs);
  if (!p.isKey("gen")) p.putUChar("gen", 2);
  // BLE mode: the report map the phone last read. Another one (`ptrmode` switched it, here or in USB mode) is
  // announced with Service Changed, as a `hidmode` switch is, so the phone reads it again.
  if (bleMode) {
    int nowMap = touch ? PTR_TOUCH : (abs ? PTR_ABS : PTR_REL);
    int last = p.isKey("blemap") ? p.getUChar("blemap") : -1;  // isKey: no NVS error log
    if (ptr_mode_map_changed(last, nowMap)) changed = true;
    if (last != nowMap) p.putUChar("blemap", (uint8_t)nowMap);
  }
  p.end();
}

bool hid_ble() { return bleMode; }
bool hid_mode_changed() { return changed; }
void hid_mode_told() { changed = false; }

bool hid_abs_save(bool on) {
  Preferences p;
  if (!p.begin("hid", false)) return false;
  bool ok = p.putBool("abs", on) == 1;
  p.end();
  return ok;
}

bool hid_touch_save(bool on) {
  Preferences p;
  if (!p.begin("hid", false)) return false;
  bool ok = p.putBool("touch", on) == 1;
  p.end();
  return ok;
}

bool hid_mode_save(bool ble) {
  Preferences p;
  if (!p.begin("hid", false)) return false;
  bool ok = p.putBool("ble", ble) == 1;
  if (ok && ble != bleMode) p.putBool("changed", true);
  p.end();
  return ok;
}
#endif
