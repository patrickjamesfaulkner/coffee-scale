# Coffee Scale

A pour-over scale with guided recipes, on a **Waveshare ESP32-S3-Touch-AMOLED-1.75** (466×466 round AMOLED) with **three load cells**. It's a sibling of the grinder controller and shares its look and UI building blocks.

![UI preview](ui-preview.png)

*Rendered from the real UI code in the desktop simulator, on a simulated three-leg platform. Top row: choosing a mode; the V60 recipe's bloom (the white dot is where you should be by now); its second pour, behind the dot; ratio mode part way to its target. Bottom row: the calibration walkthrough (start, a leg lighting up as the weight sits over it, capturing, result).*

## Status

| Part | State |
|---|---|
| Board support: display, touch, battery and charging, PWR button, sleep | **Written, compiles; not yet run on the board** |
| Load cells: 3 × HX711 driver, per-cell calibration walkthrough, adaptive smoothing | **Done**, tested against a simulated three-leg platform |
| Scale screen: weight, tare, timer (auto-start on pour), flow rate, battery, status | **Done** |
| Settings: Scale (auto timer, resolution, ratio, calibrate), Display (accent colour, brightness, sleep), System (battery, load cells, reset) | **Done** |
| Auto timer that waits for the coffee, then starts on the first pour; readout to 1, 0.1 or 0.01 g | **Done**, tested in the simulator |
| Recipe code parser with dose scaling | **Done**, with tests |
| Ratio mode and guided recipe brewing, with a mode picker | **Done**, tested in the simulator |
| Adding recipes over USB (typed commands) | **Done** |
| Adding recipes from a phone over Bluetooth: a web page (no app needed), or the same commands from a BLE terminal app | **Written, compiles; not yet run on the board.** The page is tested in its demo mode. |

---

## Parts

The scale comes in two pieces joined by a detachable cable, so the screen can sit wherever suits you:
- **Module:** the board, screen and battery.
- **Base:** the platform, load cells and amplifiers.

**Module**

| Qty | Part | Notes |
|---|---|---|
| 1 | Waveshare ESP32-S3-Touch-AMOLED-1.75 | The bundled speaker isn't used. |
| 1 | 3.7 V LiPo, about 500–1000 mAh, **MX1.25 2-pin** plug | Check polarity. Get one with built-in protection. |
| 1 | Panel-mount USB-C extension that carries **data** | Only needed if the housing covers the board's own USB-C. It must carry data so firmware can still be flashed through it. |
| 1 | 8-way 2.54 mm Dupont housing and female crimps | Plugs onto header H2 and holds the six wires together so none can work loose. Six female jumper leads cut in half also work. |
| 4 | 100 Ω resistors, ¼ W | One in series with each clock and data line, at the header. They protect the board's pins. |
| 1 | PG7 cable gland | Fixes the cable into the housing. It takes cable of about 3–6 mm. |

**Cable**

| Qty | Part | Notes |
|---|---|---|
| 1 + 1 spare | GX12 **7-pin** set: female cable plug and male panel socket | From AliExpress, Amazon UK or eBay. Quality varies, hence the spare. |
| up to 1.5 m | Slim flexible cable, 7 or more cores, about 5 mm across | Must fit the plug's cable clamp. Suitable types: LiYY 8 × 0.14 mm² control cable, or the cores of a slim stranded Ethernet patch lead. Don't use solid-core cable: it breaks when flexed. |
| | Thin heatshrink, about 1.5 mm and 3 mm | Over each solder cup and each resistor. |

**Base**

| Qty | Part | Notes |
|---|---|---|
| 3 | 1 kg load cells, 4-wire full bridge | Straight aluminium bar or mini bar type. |
| 3 | HX711 amplifier boards | Pick ones that can run at 80 samples/s (RATE jumper or pad). |
| 1 + 1 | 10 µF and 100 nF capacitors | Across 3.3 V and GND where the cable comes in. |
| 1 | Small perfboard and thin hook-up wire | Holds the three amplifiers and the socket wiring. |
| | Platform, base, 3 steel balls or rounded pins, spacers, overload stops, feet | See the mechanical notes below. |

**Also needed:**
- **A known weight** (e.g. 100 g or 500 g) to calibrate with.
- **A multimeter** for the checks before first power-up.

## Wiring

### Connector

The GX12 pins carry six signals, with one spare:

| GX12 pin | Signal | Module: header H2 pin | Base: HX711 boards |
|---|---|---|---|
| 1 | 3.3 V | 3 (VCC3V3) | VCC **and** VDD of all three |
| 2 | Clock | 6 (GPIO16), through 100 Ω | SCK of all three |
| 3 | Data A | 7 (GPIO17), through 100 Ω | DT (DOUT) of amplifier A |
| 4 | GND | 2 | GND of all three |
| 5 | Data B | 8 (GPIO18), through 100 Ω | DT (DOUT) of amplifier B |
| 6 | Data C | 5 (U0RXD/GPIO44), through 100 Ω | DT (DOUT) of amplifier C |
| 7 | Spare | Not connected | Not connected |

- **Finding the pins:** the pin numbers are moulded next to the contacts. Read them from the solder side.
- **3.3 V and GND are on pins 1 and 4,** so a solder bridge can't short the supply. If your connector has six pins around a centre one, those two should be opposite each other.
- **Unused header pins:** pin 1 (VBUS, 5 V) and pin 4 (U0TXD) stay empty. Never power the HX711s from 5 V. Pin 4 prints boot messages at power-up.
- **Spare pin 7:** it could later carry 5 V from a charging socket in the base to header pin 1.

### Module end

1. Pass the cable through the gland, then put the **female plug** on its free end. The module supplies the power, so the loose live end has recessed contacts.
2. Solder a 100 Ω resistor into each of the four clock and data lines, close to the header, and cover each one with heatshrink.
3. Crimp the six wires into the 8-way housing, following the header column above.

### Base end

1. Mount the **male socket** in the base. Its pins carry no power while it's unplugged.
2. Run short wires from the socket to the perfboard. Fit the 10 µF and 100 nF capacitors across 3.3 V and GND where those wires land.
3. Wire each load cell to its own HX711: red → E+, black → E−, green → A+, white → A−. Colours vary by maker, so check the listing. Keep these wires short.
4. Mark the amplifiers A, B and C to match the connector. It doesn't matter which leg gets which letter: the calibration walkthrough shows you.

The three HX711s together draw about 15 mA from the board's 3.3 V rail, so no separate supply is needed.

### Before first power-up

With the battery and USB unplugged:
1. With the cable plugged into the base, check continuity from each header pin in the table to its HX711 pin.
2. Check there's no short (close to 0 Ω) between 3.3 V and GND.
3. Check there's no short between any two of the clock and data lines.

### Plugging and unplugging

- **Turn the scale off before unplugging the base** (hold PWR for 4 s). A short press only sleeps it, and the base stays powered.
- **GX connectors don't connect ground first,** so plugging in live can make the board reset. The resistors protect the pins.
- **Reconnecting:** the scale finds the load cells again within a few seconds. Tap **TARE** afterwards.

### Spare I/O

This is from the GPIO table in Waveshare's schematic.

- **Header H2:** only **pin 4 (GPIO43)** is free.
  - It sends boot messages for a moment at power-up, so it suits an input (e.g. a button), or an output that doesn't mind a burst at switch-on.
  - The cable's spare **GX12 pin 7** can carry it to the base.
- **Already in use:**

  | GPIO | Used by |
  |---|---|
  | 4–7, 12, 13, 38, 39 | Display |
  | 11, 40 | Touch |
  | 14, 15 | I²C |
  | 19, 20 | USB |
  | 8, 9, 10, 42, 45, 46 | Audio |
  | 21 | Motion sensor interrupt |
  | 1, 2, 3, 41 | microSD |
  | 0 | BOOT |
  | 16, 17, 18, 44 | Load cells |
  | 26–37 | Flash and PSRAM |

- **For four more pins:** the microSD slot's lines (GPIO 1, 2, 3, 41) come out at the slot. A microSD breakout adapter turns it into a small I/O port, at the cost of using a card.
- **Built in, needing no pins:** microSD, a real-time clock, a 6-axis motion sensor, two microphones and Bluetooth.

### Mechanical notes

- Fix each load cell to the base as a short cantilever "leg".
- Rest the platform on a steel ball or rounded pin on each cell's free end, so only downward force reaches the cells.
- Add hard stops 0.3–0.5 mm under the platform so a heavy press can't permanently bend a cell.
- Keep the cells, and the socket, away from drips and steam: hot water makes the reading drift.
- In the module housing, leave access to the board's **PWR** button, BOOT button and USB-C.

## Software setup

Tested with **esp32 core 3.3.6, lvgl 9.2.2, LovyanGFX 1.3.1, SensorLib 0.3.1, XPowersLib 0.2.6**.

1. Install the libraries:

```bash
~/.local/bin/arduino-cli lib install "lvgl@9.2.2" "LovyanGFX@1.3.1" "SensorLib@0.3.1" "XPowersLib@0.2.6"
```

2. Copy `extras/lv_conf.h` into your Arduino libraries folder. The scale and the grinder share this one file, which adapts to each board, and the grinder builds exactly as before with it. If the installed copy is out of date, the build stops with an "Outdated lv_conf.h" error. From this folder, run:

```bash
cp extras/lv_conf.h ~/Documents/Arduino/libraries/lv_conf.h
```

3. Compile and upload. In the Arduino IDE, the board settings are: **ESP32S3 Dev Module**, USB CDC On Boot: **Enabled**, Flash Size: **16MB**, Partition Scheme: **16M Flash (3MB APP/9.9MB FATFS)**, PSRAM: **OPI PSRAM**.

   Or from this folder, with arduino-cli:

```bash
~/.local/bin/arduino-cli compile --upload -b esp32:esp32:esp32s3:CDCOnBoot=cdc,FlashSize=16M,PartitionScheme=app3M_fat9M_16MB,PSRAM=opi -p /dev/cu.usbmodem* .
```

If it won't connect, hold **BOOT**, tap **RESET**, release BOOT, then upload again.

**Battery charging:** `config.h` sets the charge current to **200 mA**. A small LiPo shouldn't charge faster than about half its mAh rating, so lower `BATTERY_CHARGE_MA` for a battery under 400 mAh.

## Calibrating

Do this once, after building the platform. You'll need a known weight; 100 g is the default, and it can be anything from 20 g to 1 kg.

1. **Settings › Scale › Calibrate.** Tap the weight shown to change it if yours isn't 100 g, then tap **Start**.
2. **Clear the platform** and tap **Next.** The ring fills while it measures, so hold still for about 3 seconds.
3. **Put the weight in the centre** and tap **Next.**
4. **Move it to the edge, over any leg,** and tap **Next.** The leg diagram lights up whichever leg is carrying the weight, which also tells you which leg is A, B or C.
5. **Repeat over the other two legs.**
6. Check the result, then tap **Save.**

**Why the legs matter:** each load cell gets its own sensitivity, so the three cells don't need to be matched. A cell wired with its signal wires swapped is handled too. Weights then read the same wherever they sit on the platform.

**Mistakes the walkthrough catches:**
- the weight moving mid-measurement
- the same leg used twice
- a missing or dead cell
- a wrong weight entered

Nothing is saved until a calibration checks out. Swipe right at any point to cancel.

**How the weighing works:**
- **Readings:** about 80 a second from each cell, read on the chip's second core so drawing the screen never delays one.
- **While the weight is changing** (pouring), the display follows closely: about 0.4 g behind at 5 g/s.
- **Once it settles,** it shows the average of everything since the weight stopped moving, which holds the last digit steady. At 0.01 g that average runs longer (1.5 s) and the last digit is held more firmly.
- **Putting a cup down** jumps straight to its weight and doesn't count as a pour, so it won't start the auto timer.
- **At power-on** the scale zeroes itself, and slow drift near zero is tracked out.

## Using it

- **Home:** the big number is the weight, to the **Resolution** setting (0.1 g unless changed). Long numbers step down a size to fit inside the ring.
  - **The label at the top** (SCALE, RATIO 1:16.7, or a recipe's name) picks the mode: tap it. See [Brewing modes](#brewing-modes).
  - **TARE** zeroes it.
  - **▶ / ❚❚ / ↻** starts, stops, then resets the timer.
  - **The ▶ button is bigger while it's waiting**, so it's hard to miss. TARE and ⚙ move out a little to make room. It shrinks back once the timer starts, whether you tapped it or the auto timer did. In recipe mode it stays normal size.
  - While you pour, the flow rate in g/s replaces "GRAMS".
- **⚙ Settings:** a group list (Scale, Display, System), each opening its own page.
  - Tap a row to edit it, or, for rows with a few options, to step to the next one. Swipe right or tap Back to go up a level.
  - **Scale:** Auto timer, Overtime, Resolution, Ratio, Calibrate.
  - **Display:** Accent colour, Brightness, Sleep after.
  - **System:** Battery, Reset settings, firmware version.
- **Sleep:**
  - The screen dims after 30 s untouched, and sleeps after the **Sleep after** time (default 5 minutes, or Never). It never sleeps while the timer runs.
  - Touch the screen to wake it.
  - A short press of **PWR** sleeps immediately; holding PWR for 4 s turns the scale off.

### Brewing modes

Tap the label at the top of the home screen to choose:

| Mode | What it does |
|---|---|
| **Scale** | The weight and timer. |
| **Ratio** | Weigh the coffee, then pour to dose × ratio. The ratio is set in **Settings › Scale › Ratio** (1:16.7 to start with). |
| **A recipe** | Weigh the coffee, then follow the recipe step by step. Each recipe row shows its water, total time and ratio. |

**Ratio, step by step:**
1. The screen says **ADD COFFEE**. Add it; the big number shows it as it goes in.
2. Once it settles, the dose moves to the top line (e.g. **18.0 g**). The big number becomes the **water**, starting from 0, with **TO 301 g** underneath.
3. Pour. The ring fills towards the target, then the caption reads **ON TARGET**, or e.g. **+2.1 g OVER**.
4. Stop the timer and the caption shows the ratio you actually brewed, e.g. **1:16.8**.

**A recipe, step by step:**
1. The label shows the recipe (e.g. **V60 • 90°C**) and the screen says **ADD COFFEE**.
2. Once the coffee settles, the pours are scaled to it, and the first target shows, e.g. **POUR TO 48 g** for 16 g on a 15 g recipe. The times stay as written.
3. Pour. The timer starts and the guidance follows the clock:

| Step | Label | Under the weight | Ring |
|---|---|---|---|
| First pour, when a wait follows | **BLOOM** | **TO 48 g** | Fills through the pour. A white dot shows where you should be by now. |
| Other pours | **POUR 2 OF 2** | **TO 267 g** | As above |
| Waits | **WAIT** | **NEXT 0:25** (countdown). If the last pour is more than 2 g short: **TO 48 g** | Grey, filling with time |
| Drawdown `{2:20}` | **DRAWDOWN** | **ENDS 0:40** | Grey, filling with time |
| Past the recipe's end, timer still running | **OVER** | The ratio brewed, e.g. **1:16.7** | Full. The timer holds at the recipe's time and counts the extra beside it: **2:20 +8** |
| Timer stopped | **DONE** | The ratio brewed | Full |

- **Notes:** a pour's note (e.g. `swirl`), or notes for the whole brew, show in the accent colour above the label during each pour.
- **Overtime:** the timer keeps running past the recipe's end until you stop it, for the last drips.
  - By default it shows the recipe's time plus the time over (**2:20 +8**, then **2:20 +1:05**).
  - To see plain elapsed time (**2:28**) instead, set **Settings › Scale › Overtime** to **2:28**.
- **Over-pouring** shows e.g. **+1.5 g OVER**.
- **TARE mid-brew** doesn't lose the count: the water carries on from where it was.
- **Coffee already in the dripper:** a steady pour (over 3 g/s for 2.5 s) counts as the water. The recipe then runs as written for its own dose, shown on the top line (e.g. **15 g**). Ratio mode says **NO DOSE WEIGHED**, since it has nothing to aim at.

### Auto timer

Three options, set in **Settings › Scale › Auto timer**:

| Option | The timer starts... |
|---|---|
| **Off** | Only when you tap ▶. |
| **On pour** (default) | As soon as anything is poured in, coffee included. Putting a cup down in one go doesn't count. In ratio and recipe modes it waits for the water, like **After coffee**. |
| **After coffee** | On the first pour **after** the coffee is in, timed from the start of that pour. |

**After coffee, step by step:**
1. The pill at the top reads **ADD COFFEE**.
2. Put the coffee in: tipped in, in spoonfuls, or ground straight into the dripper.
3. Once it's been still for about 1.5 s, the pill shows the dose, e.g. **DOSE 15.2 g**.
4. Pour. The timer starts once it's sure this is water, a second or so in, and counts from when the water started.
5. The dose stays on show until you reset the timer, which starts the cycle again.

**How it tells the coffee from everything else:**
- **The coffee:** a settled addition of 8–50 g (`COFFEE_MIN_G` / `COFFEE_MAX_G` in `config.h`).
- **Ignored:** anything heavier (a dripper, server or cup) or under 3 g (a paper filter).
- **Spoonfuls** add up. More coffee added before you pour joins the dose.
- **Water:** a pour that keeps adding weight for more than a second. A spoonful of coffee stops rising as it lands, so it doesn't start the timer.
- **TARE** straight after the coffee still counts it as the dose, so "add coffee, tare, pour" works.
- **Lifting things off** (e.g. the dripper) starts the coffee detection again.

**Coffee already in the dripper when you put it down** is too heavy to count as the coffee. Pour steadily (over 3 g/s) and that's taken as the water instead, or tap ▶ first.

**Things that will fool it:**
- **A dripper or cup under 50 g** counts as the coffee. Lower `COFFEE_MAX_G`, or use **On pour** in scale mode.
- **Grinding straight in with pauses** of 3 s or more: the scale can take what's in so far as the dose and the rest as a pour.
- **Tipping coffee in slowly from a cup** (over 3 g/s for more than 2.5 s) before any has been weighed looks like water.

### Resolution

**Settings › Scale › Resolution** sets the readout to **1 g**, **0.1 g** (default) or **0.01 g**.

At 0.01 g:
- **Accuracy doesn't change**, only the number of digits. After calibrating, readings agree to within about 0.03 g wherever the weight sits.
- **Settling is slower,** and the last digit is held until the weight really changes.
- **On the real cells** it should hold steady if they're as quiet as the HX711's datasheet suggests. If the last digit keeps changing on yours, the cells are noisier than expected, and the smoothing can be adjusted.

## Recipe code

The parser (`recipe.cpp`) reads Patrick's brew-code format:

```text
"Ethiopia Guji", V60, 90C, 45(10):[45]:205(35):{2:20}, swirl
```

| Piece | Meaning |
|---|---|
| `"Ethiopia Guji"` | the coffee's name, in quotes (optional; anything but quotes, up to 39 characters) |
| `V60` | brewer (words before the steps) |
| `90C` / `194F` | water temperature |
| `15g` | dose the recipe is written for (optional, default 15 g) |
| `45(10)` | pour 45 g over 10 s; pours add up |
| `45(10 swirl)` | a note for that pour only |
| `[45]` | wait 45 s after the previous pour |
| `{2:20}` | drawdown: the brew finishes at 2:20 total |
| words after the steps | notes for the whole brew |

When brewing, pour amounts scale to the coffee actually on the scale (e.g. 16 g on a 15 g recipe gives pours × 16/15), while the times stay as written.

A whole brew code can be up to 159 characters.

**Names on the scale:**
- **The mode list** shows the name, with the brewer and temperature under it (**V60 • 90°C**).
- **The home screen's label** shows the name.
- **Long names** end in "...".
- **Accents:** the scale's fonts are plain English letters, so accented letters lose their accents there (*Café Peñas* shows as *Cafe Penas*). The recipe page shows names as written.

### Adding recipes from your phone

Bluetooth is only on while the scale's **Phone** screen is open. The rest of the time the radio is off, so nothing else can connect and the battery isn't drained. The page talks straight to the scale: no app to install, and nothing goes over the internet or your Wi-Fi.

**With the recipe page** (Chrome on Android, or Chrome or Edge on a computer):
1. On the scale: tap the mode label, scroll to the bottom of the list and tap **Add from phone**. It shows **Waiting for phone**.
2. Open the recipe page (see [Putting the recipe page online](#putting-the-recipe-page-online)) and tap **Connect**. Chrome lists nearby scales: choose **Coffee Scale**.
3. The page lists the recipes on the scale. Tap one to see its steps, then **Edit** or **Delete** it.
4. **+ New recipe** opens the editor:
   - Type a brew code, or fill in the step-by-step form, which writes the code for you.
   - The preview shows the steps as the scale will read them, or what's wrong and where.
   - **Save to scale** adds it. When editing, **Save to scale** replaces that recipe in place, and **Save as new** keeps the original.
5. Tap ✓ on the scale, or swipe right. Bluetooth turns off and the new recipes are in the mode list.

**Colours:** when it connects, the page takes on the scale's accent colour (**Settings › Display › Accent**) and remembers it for next time. That covers the buttons, the status dot, the logo and the browser-tab icon. The home-screen icon is black and white; with themed icons turned on (Android 13 and later), it takes on the phone's theme colours.

**Trying it without the scale:** **No scale to hand? Try the demo** on the page, or open it with `?demo` on the end of the address. The demo uses a pretend scale that answers just like the real one.

**With a terminal app instead:**
- **Which app:** on Android, **Serial Bluetooth Terminal** (by Kai Morich). On an iPhone, where the page can't work (Safari has no Bluetooth for web pages), **Bluefruit Connect** (by Adafruit) in its UART mode.
- **Connecting:** connect to **Coffee Scale** among its Bluetooth LE devices.
- **Commands:** type the same commands as over USB (below). The reply's first line also shows on the scale, e.g. **Added as recipe 3**.

While the phone is sending commands, the scale doesn't dim or sleep. If it does go to sleep on this screen, Bluetooth turns off and it wakes on the home screen.

### Putting the recipe page online

Chrome only allows Bluetooth from pages served over HTTPS, so the page in `web/` needs hosting. GitHub Pages does this for free:

1. On github.com, create a **public** repository, e.g. `coffee-scale`.
2. **Add file › Upload files**: everything in `web/`:
   - `index.html`, `brewcode.js`, `scale.js`, `sw.js`
   - `manifest.webmanifest`, `icon.svg`, `icon-192.png`, `icon-512.png`, `icon-mono.png`

   Then commit.
3. **Settings › Pages**: Source **Deploy from a branch**, branch **main**, folder **/ (root)**, then **Save**.
4. After a minute or so it's at `https://<your-username>.github.io/coffee-scale/`.
5. On the phone, open that in Chrome, then **⋮ › Add to Home screen** (or **Install app**). It then opens like an app, and works without a signal once it has loaded once.

Any other static HTTPS host works too. The only outside request the page makes is for its font, from Google Fonts.

### Adding recipes over USB

The scale starts with two recipes: the V60 and Orea examples above. Up to 12 can be saved, and they're kept when the power is off. You can also manage them by typing commands over USB:

1. Plug the scale into the computer.
2. Open the Arduino IDE's **Serial Monitor**, set to **115200** baud and **Newline**. Or, from a terminal, run:

```bash
~/.local/bin/arduino-cli monitor -p /dev/cu.usbmodem* -c baudrate=115200
```

| Command | Does |
|---|---|
| `help` | Lists the commands |
| `list` | The saved recipes, numbered |
| `show 2` | Recipe 2 step by step, with times and weights |
| `add Kalita, 92C, 20g, 60(10):[30]:260(40 static)` | Saves a brew code. A mistake is reported with where it is, e.g. `Not added: Expected ')' at character 24` |
| `set 2 Kalita, 92C, 20g, 60(10):[30]:260(40)` | Replaces recipe 2, keeping its place in the list |
| `del 2` | Deletes recipe 2 |
| `info` | The scale's name, firmware version, accent colour (e.g. `accent #26DBFF`) and recipe count |
| `reset` | Back to the two examples |

A new recipe appears in the mode list the next time you open it.

## If something's wrong on the real board

These settings in `config.h` are set from Waveshare's examples, but haven't been checked on hardware yet:

| Setting | Symptom |
|---|---|
| `LCD_COL_OFFSET` | Picture shifted sideways, or a stripe of noise down one edge |
| `LCD_QSPI_HZ` | Garbled picture: try `20000000` |
| Touch mirroring (`setMirrorXY` in `display.cpp`) | Touches land in the wrong place |

| Load cell symptom | What to check |
|---|---|
| **NO LOAD CELLS** on the home screen | Is the base plugged in? Then 3.3 V and GND (GX12 pins 1 and 4) and the clock (GX12 pin 2, header pin 6) |
| A cell missing (Settings › System › Load cells shows e.g. "A C") | That cell's data wire (GX12 pin / header pin: A 3 / 7, B 5 / 8, C 6 / 5) and its HX711's power |
| **UNCALIBRATED** | Run Settings › Scale › Calibrate |
| Readings update slowly or seem sluggish | The HX711 boards are at 10 readings/s: set them to 80 (RATE jumper or pad) |

## Testing

`tests/` holds desktop tests, built with AddressSanitizer and UndefinedBehaviorSanitizer:

- **`recipe_test`:** the brew-code parser.
- **`scale_test`:** the weighing filter against measurable targets: steadiness at rest, step response, pour lag and flow accuracy, spikes, bumps and drift.
- **`cells_test`:** calibration on a simulated three-leg platform with mismatched cells, one wired in reverse. After calibrating, 20 random weights in random places read within 0.03 g.
- **`simtest`:** the touch UI on the same simulated platform. It covers:
  - the full calibration walkthrough
  - the "After coffee" timer with coffee tipped in, ground in and spooned in, a dripper and filter put down, and tare straight after
  - the three resolutions, and long numbers fitting inside the ring
  - the bigger start button: when it grows and shrinks, and that nothing overlaps or runs off the glass
  - the phone screen: Bluetooth on only while it's open (also checked throughout the random-touch runs), leaving by ✓, by swipe and by sleeping, and a new recipe showing up in the list
  - the mode picker, a full ratio brew, the V60 recipe followed step by step to OVER and DONE, both overtime styles, dose scaling, coffee already in the dripper, and TARE mid-brew
  - random-touch "monkey" runs
- **`guide_test`:** what the screen says at each point of a brew, for ratio mode, the V60 with 16 g, the Orea's notes, a recipe written for 20 g, and no dose weighed.
- **`make -C tests web`:** the web page's brew-code parser (`web/brewcode.js`, a port of `recipe.cpp`) against the scale's own, on 6,000 generated codes, valid and broken. Every result must match exactly, error messages included. Uses macOS's built-in JavaScriptCore shell.
- **`make -C tests webflow`:** the web page in demo mode, driven in headless Chrome through adding with the form, a bad code, editing while another recipe is deleted, saving as new, reset, and reconnecting. `make -C tests` runs both when it finds JavaScriptCore and Chrome.
- **`console_test`:** the recipe commands and the saved recipe list: adding, mistakes, deleting, full, too long, and kept across a restart. Also Bluetooth text handling: lines split across packets, several in one packet, no newline at all, and replies split into packets.

```bash
make -C tests
```

It needs lvgl 9.2.2 in `~/Documents/Arduino/libraries/lvgl` (or pass `LVGL_DIR=…`). For a longer random-touch soak, run `make -C tests monkey`.

## Files

| File | Contents |
|---|---|
| `CoffeeScale.ino` | Setup, main loop, USB commands, dimming and sleep, watchdog |
| `config.h` | Board pins (from the schematic), HX711 pins, display, battery and power settings |
| `display.cpp/.h` | AMOLED (LovyanGFX), touch (SensorLib) and LVGL glue |
| `power.cpp/.h` | Battery and charging (XPowersLib), PWR button via the I/O expander |
| `hx711.cpp/.h` | Reads the three HX711s together on a background task (core 0); detects missing cells; power-down for sleep |
| `cells.cpp/.h` | Counts to grams per cell, calibration capture and least-squares fit, saved calibration |
| `scale.cpp/.h` | Adaptive smoothing, tare, flow rate, zero tracking, readout resolution |
| `brew.cpp/.h` | Follows a brew: weighs the dose, spots the first pour (for the auto timer), measures the water |
| `guide.cpp/.h` | What the home screen says in each mode: targets, steps, countdowns, the ring |
| `weigh.h` | Moves readings through cells and the filter (shared with the simulator) |
| `recipe.cpp/.h` | Brew-code parser, timeline and dose scaling |
| `recipes.cpp/.h` | The saved recipes (in flash), starting with the two examples |
| `console.cpp/.h` | Typed recipe commands, over USB or Bluetooth |
| `phonelink.cpp/.h` | Bluetooth (BLE, Nordic UART service) for the recipe commands, on only while the phone screen is open |
| `linkbuf.cpp/.h` | Bluetooth text: packets to command lines, replies to packets |
| `web/` | The recipe page: `index.html` (the page), `brewcode.js` (brew codes, read as the scale reads them), `scale.js` (Bluetooth, and the demo scale), plus what makes it installable and work offline |
| `ui.cpp/.h` | All screens, laid out in 240 px design units and scaled to the screen |
| `settings.cpp/.h` | Settings, ranges, defaults, saving |
| `font_montserrat.c` | Montserrat font (SIL Open Font License) for the large readouts |
| `extras/lv_conf.h` | LVGL config shared with the grinder (copy to your libraries folder) |
| `tests/` | Desktop tests (`make -C tests`) |
