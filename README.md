# ZMK Pro RGB

> Module name: `zmk-vfx-pro-rgb` &nbsp;•&nbsp; Repository: `zmk-pro-rgb`

A ZMK module that replaces the stock RGB underglow with a full **per-key
reactive RGB system**, featuring 40 animated effects ported from QMK's
RGB Matrix.

Designed to be **reusable across any ZMK keyboard** with WS2812/SK6812
addressable LEDs. All board-specific configuration (LED wiring, matrix
geometry, caps indicator) is done from your zmk-config — the module
itself is hardware-agnostic.

## Features

- **40 effects** — base patterns, animated, per-key reactive, and custom
- **Per-key reactivity** — splash, cross, heatmap, digital rain, and Heat Zone
  (an area heatmap that heats up the more you type)
- **Status overlays** — caps lock, BLE/USB/dongle output, active profile,
  battery bar, low battery and charging on one key
- **Windows Dynamic Lighting** — optional HID LampArray over USB, no vendor software
- **Runtime controls** — hue, brightness, speed, effect cycling
- **Random on wake** — a fresh effect and colour every time you come back
- **Favourites** — save the current look per Bluetooth profile (and USB); it
  comes back when you switch to that output, at boot and on wake
- **Idle fade and wake ripple** — the lights dim out before the idle auto-off
  and come back as a ripple from the key you press
- **Split support** — both halves stay in sync through ZMK's global behaviour locality
- **Fully configurable** via Kconfig (no code changes needed)

## Quick Start

### 1. Add the module to your `config/west.yml`

```yaml
manifest:
  remotes:
    - name: zmkfirmware
      url-base: https://github.com/zmkfirmware
    - name: jagonmo
      url-base: https://github.com/jagonmo
  projects:
    - name: zmk
      remote: zmkfirmware
      revision: main
      import: app/west.yml
    - name: zmk-pro-rgb
      remote: jagonmo
      revision: main
  self:
    path: config
```

### 2. Create your LED mapping

Create `config/rgb_pro_led_map.h` in your zmk-config:

```c
#pragma once
#include <zephyr/kernel.h>

/* Define a layout macro matching your physical key arrangement.
 * Each parameter is a key position (0 to NUM_KEYS-1). */
#define LED_LAYOUT(                                         \
    k00, k01, k02, k03, k04,                               \
    k05, k06, k07, k08, k09                                \
) { [0]=k00,[1]=k01,[2]=k02,[3]=k03,[4]=k04,               \
    [5]=k05,[6]=k06,[7]=k07,[8]=k08,[9]=k09 }

/* Place the WS2812 chain index at each key's physical position. */
const uint8_t key_to_led[] = LED_LAYOUT(
    0,  1,  2,  3,  4,       /* row 0: LED chain order */
    9,  8,  7,  6,  5        /* row 1: reversed (serpentine) */
);

/* Visual column (for horizontal effects). */
const uint8_t key_col[] = LED_LAYOUT(
    0,  1,  2,  3,  4,
    0,  1,  2,  3,  4
);

/* Visual row (for vertical effects). */
const uint8_t key_row[] = LED_LAYOUT(
    0,  0,  0,  0,  0,
    1,  1,  1,  1,  1
);
```

### 3. Configure in your `.conf`

```ini
CONFIG_ZMK_RGB_UNDERGLOW=n
CONFIG_RGB_PRO=y

# Must match your LED map
CONFIG_RGB_PRO_NUM_KEYS=10
CONFIG_RGB_PRO_MATRIX_ROWS=2
CONFIG_RGB_PRO_MATRIX_COLS=5

# Startup defaults
CONFIG_RGB_PRO_START_ON=y
CONFIG_RGB_PRO_BRT_START=40

# Overlays (optional) — key positions are in KEYMAP ORDER
CONFIG_RGB_PRO_CAPS_INDICATOR=y
CONFIG_RGB_PRO_CAPS_KEY=42

CONFIG_RGB_PRO_STATUS_OVERLAY=y
CONFIG_RGB_PRO_STATUS_LAYER=1
CONFIG_RGB_PRO_STATUS_OUT_KEY=14
CONFIG_RGB_PRO_STATUS_BT_KEY_BASE=15

CONFIG_RGB_PRO_BATTERY_INDICATOR=y
CONFIG_RGB_PRO_BATTERY_LAYER=1
CONFIG_RGB_PRO_BATTERY_KEY_START=0
CONFIG_RGB_PRO_BATTERY_KEY_COUNT=4

CONFIG_LED_STRIP=y
CONFIG_ZMK_HID_INDICATORS=y
```

### 4. Add the behavior to your overlay

```dts
behaviors {
    rgb_pro: rgbpro {
        compatible = "zmk,behavior-rgb-pro";
        #binding-cells = <2>;
    };
};
```

> The node **name** (`rgbpro`) must be 8 characters or fewer. ZMK identifies
> behaviours by node name when forwarding them to split peripherals, and
> anything longer silently fails to run there. The label (`rgb_pro`) has no
> such limit.

### 5. Use in your keymap

```c
#define RGBP_TOG 0   /* toggle on/off */
#define RGBP_EFF 3   /* next effect */
#define RGBP_EFR 4   /* prev effect */
#define RGBP_HUI 5   /* hue up */
#define RGBP_HUD 6   /* hue down */
#define RGBP_BRI 7   /* brightness up */
#define RGBP_BRD 8   /* brightness down */
#define RGBP_SPI 9   /* speed up */
#define RGBP_SPD 10  /* speed down */
#define RGBP_FSV 17  /* save favourite */
#define RGBP_FCL 18  /* clear favourite */

&rgb_pro RGBP_TOG 0   /* toggle RGB */
&rgb_pro RGBP_EFF 0   /* next effect */
```

### 6. Power regulator (if needed)

If your LEDs are powered via a GPIO-controlled regulator, add this to
your overlay with the label `rgb_pro_pwr`:

```dts
rgb_pro_pwr: rgb_pro_pwr {
    compatible = "regulator-fixed";
    regulator-name = "rgb_pro_pwr";
    enable-gpios = <&gpio0 YOUR_PIN GPIO_ACTIVE_LOW>;
    regulator-boot-on;
};
```

## Effects

| #  | Name                    | Group          |
|----|-------------------------|----------------|
| 1  | Solid                   | Calm           |
| 2  | Breathing               | Calm           |
| 3  | Hue Breathing           | Calm           |
| 4  | Starlight               | Calm           |
| 5  | Flag                    | Calm           |
| 6  | Band Saturation         | Gradient       |
| 7  | Band Value              | Gradient       |
| 8  | Band Pinwheel Sat       | Gradient       |
| 9  | Band Pinwheel Val       | Gradient       |
| 10 | Band Spiral Sat         | Gradient       |
| 11 | Band Spiral Val         | Gradient       |
| 12 | Cycle All               | Rainbow sweep  |
| 13 | Cycle Left-Right        | Rainbow sweep  |
| 14 | Cycle Up-Down           | Rainbow sweep  |
| 15 | Rainbow Moving Chevron  | Rainbow sweep  |
| 16 | Hue Wave                | Rainbow sweep  |
| 17 | Hue Pendulum            | Rainbow sweep  |
| 18 | Cycle Out-In            | Rainbow radial |
| 19 | Cycle Out-In Dual       | Rainbow radial |
| 20 | Cycle Pinwheel          | Rainbow radial |
| 21 | Cycle Spiral            | Rainbow radial |
| 22 | Rainbow Pinwheels       | Rainbow radial |
| 23 | Rainbow Beacon          | Rainbow radial |
| 24 | Dual Beacon             | Rainbow radial |
| 25 | Raindrops               | Particles      |
| 26 | Jellybean Raindrops     | Particles      |
| 27 | Pixel Rain              | Particles      |
| 28 | Digital Rain            | Particles      |
| 29 | Pixel Flow              | Particles      |
| 30 | Pixel Fractal           | Particles      |
| 31 | Solid Reactive Simple   | Typing         |
| 32 | Solid Reactive          | Typing         |
| 33 | Complement              | Typing         |
| 34 | Layer Color             | Typing         |
| 35 | Solid Reactive Cross    | Typing         |
| 36 | Splash                  | Typing         |
| 37 | Trail                   | Typing         |
| 38 | Typing Heatmap          | Typing         |
| 39 | Heat Zone               | Typing         |
| 40 | Typing Speed            | Typing         |

`RGBP_EFF` / `RGBP_EFR` step through them in this order, so the next effect
is a variation of the one before. (Internally each effect keeps a fixed id,
because favourites store it; the order is a separate table.)

### Starlight, Trail and Typing Speed

- **Starlight** — a dim field in the base hue with stars fading in and out
  on random keys, each a little off the base hue. Speed sets how many.
- **Trail** — keys you press leave a comet tail: the newest glows in the base
  hue, older ones dim and drift round the colour wheel (~3 s at speed 1,
  ~1 s at 10).
- **Typing Speed** — the whole board follows your typing speed: calm cyan at
  rest, through green and yellow to red at `CONFIG_RGB_PRO_WPM_MAX` words per
  minute (default 100), slightly brighter the faster you type.

### Heat Zone

An area heatmap. Each press warms a round zone centred on the key
(`CONFIG_RGB_PRO_HEAT_RADIUS`), and heat adds up the more you type there:
blue → green → yellow → red. Areas you stop using cool back to
blue; the effect speed sets how fast they cool. Typing Heatmap, by
contrast, only lights the exact key and fades within a second.

## Random on wake

With `CONFIG_RGB_PRO_RANDOM_ON_WAKE=y`, the keyboard picks a new effect from
the list every time it wakes from idle.

Effects that paint from a single base colour (solid, breathing, the band and
reactive families, ...) also get a random hue. Rainbow-style effects (the
cycle family, flag, hue wave, ...) build their own palette, so only the
effect changes for those.

## Favourite pattern

`RGBP_FSV` saves what is showing right now (effect, colour, saturation,
brightness, speed and direction) to flash; `RGBP_FCL` forgets it. The board
blinks green twice on save and red twice on clear.

There is one favourite per Bluetooth profile plus one for USB, and both
commands act on the output you have selected, so every host can have its
own look. The favourite of the selected output comes back at power-on, after
every idle wake and when you switch to that output, in place of the random
pick from `CONFIG_RGB_PRO_RANDOM_ON_WAKE`. Outputs without a favourite keep
whatever is showing. You can still change effects freely; the favourite
returns at the next wake or switch.

Tap to save, hold to clear, on one key:

```dts
/ {
    behaviors {
        rgbfav: rgbfav {
            compatible = "zmk,behavior-hold-tap";
            #binding-cells = <2>;
            flavor = "tap-preferred";
            tapping-term-ms = <800>;
            bindings = <&rgb_pro>, <&rgb_pro>;
        };
    };
};

/* in a layer: hold param first, tap param second */
&rgbfav RGBP_FCL RGBP_FSV
```

Needs `CONFIG_SETTINGS` (on by default with ZMK Bluetooth). Turn the feature
off with `CONFIG_RGB_PRO_FAVORITE=n`.

## Transitions and gamma

Changing effect, hue, saturation or brightness, by key, random pick,
favourite or profile switch, cross-fades from the old look to the new one
over `CONFIG_RGB_PRO_TRANSITION_MS` (default 300 ms, 0 = instant).

`CONFIG_RGB_PRO_GAMMA=y` maps the effects through a 2.2 gamma curve so equal
brightness steps look equal. The same brightness setting looks dimmer with it
(~45-50 % looks like the old 20 %), so raise `CONFIG_RGB_PRO_BRT_START` and
re-save favourites. Status overlays and Windows Dynamic Lighting colours are
not changed.

## Idle fade

With `CONFIG_RGB_PRO_AUTO_OFF_IDLE=y`, the lights dim to black over
`CONFIG_RGB_PRO_IDLE_FADE_MS` (default 2000 ms) when ZMK reports the keyboard
idle, then switch off. A key press during the fade brings them straight back.
Set it to 0 to switch off at once.

When the lights come back after the auto-off they open as a circle from the
key that woke the keyboard (or from the centre), over
`CONFIG_RGB_PRO_WAKE_RIPPLE_MS` (default 500 ms, 0 = at once).

## Split keyboards

Both halves run their own copy of the module and drive their own strip. The
`&rgb_pro` behaviour is declared with `BEHAVIOR_LOCALITY_GLOBAL`, so ZMK
forwards every command to the central *and* every peripheral — toggling,
cycling effects, hue, brightness and speed all apply to the whole keyboard,
exactly like the stock `&rgb_ug`.

### Per-side LED map

Key positions on a peripheral are **local** to that half (they start at 0),
so each side needs its own tables. Put both in one
`config/rgb_pro_led_map.h` and switch on the split role:

```c
#if IS_ENABLED(CONFIG_ZMK_SPLIT_ROLE_CENTRAL)
    /* left half: its own key count, its own chain */
    const uint8_t key_to_led[] = LED_LAYOUT_LEFT( ... );
    const uint8_t key_col[]    = LED_LAYOUT_LEFT( ... );
    const uint8_t key_row[]    = LED_LAYOUT_LEFT( ... );
#else
    /* right half */
    const uint8_t key_to_led[] = LED_LAYOUT_RIGHT( ... );
    const uint8_t key_col[]    = LED_LAYOUT_RIGHT( ... );
    const uint8_t key_row[]    = LED_LAYOUT_RIGHT( ... );
#endif
```

Set `CONFIG_RGB_PRO_NUM_KEYS` per side in `<shield>_left.conf` /
`<shield>_right.conf` to that half's key count.

Keep `key_col` **continuous across the whole keyboard** — if the left half
ends at column 5, the right half should start at column 6. Effects read these
columns, so continuing the numbering is what makes a left-to-right sweep run
across both halves instead of restarting in the middle.

`CONFIG_RGB_PRO_MATRIX_COLS` / `_ROWS` describe the **full** keyboard and are
the same on both sides.

### What runs where

| Feature | Central | Peripheral |
|---------|---------|------------|
| Effects and animation | ✅ | ✅ |
| Commands (toggle, effect, hue, brightness, speed) | ✅ | ✅ synced |
| Reactive effects | own keys | own keys |
| Caps lock overlay | ✅ | ✅ behind a dongle only (see below) |
| BLE/USB status overlay | ✅ | ✅ behind a dongle only (see below) |
| Battery overlay | ✅ | ✅ behind a dongle only (own battery) |
| Layer Color effect | ✅ | base hue only |
| Random on wake | unibody only | single peripheral behind a dongle only |

### Known limitations

- **Reactive effects are per-half.** A peripheral only sees its own key
  presses, so a splash started on the left does not spread onto the right.
- **Animations drift.** Each side advances its own frame counter, so long
  travelling effects can slowly fall out of step. Toggling the effect
  re-aligns them.
- **Host state is central-only.** Peripherals have no host link, so caps
  lock, BLE profile and layer state are unavailable there. The exception is a
  keyboard behind a dongle (below), which receives them from the dongle.

### Behind a dongle

A unibody keyboard can run as the only peripheral of a dongle (a central with
no keys and no LEDs). ZMK's split link carries only key events, behavior
invocations and HID indicators, so:

- **Lighting commands.** On the dongle set `CONFIG_RGB_PRO_FORWARD_ONLY=y`.
  It builds only the `&rgb_pro` behavior, which ZMK forwards to the keyboard
  by device name, so the dongle needs the same `rgb_pro: rgbpro` node as the
  keyboard. On the dongle the command itself does nothing.
- **Keyboard.** Set `CONFIG_RGB_PRO_DONGLE_PERIPHERAL=y`. There is no sibling
  half, so `CONFIG_RGB_PRO_RANDOM_ON_WAKE` is allowed again.
- **Caps lock.** Set `CONFIG_ZMK_HID_INDICATORS=y` and
  `CONFIG_ZMK_SPLIT_PERIPHERAL_HID_INDICATORS=y` on **both** the dongle and
  the keyboard. The dongle sends the state when it changes, not when the
  keyboard reconnects, so after a reboot the overlay catches up at the next
  caps toggle.
- **Status and battery overlays.** Both are shown on a layer, and the status
  overlay shows the dongle's host link, neither of which the keyboard can see.
  With `CONFIG_RGB_PRO_FORWARD_SYNC=y` (default with `FORWARD_ONLY`) the dongle
  sends the active layer and its BLE/output state to the keyboard, and the
  keyboard draws the overlays. The battery bar shows the keyboard's own
  battery. The state is sent when it changes and repeated every
  `CONFIG_RGB_PRO_SYNC_PERIOD_MS` (default 2000), which is what brings a
  keyboard that just woke up or reconnected up to date: the dongle has no
  "peripheral connected" event and ZMK drops commands for a peripheral that
  is not ready. Set the same `CONFIG_RGB_PRO_STATUS_*` and
  `CONFIG_RGB_PRO_BATTERY_*` options on the keyboard as you would on a
  unibody board.
- **Not available behind a dongle:** HID LampArray (it needs USB on the
  keyboard itself).

## Overlays

Overlays paint on top of whichever effect is running. All positions are given
as **key positions in keymap order**, not raw LED indices — the module maps
them through your `key_to_led[]` table.

Overlays always draw at full brightness and are **not** affected by the
brightness controls (`RGBP_BRI` / `RGBP_BRD`), so status information stays
readable even with the effects dimmed all the way down.

### Caps lock
Blinks one key while caps lock is on. Colour and blink rate are configurable.
Needs `CONFIG_ZMK_HID_INDICATORS=y`.

### Output / Bluetooth status
Shown while a chosen layer is held:

| Key | State | Colour |
|-----|-------|--------|
| Output toggle | BLE selected | Solid blue |
| Output toggle | USB selected | Solid red |
| Output toggle | Receiver dongle (needs `CONFIG_RGB_PRO_LAMP_ARRAY_REMOTE`) | Solid purple |
| Output toggle | Receiver dongle chosen but not connected | Blinking purple |
| Active profile | Connected | Solid blue |
| Active profile | Connected to the receiver dongle | Solid purple |
| Active profile | Paired, disconnected | Blinking blue (purple for the dongle) |
| Active profile | Not paired | Blinking green |
| Other profiles | — | Dim white |

The keyboard recognises the receiver dongle by its address, which it learns
the first time the dongle connects (the dongle writes to the lamp service
right away) and keeps in flash, so "dongle chosen but switched off" still
shows after a reboot. Clearing the dongle's profile ends the match.

> Non-active profiles show dim because ZMK keeps its profile table private to
> `app/src/ble.c`; only the active profile's state is reachable from a module.

### Battery
Shown while a chosen layer is held. Fills a run of keys as a bar and sweeps
the colour from red (empty) to green (full). On USB power (charging) the bar
breathes slowly.
Needs `CONFIG_ZMK_BATTERY_REPORTING=y` and a `zmk,battery` chosen node.

### Low battery
With `CONFIG_RGB_PRO_BATTERY_LOW_WARN=y`, one key
(`CONFIG_RGB_PRO_BATTERY_LOW_KEY`, default 0) blinks red on every layer and
over any effect while the battery is at or below
`CONFIG_RGB_PRO_BATTERY_LOW_PCT` (default 15) and the keyboard is not on USB
power.

### Charging
With `CONFIG_RGB_PRO_BATTERY_CHARGE_INDICATOR=y`, one key
(`CONFIG_RGB_PRO_BATTERY_CHARGE_KEY`, default 0) breathes slowly in the battery
colour (red to green by level) on every layer while the keyboard is on USB
power. Put it on the same key as the low battery warning to have one battery
key: blinking red off USB, breathing on USB.

Once the level reaches 100 % on USB it stops breathing and stays solid green.

While charging, a voltage-based level reads close to full whatever the real
charge. On boards where the charger's status pins are not wired to the MCU,
point the `zmk,battery` chosen node at a charge-estimate sensor (the FlatCat
config has one, `zmk,battery-charge-estimate`) so these overlays and the
Bluetooth battery level show a realistic value while charging.

### Required options

| Overlay  | Also needs                        |
|----------|-----------------------------------|
| Caps     | `CONFIG_ZMK_HID_INDICATORS=y`     |
| Status   | `CONFIG_ZMK_BLE=y`                |
| Battery  | `CONFIG_ZMK_BATTERY_REPORTING=y`  |
| Low battery | `CONFIG_ZMK_BATTERY_REPORTING=y` |
| Charging | `CONFIG_ZMK_BATTERY_REPORTING=y`, `CONFIG_ZMK_USB=y` |
| Dongle colours in Status | `CONFIG_RGB_PRO_LAMP_ARRAY_REMOTE=y` |

## Windows Dynamic Lighting (HID LampArray)

On Windows 11 the keyboard can show up under **Settings → Personalization →
Dynamic Lighting**, where Windows sets brightness, colour and effects without
any vendor software. It uses the open HID LampArray standard (HID Usage Tables
1.4, page 0x59).

Enable it in your `.conf`. Both lines go together:

```
CONFIG_USB_HID_DEVICE_COUNT=2
CONFIG_RGB_PRO_LAMP_ARRAY=y
```

How it behaves:

- LampArray is a **second USB HID interface** (`HID_1`) next to ZMK's keyboard
  interface. ZMK itself is not modified, and the keyboard descriptor, Bluetooth
  HID service and existing bonds are untouched.
- Until Windows takes control, the normal effects run. While Windows has
  control, its colours replace the effect. The status overlays (caps lock,
  BLE/USB, battery) still draw on top, and `&rgb_pro` on/off still applies.
- By default the brightness set with `RGBP_BRI` / `RGBP_BRD` also caps the
  colours Windows sends. Set `CONFIG_RGB_PRO_LAMP_ARRAY_APPLY_BRT=n` to show
  them exactly as sent.
- Unplugging the cable returns the keyboard to its own effects.
- Each lamp's position is derived from its matrix column and row and the key
  pitch (`CONFIG_RGB_PRO_LAMP_ARRAY_PITCH_UM`, default 19.05 mm), so spatial
  effects follow your layout only as far as the matrix does.

Limits:

- **USB only.** Over Bluetooth the keyboard keeps running its own effects,
  unless it is used through a receiver dongle (next section).
- On a split keyboard only the central half's LEDs follow Windows.
- Only a real disconnect (VBUS lost) hands the lamps back to the keyboard. If
  the PC restarts while the cable stays powered, the keyboard keeps showing
  the last Windows frame until Windows takes control again or you replug it.
- Windows caches the USB descriptors. After the first flash with this option,
  unplug and replug the keyboard; if it does not appear, remove the device in
  Device Manager and plug it in again.
- Lamps are not mapped to key codes (`InputBinding` is 0), so Windows cannot
  tell which key a lamp sits behind.
- Set `CONFIG_USB_HID_DEVICE_COUNT=2` only together with
  `CONFIG_RGB_PRO_LAMP_ARRAY=y`. Enabling the option without it stops the build
  with an explicit message.

The report descriptor and report layouts are Microsoft's, from
[ArduinoHidForWindows](https://github.com/microsoft/ArduinoHidForWindows) and
[RP2040MacropadHidSample](https://github.com/microsoft/RP2040MacropadHidSample)
(MIT licence).

### Through a receiver dongle (Bluetooth)

A Bluetooth-to-USB receiver dongle can expose LampArray to Windows on its own
USB port and forward the colours to the keyboard over Bluetooth. On the
keyboard, instead of the two USB lines above:

```
CONFIG_RGB_PRO_LAMP_ARRAY_REMOTE=y
```

This adds a small GATT service to the keyboard (wire format in
`include/zmk_vfx_pro_rgb/lamp_remote.h`). It is linked after the HID service,
so the HID attribute handles that hosts have cached do not move.

- Windows' colours show only while the dongle's Bluetooth profile is the
  active output. Any other profile brings the keyboard's own effects back;
  switching back shows Windows' last frame again.
- When the dongle disconnects the keyboard returns to its own effects.
- Overlays, `&rgb_pro` on/off and `CONFIG_RGB_PRO_LAMP_ARRAY_APPLY_BRT` behave
  as with USB.
- Cannot be combined with the USB version (`CONFIG_RGB_PRO_LAMP_ARRAY`).

The dongle side reuses this module's LampArray descriptor and reports from
`include/zmk_vfx_pro_rgb/lamp_array_hid.h`.


The dongle also tells the keyboard when the PC suspends its USB port. With
`CONFIG_RGB_PRO_HOST_SLEEP_OFF=y` (default) and the dongle's profile selected,
the keyboard's lights stay off while the PC sleeps and come back (with the
wake ripple) when it wakes.

## Kconfig Reference

| Option                          | Default | Description                       |
|---------------------------------|---------|-----------------------------------|
| `CONFIG_RGB_PRO`                | n       | Enable the module                 |
| `CONFIG_RGB_PRO_NUM_KEYS`       | 0       | Total number of LEDs              |
| `CONFIG_RGB_PRO_MATRIX_ROWS`    | 1       | Rows in the visual layout         |
| `CONFIG_RGB_PRO_MATRIX_COLS`    | 1       | Columns in the visual layout      |
| `CONFIG_RGB_PRO_TICK_MS`        | 33      | Frame interval (ms)               |
| `CONFIG_RGB_PRO_BRT_START`      | 40      | Startup brightness (0-100)        |
| `CONFIG_RGB_PRO_BRT_STEP`       | 10      | Brightness step per press         |
| `CONFIG_RGB_PRO_HUE_STEP`       | 15      | Hue step (degrees)                |
| `CONFIG_RGB_PRO_REACTIVE_DECAY` | 12      | Reactive fade speed               |
| `CONFIG_RGB_PRO_HEAT_RADIUS`    | 3       | Heat Zone radius (keys)           |
| `CONFIG_RGB_PRO_HEAT_GAIN`      | 4       | Heat Zone heat per press (%)      |
| `CONFIG_RGB_PRO_START_ON`       | y       | Start with RGB on                 |
| `CONFIG_RGB_PRO_AUTO_OFF_IDLE`  | y       | Turn off when idle                |
| `CONFIG_RGB_PRO_IDLE_FADE_MS`   | 2000    | Fade-out before idle off (0 = cut) |
| `CONFIG_RGB_PRO_WAKE_RIPPLE_MS` | 500     | Wake ripple duration (0 = off)    |
| `CONFIG_RGB_PRO_TRANSITION_MS` | 300     | Cross-fade on effect/colour change (0 = off) |
| `CONFIG_RGB_PRO_GAMMA`          | n       | Gamma-correct the effects         |
| `CONFIG_RGB_PRO_WPM_MAX`        | 100     | Typing Speed: WPM shown as red    |
| `CONFIG_RGB_PRO_RANDOM_ON_WAKE` | n       | Random effect after each idle wake |
| `CONFIG_RGB_PRO_FORWARD_ONLY`   | n       | Dongle: forward `&rgb_pro` to the keyboard, no LEDs |
| `CONFIG_RGB_PRO_DONGLE_PERIPHERAL` | n     | Keyboard is the only peripheral of a dongle |
| `CONFIG_RGB_PRO_FORWARD_SYNC`   | y       | Dongle: send layer and BLE state to the keyboard |
| `CONFIG_RGB_PRO_SYNC_PERIOD_MS` | 2000    | Dongle: how often that state is repeated |
| `CONFIG_RGB_PRO_FAVORITE`       | y       | Favourite pattern per output (BT profile / USB) |
| `CONFIG_RGB_PRO_CAPS_INDICATOR` | n       | Enable caps-lock overlay          |
| `CONFIG_RGB_PRO_CAPS_KEY`       | 0       | Key position of the caps key      |
| `CONFIG_RGB_PRO_CAPS_R/G/B`     | 0/255/0 | Caps indicator colour             |
| `CONFIG_RGB_PRO_CAPS_BLINK_MS`  | 1000    | Caps blink cycle (ms)             |
| `CONFIG_RGB_PRO_NUM_INDICATOR` | n       | Enable num-lock overlay (steady colour) |
| `CONFIG_RGB_PRO_NUM_KEY`        | 0       | Key position of the num-lock indicator |
| `CONFIG_RGB_PRO_NUM_SHOW_WHEN_OFF` | n    | Light the key while num lock is off instead |
| `CONFIG_RGB_PRO_NUM_R/G/B`      | 0/160/255 | Num indicator colour            |
| `CONFIG_RGB_PRO_SCROLL_INDICATOR` | n     | Enable scroll-lock overlay (steady colour) |
| `CONFIG_RGB_PRO_SCROLL_KEY`     | 0       | Key position of the scroll-lock indicator |
| `CONFIG_RGB_PRO_SCROLL_R/G/B`   | 255/120/0 | Scroll indicator colour         |
| `CONFIG_RGB_PRO_STATUS_OVERLAY` | n       | Enable output/BT status overlay   |
| `CONFIG_RGB_PRO_STATUS_LAYER`   | 1       | Layer that shows the status       |
| `CONFIG_RGB_PRO_STATUS_OUT_KEY` | 0       | Key position of the output toggle |
| `CONFIG_RGB_PRO_STATUS_BT_KEY_BASE` | 0   | Key position of BT profile 0      |
| `CONFIG_RGB_PRO_STATUS_BT_COUNT` | 5      | Number of BT profile keys         |
| `CONFIG_RGB_PRO_STATUS_BLINK_MS` | 600    | Status blink cycle (ms)           |
| `CONFIG_RGB_PRO_BATTERY_INDICATOR` | n    | Enable battery bar                |
| `CONFIG_RGB_PRO_BATTERY_LAYER`  | 1       | Layer that shows the battery bar  |
| `CONFIG_RGB_PRO_BATTERY_KEY_START` | 0    | First key of the bar              |
| `CONFIG_RGB_PRO_BATTERY_KEY_COUNT` | 4    | Number of keys in the bar         |
| `CONFIG_RGB_PRO_BATTERY_KEY_LIST` | ""   | Bar keys as a list, e.g. `"0,1,2,13,27"` (overrides START/COUNT) |
| `CONFIG_RGB_PRO_BATTERY_RED_BELOW` | 15   | Level that shows pure red (%)     |
| `CONFIG_RGB_PRO_BATTERY_LOW_WARN` | n     | Low battery: one key blinks red, every layer |
| `CONFIG_RGB_PRO_BATTERY_LOW_PCT` | 15     | Low battery threshold (%)         |
| `CONFIG_RGB_PRO_BATTERY_LOW_KEY` | 0      | Key position of the warning       |
| `CONFIG_RGB_PRO_BATTERY_CHARGE_INDICATOR` | n | On USB power one key breathes, every layer |
| `CONFIG_RGB_PRO_BATTERY_CHARGE_KEY` | 0   | Key position of the charging indicator |
| `CONFIG_RGB_PRO_LAMP_ARRAY`     | n       | Windows Dynamic Lighting over USB |
| `CONFIG_RGB_PRO_LAMP_ARRAY_PITCH_UM` | 19050 | Key pitch reported to Windows (µm) |
| `CONFIG_RGB_PRO_LAMP_ARRAY_REMOTE` | n | Dynamic Lighting through a receiver dongle (Bluetooth) |
| `CONFIG_RGB_PRO_LAMP_ARRAY_APPLY_BRT` | y | Cap Windows colours with the keyboard brightness |
| `CONFIG_RGB_PRO_HOST_SLEEP_OFF` | y | Lights off while the PC behind the dongle sleeps |

## License

MIT
