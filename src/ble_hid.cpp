#include "ble_hid.h"
#include "ui_config.h"
#include <Arduino.h>
#include <NimBLEDevice.h>
#include <NimBLEHIDDevice.h>
#include <Preferences.h>

static const uint8_t RID_KEYBOARD = 1;
static const uint8_t RID_MOUSE = 2;
static const uint8_t RID_MEDIA = 3;

static const uint8_t REPORT_MAP[] = {
  // ---- Keyboard (report 1): modifiers, reserved, 6 keys ----
  0x05, 0x01, 0x09, 0x06, 0xA1, 0x01, 0x85, RID_KEYBOARD,
  0x05, 0x07, 0x19, 0xE0, 0x29, 0xE7, 0x15, 0x00, 0x25, 0x01,
  0x75, 0x01, 0x95, 0x08, 0x81, 0x02,
  0x95, 0x01, 0x75, 0x08, 0x81, 0x01,
  0x95, 0x06, 0x75, 0x08, 0x15, 0x00, 0x25, 0x65,
  0x05, 0x07, 0x19, 0x00, 0x29, 0x65, 0x81, 0x00,
  0xC0,
  // ---- Mouse (report 2): buttons, x, y, wheel, horizontal pan ----
  0x05, 0x01, 0x09, 0x02, 0xA1, 0x01, 0x85, RID_MOUSE,
  0x09, 0x01, 0xA1, 0x00,
  0x05, 0x09, 0x19, 0x01, 0x29, 0x05, 0x15, 0x00, 0x25, 0x01,
  0x95, 0x05, 0x75, 0x01, 0x81, 0x02,
  0x95, 0x01, 0x75, 0x03, 0x81, 0x03,
  0x05, 0x01, 0x09, 0x30, 0x09, 0x31, 0x09, 0x38,
  0x15, 0x81, 0x25, 0x7F, 0x75, 0x08, 0x95, 0x03, 0x81, 0x06,
  0x05, 0x0C, 0x0A, 0x38, 0x02,
  0x15, 0x81, 0x25, 0x7F, 0x75, 0x08, 0x95, 0x01, 0x81, 0x06,
  0xC0, 0xC0,
  // ---- Consumer control (report 3): one 16-bit usage ----
  0x05, 0x0C, 0x09, 0x01, 0xA1, 0x01, 0x85, RID_MEDIA,
  0x15, 0x00, 0x26, 0xFF, 0x03, 0x19, 0x00, 0x2A, 0xFF, 0x03,
  0x75, 0x10, 0x95, 0x01, 0x81, 0x00,
  0xC0,
};

static NimBLEHIDDevice *hid;
static NimBLECharacteristic *in_keyboard, *in_mouse, *in_media;
static volatile bool connected = false;
static uint8_t mouse_buttons = 0;

// Reports are sent from the UI and the air-mouse task, so serialize them.
static SemaphoreHandle_t report_mutex = xSemaphoreCreateMutex();
struct ReportLock {
  ReportLock() { xSemaphoreTake(report_mutex, portMAX_DELAY); }
  ~ReportLock() { xSemaphoreGive(report_mutex); }
};

// ---------------- Paired computers ----------------
// The remote keeps a number for each paired ("bonded") computer, stable while it stays
// paired. One is "selected": only it may connect, using the Bluetooth controller's
// accept list, so other paired computers nearby can't grab the remote. With none
// selected (first start, or after forgetting the selected one) any paired computer may
// connect, and the first that does becomes selected.
//
// Pairing mode lets only a computer that isn't paired yet pair. A paired computer that
// connects meanwhile is kept connected but "on hold" (it gets no input): turned away,
// a Linux PC reconnects at once, over and over, and blocks the new one. When pairing
// ends, a computer on hold that isn't the selected one is disconnected.
//
// NimBLE calls the callbacks from its own task; they only record what happened, and
// ble_hid_loop() (main loop) decides. Shared fields are guarded by s_mux.

static const int MAX_KNOWN = CONFIG_BT_NIMBLE_MAX_BONDS;
static const int MAX_CONNS = CONFIG_BT_NIMBLE_MAX_CONNECTIONS;
static const uint32_t PAIRING_MS = 60000;

// ---- Power ----
// Transmit power: +3 dBm reaches across a living room; the maximum (+9) costs more.
static const esp_power_level_t TX_POWER = ESP_PWR_LVL_P3;
// Connection timing asked of the computer once connected: a short interval (7.5-15 ms)
// so input goes out at once, plus "peripheral latency": with nothing to send, the
// remote may skip up to 30 slots in a row (~0.45 s), so its radio mostly sleeps.
static const uint16_t CONN_MIN_ITVL = 6;    // x 1.25 ms
static const uint16_t CONN_MAX_ITVL = 12;   // x 1.25 ms
static const uint16_t CONN_LATENCY = 30;    // slots it may skip
static const uint16_t CONN_TIMEOUT = 500;   // x 10 ms: link lost after 5 s of silence
static const uint32_t CONN_ASK_AFTER_MS = 2000;  // let the computer finish setting up first

struct Known {
  NimBLEAddress addr;
  uint8_t num;
};
struct Conn {
  uint16_t handle;
  NimBLEAddress id;
};

static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
static Known s_known[MAX_KNOWN];   // paired computers and their numbers
static int s_nknown = 0;
static Conn s_conns[MAX_CONNS];    // open connections
static int s_nconn = 0;
static uint8_t s_sel = 0;          // selected computer number (0 = any paired computer)
static bool s_pairing = false;
static uint32_t s_pair_until = 0;
static uint16_t s_active = BLE_HS_CONN_HANDLE_NONE;  // the connection that gets input
static uint8_t s_active_num = 0;
static volatile bool s_dirty = true;     // something happened: ble_hid_loop() re-checks
static volatile bool s_new_bond = false;
static NimBLEAddress s_new_addr;
static volatile uint32_t s_version = 1;
static NimBLEServer *s_server;
static uint16_t s_ask_handle = BLE_HS_CONN_HANDLE_NONE;  // connection to ask for low-power timing
static uint32_t s_ask_at = 0;
static uint8_t s_ask_step = 0;  // 1 = ask at s_ask_at, 2 = report what was agreed at s_ask_at
static void conn_timing_loop();

static int known_index(const NimBLEAddress &a) {  // call under s_mux
  for (int i = 0; i < s_nknown; i++)
    if (s_known[i].addr == a && s_known[i].addr.getType() == a.getType()) return i;
  return -1;
}

static uint8_t number_of(const NimBLEAddress &a) {  // call under s_mux
  int i = known_index(a);
  return i < 0 ? 0 : s_known[i].num;
}

static void save_known() {
  struct Rec {
    uint8_t a[6], type, num;
  } recs[MAX_KNOWN];
  int n;
  uint8_t sel;
  portENTER_CRITICAL(&s_mux);
  n = s_nknown;
  for (int i = 0; i < n; i++) {
    memcpy(recs[i].a, s_known[i].addr.getNative(), 6);
    recs[i].type = s_known[i].addr.getType();
    recs[i].num = s_known[i].num;
  }
  sel = s_sel;
  portEXIT_CRITICAL(&s_mux);
  Preferences p;
  p.begin("bt", false);
  p.putBytes("known", recs, n * sizeof(Rec));
  p.putUChar("sel", sel);
  p.end();
}

static void load_known() {
  struct Rec {
    uint8_t a[6], type, num;
  } recs[MAX_KNOWN];
  Preferences p;
  size_t len = 0;
  uint8_t sel = 0;
  if (p.begin("bt", true)) {
    len = p.getBytes("known", recs, sizeof(recs));
    sel = p.getUChar("sel", 0);
    p.end();
  }
  portENTER_CRITICAL(&s_mux);
  s_nknown = 0;
  for (size_t i = 0; i < len / sizeof(Rec); i++) {
    ble_addr_t a;  // (not NimBLEAddress(uint8_t[6]): that one reverses the bytes)
    a.type = recs[i].type;
    memcpy(a.val, recs[i].a, 6);
    s_known[s_nknown++] = {NimBLEAddress(a), recs[i].num};
  }
  s_sel = sel;
  portEXIT_CRITICAL(&s_mux);
}

// Brings the numbered list in line with NimBLE's bonds: new bonds get the lowest free
// number, forgotten ones drop out (NimBLE also drops the oldest when its list is full).
static void sync_known() {
  Known next[MAX_KNOWN];
  int n = 0;
  int bonds = NimBLEDevice::getNumBonds();  // (reads flash: not inside the lock)
  for (int b = 0; b < bonds && n < MAX_KNOWN; b++) next[n++] = {NimBLEDevice::getBondedAddress(b), 0};
  portENTER_CRITICAL(&s_mux);
  for (int i = 0; i < n; i++) next[i].num = number_of(next[i].addr);
  for (int i = 0; i < n; i++) {
    if (next[i].num) continue;
    for (uint8_t num = 1;; num++) {
      bool used = false;
      for (int j = 0; j < n; j++) used |= next[j].num == num;
      if (!used) {
        next[i].num = num;
        break;
      }
    }
  }
  bool changed = n != s_nknown;
  for (int i = 0; i < n && !changed; i++)
    changed = !(next[i].addr == s_known[i].addr) || next[i].num != s_known[i].num;
  memcpy(s_known, next, sizeof(Known) * n);  // Known is plain data
  s_nknown = n;
  bool sel_ok = false;
  for (int i = 0; i < n; i++) sel_ok |= s_known[i].num == s_sel;
  if (!sel_ok && s_sel) {
    s_sel = 0;
    changed = true;
  }
  portEXIT_CRITICAL(&s_mux);
  if (changed) {
    save_known();
    s_version++;
  }
}

// Advertising: only to the selected computer, or to anyone in pairing mode / with
// none selected. Runs only while nobody who should have the remote is connected.
static void apply_advertising() {
  NimBLEAdvertising *adv = NimBLEDevice::getAdvertising();
  adv->stop();
  while (NimBLEDevice::getWhiteListCount())
    NimBLEDevice::whiteListRemove(NimBLEDevice::getWhiteListAddress(0));
  portENTER_CRITICAL(&s_mux);
  bool pairing = s_pairing;
  uint8_t sel = s_sel;
  int k = -1;
  for (int i = 0; i < s_nknown; i++)
    if (s_known[i].num == sel) k = i;
  NimBLEAddress sel_addr = k >= 0 ? s_known[k].addr : NimBLEAddress();
  bool active = s_active != BLE_HS_CONN_HANDLE_NONE;
  portEXIT_CRITICAL(&s_mux);
  bool filter = !pairing && sel && k >= 0;
  if (filter && !NimBLEDevice::whiteListAdd(sel_addr)) {
    Serial.println("[ble] couldn't set the accept list; any paired computer may connect");
    filter = false;
  }
  adv->setScanFilter(false, filter);
  if (pairing || !active) adv->start();
  if (pairing) Serial.println("[ble] pairing mode: advertising for a new computer");
  else if (filter) Serial.printf("[ble] advertising for Computer %d only\n", sel);
  else Serial.println("[ble] advertising for any paired computer");
}

static void disconnect_others(uint8_t keep_num) {
  uint16_t drop[MAX_CONNS];
  int n = 0;
  portENTER_CRITICAL(&s_mux);
  for (int i = 0; i < s_nconn; i++)
    if (!keep_num || number_of(s_conns[i].id) != keep_num) drop[n++] = s_conns[i].handle;
  portEXIT_CRITICAL(&s_mux);
  for (int i = 0; i < n; i++) s_server->disconnect(drop[i]);
}

class ServerCallbacks : public NimBLEServerCallbacks {
  void onConnect(NimBLEServer *server, ble_gap_conn_desc *desc) override {
    NimBLEAddress id(desc->peer_id_addr);
    bool turn_away;
    portENTER_CRITICAL(&s_mux);
    if (s_nconn < MAX_CONNS) s_conns[s_nconn++] = {desc->conn_handle, id};
    // Safety net behind the accept list: the selected computer only, unless pairing
    turn_away = !s_pairing && s_sel && number_of(id) != s_sel;
    bool pairing = s_pairing;
    portEXIT_CRITICAL(&s_mux);
    Serial.printf("[ble] connected: %s%s\n", id.toString().c_str(), turn_away ? " (not selected: disconnecting)" : "");
    if (turn_away) server->disconnect(desc->conn_handle);
    else if (pairing) NimBLEDevice::startAdvertising();  // stay findable for the new computer
    s_dirty = true;
  }
  void onDisconnect(NimBLEServer *server, ble_gap_conn_desc *desc) override {
    portENTER_CRITICAL(&s_mux);
    for (int i = 0; i < s_nconn; i++)
      if (s_conns[i].handle == desc->conn_handle) s_conns[i] = s_conns[--s_nconn];
    if (s_active == desc->conn_handle) {
      s_active = BLE_HS_CONN_HANDLE_NONE;
      connected = false;
    }
    portEXIT_CRITICAL(&s_mux);
    Serial.println("[ble] disconnected");
    s_dirty = true;
  }
  void onAuthenticationComplete(ble_gap_conn_desc *desc) override {
    NimBLEAddress id(desc->peer_id_addr);  // a private address is resolved by now
    bool turn_away, is_new;
    portENTER_CRITICAL(&s_mux);
    for (int i = 0; i < s_nconn; i++)
      if (s_conns[i].handle == desc->conn_handle) s_conns[i].id = id;
    is_new = desc->sec_state.bonded && known_index(id) < 0;
    turn_away = !s_pairing && s_sel && !is_new && number_of(id) != s_sel;
    portEXIT_CRITICAL(&s_mux);
    Serial.printf("[ble] pairing %s (bonded=%d%s)\n", desc->sec_state.encrypted ? "OK" : "FAILED",
                  desc->sec_state.bonded, is_new ? ", new computer" : "");
    if (turn_away) s_server->disconnect(desc->conn_handle);
    if (is_new) {
      s_new_addr = id;
      s_new_bond = true;
    }
    s_dirty = true;
  }
};

static void set_pairing(bool on) {
  portENTER_CRITICAL(&s_mux);
  s_pairing = on;
  s_pair_until = millis() + PAIRING_MS;
  portEXIT_CRITICAL(&s_mux);
  s_dirty = true;
  s_version++;
}

void ble_hid_loop() {
  if (s_pairing && (int32_t)(millis() - s_pair_until) >= 0) {
    Serial.println("[ble] pairing mode timed out");
    bt_pair_cancel();
  }
  conn_timing_loop();
  if (!s_dirty) return;
  s_dirty = false;
  bool readvertise = false;

  if (s_new_bond) {  // a new computer paired: it becomes the selected one
    s_new_bond = false;
    sync_known();
    portENTER_CRITICAL(&s_mux);
    uint8_t num = number_of(s_new_addr);
    if (num) s_sel = num;
    bool was_pairing = s_pairing;
    s_pairing = false;
    portEXIT_CRITICAL(&s_mux);
    Serial.printf("[ble] paired Computer %d\n", num);
    save_known();
    if (was_pairing) disconnect_others(num);
    readvertise = true;
  }

  // Which connection gets input: the selected computer's (or, with none selected,
  // the first one, which then becomes selected once it is paired)
  portENTER_CRITICAL(&s_mux);
  uint16_t active = BLE_HS_CONN_HANDLE_NONE;
  uint8_t active_num = 0;
  bool auto_select = false;
  if (!s_pairing) {
    for (int i = 0; i < s_nconn && active == BLE_HS_CONN_HANDLE_NONE; i++) {
      uint8_t num = number_of(s_conns[i].id);
      if (s_sel ? num == s_sel : true) {
        active = s_conns[i].handle;
        active_num = num;
      }
    }
    if (!s_sel && active_num) {
      s_sel = active_num;
      auto_select = true;
    }
  }
  bool changed = active != s_active || active_num != s_active_num;
  s_active = active;
  s_active_num = active_num;
  connected = active != BLE_HS_CONN_HANDLE_NONE;
  portEXIT_CRITICAL(&s_mux);

  if (auto_select) {
    Serial.printf("[ble] Computer %d connected: it is now the selected one\n", active_num);
    save_known();
    readvertise = true;
  }
  if (readvertise) apply_advertising();
  else if (changed && active != BLE_HS_CONN_HANDLE_NONE) NimBLEDevice::getAdvertising()->stop();
  if (changed || readvertise) s_version++;
  if (changed && active != BLE_HS_CONN_HANDLE_NONE) {
    s_ask_handle = active;
    s_ask_at = millis() + CONN_ASK_AFTER_MS;
    s_ask_step = 1;
  }
}

static void print_conn_timing(uint16_t handle, const char *prefix) {
  ble_gap_conn_desc d;
  if (ble_gap_conn_find(handle, &d) != 0) return;
  Serial.printf("%sinterval %.2f ms, latency %d, timeout %d ms\n", prefix, d.conn_itvl * 1.25f,
                d.conn_latency, d.supervision_timeout * 10);
}

// Asks the computer in use for the low-power connection timing, then logs what it chose.
static void conn_timing_loop() {
  if (!s_ask_step || (int32_t)(millis() - s_ask_at) < 0) return;
  if (s_ask_handle != s_active) {
    s_ask_step = 0;
    return;
  }
  if (s_ask_step == 1) {
    print_conn_timing(s_ask_handle, "[ble] connection timing was ");
    s_server->updateConnParams(s_ask_handle, CONN_MIN_ITVL, CONN_MAX_ITVL, CONN_LATENCY, CONN_TIMEOUT);
    s_ask_step = 2;
    s_ask_at = millis() + 3000;
  } else {
    print_conn_timing(s_ask_handle, "[ble] connection timing now ");
    s_ask_step = 0;
  }
}

void ble_hid_begin(const char *name) {
  NimBLEDevice::init(name);
  NimBLEDevice::setPower(TX_POWER);
  // Bonding + secure connections, "just works" pairing (no PIN on the remote)
  NimBLEDevice::setSecurityAuth(true, false, true);
  NimBLEDevice::setSecurityIOCap(BLE_HS_IO_NO_INPUT_OUTPUT);

  s_server = NimBLEDevice::createServer();
  s_server->setCallbacks(new ServerCallbacks());

  hid = new NimBLEHIDDevice(s_server);
  in_keyboard = hid->inputReport(RID_KEYBOARD);
  in_mouse = hid->inputReport(RID_MOUSE);
  in_media = hid->inputReport(RID_MEDIA);
  hid->manufacturer()->setValue(DEVICE_MAKER);
  hid->pnp(0x02, 0xE502, 0xA111, 0x0210);
  hid->hidInfo(0x00, 0x01);
  hid->reportMap((uint8_t *)REPORT_MAP, sizeof(REPORT_MAP));
  hid->startServices();
  hid->setBatteryLevel(100);

  NimBLEAdvertising *adv = s_server->getAdvertising();
  adv->setAppearance(0x03C2);  // HID mouse
  adv->addServiceUUID(hid->hidService()->getUUID());
  adv->setScanResponse(true);

  load_known();
  sync_known();
  Serial.printf("[ble] \"%s\" (%s), %d paired computer(s), selected: %d\n", name,
                NimBLEDevice::getAddress().toString().c_str(), s_nknown, s_sel);
  apply_advertising();
}

bool ble_hid_connected() { return connected; }

void ble_hid_prepare_sleep() {
  s_server->advertiseOnDisconnect(false);  // or the computer reconnects at once
  NimBLEDevice::getAdvertising()->stop();
  disconnect_others(0);
  delay(200);  // let the disconnects go out
}

// ---- For the Bluetooth panel ----
int bt_list(BtComputer *out, int max) {
  int n = 0;
  portENTER_CRITICAL(&s_mux);
  for (uint8_t num = 1; num < 32 && n < max && n < s_nknown; num++) {
    for (int i = 0; i < s_nknown; i++) {
      if (s_known[i].num != num) continue;
      bool conn = false;
      for (int c = 0; c < s_nconn; c++) conn |= number_of(s_conns[c].id) == num;
      out[n++] = {num, num == s_sel, num == s_active_num && s_active != BLE_HS_CONN_HANDLE_NONE, conn};
    }
  }
  portEXIT_CRITICAL(&s_mux);
  return n;
}

uint8_t bt_selected() { return s_sel; }

void bt_renumber() {
  portENTER_CRITICAL(&s_mux);
  NimBLEAddress sel_addr;
  bool had_sel = false;
  for (int i = 0; i < s_nknown; i++)
    if (s_known[i].num == s_sel) sel_addr = s_known[i].addr, had_sel = true;
  s_nknown = 0;  // forget the numbers: sync_known() hands out 1, 2, ... again
  portEXIT_CRITICAL(&s_mux);
  sync_known();
  portENTER_CRITICAL(&s_mux);
  s_sel = had_sel ? number_of(sel_addr) : 0;
  portEXIT_CRITICAL(&s_mux);
  save_known();
  apply_advertising();
  s_dirty = true;
  s_version++;
}

void bt_print() {
  portENTER_CRITICAL(&s_mux);
  Known k[MAX_KNOWN];
  int n = s_nknown;
  memcpy(k, s_known, sizeof(Known) * n);
  int nconn = s_nconn;
  Conn conns[MAX_CONNS];
  memcpy(conns, s_conns, sizeof(Conn) * nconn);
  portEXIT_CRITICAL(&s_mux);
  for (int i = 0; i < n; i++)
    Serial.printf("[bt]   Computer %d = %s%s\n", k[i].num, k[i].addr.toString().c_str(), k[i].num == s_sel ? " (selected)" : "");
  Serial.printf("[bt]   connections %d, advertising %d, accept list:", nconn, NimBLEDevice::getAdvertising()->isAdvertising());
  for (size_t i = 0; i < NimBLEDevice::getWhiteListCount(); i++)
    Serial.printf(" %s", NimBLEDevice::getWhiteListAddress(i).toString().c_str());
  Serial.println();
  for (int i = 0; i < nconn; i++) {
    Serial.printf("[bt]   %s: ", conns[i].id.toString().c_str());
    print_conn_timing(conns[i].handle, "");
  }
}
uint8_t bt_active() { return connected ? s_active_num : 0; }

void bt_select(uint8_t num) {
  portENTER_CRITICAL(&s_mux);
  bool known = false;
  for (int i = 0; i < s_nknown; i++) known |= s_known[i].num == num;
  bool same = s_sel == num && !s_pairing;
  if (known) {
    s_sel = num;
    s_pairing = false;
  }
  portEXIT_CRITICAL(&s_mux);
  if (!known || same) return;
  Serial.printf("[ble] switching to Computer %d\n", num);
  save_known();
  apply_advertising();
  disconnect_others(num);
  s_dirty = true;
  s_version++;
}

void bt_forget(uint8_t num) {
  NimBLEAddress addr;
  bool found = false;
  portENTER_CRITICAL(&s_mux);
  for (int i = 0; i < s_nknown; i++)
    if (s_known[i].num == num) {
      addr = s_known[i].addr;
      found = true;
    }
  portEXIT_CRITICAL(&s_mux);
  if (!found) return;
  Serial.printf("[ble] forgetting Computer %d\n", num);
  uint16_t drop = BLE_HS_CONN_HANDLE_NONE;
  portENTER_CRITICAL(&s_mux);
  for (int i = 0; i < s_nconn; i++)
    if (s_conns[i].id == addr) drop = s_conns[i].handle;
  portEXIT_CRITICAL(&s_mux);
  if (drop != BLE_HS_CONN_HANDLE_NONE) s_server->disconnect(drop);
  NimBLEDevice::deleteBond(addr);
  sync_known();  // also clears the selection if it was this one
  apply_advertising();
  s_dirty = true;
  s_version++;
}

void bt_pair_start() {
  Serial.println("[ble] pairing mode for 60 s");
  set_pairing(true);
  apply_advertising();
  // The computer in use is kept on hold rather than disconnected (see above)
}

void bt_pair_cancel() {
  if (!s_pairing) return;
  Serial.println("[ble] pairing mode off");
  set_pairing(false);
  disconnect_others(s_sel);  // a computer on hold that isn't the selected one
  apply_advertising();
}

int bt_pair_seconds_left() {
  if (!s_pairing) return 0;
  int32_t left = (int32_t)(s_pair_until - millis());
  return left <= 0 ? 0 : (left + 999) / 1000;
}

uint32_t bt_version() { return s_version; }

static void send_mouse(int dx, int dy, int wheel, int pan) {
  if (!connected) return;
  ReportLock lock;
  uint8_t r[5] = {mouse_buttons, (uint8_t)(int8_t)dx, (uint8_t)(int8_t)dy,
                  (uint8_t)(int8_t)wheel, (uint8_t)(int8_t)pan};
  in_mouse->setValue(r, sizeof(r));
  in_mouse->notify();
}

static int clamp127(int v) { return v > 127 ? 127 : (v < -127 ? -127 : v); }

void mouse_move(int dx, int dy, int wheel, int pan) {
  // Split large moves into several reports so nothing is clipped
  while (dx || dy || wheel || pan) {
    int sx = clamp127(dx), sy = clamp127(dy), sw = clamp127(wheel), sp = clamp127(pan);
    send_mouse(sx, sy, sw, sp);
    dx -= sx; dy -= sy; wheel -= sw; pan -= sp;
  }
}

void mouse_press(uint8_t b) {
  { ReportLock lock; mouse_buttons |= b; }
  send_mouse(0, 0, 0, 0);
}
void mouse_release(uint8_t b) {
  { ReportLock lock; mouse_buttons &= ~b; }
  send_mouse(0, 0, 0, 0);
}
void mouse_click(uint8_t b) { mouse_press(b); delay(10); mouse_release(b); }

void key_press(uint8_t modifiers, uint8_t keycode) {
  if (!connected) return;
  ReportLock lock;
  uint8_t r[8] = {modifiers, 0, keycode, 0, 0, 0, 0, 0};
  in_keyboard->setValue(r, sizeof(r));
  in_keyboard->notify();
}

void key_release_all() {
  if (!connected) return;
  ReportLock lock;
  uint8_t r[8] = {0};
  in_keyboard->setValue(r, sizeof(r));
  in_keyboard->notify();
}

void key_tap(uint8_t modifiers, uint8_t keycode) {
  key_press(modifiers, keycode);
  delay(10);
  key_release_all();
}

void media_press(uint16_t usage) {
  if (!connected) return;
  ReportLock lock;
  uint8_t r[2] = {(uint8_t)(usage & 0xFF), (uint8_t)(usage >> 8)};
  in_media->setValue(r, 2);
  in_media->notify();
}

void media_release() {
  if (!connected) return;
  ReportLock lock;
  uint8_t z[2] = {0, 0};
  in_media->setValue(z, 2);
  in_media->notify();
}

void media_tap(uint16_t usage) {
  media_press(usage);
  delay(10);
  media_release();
}

void ble_hid_set_battery(uint8_t percent) {
  if (hid) hid->setBatteryLevel(percent);
}
