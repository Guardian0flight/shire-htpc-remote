// Pointer calibration screen: walks through holding still, tilting the tip up and down
// and turning it left, so pointing works however the motion chip sits on the board.
// Opened from the Workshop page (and by itself the first time Air is switched on, on a
// board that was never calibrated); covers the whole screen.
#pragma once

void ptr_panel_open();
void ptr_panel_close();  // also called before the screen is rebuilt
void ptr_panel_poll();   // a few times a second
bool ptr_panel_is_open();
