# Coffee Scale

A scale designed to fix the issues with my brewing.

It's a pour-over scale with three load cells and a round touchscreen. It weighs the coffee, then guides the pour: by ratio, or step by step through a recipe. A web page on your phone adds and edits its recipes over Bluetooth, with no app to install.

**Recipe page:** https://patrickjamesfaulkner.github.io/coffee-scale/ (or try it without the scale: [demo](https://patrickjamesfaulkner.github.io/coffee-scale/?demo))

## Using the recipe page

The page needs **Chrome on Android**, or Chrome or Edge on a computer. Safari and Firefox can't use Bluetooth from a web page.

1. On the scale, tap the label at the top of the home screen. Scroll to the bottom of the list and tap **Add from phone**.
2. On the page, tap **Connect** and choose **Coffee Scale**.
3. Your recipes are listed:
   - **Tap one** to see its steps, then **Edit** or **Delete** it.
   - **+ New recipe** opens a form that writes the brew code for you, or you can type the code yourself. A preview shows exactly how the scale will read it.
4. Tap ✓ on the scale when you're done. Bluetooth switches off, and the new recipes are in its list.

**On your phone's home screen:** in Chrome, open **⋮ › Add to Home screen**. It then opens like an app, and works without a signal once it has loaded once.

**Colours:** the page takes on the scale's accent colour when it connects.

**iPhone:** use the **Bluefruit Connect** app (UART mode) and the scale's text commands; see [the firmware README](firmware/CoffeeScale/README.md#adding-recipes-from-your-phone).

## Brew codes

```text
"Ethiopia Guji", V60, 90C, 45(10):[45]:205(35):{2:20}, swirl
```

| Piece | Meaning |
|---|---|
| `"Ethiopia Guji"` | The coffee's name, in quotes (optional) |
| `V60` | The brewer |
| `90C` | Water temperature (`194F` works too) |
| `15g` | The coffee the recipe is written for (optional; 15 g if left out) |
| `45(10)` | Pour 45 g over 10 seconds. Pours add up. |
| `45(10 swirl)` | A note for that pour |
| `[45]` | Wait 45 seconds (`[1:05]` works too) |
| `{2:20}` | The brew is finished by 2:20 |
| words at the end | A note for every pour |

On the scale, the pours scale to the coffee you actually weigh, and the times stay as written.

## The scale

- **Board:** Waveshare ESP32-S3-Touch-AMOLED-1.75, with three load cells, each on its own HX711 amplifier.
- **Modes:**
  - **Scale:** weight, flow rate and an auto-starting timer.
  - **Ratio:** pour to dose × ratio.
  - **Recipe:** follow a brew code step by step, with targets, countdowns and a pace marker.
- **Settings:** a step-by-step calibration walkthrough, Bluetooth recipe upload, accent colour, sleep, and readout to 1, 0.1 or 0.01 g.

Parts, wiring, building, calibrating and using it are all in **[firmware/CoffeeScale/README.md](firmware/CoffeeScale/README.md)**.

**Flashing it, in short:**
1. Install the Arduino ESP32 core.
2. Install the libraries listed in the firmware README.
3. Copy `extras/lv_conf.h` into your Arduino libraries folder.
4. Open `firmware/CoffeeScale/CoffeeScale.ino` with these board settings:
   - **ESP32S3 Dev Module**
   - USB CDC On Boot: **Enabled**
   - Flash Size: **16MB**
   - Partition Scheme: **16M Flash (3MB APP/9.9MB FATFS)**
   - PSRAM: **OPI PSRAM**
5. Upload.

## What's in this repository

| Path | What it is |
|---|---|
| `index.html`, `brewcode.js`, `scale.js`, `sw.js`, `manifest.webmanifest`, `icon*` | The recipe page, as published by GitHub Pages |
| `firmware/CoffeeScale/` | The scale's firmware (an Arduino sketch), its desktop tests, and the recipe page's source in `web/` |

## Making changes

- **The recipe page:** its source is `firmware/CoffeeScale/web/`.
  - The published copy is the same files at the top of this repository.
  - After changing a page file, upload it in both places (**Add file › Upload files**).
  - GitHub Pages republishes in a minute or two. A phone can take about 10 minutes to see the change.
- **The firmware:** open `firmware/CoffeeScale/` on GitHub, choose **Add file › Upload files**, and drag in the changed files.
- **Tests:** `make -C firmware/CoffeeScale/tests` runs the firmware, touch-screen and page tests on a Mac (needs lvgl 9.2.2).
