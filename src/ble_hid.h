// Bluetooth LE HID: one device that is a mouse, a keyboard and a media remote.
#pragma once
#include <stdint.h>

#define MOUSE_LEFT   0x01
#define MOUSE_RIGHT  0x02
#define MOUSE_MIDDLE 0x04

void ble_hid_begin(const char *name);
void ble_hid_loop();       // call from loop(): pairing timeout and switching computers
bool ble_hid_connected();  // the selected computer is connected and gets input
void ble_hid_prepare_sleep();  // before deep rest: stop advertising, disconnect politely

// Paired computers, numbered 1, 2, ... (a computer keeps its number while it stays paired).
// Only the selected one may connect; others nearby can't take over the remote.
struct BtComputer {
  uint8_t number;
  bool selected;
  bool active;     // connected and getting input
  bool connected;  // connected (maybe on hold during pairing mode)
};
int bt_list(BtComputer *out, int max);  // sorted by number
uint8_t bt_selected();                  // 0 = none: any paired computer may connect
uint8_t bt_active();                    // connected computer getting input (0 = none)
void bt_select(uint8_t number);         // switch: disconnects the computer in use
void bt_forget(uint8_t number);         // unpair (on the remote's side)
void bt_pair_start();                   // 60 s in which only a new computer may connect
void bt_pair_cancel();
int bt_pair_seconds_left();             // 0 = not in pairing mode
uint32_t bt_version();                  // changes whenever any of this does
void bt_print();
void bt_renumber();                     // number the paired computers 1, 2, ... afresh (serial "bt renumber")                        // addresses, connections and accept list (serial "bt")

// Mouse
void mouse_move(int dx, int dy, int wheel = 0, int pan = 0);
void mouse_press(uint8_t buttons);
void mouse_release(uint8_t buttons);
void mouse_click(uint8_t buttons);

// Keyboard (HID usage codes; modifiers are the HID modifier bitmask)
void key_press(uint8_t modifiers, uint8_t keycode);
void key_release_all();
void key_tap(uint8_t modifiers, uint8_t keycode);

// Media / consumer-control keys (HID consumer usage, e.g. 0xCD play/pause)
void media_press(uint16_t usage);
void media_release();
void media_tap(uint16_t usage);

// 0-100, shown as the device battery level on the PC
void ble_hid_set_battery(uint8_t percent);
