// Desktop tests for the recipe commands (console.cpp) and the recipe store (recipes.cpp).
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include "console.h"
#include <Preferences.h>
#include "linkbuf.h"
#include "recipes.h"
#include "settings.h"

static int fails = 0;
#define CHECK(c, ...)                                   \
  do {                                                  \
    if (!(c)) {                                         \
      fails++;                                          \
      printf("  FAIL line %d: ", __LINE__);             \
      printf(__VA_ARGS__);                              \
      printf("\n");                                     \
    }                                                   \
  } while (0)

static std::vector<std::string> lines;
static void capture(const char* t) { lines.push_back(t); }
static std::string run(const char* cmd) {
  lines.clear();
  consoleLine(cmd, capture);
  std::string all;
  for (auto& l : lines) all += l + "\n";
  printf("> %s\n%s", cmd, all.c_str());
  return all;
}
static bool has(const std::string& s, const char* t) { return s.find(t) != std::string::npos; }

int main() {
  settingsLoad();
  recipesLoad();
  std::string info = run("info");
  CHECK(has(info, "name Coffee Scale") && has(info, "accent #26DBFF") && has(info, "recipes 2 of 12") &&
            has(info, "firmware "),
        "info");
  settings.accentHue = 0;
  settings.accentSat = 100;
  CHECK(has(run("info"), "accent #FF0000"), "info follows the accent setting");
  settings.accentSat = 0;
  CHECK(has(run("info"), "accent #FFFFFF"), "white accent");
  CHECK(recipesCount() == 2, "should start with the two examples (%d)", recipesCount());
  std::string o = run("list");
  CHECK(has(o, " 1  V60, 90C") && has(o, " 2  Orea"), "list");
  o = run("show 1");
  CHECK(has(o, "15 g coffee, 250 g water (1:16.7)") && has(o, "0:00-0:10  pour 45 g, to 45 g") &&
            has(o, "0:10-0:55  wait") && has(o, "1:30-2:20  drawdown"),
        "show 1");
  o = run("ADD Kalita Wave, 92C, 20g, 60(10):[30]:260(40 static)");
  CHECK(has(o, "Added as recipe 3") && recipesCount() == 3 && has(o, "static"), "add (upper case command)");
  o = run("add V60, 90C, 45(10):[45:205(35)");
  CHECK(has(o, "Not added: Expected wait time at character 21") && recipesCount() == 3, "bad code rejected");
  o = run("add");
  CHECK(has(o, "Add what?"), "add with nothing");
  o = run("del 9");
  CHECK(has(o, "No recipe 9 (there are 3)"), "del out of range");
  o = run("del x");
  CHECK(has(o, "No recipe 0") && recipesCount() == 3, "del not a number");
  o = run("set 2 Orea, 92C, 50(10):[40]:200(30):{2:10}");
  CHECK(has(o, "Saved recipe 2") && !strncmp(recipeCode(1), "Orea, 92C", 9) && recipesCount() == 3 &&
            has(o, "50 g coffee") == false && has(o, "250 g water"),
        "set replaces in place");
  o = run("set 2 Orea, 92C, 50(10:[40]");
  CHECK(has(o, "Not saved: Expected ')' at character") && !strncmp(recipeCode(1), "Orea, 92C, 50(10):[40]", 22),
        "a bad set leaves the recipe alone");
  o = run("set 7 V60, 45(10)");
  CHECK(has(o, "Not saved: No recipe 7 (there are 3)"), "set out of range");
  o = run("set 2");
  CHECK(has(o, "Set recipe 2 to what?"), "set without a code");
  o = run("set");
  CHECK(has(o, "Set which?"), "set without a number");
  o = run("del 1");
  CHECK(has(o, "Deleted. 2 left") && !strncmp(recipeCode(0), "Orea", 4), "del 1 shifts the rest up");

  // Saved across a restart
  recipesLoad();
  CHECK(recipesCount() == 2 && !strncmp(recipeCode(1), "Kalita", 6), "not kept after reload (%d)", recipesCount());

  // Full, and too long
  for (int i = recipesCount(); i < MAX_RECIPES; i++) run("add 50(10):200(40)");
  o = run("add 50(10):200(40)");
  CHECK(has(o, "Full") && recipesCount() == MAX_RECIPES, "full");
  run("del 1");
  std::string longCode = "V60, 90C, ";
  while (longCode.size() < RECIPE_CODE_MAX) longCode += "10(5):";
  o = run(("add " + longCode).c_str());
  CHECK(has(o, "Too long"), "too long");

  o = run("reset");
  CHECK(recipesCount() == 2 && has(o, "Back to the example recipes"), "reset");
  o = run("frobnicate");
  CHECK(has(o, "Unknown command"), "unknown command");
  o = run("help");
  CHECK(has(o, "add <code>"), "help");
  run("del 1");
  run("del 1");
  o = run("list");
  CHECK(has(o, "No recipes saved"), "empty list");

  // Bluetooth text: lines from packets, replies in packets
  {
    LineIn in;
    char line[160];
    in.add("li", 2, 1000);
    CHECK(!in.take(line, sizeof line, 1100), "half a line came out early");
    const char* packet = "st\r\nshow 1\nadd 45(10";
    in.add(packet, strlen(packet), 1150);
    CHECK(in.take(line, sizeof line, 1150) && !strcmp(line, "list"), "line split across packets: '%s'", line);
    CHECK(in.take(line, sizeof line, 1150) && !strcmp(line, "show 1"), "second line in a packet: '%s'", line);
    CHECK(!in.take(line, sizeof line, 1200), "unfinished line came out before the pause");
    CHECK(in.take(line, sizeof line, 1150 + LineIn::PAUSE_MS) && !strcmp(line, "add 45(10"),
          "no newline: should end at the pause ('%s')", line);
    CHECK(!in.take(line, sizeof line, 5000), "nothing left");
    std::string big(400, 'x');
    in.add(big.c_str(), big.size(), 6000);
    CHECK(in.take(line, sizeof line, 6000) && strlen(line) == sizeof line - 1, "an overlong line is cut short");

    TextOut out;
    out.addLine("Added as recipe 3");
    out.addLine("V60");
    std::string sent;
    char piece[20];
    size_t n;
    int packets = 0;
    while ((n = out.next(piece, sizeof piece)) > 0) { sent.append(piece, n); packets++; }
    CHECK(sent == "Added as recipe 3\r\nV60\r\n" && packets == 2, "replies in 20-byte packets: %d packets", packets);
    for (int i = 0; i < 1000; i++) out.addLine("a long line of reply text that fills the queue up");
    size_t total = 0;
    while ((n = out.next(piece, sizeof piece)) > 0) total += n;
    CHECK(total > 2000 && total <= 3072, "a full queue drops the rest (%zu bytes)", total);
  }

  // Recipes saved by the first firmware (120-byte codes) are carried across to the longer ones
  {
    Preferences prefs;
    prefs.begin("recipes", false);
    static char old[MAX_RECIPES][120];
    memset(old, 0, sizeof old);
    snprintf(old[0], 120, "V60, 90C, 45(10):[45]:205(35):{2:20}");
    snprintf(old[1], 120, "Kalita, 92C, 20g, 60(10):[30]:260(40)");
    prefs.putUShort("ver", 1);
    prefs.putUShort("n", 2);
    prefs.putBytes("codes", old, sizeof old);
    prefs.end();
    recipesLoad();
    CHECK(recipesCount() == 2 && !strcmp(recipeCode(1), "Kalita, 92C, 20g, 60(10):[30]:260(40)"),
          "old recipes kept (%d: '%s')", recipesCount(), recipeCode(1));
    std::string o2 = run("add \"Ethiopia Guji\", V60, 90C, 45(10):[45]:205(35):{2:20}");
    CHECK(has(o2, "Added as recipe 3") && has(o2, "Ethiopia Guji \xE2\x80\xA2 V60 \xE2\x80\xA2 90\xC2\xB0" "C: 15 g coffee"),
          "named recipe added and shown");
    recipesLoad();
    CHECK(recipesCount() == 3 && !strncmp(recipeCode(2), "\"Ethiopia", 9), "kept in the new layout (%d)", recipesCount());
    const std::string code = "\"Finca El Paraiso Lychee Anaerobic\", Kalita Wave, 92C, 20g, "
                             "60(10 swirl):[30]:70(15 static):[10]:80(15):70(15 static):{3:00}, swirl gently";
    o2 = run(("add " + code).c_str());
    CHECK(has(o2, "Added") && code.size() > 120, "a %zu-character code fits now: %s", code.size(), o2.c_str());
  }

  printf("\n%s (%d failures)\n", fails ? "FAILED" : "all passed", fails);
  return fails ? 1 : 0;
}
