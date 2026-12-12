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

#include <zmk/event_manager.h>
#include <zmk/events/position_state_changed.h>
#include <zmk/events/activity_state_changed.h>
#include <zmk/keymap.h>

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

/* ---- Favourite pattern ----
 * One saved snapshot of the look (effect, colour, brightness, speed,
 * direction) kept in flash through Zephyr settings. When present it is
 * restored at boot and on every idle wake, taking the place of the random
 * pick. Saving or clearing flashes the whole board green or red once so
 * there is visible confirmation. */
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
static struct rgb_pro_fav fav;
static bool fav_valid;

static bool fav_apply(void) {
    if (!fav_valid) return false;
    state.effect = (enum rgb_pro_effect)fav.effect;
    state.hue    = fav.hue;
    state.sat    = fav.sat;
    state.brt    = fav.brt;
    state.speed  = fav.speed;
    state.dir    = fav.dir;
    state.phase  = 0;
    return true;
}

static bool fav_check(const struct rgb_pro_fav *f) {
    return f->version == FAV_VERSION && f->effect < RGB_PRO_EFF_NUM &&
           f->hue < 360 && f->sat <= 100 && f->brt <= 100 &&
           f->speed >= 1 && f->speed <= 10 && (f->dir == 1 || f->dir == -1);
}

/* Flash writes can block, so they run from a work item instead of the
 * key event path. */
static bool fav_pending_delete;
static void fav_save_work_handler(struct k_work *work) {
    ARG_UNUSED(work);
    int rc = fav_pending_delete ? settings_delete("rgb_pro/fav")
                                : settings_save_one("rgb_pro/fav", &fav, sizeof(fav));
    if (rc) LOG_ERR("favourite %s failed: %d", fav_pending_delete ? "clear" : "save", rc);
}
static K_WORK_DEFINE(fav_save_work, fav_save_work_handler);

static int fav_settings_set(const char *name, size_t len, settings_read_cb read_cb, void *cb_arg) {
    const char *next;
    if (settings_name_steq(name, "fav", &next) && !next) {
        struct rgb_pro_fav f;
        if (len != sizeof(f)) return -EINVAL;
        int rc = read_cb(cb_arg, &f, sizeof(f));
        if (rc < 0) return rc;
        if (fav_check(&f)) {
            fav = f;
            fav_valid = true;
        }
        return 0;
    }
    return -ENOENT;
}

/* Runs at the end of settings_load() in ZMK's main(), after our SYS_INIT
 * has already rolled a random effect, so the favourite wins at boot. */
static int fav_settings_commit(void) {
    fav_apply();
    return 0;
}

SETTINGS_STATIC_HANDLER_DEFINE(rgb_pro, "rgb_pro", NULL, fav_settings_set, fav_settings_commit,
                               NULL);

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
    fav = (struct rgb_pro_fav){
        .version = FAV_VERSION,
        .effect  = (uint8_t)state.effect,
        .hue     = state.hue,
        .sat     = state.sat,
        .brt     = state.brt,
        .speed   = state.speed,
        .dir     = state.dir,
    };
    fav_valid = true;
    fav_pending_delete = false;
    k_work_submit(&fav_save_work);
    fav_flash(120); /* green */
}

static void fav_clear(void) {
    fav_valid = false;
    fav_pending_delete = true;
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
    if      (e >= RGB_PRO_EFF_FLAG)            rgbp_render_extra(e);
    else if (e >= RGB_PRO_EFF_TYPING_HEATMAP)  rgbp_render_reactive(e);
    else if (e >= RGB_PRO_EFF_RAINDROPS)       rgbp_render_animated(e);
    else                                       rgbp_render_base(e);
}

/* ---- Tick ---- */
static void rgb_pro_tick(struct k_work *work);
static K_WORK_DELAYABLE_DEFINE(rgb_pro_work, rgb_pro_tick);

static void rgb_pro_tick(struct k_work *work) {
    if (!state.on) return;
#if defined(CONFIG_RGB_PRO_LAMP_RENDER)
    /* Windows Dynamic Lighting owns the lamps while it is in host mode. */
    if (!rgbp_lamp_array_render())
#endif
        render_current();
    decay_reactive();
    rgbp_render_overlays();
#if IS_ENABLED(CONFIG_RGB_PRO_FAVORITE)
    fav_render_flash();
#endif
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
static void ext_power_set(bool on) {
    if (!led_pwr || !device_is_ready(led_pwr)) return;
    on ? regulator_enable(led_pwr) : regulator_disable(led_pwr);
}
#else
static void ext_power_set(bool on) { ARG_UNUSED(on); }
#endif

static void start_anim(void) { ext_power_set(true); k_work_reschedule(&rgb_pro_work, K_NO_WAIT); }
static void stop_anim(void) { k_work_cancel_delayable(&rgb_pro_work); clear_strip(); ext_power_set(false); }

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
    case RGB_PRO_CMD_EFF_NEXT: state.effect = (state.effect + 1) % RGB_PRO_EFF_NUM; break;
    case RGB_PRO_CMD_EFF_PREV: state.effect = (state.effect + RGB_PRO_EFF_NUM - 1) % RGB_PRO_EFF_NUM; break;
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
    if (led < NKEYS) { reactive[led] = 255; rgbp_reactive_note_press(led); }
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
        /* A saved favourite takes the place of the random pick. */
        if (!fav_apply()) {
#if IS_ENABLED(CONFIG_RGB_PRO_RANDOM_ON_WAKE)
            randomize_effect();
#endif
        }
    }
    was_active = now_active;

#if IS_ENABLED(CONFIG_RGB_PRO_AUTO_OFF_IDLE)
    (now_active && state.on) ? start_anim() : stop_anim();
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
