// Text commands for the saved recipes, over USB serial or Bluetooth (phonelink.h).
//
//   help            the commands
//   list            the saved recipes, numbered
//   show <n>        recipe n step by step: times and weights
//   add <code>      save a brew code, e.g.  add V60, 90C, 45(10):[45]:205(35):{2:20}
//   set <n> <code>  replace recipe n, keeping its place in the list
//   del <n>         delete recipe n
//   reset           back to the two example recipes
//   info            name, firmware version, accent colour (#RRGGBB) and recipe count
//
// No Arduino dependencies, so it builds on the desktop for tests.
#pragma once

// Handles one line of input. Replies through print(), one line per call (no newline).
void consoleLine(const char* line, void (*print)(const char* text));
