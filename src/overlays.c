/*
 * Status overlays — drawn on top of whatever effect is running.
 *
 *   caps    : blinks a key while caps lock is active
 *   num/scroll : light a key for num lock / scroll lock (off by default)
 *   status  : BLE/USB output + active profile state, shown on a chosen layer
 *   battery : battery level as a red-to-green bar, shown on a chosen layer
 *
 * All positions are given as KEY POSITIONS (same order as the keymap), not
 * raw LED indices — the module converts them through key_to_led[].
 */

#include <stdlib.h>

#include <zmk_vfx_pro_rgb/effects.h>
#include <zmk_vfx_pro_rgb/commands.h>

/* Any overlay that shows a lock LED of the host. */
#if defined(CONFIG_RGB_PRO_CAPS_INDICATOR) || defined(CONFIG_RGB_PRO_NUM_INDICATOR) || \
    defined(CONFIG_RGB_PRO_SCROLL_INDICATOR)
#define RGBP_LOCK_OVERLAYS 1
#else
#define RGBP_LOCK_OVERLAYS 0
#endif

#if RGBP_LOCK_OVERLAYS && RGB_PRO_IS_CENTRAL
#include <zmk/hid_indicators.h>
#elif RGBP_LOCK_OVERLAYS && RGB_PRO_HAS_HOST_INDICATORS
#include <zmk/event_manager.h>
#include <zmk/events/hid_indicators_changed.h>
#endif

#if defined(CONFIG_RGB_PRO_STATUS_OVERLAY) && RGB_PRO_IS_CENTRAL
#include <zmk/endpoints.h>
#include <zmk/ble.h>
#endif

#if IS_ENABLED(CONFIG_RGB_PRO_BATTERY_INDICATOR) || IS_ENABLED(CONFIG_RGB_PRO_BATTERY_LOW_WARN) || \
    IS_ENABLED(CONFIG_RGB_PRO_BATTERY_CHARGE_INDICATOR)
#include <zmk/battery.h>
#endif
#if (IS_ENABLED(CONFIG_RGB_PRO_BATTERY_INDICATOR) || IS_ENABLED(CONFIG_RGB_PRO_BATTERY_LOW_WARN) || \
     IS_ENABLED(CONFIG_RGB_PRO_BATTERY_CHARGE_INDICATOR)) && \
    IS_ENABLED(CONFIG_ZMK_USB)
#include <zmk/usb.h>
#include <zmk/event_manager.h>
#include <zmk/events/usb_conn_state_changed.h>
#include <zmk/events/battery_state_changed.h>
#define RGBP_USB_POWERED() zmk_usb_is_powered()
#else
#define RGBP_USB_POWERED() false
#endif

#if (defined(CONFIG_RGB_PRO_STATUS_OVERLAY) || defined(CONFIG_RGB_PRO_BATTERY_INDICATOR)) && RGB_PRO_IS_CENTRAL
#include <zmk/keymap.h>
#endif

#define NKEYS RGB_PRO_KEYS

/* Paint a key position (not an LED index). */
static inline void paint_key(uint8_t pos, struct led_rgb c) {
    if (pos >= NKEYS) return;
    uint8_t led = key_to_led[pos];
    if (led < NKEYS) pixels[led] = c;
}

static inline bool blink(uint16_t period_ms) {
    return (k_uptime_get() / (period_ms / 2)) & 1;
}

/* Two flashes, a gap between them, then a longer pause, repeating.
 * Timeline per cycle: [on_ms lit][gap_ms off][on_ms lit][pause_ms off] */
static inline bool double_pulse(uint16_t on_ms, uint16_t gap_ms, uint16_t pause_ms) {
    uint32_t period = 2u * on_ms + gap_ms + pause_ms;
    uint32_t t = (uint32_t)(k_uptime_get() % period);
    return t < on_ms || (t >= on_ms + gap_ms && t < 2u * on_ms + gap_ms);
}

#define OFF   ((struct led_rgb){0, 0, 0})
#define RED   ((struct led_rgb){255, 0, 0})
#define GREEN ((struct led_rgb){0, 255, 0})
#define BLUE  ((struct led_rgb){0, 0, 255})
#define PURPLE ((struct led_rgb){160, 0, 255}) /* red + blue: receiver dongle */
#define DIM_W ((struct led_rgb){12, 12, 12})

/* ---- State received from the dongle (used on a peripheral behind one) ---- */
static volatile uint8_t synced_layer;
static volatile uint8_t synced_status;

void rgbp_sync_layer(uint8_t layer)   { synced_layer = layer; }
void rgbp_sync_status(uint8_t packed) { synced_status = packed; }

#if (defined(CONFIG_RGB_PRO_STATUS_OVERLAY) || defined(CONFIG_RGB_PRO_BATTERY_INDICATOR)) && \
    RGB_PRO_HAS_LAYER_STATE
static inline uint8_t overlay_layer(void) {
#if RGB_PRO_IS_CENTRAL
    return zmk_keymap_highest_layer_active();
#else
    return synced_layer;
#endif
}
#endif

/* ---- Lock LEDs (HID indicators come from the host) ---- */
/* USB HID LED bits: 0 num lock, 1 caps lock, 2 scroll lock. */
#define RGBP_LED_NUM    0x01
#define RGBP_LED_CAPS   0x02
#define RGBP_LED_SCROLL 0x04

#if RGBP_LOCK_OVERLAYS && RGB_PRO_HAS_HOST_INDICATORS
#if RGB_PRO_IS_CENTRAL
static inline zmk_hid_indicators_t host_indicators(void) {
    return zmk_hid_indicators_get_current_profile();
}
#else
/* Peripheral behind a dongle: the state arrives as an event from the central,
 * and only when it changes. Keep the last value. */
static volatile zmk_hid_indicators_t peripheral_indicators;

static int host_indicators_listener(const zmk_event_t *eh) {
    const struct zmk_hid_indicators_changed *ev = as_zmk_hid_indicators_changed(eh);
    if (ev) peripheral_indicators = ev->indicators;
    return ZMK_EV_EVENT_BUBBLE;
}
ZMK_LISTENER(rgbp_host_indicators, host_indicators_listener);
ZMK_SUBSCRIPTION(rgbp_host_indicators, zmk_hid_indicators_changed);

static inline zmk_hid_indicators_t host_indicators(void) { return peripheral_indicators; }
#endif
#endif /* RGBP_LOCK_OVERLAYS && RGB_PRO_HAS_HOST_INDICATORS */

#if defined(CONFIG_RGB_PRO_CAPS_INDICATOR) && RGB_PRO_HAS_HOST_INDICATORS
static void caps_overlay(void) {
    zmk_hid_indicators_t ind = host_indicators();
    if (!(ind & RGBP_LED_CAPS)) return;

#if IS_ENABLED(CONFIG_RGB_PRO_CAPS_STYLE_DOUBLE)
    bool lit = double_pulse(CONFIG_RGB_PRO_CAPS_DOUBLE_ON_MS,
                            CONFIG_RGB_PRO_CAPS_DOUBLE_GAP_MS,
                            CONFIG_RGB_PRO_CAPS_DOUBLE_PAUSE_MS);
#else
    bool lit = blink(CONFIG_RGB_PRO_CAPS_BLINK_MS);
#endif
    struct led_rgb c = lit
        ? (struct led_rgb){CONFIG_RGB_PRO_CAPS_R,
                           CONFIG_RGB_PRO_CAPS_G,
                           CONFIG_RGB_PRO_CAPS_B}
        : OFF;
    paint_key(CONFIG_RGB_PRO_CAPS_KEY, c);
}
#else
static void caps_overlay(void) {}
#endif

/* Steady colour while the lock is on (or, with SHOW_WHEN_OFF, while it is
 * off: num lock is on most of the time, so "off" is the state worth seeing). */
#if defined(CONFIG_RGB_PRO_NUM_INDICATOR) && RGB_PRO_HAS_HOST_INDICATORS
static void num_overlay(void) {
    bool on = host_indicators() & RGBP_LED_NUM;
    if (on == IS_ENABLED(CONFIG_RGB_PRO_NUM_SHOW_WHEN_OFF)) return;
    paint_key(CONFIG_RGB_PRO_NUM_KEY, (struct led_rgb){CONFIG_RGB_PRO_NUM_R,
                                                       CONFIG_RGB_PRO_NUM_G,
                                                       CONFIG_RGB_PRO_NUM_B});
}
#else
static void num_overlay(void) {}
#endif

#if defined(CONFIG_RGB_PRO_SCROLL_INDICATOR) && RGB_PRO_HAS_HOST_INDICATORS
static void scroll_overlay(void) {
    if (!(host_indicators() & RGBP_LED_SCROLL)) return;
    paint_key(CONFIG_RGB_PRO_SCROLL_KEY, (struct led_rgb){CONFIG_RGB_PRO_SCROLL_R,
                                                          CONFIG_RGB_PRO_SCROLL_G,
                                                          CONFIG_RGB_PRO_SCROLL_B});
}
#else
static void scroll_overlay(void) {}
#endif

/* ---- BLE / USB status (host link: read on the central, from the dongle on a peripheral) ---- */
#if defined(CONFIG_RGB_PRO_STATUS_OVERLAY) && RGB_PRO_HAS_LAYER_STATE
struct status_view {
    bool usb;     /* selected output is USB */
    int dongle;   /* RGBP_DONGLE_*: output is the receiver dongle (0 = no) */
    int active;   /* active BLE profile */
    int state;    /* RGB_PRO_BT_* */
};

static struct status_view status_now(void) {
#if RGB_PRO_IS_CENTRAL
    struct status_view v;
    v.usb = zmk_endpoint_get_selected().transport == ZMK_TRANSPORT_USB;
#if defined(CONFIG_RGB_PRO_LAMP_ARRAY_REMOTE)
    v.dongle = v.usb ? 0 : rgbp_lamp_remote_dongle_state();
#else
    v.dongle = 0;
#endif
    v.active = zmk_ble_active_profile_index();
    v.state = zmk_ble_active_profile_is_connected() ? RGB_PRO_BT_CONNECTED
            : zmk_ble_active_profile_is_open()      ? RGB_PRO_BT_OPEN
                                                    : RGB_PRO_BT_PAIRED;
    return v;
#else
    uint8_t s = synced_status;
    return (struct status_view){.usb = RGB_PRO_STATUS_USB(s),
                                .dongle = 0,
                                .active = RGB_PRO_STATUS_PROFILE(s),
                                .state = RGB_PRO_STATUS_STATE(s)};
#endif
}

static void status_overlay(void) {
    if (overlay_layer() != CONFIG_RGB_PRO_STATUS_LAYER) return;

    bool on = blink(CONFIG_RGB_PRO_STATUS_BLINK_MS);
    struct status_view sv = status_now();

    /* Output selector: blue = BLE, red = USB, purple = receiver dongle
     * (blinking while the dongle is the chosen output but not connected). */
    struct led_rgb out = sv.usb ? RED : BLUE;
    if (sv.dongle) {
        out = (sv.dongle == 1 || on) ? PURPLE : OFF; /* 1 = RGBP_DONGLE_CONNECTED */
    }
    paint_key(CONFIG_RGB_PRO_STATUS_OUT_KEY, out);

    /* Profile keys. Only the active profile's real state is queryable
     * through ZMK's public API; the rest are shown dim. */
    for (int i = 0; i < CONFIG_RGB_PRO_STATUS_BT_COUNT; i++) {
        uint8_t pos = CONFIG_RGB_PRO_STATUS_BT_KEY_BASE + i;
        struct led_rgb c;

        if (i != sv.active) {
            c = DIM_W;
        } else if (sv.state == RGB_PRO_BT_CONNECTED) {
            c = sv.dongle ? PURPLE : BLUE;  /* connected: solid (purple = dongle) */
        } else if (sv.state == RGB_PRO_BT_OPEN) {
            c = on ? GREEN : OFF;           /* unpaired: blinking green */
        } else {
            /* paired, not connected: blinking blue (purple for the dongle) */
            c = on ? (sv.dongle ? PURPLE : BLUE) : OFF;
        }
        paint_key(pos, c);
    }
}
#else
static void status_overlay(void) {}
#endif

/* ---- Battery helpers ---- */
#if IS_ENABLED(CONFIG_RGB_PRO_BATTERY_INDICATOR) || IS_ENABLED(CONFIG_RGB_PRO_BATTERY_CHARGE_INDICATOR) || \
    IS_ENABLED(CONFIG_RGB_PRO_BATTERY_LOW_WARN)
/* Level to show. ZMK estimates the charge from the cell voltage, and while
 * the charger is pushing current that voltage reads high (near 4.2 V, so
 * ~100 %) whatever the real charge. The TP4056 status pins are not wired, so
 * on USB power we show an estimate instead: the last level read before USB
 * was plugged in, rising at the rate the charger sets (see below), never
 * above the voltage reading, which is an upper bound. Off USB the reading is
 * used as is. */
#if IS_ENABLED(CONFIG_ZMK_USB)
static bool on_usb;
static uint8_t last_off_usb;  /* last level read off USB, 0 = none yet */
static uint8_t charge_base;   /* level the estimate starts from */
static int64_t plugged_ms;

/* Events, so plugging in while the lights are off is still timed right. */
static int battery_usb_listener(const zmk_event_t *eh) {
    const struct zmk_battery_state_changed *bat = as_zmk_battery_state_changed(eh);
    if (bat) {
        if (!on_usb && bat->state_of_charge) last_off_usb = bat->state_of_charge;
        return ZMK_EV_EVENT_BUBBLE;
    }
    const struct zmk_usb_conn_state_changed *usb = as_zmk_usb_conn_state_changed(eh);
    if (usb) {
        bool powered = usb->conn_state != ZMK_USB_CONN_NONE;
        if (powered && !on_usb) {
            /* ZMK samples the cell every few seconds, so last_off_usb is a
             * pre-plug value. Booting on USB leaves nothing better than the
             * (inflated) reading, taken in battery_level(). */
            charge_base = last_off_usb;
            plugged_ms = k_uptime_get();
        }
        on_usb = powered;
    }
    return ZMK_EV_EVENT_BUBBLE;
}
ZMK_LISTENER(rgbp_battery_usb, battery_usb_listener);
ZMK_SUBSCRIPTION(rgbp_battery_usb, zmk_battery_state_changed);
ZMK_SUBSCRIPTION(rgbp_battery_usb, zmk_usb_conn_state_changed);
#endif

/* Charge model. TP4056: I = 1200 V / RPROG (1.2 kOhm -> 1000 mA). Constant
 * current up to ~80 %, then the constant-voltage phase tapers the current;
 * modelled as half the rate for the last 20 %. ~90 % of the current ends up
 * stored. 1 % of C mAh at I mA takes C * 36000 / I ms. */
#define CHG_MA       (1200000 / CONFIG_RGB_PRO_BATTERY_CHARGE_RPROG_OHM)
#define CHG_MS_PCT   ((int64_t)CONFIG_RGB_PRO_BATTERY_CAPACITY_MAH * 36000 * 10 / (CHG_MA * 9))
#define CHG_CC_LIMIT 80
BUILD_ASSERT(CHG_MA > 0, "RGB_PRO_BATTERY_CHARGE_RPROG_OHM too large");

static int charge_gained_pct(int from, int64_t elapsed_ms) {
    int gained = 0;
    if (from < CHG_CC_LIMIT) {
        int64_t cc_ms = (int64_t)(CHG_CC_LIMIT - from) * CHG_MS_PCT;
        if (elapsed_ms < cc_ms) return (int)(elapsed_ms / CHG_MS_PCT);
        gained = CHG_CC_LIMIT - from;
        elapsed_ms -= cc_ms;
    }
    return gained + (int)(elapsed_ms / (2 * CHG_MS_PCT));
}

static uint8_t battery_level(void) {
    uint8_t pct = zmk_battery_state_of_charge();
#if IS_ENABLED(CONFIG_ZMK_USB)
    if (!RGBP_USB_POWERED()) {
        if (pct) last_off_usb = pct;
        return pct;
    }
    if (!on_usb) { /* event not seen yet (e.g. at boot) */
        on_usb = true;
        charge_base = last_off_usb;
        plugged_ms = k_uptime_get();
    }
    if (!charge_base) charge_base = pct; /* booted on USB */

    int64_t est = charge_base + charge_gained_pct(charge_base, k_uptime_get() - plugged_ms);
    if (est > pct) est = pct;                  /* the voltage reading is an upper bound */
    if (est < charge_base) est = charge_base;  /* ...but never pulls it below the start */
    if (est > 100) est = 100;
    return (uint8_t)est;
#else
    return pct;
#endif
}
#endif

#if IS_ENABLED(CONFIG_RGB_PRO_BATTERY_INDICATOR) || IS_ENABLED(CONFIG_RGB_PRO_BATTERY_CHARGE_INDICATOR)
/* Hue sweeps red (0deg) to green (120deg). Anything at or below the floor
 * stays pure red, so a low battery reads unmistakably as red instead of
 * drifting into orange. */
static struct led_rgb battery_colour(uint8_t pct) {
#if IS_ENABLED(CONFIG_RGB_PRO_BATTERY_INDICATOR)
    const int floor_pct = CONFIG_RGB_PRO_BATTERY_RED_BELOW;
#else
    const int floor_pct = 15;
#endif
    uint16_t hue = (pct <= floor_pct)
        ? 0
        : (uint16_t)(pct - floor_pct) * 120 / (100 - floor_pct);
    return rgbp_hsb(hue, 100, 100);
}

/* Slow breathing between ~30 % and full, 2 s period: "on USB power". */
static struct led_rgb breathe(struct led_rgb c) {
    uint8_t s = rgbp_sin8((uint8_t)(k_uptime_get() * 256 / 2000));
    return rgbp_scale(c, 77 + (uint16_t)s * (255 - 77) / 255);
}
#endif

/* ---- Battery level (each half shows its own pack) ---- */
#if defined(CONFIG_RGB_PRO_BATTERY_INDICATOR) && RGB_PRO_HAS_LAYER_STATE
/* Bar keys: RGB_PRO_BATTERY_KEY_LIST ("0,1,2,...,13,27") when set, so the
 * bar can follow the physical row even where keymap order jumps; otherwise
 * KEY_COUNT keys from KEY_START. Parsed once. */
#define BATT_MAX_KEYS 32
static uint8_t batt_keys[BATT_MAX_KEYS];
static int batt_count = -1;

static void battery_keys_init(void) {
    const char *p = CONFIG_RGB_PRO_BATTERY_KEY_LIST;
    batt_count = 0;
    while (*p && batt_count < BATT_MAX_KEYS) {
        char *end;
        long v = strtol(p, &end, 10);
        if (end == p) { p++; continue; } /* skip commas/spaces */
        if (v >= 0 && v < NKEYS) batt_keys[batt_count++] = (uint8_t)v;
        p = end;
    }
    if (batt_count == 0) {
        for (int i = 0; i < CONFIG_RGB_PRO_BATTERY_KEY_COUNT && i < BATT_MAX_KEYS; i++) {
            batt_keys[batt_count++] = (uint8_t)(CONFIG_RGB_PRO_BATTERY_KEY_START + i);
        }
    }
}

static void battery_overlay(void) {
    if (overlay_layer() != CONFIG_RGB_PRO_BATTERY_LAYER) return;
    if (batt_count < 0) battery_keys_init();

    uint8_t pct = battery_level();
    const int count = batt_count;

    struct led_rgb lit = battery_colour(pct);

    /* Bar fill: at least one segment lit while the battery reports > 0. */
    int filled = (pct * count + 99) / 100;
    if (filled > count) filled = count;

    /* On USB power (charging) the bar breathes between ~30 % and full. */
    if (RGBP_USB_POWERED()) {
        lit = breathe(lit);
    }

    for (int i = 0; i < count; i++) {
        paint_key(batt_keys[i], i < filled ? lit : OFF);
    }
}
#else
static void battery_overlay(void) {}
#endif

/* ---- Charging: one key breathes in the battery colour, on every layer ---- */
#if IS_ENABLED(CONFIG_RGB_PRO_BATTERY_CHARGE_INDICATOR)
static void battery_charge_overlay(void) {
    if (!RGBP_USB_POWERED()) return;
    paint_key(CONFIG_RGB_PRO_BATTERY_CHARGE_KEY, breathe(battery_colour(battery_level())));
}
#else
static void battery_charge_overlay(void) {}
#endif

/* ---- Low battery warning: on every layer, over any effect ---- */
#if IS_ENABLED(CONFIG_RGB_PRO_BATTERY_LOW_WARN)
static void battery_low_overlay(void) {
    uint8_t pct = battery_level();
    /* 0 means "no reading yet"; on USB it is charging, nothing to warn. */
    if (pct == 0 || pct > CONFIG_RGB_PRO_BATTERY_LOW_PCT || RGBP_USB_POWERED()) return;
    paint_key(CONFIG_RGB_PRO_BATTERY_LOW_KEY, blink(1000) ? RED : OFF);
}
#else
static void battery_low_overlay(void) {}
#endif

/* ---- Entry point, called once per frame after the effect renders ---- */
void rgbp_render_overlays(void) {
    caps_overlay();
    num_overlay();
    scroll_overlay();
    status_overlay();
    battery_overlay();
    battery_low_overlay();
    battery_charge_overlay();
}
