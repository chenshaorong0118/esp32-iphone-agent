#ifdef HID_TRANSPORT_BLE
#include "ble_hid.h"
#include "ble_link.h"
#include "hid_keys.h"
#include "board_support.h"
#include "ble_hid_target.h"
#include "usb_id.h"
#include <math.h>
#include <NimBLEDevice.h>
#include <NimBLEHIDDevice.h>
#include "nimble/nimble/host/include/host/ble_hs.h"
#include "USBHIDKeyboard.h"
#include "tusb.h"

static NimBLEHIDDevice *hidDevice;
static NimBLECharacteristic *inputs[4];  // 0: mouse, 1: keyboard, 2: consumer, 3: touch digitizer (when touchMode)
static BleHidTarget target;
static unsigned lastGeneration;
static bool failed, releasePending;
static uint8_t mouseButtons, keys[8];
static uint32_t batteryAt, lastReportAt;
static volatile uint32_t reportsSent, reportsFailed, reportsWaited, reportMaxMs;  // ble_hid_diag

// The Bluetooth mouse is relative, absolute mouse, or a 5-finger absolute touch digitizer (ble_hid_use_touch,
// before ble_hid_begin). iOS keeps the report map it read when it paired: a change reaches it with Service Changed
// (hid_mode.cpp) or a new pairing.
static bool absMouse;
static bool touchMode;
static const int ABS_FULL = 32767, ABS_MOVE_SCALE = 50;  // as AbsMouse (abs_mouse.h)
static uint16_t absX, absY;
static TouchContact activeTouches[TOUCH_MAX_CONTACTS];
static int activeTouchCount;
static size_t mouseReport() { return absMouse ? 6 : 5; }

void ble_hid_use_absolute(bool on) { absMouse = on; }
bool ble_hid_absolute() { return absMouse; }
void ble_hid_use_touch(bool on) { touchMode = on; }
bool ble_hid_touch() { return touchMode; }

static void resetReports() {
  uint8_t zero[TOUCH_REPORT_LEN > 8 ? TOUCH_REPORT_LEN : 8] = {};
  inputs[0]->setValue(zero, mouseReport());
  inputs[1]->setValue(zero, 8);
  inputs[2]->setValue(zero, 2);
  if (touchMode && inputs[3]) inputs[3]->setValue(zero, TOUCH_REPORT_LEN);
  activeTouchCount = 0;
}

class HidSubscription : public NimBLECharacteristicCallbacks {
  void onSubscribe(NimBLECharacteristic *, NimBLEConnInfo &info, uint16_t sub) override {
    ble_hid_subscribe(info.getConnHandle(), sub & 1);
  }
};
static HidSubscription hidSubscription;

// One finger slot for the HID Touch Screen digitizer (57 bytes; logical axes 0..10000).
#define HID_TOUCH_FINGER_DESC \
  0x05, 0x0D,       /* Usage Page (Digitizer) */ \
  0x09, 0x22,       /* Usage (Finger) */ \
  0xA1, 0x02,       /* Collection (Logical) */ \
  0x09, 0x42,       /*   Usage (Tip Switch) */ \
  0x15, 0x00,       /*   Logical Minimum (0) */ \
  0x25, 0x01,       /*   Logical Maximum (1) */ \
  0x75, 0x01,       /*   Report Size (1) */ \
  0x95, 0x01,       /*   Report Count (1) */ \
  0x81, 0x02,       /*   Input (Data,Var,Abs) */ \
  0x75, 0x07,       /*   Report Size (7) */ \
  0x95, 0x01,       /*   Report Count (1) */ \
  0x81, 0x03,       /*   Input (Const) - padding */ \
  0x09, 0x51,       /*   Usage (Contact Identifier) */ \
  0x75, 0x08,       /*   Report Size (8) */ \
  0x95, 0x01,       /*   Report Count (1) */ \
  0x15, 0x00,       /*   Logical Minimum (0) */ \
  0x26, 0xFF, 0x00, /*   Logical Maximum (255) */ \
  0x81, 0x02,       /*   Input (Data,Var,Abs) */ \
  0x05, 0x01,       /*   Usage Page (Generic Desktop) */ \
  0x09, 0x30,       /*   Usage (X) */ \
  0x15, 0x00,       /*   Logical Minimum (0) */ \
  0x26, 0x10, 0x27, /*   Logical Maximum (10000) */ \
  0x75, 0x10,       /*   Report Size (16) */ \
  0x95, 0x01,       /*   Report Count (1) */ \
  0x81, 0x02,       /*   Input (Data,Var,Abs) */ \
  0x09, 0x31,       /*   Usage (Y) */ \
  0x81, 0x02,       /*   Input (Data,Var,Abs) */ \
  0xC0              /* End Collection */

void ble_hid_begin(NimBLEServer *server) {
  auto *hid = new NimBLEHIDDevice(server);
  hidDevice = hid;
  static uint8_t relMap[] = {
    TUD_HID_REPORT_DESC_MOUSE(HID_REPORT_ID(1)),
    TUD_HID_REPORT_DESC_KEYBOARD(HID_REPORT_ID(2)),
    TUD_HID_REPORT_DESC_CONSUMER(HID_REPORT_ID(3))
  };
  static uint8_t absMap[] = {
    0x05, 0x01, 0x09, 0x02, 0xA1, 0x01,  // Generic Desktop, Mouse, Application
    0x85, 0x01,                          //   report ID 1, as the relative mouse's
    0x09, 0x01, 0xA1, 0x00,              //   Pointer, Physical
    0x05, 0x09, 0x19, 0x01, 0x29, 0x03,  //     Buttons 1-3
    0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x03, 0x81, 0x02,
    0x95, 0x05, 0x81, 0x03,              //     padding
    0x05, 0x01, 0x09, 0x30, 0x09, 0x31,  //     X, Y: absolute, 0-32767
    0x15, 0x00, 0x26, 0xFF, 0x7F, 0x35, 0x00, 0x46, 0xFF, 0x7F, 0x75, 0x10, 0x95, 0x02, 0x81, 0x02,
    0x09, 0x38, 0x15, 0x81, 0x25, 0x7F, 0x35, 0x00, 0x45, 0x00, 0x75, 0x08, 0x95, 0x01, 0x81, 0x06,  // Wheel
    0xC0, 0xC0,
    TUD_HID_REPORT_DESC_KEYBOARD(HID_REPORT_ID(2)),
    TUD_HID_REPORT_DESC_CONSUMER(HID_REPORT_ID(3))
  };
  // Relative mouse (ID 1) + keyboard (ID 2) + consumer (ID 3) + 5-finger absolute touch digitizer (ID 4).
  static uint8_t touchMap[] = {
    TUD_HID_REPORT_DESC_MOUSE(HID_REPORT_ID(1)),
    TUD_HID_REPORT_DESC_KEYBOARD(HID_REPORT_ID(2)),
    TUD_HID_REPORT_DESC_CONSUMER(HID_REPORT_ID(3)),
    0x05, 0x0D,        // Usage Page (Digitizer)
    0x09, 0x04,        // Usage (Touch Screen)
    0xA1, 0x01,        // Collection (Application)
    0x85, 0x04,        //   Report ID (4)
    HID_TOUCH_FINGER_DESC,
    HID_TOUCH_FINGER_DESC,
    HID_TOUCH_FINGER_DESC,
    HID_TOUCH_FINGER_DESC,
    HID_TOUCH_FINGER_DESC,
    0x05, 0x0D,        //   Usage Page (Digitizer)
    0x09, 0x54,        //   Usage (Contact Count)
    0x15, 0x00,        //   Logical Minimum (0)
    0x25, TOUCH_MAX_CONTACTS,
    0x75, 0x08,        //   Report Size (8)
    0x95, 0x01,        //   Report Count (1)
    0x81, 0x02,        //   Input (Data,Var,Abs)
    0xC0               // End Collection
  };
  static_assert(sizeof(touchMap) <= 512, "BLE HID report map exceeds 512-byte GATT attribute limit");
  if (touchMode) hid->setReportMap(touchMap, sizeof touchMap);
  else if (absMouse) hid->setReportMap(absMap, sizeof absMap);
  else hid->setReportMap(relMap, sizeof relMap);
  hid->setManufacturer("ESP32 iPhone Agent");
  hid->setPnp(2, MANINA_USB_VID, MANINA_USB_PID, 0x0101);  // usb_id.h
  hid->setHidInfo(0, 3);
  for (int i = 0; i < 3; i++) inputs[i] = hid->getInputReport(i + 1);
  if (touchMode) inputs[3] = hid->getInputReport(4);
  resetReports();
  (touchMode ? inputs[3] : inputs[0])->setCallbacks(&hidSubscription);
  hid->getOutputReport(2)->setValue(uint8_t(0));
  // Let the board supply the battery level; a board without a battery reports zero.
  hid->setBatteryLevel(board_battery_percent());
  batteryAt = millis();
}

void ble_hid_disconnected(uint16_t handle) {
  target.disconnect(handle);
}

uint32_t ble_hid_session() { return target.session(); }

uint16_t ble_hid_service_handle() { return hidDevice ? hidDevice->getHidService()->getHandle() : 0; }

void ble_hid_claim(uint16_t handle, bool subscribed) {
  if (target.subscribe(handle, ble_hid_trusted(handle), subscribed)) resetReports();
}

bool ble_hid_allows(int handle) {
  return handle >= 0 && target.allows(handle, ble_hid_trusted(handle));
}

bool ble_hid_ready() {
  return ble_hid_trusted(BleHidTarget::peer(target.session()));
}

bool ble_hid_command_begin(uint32_t session) {
  if (session != target.session()) return false;
  failed = false;
  if (lastGeneration != session) {
    mouseButtons = 0;
    activeTouchCount = 0;
    memset(keys, 0, sizeof keys);
    releasePending = false;
    lastGeneration = session;
  }
  return true;
}

bool ble_hid_command_ok() {
  // A press may already have reached the phone. Retry its release in the main loop.
  if (failed) releasePending = true;
  return !failed;
}

static void send(int input, const void *data, size_t size) {
  if (failed || !inputs[input]) return;
  // A notification can also fail during timer expiry or disconnect cleanup, outside a command.
  int handle = BleHidTarget::peer(lastGeneration);
  uint32_t start = millis();
  for (;;) {
    if (handle < 0 || target.session() != lastGeneration || !ble_hid_ready()) {
      failed = releasePending = true;
      reportsFailed++;
      return;
    }
    // As in the video path, retry only when the host runs out of buffers.
    os_mbuf *packet = ble_hs_mbuf_from_flat(data, size);
    int rc = packet ? ble_gatts_notify_custom(handle, inputs[input]->getHandle(), packet) : BLE_HS_ENOMEM;
    if (rc == 0) {
      lastReportAt = millis();
      uint32_t took = lastReportAt - start;
      reportsSent++;
      if (took) reportsWaited++;
      if (took > reportMaxMs) reportMaxMs = took;
      return;
    }
    if (rc != BLE_HS_ENOMEM || millis() - start >= 100) {
      failed = releasePending = true;
      reportsFailed++;
#if DEBUG_SERIAL
      Serial.printf("BLE HID report failed: rc=%d\n", rc);
#endif
      return;
    }
    vTaskDelay(1);
  }
}

static void sendTouchRaw(const TouchContact *contacts, int count) {
  uint8_t report[TOUCH_REPORT_LEN];
  touch_encode_report(contacts, count, report);
  send(3, report, sizeof report);
}

void ble_hid_touch_frame(const TouchContact *contacts, int count) {
  if (!touchMode) return;
  if (!contacts || count <= 0) {
    activeTouchCount = 0;
    sendTouchRaw(nullptr, 0);
    return;
  }
  if (count > TOUCH_MAX_CONTACTS) count = TOUCH_MAX_CONTACTS;
  // Track contacts currently touching so a subsequent lift/timeout releases them at their last spot.
  int down = 0;
  for (int i = 0; i < count; i++) {
    if (contacts[i].tip) activeTouches[down++] = contacts[i];
  }
  activeTouchCount = down;
  sendTouchRaw(contacts, count);
}

void ble_hid_touch_lift() {
  if (!touchMode) return;
  if (activeTouchCount > 0) {
    TouchContact lifted[TOUCH_MAX_CONTACTS];
    int n = touch_lift_contacts(activeTouches, activeTouchCount, lifted);
    sendTouchRaw(lifted, n);
    delay(12);
    if (!failed) activeTouchCount = 0;
  }
  sendTouchRaw(nullptr, 0);
}

static void touchFinger0(bool tip) {
  TouchContact c = {0, touch_from_abs(absX), touch_from_abs(absY), tip};
  ble_hid_touch_frame(&c, 1);
}

void ble_hid_touch_pinch(long cx, long cy, long r1, long r2, int ms, int steps) {
  if (!touchMode) return;
  steps = constrain(steps, 1, 60);
  ms = constrain(ms, 40, 5000);
  int pause = max(10, ms / steps);
  for (int i = 0; i <= steps && !failed; i++) {
    long r = r1 + (r2 - r1) * i / steps;
    TouchContact c[2] = {
      {0, touch_from_abs(constrain(cx - r, 0L, (long)ABS_FULL)), touch_from_abs(constrain(cy, 0L, (long)ABS_FULL)), true},
      {1, touch_from_abs(constrain(cx + r, 0L, (long)ABS_FULL)), touch_from_abs(constrain(cy, 0L, (long)ABS_FULL)), true},
    };
    ble_hid_touch_frame(c, 2);
    delay(pause);
  }
  ble_hid_touch_lift();
}

void ble_hid_touch_rotate(long cx, long cy, long r, int deg1, int deg2, int ms, int steps) {
  if (!touchMode) return;
  steps = constrain(steps, 1, 60);
  ms = constrain(ms, 40, 5000);
  int pause = max(10, ms / steps);
  for (int i = 0; i <= steps && !failed; i++) {
    float rad = (deg1 + (deg2 - deg1) * (float)i / (float)steps) * 3.14159265f / 180.0f;
    long dx = (long)(cosf(rad) * (float)r);
    long dy = (long)(sinf(rad) * (float)r);
    TouchContact c[2] = {
      {0, touch_from_abs(constrain(cx - dx, 0L, (long)ABS_FULL)), touch_from_abs(constrain(cy - dy, 0L, (long)ABS_FULL)), true},
      {1, touch_from_abs(constrain(cx + dx, 0L, (long)ABS_FULL)), touch_from_abs(constrain(cy + dy, 0L, (long)ABS_FULL)), true},
    };
    ble_hid_touch_frame(c, 2);
    delay(pause);
  }
  ble_hid_touch_lift();
}

void ble_hid_touch_two_drag(long x1a, long y1a, long x1b, long y1b,
                            long x2a, long y2a, long x2b, long y2b, int ms, int steps) {
  if (!touchMode) return;
  steps = constrain(steps, 1, 60);
  ms = constrain(ms, 40, 5000);
  int pause = max(10, ms / steps);
  for (int i = 0; i <= steps && !failed; i++) {
    TouchContact c[2] = {
      {0, touch_from_abs(constrain(x1a + (x1b - x1a) * i / steps, 0L, (long)ABS_FULL)),
          touch_from_abs(constrain(y1a + (y1b - y1a) * i / steps, 0L, (long)ABS_FULL)), true},
      {1, touch_from_abs(constrain(x2a + (x2b - x2a) * i / steps, 0L, (long)ABS_FULL)),
          touch_from_abs(constrain(y2a + (y2b - y2a) * i / steps, 0L, (long)ABS_FULL)), true},
    };
    ble_hid_touch_frame(c, 2);
    delay(pause);
  }
  ble_hid_touch_lift();
}

void ble_hid_diag(uint32_t *sent, uint32_t *failedReports, uint32_t *waited, uint32_t *maxMs) {
  *sent = reportsSent;
  *failedReports = reportsFailed;
  *waited = reportsWaited;
  *maxMs = reportMaxMs;
  reportMaxMs = 0;
}

void ble_hid_poll(bool timedHold) {
  uint32_t now = millis();
  if (hidDevice && now - batteryAt >= 30000) {
    hidDevice->setBatteryLevel(board_battery_percent(), true);
    batteryAt = now;
  }
  bool anyDown = mouseButtons != 0 || activeTouchCount > 0;
  // An explicit press_for has its own deadline. Unbounded idle presses expire after 5 s; a failed release retries at once.
  if (ble_hid_ready() && (releasePending || (!timedHold && anyDown && now - lastReportAt >= 5000))) {
    if (!ble_hid_command_begin(lastGeneration)) return;
    uint8_t zero[8] = {};
    if (touchMode) {
      ble_hid_touch_lift();
    } else if (absMouse) {
      uint8_t up[] = {0, (uint8_t)absX, (uint8_t)(absX >> 8), (uint8_t)absY, (uint8_t)(absY >> 8), 0};  // stays put
      send(0, up, sizeof up);
    } else {
      send(0, zero, 5);
    }
    send(1, zero, 8);
    send(2, zero, 2);
    if (!failed) {
#if DEBUG_SERIAL
      if (releasePending) Serial.println("BLE HID inputs released after command failure");
#endif
      mouseButtons = 0;
      activeTouchCount = 0;
      memset(keys, 0, sizeof keys);
      releasePending = false;
    } else {
      releasePending = true;
    }
  }
}

static void absReport(int8_t wheel) {
  uint8_t r[] = {mouseButtons, (uint8_t)absX, (uint8_t)(absX >> 8), (uint8_t)absY, (uint8_t)(absY >> 8), (uint8_t)wheel};
  send(0, r, sizeof r);
}
void BleHidMouse::move(int8_t x, int8_t y, int8_t wheel, int8_t pan) {
  if (touchMode) {
    if (mouseButtons) {
      if (x || y) {
        absX = constrain((long)absX + x * ABS_MOVE_SCALE, 0, ABS_FULL);
        absY = constrain((long)absY + y * ABS_MOVE_SCALE, 0, ABS_FULL);
        touchFinger0(true);
      }
      return;
    }
    // While no finger is down, forward relative mouse nudges (`move 1 0` / `-1 0` keep-awake) and wheel
    // on report ID 1: keeps iOS awake without drawing a cursor when AssistiveTouch is off.
    if (x || y || wheel || pan) {
      int8_t report[] = {0, x, y, wheel, pan};
      send(0, report, sizeof report);
    }
    return;
  }
  if (!absMouse) {
    int8_t report[] = {static_cast<int8_t>(mouseButtons), x, y, wheel, pan};
    return send(0, report, sizeof report);
  }
  if (x || y) {
    absX = constrain((long)absX + x * ABS_MOVE_SCALE, 0, ABS_FULL);
    absY = constrain((long)absY + y * ABS_MOVE_SCALE, 0, ABS_FULL);
  }
  absReport(wheel);
}
void BleHidMouse::moveTo(long x, long y) {
  absX = constrain(x, 0, ABS_FULL);
  absY = constrain(y, 0, ABS_FULL);
  if (touchMode) {
    if (mouseButtons) touchFinger0(true);
    return;
  }
  absReport(0);
}
// As AbsMouse::glideTo: bounded steps and reports (the 8 s watchdog), each report one notification
void BleHidMouse::glideTo(long x, long y, int step, int ms) {
  step = max(step, 64);
  x = constrain(x, 0, ABS_FULL);
  y = constrain(y, 0, ABS_FULL);
  long x0 = absX, y0 = absY;
  long n = min(max(labs(x - x0), labs(y - y0)) / step + 1, 250L);
  int gap = touchMode ? max(ms, 10) : ms;
  for (long i = 1; i <= n; i++) {
    moveTo(x0 + (x - x0) * i / n, y0 + (y - y0) * i / n);
    delay(gap);
  }
}
bool BleHidMouse::held() const { return mouseButtons != 0 || activeTouchCount > 0; }
void BleHidMouse::press(uint8_t buttons) {
  mouseButtons |= buttons;
  if (touchMode) touchFinger0(true);
  else move(0, 0);
}
void BleHidMouse::release(uint8_t buttons) {
  mouseButtons &= ~buttons;
  if (touchMode) ble_hid_touch_lift();
  else move(0, 0);
}

void BleHidKeyboard::press(uint8_t key) {
  if (!hid_key_press(keys, key, KeyboardLayout_en_US)) { failed = true; return; }
  send(1, keys, sizeof keys);
}
void BleHidKeyboard::releaseAll() { memset(keys, 0, sizeof keys); send(1, keys, sizeof keys); }
size_t BleHidKeyboard::write(uint8_t value) {
  if (value >= 128) { failed = true; return 0; }
  press(value);
  if (failed) return 0;  // the key-down never reached the phone: not typed
  delay(8);
  releaseAll();  // if only this fails, the character is in; ble_hid_poll releases the key
  delay(8);
  return 1;
}

void BleHidConsumer::press(uint16_t usage) {
  uint8_t report[] = {static_cast<uint8_t>(usage), static_cast<uint8_t>(usage >> 8)};
  send(2, report, sizeof report);
}
void BleHidConsumer::release() { press(0); }
#endif
