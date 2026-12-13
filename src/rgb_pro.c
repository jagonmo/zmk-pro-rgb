/*
 * ZMK Pro RGB — Core
 *
 * The LED mapping arrays (key_to_led, key_col, key_row) must be provided
 * by the user in a file called "rgb_pro_led_map.h" placed in their shield
 * directory (e.g. config/boards/shields/myboard/rgb_pro_led_map.h).
 */

#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/led_strip.h>
#include <zephyr/drivers/regulator.h>
#include <zephyr/logging/log.h>
#include <zephyr/random/random.h>
#include <zephyr/settings/settings.h>
#include <zephyr/sys/atomic.h>
#include <stdio.h>
#include <stdlib.h>

#include <zmk/event_manager.h>
#include <zmk/events/position_state_changed.h>
#include <zmk/events/activity_state_changed.h>
#include <zmk/keymap.h>
#if IS_ENABLED(CONFIG_RGB_PRO_FAVORITE) && IS_ENABLED(CONFIG_ZMK_BLE)
#include <zmk/ble.h>
#include <zmk/endpoints.h>
#include <zmk/events/ble_active_profile_changed.h>
#include <zmk/events/endpoint_changed.h>
#endif

#if IS_ENABLED(CONFIG_RGB_PRO_CAPS_INDICATOR)
#endif

#include <zmk_vfx_pro_rgb/rgb_pro.h>
#include <zmk_vfx_pro_rgb/effects.h>

/* Board-specific LED mapping — provided by the user's zmk-config. */
#include <rgb_pro_led_map.h>

LOG_MODULE_REGISTER(rgb_pro, CONFIG_ZMK_LOG_LEVEL);

#define STRIP_CHOSEN DT_CHOSEN(zmk_underglow)
#define STRIP_NUM    DT_PROP(STRIP_CHOSEN, chain_length)
#define NKEYS        RGB_PRO_KEYS

BUILD_ASSERT(STRIP_NUM >= NKEYS, "LED chain shorter than RGB_PRO_NUM_KEYS");

static const struct device *led_strip = DEVICE_DT_GET(STRIP_CHOSEN);

/* ---- Shared globals ---- */
struct led_rgb pixels[NKEYS];
uint8_t reactive[NKEYS];

/* LED-indexed geometry tables, built at init from the user's key-indexed
 * tables (key_to_led, key_col, key_row). Effects always index these by
 * physical LED number, not key position. */
uint8_t led_col[NKEYS];
uint8_t led_row[NKEYS];

static void build_led_geometry(void) {
    for (int pos = 0; pos < NKEYS; pos++) {
        uint8_t led = key_to_led[pos];
        if (led < NKEYS) {
            led_col[led] = key_col[pos];
            led_row[led] = key_row[pos];
        }
    }
}

struct rgb_pro_state state = {
    .on     = IS_ENABLED(CONFIG_RGB_PRO_START_ON),
    .effect = RGB_PRO_EFF_SOLID,
    .hue    = 0,
    .sat    = 100,
    .brt    = CONFIG_RGB_PRO_BRT_START,
    .speed  = CONFIG_RGB_PRO_SPEED_START,
    .dir    = 1,
};

/* ---- HSB to RGB (integer math) ---- */
struct led_rgb rgbp_hsb(uint16_t h, uint8_t s, uint8_t b) {
    uint32_t rp = 0, gp = 0, bp = 0;
    uint8_t sector = (h / 60) % 6;
    uint32_t f = h % 60, v = b;
    uint32_t p = v * (100 - s) / 100;
    uint32_t q = v * (100 - (s * f) / 60) / 100;
    uint32_t t = v * (100 - (s * (60 - f)) / 60) / 100;
    switch (sector) {
    case 0: rp=v; gp=t; bp=p; break; case 1: rp=q; gp=v; bp=p; break;
    case 2: rp=p; gp=v; bp=t; break; case 3: rp=p; gp=q; bp=v; break;
    case 4: rp=t; gp=p; bp=v; break; case 5: rp=v; gp=p; bp=q; break;
    }
    return (struct led_rgb){.r=(uint8_t)(rp*255/100),.g=(uint8_t)(gp*255/100),.b=(uint8_t)(bp*255/100)};
}

struct led_rgb rgbp_scale(struct led_rgb c, uint8_t factor) {
    c.r=(uint16_t)c.r*factor/255; c.g=(uint16_t)c.g*factor/255; c.b=(uint16_t)c.b*factor/255;
    return c;
}

/* ---- 8-bit sine LUT (0-255 domain -> 0-255 range, centered at 128) ----
 * Used in place of linear triangle ramps so brightness/hue "breathing"
 * accelerates and decelerates like a natural oscillation instead of
 * moving at constant speed and reversing sharply at the peaks. All
 * integer math, no libm dependency — same style as rgbp_hsb() above. */
static const uint8_t sin8_lut[256] = {
    128, 131, 134, 137, 140, 143, 146, 149, 152, 155, 158, 162, 165, 167, 170, 173,
    176, 179, 182, 185, 188, 190, 193, 196, 198, 201, 203, 206, 208, 211, 213, 215,
    218, 220, 222, 224, 226, 228, 230, 232, 234, 235, 237, 238, 240, 241, 243, 244,
    245, 246, 248, 249, 250, 250, 251, 252, 253, 253, 254, 254, 254, 255, 255, 255,
    255, 255, 255, 255, 254, 254, 254, 253, 253, 252, 251, 250, 250, 249, 248, 246,
    245, 244, 243, 241, 240, 238, 237, 235, 234, 232, 230, 228, 226, 224, 222, 220,
    218, 215, 213, 211, 208, 206, 203, 201, 198, 196, 193, 190, 188, 185, 182, 179,
    176, 173, 170, 167, 165, 162, 158, 155, 152, 149, 146, 143, 140, 137, 134, 131,
    128, 124, 121, 118, 115, 112, 109, 106, 103, 100, 97, 93, 90, 88, 85, 82,
    79, 76, 73, 70, 67, 65, 62, 59, 57, 54, 52, 49, 47, 44, 42, 40,
    37, 35, 33, 31, 29, 27, 25, 23, 21, 20, 18, 17, 15, 14, 12, 11,
    10, 9, 7, 6, 5, 5, 4, 3, 2, 2, 1, 1, 1, 0, 0, 0,
    0, 0, 0, 0, 1, 1, 1, 2, 2, 3, 4, 5, 5, 6, 7, 9,
    10, 11, 12, 14, 15, 17, 18, 20, 21, 23, 25, 27, 29, 31, 33, 35,
    37, 40, 42, 44, 47, 49, 52, 54, 57, 59, 62, 65, 67, 70, 73, 76,
    79, 82, 85, 88, 90, 93, 97, 100, 103, 106, 109, 112, 115, 118, 121, 124,
};

uint8_t rgbp_sin8(uint8_t theta) {
    return sin8_lut[theta];
}

/* ---- Favourite pattern, one per output ----
 * A snapshot of the look (effect, colour, brightness, speed, direction)
 * kept in flash through Zephyr settings, one slot per Bluetooth profile plus
 * one for USB. The slot follows the output you have selected, so each host
 * (the dongle at work, a phone, a laptop...) can have its own look. A
 * saved favourite is restored at boot, on every idle wake and whenever you
 * switch to that output, taking the place of the random pick. Outputs with
 * no favourite keep whatever is showing. Saving or clearing flashes the
 * whole board green or red so there is visible confirmation. */
#if IS_ENABLED(CONFIG_RGB_PRO_FAVORITE)
#define FAV_VERSION 1
struct rgb_pro_fav {
    uint8_t version;
    uint8_t effect;
    uint16_t hue;
    uint8_t sat;
    uint8_t brt;
    uint8_t speed;
    int8_t dir;
};

#if IS_ENABLED(CONFIG_ZMK_BLE) && RGB_PRO_IS_CENTRAL
#define FAV_SLOTS   (ZMK_BLE_PROFILE_COUNT + 1)
#define FAV_SLOT_USB ZMK_BLE_PROFILE_COUNT

/* Follows the output the user picked (OUT_USB/OUT_BLE + profile), not the
 * one that happens to be connected right now. */
static int fav_slot(void) {
    if (zmk_endpoint_get_preferred_transport() == ZMK_TRANSPORT_USB) {
        return FAV_SLOT_USB;
    }
    int p = zmk_ble_active_profile_index();
    return (p >= 0 && p < ZMK_BLE_PROFILE_COUNT) ? p : FAV_SLOT_USB;
}
#else
#define FAV_SLOTS 1
static int fav_slot(void) { return 0; }
#endif
BUILD_ASSERT(FAV_SLOTS <= 32, "fav_dirty is a 32-bit mask");

static struct rgb_pro_fav fav[FAV_SLOTS];
static bool fav_valid[FAV_SLOTS];

static bool fav_apply(void) {
    int slot = fav_slot();
    if (!fav_valid[slot]) return false;
    const struct rgb_pro_fav *f = &fav[slot];
    state.effect = (enum rgb_pro_effect)f->effect;
    state.hue    = f->hue;
    state.sat    = f->sat;
    state.brt    = f->brt;
    state.speed  = f->speed;
    state.dir    = f->dir;
    state.phase  = 0;
    return true;
}

static bool fav_check(const struct rgb_pro_fav *f) {
    return f->version == FAV_VERSION && f->effect < RGB_PRO_EFF_NUM &&
           f->hue < 360 && f->sat <= 100 && f->brt <= 100 &&
           f->speed >= 1 && f->speed <= 10 && (f->dir == 1 || f->dir == -1);
}

/* Flash writes can block, so they run from a work item instead of the key
 * event path. Each changed slot is written (or deleted) once. */
static atomic_t fav_dirty;
static void fav_save_work_handler(struct k_work *work) {
    ARG_UNUSED(work);
    uint32_t dirty = (uint32_t)atomic_clear(&fav_dirty);
    for (int i = 0; i < FAV_SLOTS; i++) {
        if (!(dirty & BIT(i))) continue;
        char key[20];
        snprintf(key, sizeof(key), "rgb_pro/fav/%d", i);
        int rc = fav_valid[i] ? settings_save_one(key, &fav[i], sizeof(fav[i]))
                              : settings_delete(key);
        if (rc) LOG_ERR("favourite %d %s failed: %d", i, fav_valid[i] ? "save" : "clear", rc);
    }
}
static K_WORK_DEFINE(fav_save_work, fav_save_work_handler);

static int fav_settings_set(const char *name, size_t len, settings_read_cb read_cb, void *cb_arg) {
    const char *next;
    /* "fav/<slot>". The single "fav" key of the first version is ignored. */
    if (!settings_name_steq(name, "fav", &next) || !next) return -ENOENT;

    char *end;
    long slot = strtol(next, &end, 10);
    if (end == next || *end || slot < 0 || slot >= FAV_SLOTS) return 0;

    struct rgb_pro_fav f;
    if (len != sizeof(f)) return 0;
    int rc = read_cb(cb_arg, &f, sizeof(f));
    if (rc < 0) return rc;
    if (fav_check(&f)) {
        fav[slot] = f;
        fav_valid[slot] = true;
    }
    return 0;
}

/* Runs at the end of settings_load() in ZMK's main(), after our SYS_INIT
 * rolled a random effect and after ZMK restored the active profile, so the
 * favourite of the current output wins at boot. */
static int fav_settings_commit(void) {
    fav_apply();
    return 0;
}

SETTINGS_STATIC_HANDLER_DEFINE(rgb_pro, "rgb_pro", NULL, fav_settings_set, fav_settings_commit,
                               NULL);

/* Switching output or profile brings that output's favourite. */
#if IS_ENABLED(CONFIG_ZMK_BLE) && RGB_PRO_IS_CENTRAL
static int fav_output_listener(const zmk_event_t *eh) {
    fav_apply();
    return ZMK_EV_EVENT_BUBBLE;
}
ZMK_LISTENER(rgb_pro_fav_output, fav_output_listener);
ZMK_SUBSCRIPTION(rgb_pro_fav_output, zmk_ble_active_profile_changed);
ZMK_SUBSCRIPTION(rgb_pro_fav_output, zmk_endpoint_changed);
#endif

/* Confirmation flash: two short blinks over the whole board. */
static int64_t fav_flash_start;
static uint16_t fav_flash_hue;
#define FAV_FLASH_MS 600

static void fav_flash(uint16_t hue) {
    fav_flash_hue = hue;
    fav_flash_start = k_uptime_get();
}

static void fav_render_flash(void) {
    if (!fav_flash_start) return;
    int64_t t = k_uptime_get() - fav_flash_start;
    if (t >= FAV_FLASH_MS) { fav_flash_start = 0; return; }
    /* on 0-150, off 150-300, on 300-450, off 450-600 */
    bool lit = (t / 150) % 2 == 0;
    struct led_rgb c = lit ? rgbp_hsb(fav_flash_hue, 100, MAX(state.brt, 30))
                           : (struct led_rgb){0, 0, 0};
    for (int i = 0; i < NKEYS; i++) pixels[i] = c;
}

static void fav_save(void) {
    int slot = fav_slot();
    fav[slot] = (struct rgb_pro_fav){
        .version = FAV_VERSION,
        .effect  = (uint8_t)state.effect,
        .hue     = state.hue,
        .sat     = state.sat,
        .brt     = state.brt,
        .speed   = state.speed,
        .dir     = state.dir,
    };
    fav_valid[slot] = true;
    atomic_or(&fav_dirty, BIT(slot));
    k_work_submit(&fav_save_work);
    fav_flash(120); /* green */
}

static void fav_clear(void) {
    int slot = fav_slot();
    fav_valid[slot] = false;
    atomic_or(&fav_dirty, BIT(slot));
    k_work_submit(&fav_save_work);
    fav_flash(0); /* red */
}
#else
static bool fav_apply(void) { return false; }
#endif /* CONFIG_RGB_PRO_FAVORITE */

/* ---- Reactive decay ---- */
static void decay_reactive(void) {
    for (int i = 0; i < NKEYS; i++) {
        reactive[i] = reactive[i] > CONFIG_RGB_PRO_REACTIVE_DECAY
            ? reactive[i] - CONFIG_RGB_PRO_REACTIVE_DECAY : 0;
    }
}


/* ---- Dispatch ---- */
static void render_current(void) {
    enum rgb_pro_effect e = state.effect;
    if      (e == RGB_PRO_EFF_STARLIGHT)       rgbp_render_animated(e);
    else if (e >= RGB_PRO_EFF_TRAIL)           rgbp_render_reactive(e);
    else if (e >= RGB_PRO_EFF_FLAG)            rgbp_render_extra(e);
    else if (e >= RGB_PRO_EFF_TYPING_HEATMAP)  rgbp_render_reactive(e);
    else if (e >= RGB_PRO_EFF_RAINDROPS)       rgbp_render_animated(e);
    else                                       rgbp_render_base(e);
}

/* ---- Cycle order ----
 * RGBP_EFF / RGBP_EFR step through the effects in this order: similar looks
 * sit together, so the next effect is a variation of the last one rather
 * than a jump across styles. Effect ids (the enum) never change, because
 * favourites store them in flash; only this table decides the order. */
static const uint8_t effect_cycle_order[] = {
    /* Calm: one colour, slow */
    RGB_PRO_EFF_SOLID, RGB_PRO_EFF_BREATHING, RGB_PRO_EFF_HUE_BREATHING,
    RGB_PRO_EFF_STARLIGHT, RGB_PRO_EFF_FLAG,
    /* Gradients from the base hue */
    RGB_PRO_EFF_BAND_SAT, RGB_PRO_EFF_BAND_VAL,
    RGB_PRO_EFF_BAND_PINWHEEL_SAT, RGB_PRO_EFF_BAND_PINWHEEL_VAL,
    RGB_PRO_EFF_BAND_SPIRAL_SAT, RGB_PRO_EFF_BAND_SPIRAL_VAL,
    /* Rainbow, sweeping across */
    RGB_PRO_EFF_CYCLE_ALL, RGB_PRO_EFF_CYCLE_LEFT_RIGHT, RGB_PRO_EFF_CYCLE_UP_DOWN,
    RGB_PRO_EFF_RAINBOW_MOVING_CHEVRON, RGB_PRO_EFF_HUE_WAVE, RGB_PRO_EFF_HUE_PENDULUM,
    /* Rainbow, round a centre */
    RGB_PRO_EFF_CYCLE_OUT_IN, RGB_PRO_EFF_CYCLE_OUT_IN_DUAL,
    RGB_PRO_EFF_CYCLE_PINWHEEL, RGB_PRO_EFF_CYCLE_SPIRAL,
    RGB_PRO_EFF_RAINBOW_PINWHEELS, RGB_PRO_EFF_RAINBOW_BEACON, RGB_PRO_EFF_DUAL_BEACON,
    /* Particles */
    RGB_PRO_EFF_RAINDROPS, RGB_PRO_EFF_JELLYBEAN_RAINDROPS, RGB_PRO_EFF_PIXEL_RAIN,
    RGB_PRO_EFF_DIGITAL_RAIN, RGB_PRO_EFF_PIXEL_FLOW, RGB_PRO_EFF_PIXEL_FRACTAL,
    /* Typing */
    RGB_PRO_EFF_SOLID_REACTIVE_SIMPLE, RGB_PRO_EFF_SOLID_REACTIVE, RGB_PRO_EFF_COMPLEMENT,
    RGB_PRO_EFF_LAYER_COLOR, RGB_PRO_EFF_SOLID_REACTIVE_CROSS, RGB_PRO_EFF_SPLASH,
    RGB_PRO_EFF_TRAIL, RGB_PRO_EFF_TYPING_HEATMAP, RGB_PRO_EFF_HEAT_ZONE,
    RGB_PRO_EFF_WPM_AMBIENT,
};
BUILD_ASSERT(ARRAY_SIZE(effect_cycle_order) == RGB_PRO_EFF_NUM,
             "every effect must appear exactly once in effect_cycle_order");

static enum rgb_pro_effect effect_step(enum rgb_pro_effect cur, int dir) {
    int pos = 0;
    for (int i = 0; i < RGB_PRO_EFF_NUM; i++) {
        if (effect_cycle_order[i] == cur) { pos = i; break; }
    }
    pos = (pos + dir + RGB_PRO_EFF_NUM) % RGB_PRO_EFF_NUM;
    return (enum rgb_pro_effect)effect_cycle_order[pos];
}

/* ---- Gamma ----
 * The eye sees LED brightness on a curve, not linearly: without correction
 * the low settings jump a lot and the top ones barely change. With
 * RGB_PRO_GAMMA the effect layer is mapped through a 2.2 curve, so equal
 * brightness steps look equal. Overlays and Windows Dynamic Lighting colours
 * are left as they are. Any non-zero value stays at least 1. */
#if IS_ENABLED(CONFIG_RGB_PRO_GAMMA)
static const uint8_t gamma22[256] = {
      0,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,
      1,   1,   1,   1,   1,   1,   1,   1,   1,   2,   2,   2,   2,   2,   2,   2,
      3,   3,   3,   3,   3,   4,   4,   4,   4,   5,   5,   5,   5,   6,   6,   6,
      6,   7,   7,   7,   8,   8,   8,   9,   9,   9,  10,  10,  11,  11,  11,  12,
     12,  13,  13,  13,  14,  14,  15,  15,  16,  16,  17,  17,  18,  18,  19,  19,
     20,  20,  21,  22,  22,  23,  23,  24,  25,  25,  26,  26,  27,  28,  28,  29,
     30,  30,  31,  32,  33,  33,  34,  35,  35,  36,  37,  38,  39,  39,  40,  41,
     42,  43,  43,  44,  45,  46,  47,  48,  49,  49,  50,  51,  52,  53,  54,  55,
     56,  57,  58,  59,  60,  61,  62,  63,  64,  65,  66,  67,  68,  69,  70,  71,
     73,  74,  75,  76,  77,  78,  79,  81,  82,  83,  84,  85,  87,  88,  89,  90,
     91,  93,  94,  95,  97,  98,  99, 100, 102, 103, 105, 106, 107, 109, 110, 111,
    113, 114, 116, 117, 119, 120, 121, 123, 124, 126, 127, 129, 130, 132, 133, 135,
    137, 138, 140, 141, 143, 145, 146, 148, 149, 151, 153, 154, 156, 158, 159, 161,
    163, 165, 166, 168, 170, 172, 173, 175, 177, 179, 181, 182, 184, 186, 188, 190,
    192, 194, 196, 197, 199, 201, 203, 205, 207, 209, 211, 213, 215, 217, 219, 221,
    223, 225, 227, 229, 231, 234, 236, 238, 240, 242, 244, 246, 248, 251, 253, 255,
};
static void apply_gamma(void) {
    for (int i = 0; i < NKEYS; i++) {
        pixels[i].r = gamma22[pixels[i].r];
        pixels[i].g = gamma22[pixels[i].g];
        pixels[i].b = gamma22[pixels[i].b];
    }
}
#else
static inline void apply_gamma(void) {}
#endif

/* ---- Transitions ----
 * When the effect or its colour, saturation or brightness changes (keys,
 * random pick, favourite, profile switch), the old frame fades into the new
 * one over RGB_PRO_TRANSITION_MS instead of switching at once. */
#if CONFIG_RGB_PRO_TRANSITION_MS > 0
static struct led_rgb fx_last[NKEYS];   /* last effect frame shown */
static struct led_rgb fx_from[NKEYS];   /* frame we are fading from */
static bool fx_valid;
static int64_t fx_start;
static struct { uint8_t effect; uint16_t hue; uint8_t sat, brt; } fx_key;

static void transition_reset(void) { fx_valid = false; fx_start = 0; }

static void apply_transition(void) {
    bool changed = fx_key.effect != state.effect || fx_key.hue != state.hue ||
                   fx_key.sat != state.sat || fx_key.brt != state.brt;
    fx_key.effect = state.effect;
    fx_key.hue = state.hue;
    fx_key.sat = state.sat;
    fx_key.brt = state.brt;

    if (changed && fx_valid) {
        memcpy(fx_from, fx_last, sizeof(fx_from));
        fx_start = k_uptime_get();
    }
    if (fx_start) {
        int64_t t = k_uptime_get() - fx_start;
        if (t >= CONFIG_RGB_PRO_TRANSITION_MS) {
            fx_start = 0;
        } else {
            int32_t a = (int32_t)(t * 256 / CONFIG_RGB_PRO_TRANSITION_MS);
            for (int i = 0; i < NKEYS; i++) {
                pixels[i].r = fx_from[i].r + ((pixels[i].r - fx_from[i].r) * a >> 8);
                pixels[i].g = fx_from[i].g + ((pixels[i].g - fx_from[i].g) * a >> 8);
                pixels[i].b = fx_from[i].b + ((pixels[i].b - fx_from[i].b) * a >> 8);
            }
        }
    }
    memcpy(fx_last, pixels, sizeof(fx_last));
    fx_valid = true;
}
#else
static inline void transition_reset(void) {}
static inline void apply_transition(void) {}
#endif

/* ---- Tick ---- */
static void rgb_pro_tick(struct k_work *work);
static K_WORK_DELAYABLE_DEFINE(rgb_pro_work, rgb_pro_tick);
static void stop_anim(void);

/* Idle fade: when the keyboard goes idle the lights dim to black over
 * RGB_PRO_IDLE_FADE_MS instead of cutting off; a key press during the fade
 * brings them straight back (the activity listener clears fade_start). */
#if IS_ENABLED(CONFIG_RGB_PRO_AUTO_OFF_IDLE) && CONFIG_RGB_PRO_IDLE_FADE_MS > 0
static int64_t fade_start;

/* Returns false once the fade has finished and the strip was turned off. */
static bool apply_idle_fade(void) {
    if (!fade_start) return true;
    int64_t t = k_uptime_get() - fade_start;
    if (t >= CONFIG_RGB_PRO_IDLE_FADE_MS) {
        fade_start = 0;
        stop_anim();
        return false;
    }
    uint8_t f = (uint8_t)((CONFIG_RGB_PRO_IDLE_FADE_MS - t) * 255 / CONFIG_RGB_PRO_IDLE_FADE_MS);
    for (int i = 0; i < NKEYS; i++) pixels[i] = rgbp_scale(pixels[i], f);
    return true;
}
#define RGBP_IDLE_FADE 1
#else
static inline bool apply_idle_fade(void) { return true; }
#define RGBP_IDLE_FADE 0
#endif

/* Wake ripple: coming back from idle (or the PC behind the dongle waking),
 * the lights open as a circle from the key that was pressed, or from the
 * centre if no key started it, instead of appearing all at once. */
#if CONFIG_RGB_PRO_WAKE_RIPPLE_MS > 0
#define RIPPLE_FP   16                 /* distances in 1/16 key */
#define RIPPLE_EDGE (2 * RIPPLE_FP)    /* soft edge, 2 keys wide */
static int64_t ripple_start;
static int ripple_led = -1;            /* -1 = centre */
static int last_press_led = -1;
static int64_t last_press_ms;

static uint32_t isqrt32(uint32_t v) {
    uint32_t r = 0, bit = 1u << 30;
    while (bit > v) bit >>= 2;
    while (bit) {
        if (v >= r + bit) { v -= r + bit; r = (r >> 1) + bit; } else { r >>= 1; }
        bit >>= 2;
    }
    return r;
}

static void ripple_begin(void) {
    int64_t now = k_uptime_get();
    ripple_start = now;
    /* The key that woke the board, if its event got here first. */
    ripple_led = (last_press_led >= 0 && now - last_press_ms < 300) ? last_press_led : -1;
}

/* Called for every press: the activity event can arrive before the key. */
static void ripple_note_press(uint8_t led) {
    int64_t now = k_uptime_get();
    last_press_led = led;
    last_press_ms = now;
    if (ripple_start && ripple_led < 0 && now - ripple_start < 100) ripple_led = led;
}

static void apply_wake_ripple(void) {
    if (!ripple_start) return;
    int64_t t = k_uptime_get() - ripple_start;
    /* Radius grows from 0 to the far corner plus the soft edge. */
    const int32_t span = (int32_t)isqrt32((uint32_t)(RGB_PRO_COLS * RGB_PRO_COLS +
                                                     RGB_PRO_ROWS * RGB_PRO_ROWS)) * RIPPLE_FP +
                         RIPPLE_EDGE;
    if (t >= CONFIG_RGB_PRO_WAKE_RIPPLE_MS) { ripple_start = 0; return; }
    int32_t r = (int32_t)(t * span / CONFIG_RGB_PRO_WAKE_RIPPLE_MS);

    int32_t sc = ripple_led >= 0 ? led_col[ripple_led] * RIPPLE_FP : (RGB_PRO_COLS - 1) * RIPPLE_FP / 2;
    int32_t sr = ripple_led >= 0 ? led_row[ripple_led] * RIPPLE_FP : (RGB_PRO_ROWS - 1) * RIPPLE_FP / 2;
    for (int i = 0; i < NKEYS; i++) {
        int32_t dc = led_col[i] * RIPPLE_FP - sc;
        int32_t dr = led_row[i] * RIPPLE_FP - sr;
        int32_t d = (int32_t)isqrt32((uint32_t)(dc * dc + dr * dr));
        int32_t in = r - d; /* how far inside the front */
        if (in <= 0) {
            pixels[i] = (struct led_rgb){0, 0, 0};
        } else if (in < RIPPLE_EDGE) {
            pixels[i] = rgbp_scale(pixels[i], (uint8_t)(in * 255 / RIPPLE_EDGE));
        }
    }
}
#else
static inline void ripple_begin(void) {}
static inline void ripple_note_press(uint8_t led) { ARG_UNUSED(led); }
static inline void apply_wake_ripple(void) {}
#endif

/* PC behind the dongle asleep: lights off until it wakes. */
#if defined(CONFIG_RGB_PRO_LAMP_ARRAY_REMOTE) && IS_ENABLED(CONFIG_RGB_PRO_HOST_SLEEP_OFF)
static void ext_power_set(bool on);

/* Returns true while the lights must stay off. The strip is cleared and its
 * power cut (WS2812s draw current even when black), as the idle auto-off
 * does; the tick keeps polling slowly to notice the PC waking. */
static bool host_sleep_off(void) {
    static bool was_asleep;
    bool asleep = rgbp_lamp_remote_host_asleep();
    if (asleep) {
        if (!was_asleep) {
            memset(pixels, 0, sizeof(pixels));
            led_strip_update_rgb(led_strip, pixels, STRIP_NUM);
            ext_power_set(false);
        }
        was_asleep = true;
        return true;
    }
    if (was_asleep) {
        was_asleep = false;
        ext_power_set(true);
        ripple_begin();
    }
    return false;
}
#else
static inline bool host_sleep_off(void) { return false; }
#endif

static void rgb_pro_tick(struct k_work *work) {
    if (!state.on) return;
    if (host_sleep_off()) {
        /* Check a few times a second; nothing to draw meanwhile. */
        k_work_reschedule(&rgb_pro_work, K_MSEC(250));
        return;
    }
#if defined(CONFIG_RGB_PRO_LAMP_RENDER)
    /* Windows Dynamic Lighting owns the lamps while it is in host mode. */
    if (rgbp_lamp_array_render()) {
        transition_reset(); /* coming back: no fade from a stale frame */
    } else
#endif
    {
        render_current();
        apply_gamma();
        apply_transition();
    }
    decay_reactive();
    rgbp_render_overlays();
#if IS_ENABLED(CONFIG_RGB_PRO_FAVORITE)
    fav_render_flash();
#endif
    apply_wake_ripple();
    if (!apply_idle_fade()) return;
    led_strip_update_rgb(led_strip, pixels, STRIP_NUM);
    state.phase += (int16_t)(state.speed * state.dir);
    k_work_reschedule(&rgb_pro_work, K_MSEC(CONFIG_RGB_PRO_TICK_MS));
}

static void clear_strip(void) {
    memset(pixels, 0, sizeof(pixels));
    led_strip_update_rgb(led_strip, pixels, STRIP_NUM);
}

/* ---- Ext-power (optional) ---- */
#if DT_NODE_EXISTS(DT_NODELABEL(rgb_pro_pwr))
static const struct device *led_pwr = DEVICE_DT_GET(DT_NODELABEL(rgb_pro_pwr));
/* Zephyr regulators are reference-counted: every regulator_enable() needs
 * its own regulator_disable(). start_anim() runs on every command and every
 * wake, so calling enable each time piled up references and the single
 * disable at idle never reached zero: the strip stayed powered. Hold exactly
 * one reference instead, and adopt the one regulator-boot-on already took at
 * init, so a disable really turns the strip off. */
static void ext_power_set(bool on) {
    static bool init, held;
    if (!led_pwr || !device_is_ready(led_pwr)) return;
    if (!init) {
        init = true;
        held = regulator_is_enabled(led_pwr); /* boot-on reference */
    }
    if (on == held) return;
    int rc = on ? regulator_enable(led_pwr) : regulator_disable(led_pwr);
    if (rc == 0) {
        held = on;
    } else {
        LOG_WRN("LED power %s failed: %d", on ? "on" : "off", rc);
    }
}
#else
static void ext_power_set(bool on) { ARG_UNUSED(on); }
#endif

static bool anim_running;
static void start_anim(void) { anim_running = true; ext_power_set(true); k_work_reschedule(&rgb_pro_work, K_NO_WAIT); }
static void stop_anim(void) { transition_reset(); anim_running = false; k_work_cancel_delayable(&rgb_pro_work); clear_strip(); ext_power_set(false); }

/* ---- Behavior command ---- */
/* Defined further down, next to the wake handling. */
static void randomize_effect(void);

int rgb_pro_command(uint8_t cmd, uint8_t param) {
    switch (cmd) {
    /* Sync from the dongle: store and return. Falling through to the
     * start/stop below would relight an idle keyboard on every resend. */
    case RGB_PRO_CMD_SYNC_LAYER:  rgbp_sync_layer(param);  return 0;
    case RGB_PRO_CMD_SYNC_STATUS: rgbp_sync_status(param); return 0;

    case RGB_PRO_CMD_TOGGLE:   state.on = !state.on; break;
    case RGB_PRO_CMD_ON:       state.on = true; break;
    case RGB_PRO_CMD_OFF:      state.on = false; break;
    case RGB_PRO_CMD_EFF_NEXT: state.effect = effect_step(state.effect, 1); break;
    case RGB_PRO_CMD_EFF_PREV: state.effect = effect_step(state.effect, -1); break;
    case RGB_PRO_CMD_HUE_UP:   state.hue = (state.hue + CONFIG_RGB_PRO_HUE_STEP) % 360; break;
    case RGB_PRO_CMD_HUE_DN:   state.hue = (state.hue + 360 - CONFIG_RGB_PRO_HUE_STEP) % 360; break;
    case RGB_PRO_CMD_BRT_UP:   state.brt = MIN(100, state.brt + CONFIG_RGB_PRO_BRT_STEP); break;
    case RGB_PRO_CMD_BRT_DN:   state.brt = state.brt > CONFIG_RGB_PRO_BRT_STEP ? state.brt - CONFIG_RGB_PRO_BRT_STEP : 0; break;
    case RGB_PRO_CMD_SPD_UP:   if (state.speed < 10) state.speed++; break;
    case RGB_PRO_CMD_SPD_DN:   if (state.speed > 1)  state.speed--; break;
    case RGB_PRO_CMD_RANDOM:   randomize_effect(); break;
    case RGB_PRO_CMD_DIR_TOG:  state.dir = -state.dir; break;
    case RGB_PRO_CMD_DIR_FWD:  state.dir = 1; break;
    case RGB_PRO_CMD_DIR_REV:  state.dir = -1; break;
#if IS_ENABLED(CONFIG_RGB_PRO_FAVORITE)
    case RGB_PRO_CMD_FAV_SAVE:  fav_save(); break;
    case RGB_PRO_CMD_FAV_CLEAR: fav_clear(); break;
#endif
    default: return -ENOTSUP;
    }
    state.on ? start_anim() : stop_anim();
    return 0;
}

/* ---- Key listener ---- */
static int rgb_pro_key_listener(const zmk_event_t *eh) {
    const struct zmk_position_state_changed *ev = as_zmk_position_state_changed(eh);
    if (!ev || !ev->state) return ZMK_EV_EVENT_BUBBLE;

    /* Positions arrive in whole-keyboard numbering; shift them into this
     * half's local range before indexing the LED tables. */
    int pos = (int)ev->position - CONFIG_RGB_PRO_POSITION_OFFSET;
    if (pos < 0 || pos >= NKEYS) return ZMK_EV_EVENT_BUBBLE;

    uint8_t led = key_to_led[pos];
    if (led < NKEYS) {
        reactive[led] = 255;
        rgbp_reactive_note_press(led);
        ripple_note_press(led);
    }
    return ZMK_EV_EVENT_BUBBLE;
}
ZMK_LISTENER(rgb_pro_keys, rgb_pro_key_listener);
ZMK_SUBSCRIPTION(rgb_pro_keys, zmk_position_state_changed);

/* ---- Idle listener ---- */
/* Effects that paint from state.hue as a single base colour. The rainbow
 * family generates its own palette and ignores the base hue, so randomising
 * the colour there would have no visible effect. */
static bool effect_uses_base_hue(enum rgb_pro_effect e) {
    switch (e) {
    case RGB_PRO_EFF_SOLID:
    case RGB_PRO_EFF_BREATHING:
    case RGB_PRO_EFF_BAND_SAT:
    case RGB_PRO_EFF_BAND_VAL:
    case RGB_PRO_EFF_BAND_PINWHEEL_SAT:
    case RGB_PRO_EFF_BAND_PINWHEEL_VAL:
    case RGB_PRO_EFF_BAND_SPIRAL_SAT:
    case RGB_PRO_EFF_BAND_SPIRAL_VAL:
    case RGB_PRO_EFF_DUAL_BEACON:
    case RGB_PRO_EFF_RAINDROPS:
    case RGB_PRO_EFF_HUE_BREATHING:
    case RGB_PRO_EFF_PIXEL_FRACTAL:
    case RGB_PRO_EFF_SOLID_REACTIVE_SIMPLE:
    case RGB_PRO_EFF_SOLID_REACTIVE:
    case RGB_PRO_EFF_SOLID_REACTIVE_CROSS:
    case RGB_PRO_EFF_SPLASH:
    case RGB_PRO_EFF_LAYER_COLOR:
    case RGB_PRO_EFF_COMPLEMENT:
    case RGB_PRO_EFF_STARLIGHT:
    case RGB_PRO_EFF_TRAIL:
        return true;
    default:
        return false;
    }
}

static void randomize_effect(void) {
    /* Zephyr's RNG is entropy-backed, so this varies at boot too. A PRNG
     * seeded from a constant would pick the same effect every power-on. */
    uint32_t r = sys_rand32_get();

    state.effect = r % RGB_PRO_EFF_NUM;
    if (effect_uses_base_hue(state.effect)) {
        state.hue = (r >> 8) % 360;
    }
    state.phase = 0;
}

static int rgb_pro_activity_listener(const zmk_event_t *eh) {
    const struct zmk_activity_state_changed *ev = as_zmk_activity_state_changed(eh);
    if (!ev) return ZMK_EV_EVENT_BUBBLE;

    static bool was_active = true;
    bool now_active = (ev->state == ZMK_ACTIVITY_ACTIVE);

    if (now_active && !was_active) {
        /* Only when the lights were actually off (not mid-fade). */
        if (!anim_running && state.on) ripple_begin();
        /* A saved favourite takes the place of the random pick. */
        if (!fav_apply()) {
#if IS_ENABLED(CONFIG_RGB_PRO_RANDOM_ON_WAKE)
            randomize_effect();
#endif
        }
    }
    was_active = now_active;

#if IS_ENABLED(CONFIG_RGB_PRO_AUTO_OFF_IDLE)
#if RGBP_IDLE_FADE
    if (now_active) {
        fade_start = 0;
        if (state.on) start_anim();
    } else if (ev->state == ZMK_ACTIVITY_IDLE && state.on) {
        /* Fade out from the tick; it turns the strip off at the end. */
        if (!fade_start) fade_start = k_uptime_get();
    } else {
        fade_start = 0; /* going to sleep: off now */
        stop_anim();
    }
#else
    (now_active && state.on) ? start_anim() : stop_anim();
#endif
#else
    if (now_active && state.on) start_anim();
#endif
    return ZMK_EV_EVENT_BUBBLE;
}
ZMK_LISTENER(rgb_pro_activity, rgb_pro_activity_listener);
ZMK_SUBSCRIPTION(rgb_pro_activity, zmk_activity_state_changed);

/* ---- Init ---- */
static int rgb_pro_init(void) {
    if (!device_is_ready(led_strip)) { LOG_ERR("LED strip not ready"); return -ENODEV; }
    build_led_geometry();
#if IS_ENABLED(CONFIG_RGB_PRO_RANDOM_ON_WAKE)
    /* Also covers waking from deep sleep: ZMK's sleep resets the SoC, so
     * the firmware comes back through init. */
    randomize_effect();
#endif
    if (state.on) start_anim();
    return 0;
}
SYS_INIT(rgb_pro_init, APPLICATION, CONFIG_APPLICATION_INIT_PRIORITY);
