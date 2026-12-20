// Battery log: the battery voltage every few minutes, plus events (start-up, deep rest,
// waking), kept in flash for about a week. Serial "batlog" prints it, "batlog clear"
// empties it. For comparing how fast the battery drains.
#pragma once

void batlog_begin();                 // after the flash file system is mounted (macros_begin)
void batlog_loop();                  // call every loop(): writes a line every 5 minutes
void batlog_event(const char *what);  // a line now, e.g. "rest"
void batlog_print();
void batlog_clear();
