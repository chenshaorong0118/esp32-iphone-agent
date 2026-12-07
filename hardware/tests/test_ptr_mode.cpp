// The pointer a USB+BLE board boots with (hid_bridge/src/hid/ptr_mode.h).
#include <assert.h>
#include <stdio.h>
#include "../hid_bridge/src/hid/ptr_mode.h"

int main() {
  // A new board (no hid namespace, or nothing saved): USB mode, relative
  assert(!ptr_mode_abs_at_boot(false, false, false));
  assert(ptr_mode_at_boot(false, false, false, false, false) == PTR_REL);
  // USB: what was chosen (touch flag is BLE-only and never affects USB)
  assert(ptr_mode_abs_at_boot(true, true, false));
  assert(ptr_mode_at_boot(true, true, true, true, false) == PTR_ABS);
  assert(!ptr_mode_abs_at_boot(true, false, false));
  assert(ptr_mode_at_boot(true, false, true, true, false) == PTR_REL);
  // BLE: relative by default (never absolute mouse, issue #203); touch digitizer when opted in
  assert(!ptr_mode_abs_at_boot(true, true, true));
  assert(!ptr_mode_abs_at_boot(false, true, true));
  assert(ptr_mode_at_boot(true, true, false, false, true) == PTR_REL);
  assert(ptr_mode_at_boot(true, true, true, false, true) == PTR_REL);
  assert(ptr_mode_at_boot(true, true, true, true, true) == PTR_TOUCH);
  assert(ptr_mode_at_boot(false, false, true, true, true) == PTR_TOUCH);

  // Service Changed only when the phone read another map before
  assert(!ptr_mode_map_changed(-1, PTR_REL) && !ptr_mode_map_changed(-1, PTR_ABS) && !ptr_mode_map_changed(-1, PTR_TOUCH));
  assert(!ptr_mode_map_changed(PTR_REL, PTR_REL) && !ptr_mode_map_changed(PTR_ABS, PTR_ABS) && !ptr_mode_map_changed(PTR_TOUCH, PTR_TOUCH));
  assert(ptr_mode_map_changed(PTR_REL, PTR_TOUCH) && ptr_mode_map_changed(PTR_TOUCH, PTR_REL));
  assert(ptr_mode_map_changed(PTR_REL, PTR_ABS) && ptr_mode_map_changed(PTR_ABS, PTR_TOUCH));
  puts("pointer mode at boot: USB rel/abs, BLE rel or opt-in touch digitizer, map changes announced");
  return 0;
}
