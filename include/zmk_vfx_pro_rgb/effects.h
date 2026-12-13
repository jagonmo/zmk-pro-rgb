#pragma once

#include <zephyr/kernel.h>
#include <zephyr/drivers/led_strip.h>

/* True on a unibody board and on the central half of a split. Peripherals
 * cannot reach host state (HID indicators, BLE profiles), so overlays that
 * depend on it are compiled out there. */
/* Use defined() rather than IS_ENABLED(): Kconfig emits `#define CONFIG_X 1`
 * for enabled symbols and nothing at all for disabled ones, so defined() is
 * unambiguous in #if context. IS_ENABLED() expands to true/false, which the
 * preprocessor can read as 0 in #if, silently making this always-central. */
#if !defined(CONFIG_ZMK_SPLIT) || defined(CONFIG_ZMK_SPLIT_ROLE_CENTRAL)
#define RGB_PRO_IS_CENTRAL 1
#else
#define RGB_PRO_IS_CENTRAL 0
#endif

/* Host indicators (caps lock...) are available directly on the central, and on
 * a peripheral when the dongle forwards them (SPLIT_PERIPHERAL_HID_INDICATORS
 * on both sides). */
#if RGB_PRO_IS_CENTRAL || defined(CONFIG_ZMK_SPLIT_PERIPHERAL_HID_INDICATORS)
#define RGB_PRO_HAS_HOST_INDICATORS 1
#else
#define RGB_PRO_HAS_HOST_INDICATORS 0
#endif

/* Active layer and BLE/output state, for the status and battery overlays. Read
 * directly on the central; on a peripheral behind a dongle they are received
 * from the dongle (RGB_PRO_CMD_SYNC_*). */
#if RGB_PRO_IS_CENTRAL || defined(CONFIG_RGB_PRO_DONGLE_PERIPHERAL)
#define RGB_PRO_HAS_LAYER_STATE 1
#else
#define RGB_PRO_HAS_LAYER_STATE 0
#endif

void rgbp_sync_layer(uint8_t layer);
void rgbp_sync_status(uint8_t packed);

/* Matrix geometry from Kconfig (set by the user's .conf). */
#define RGB_PRO_COLS CONFIG_RGB_PRO_MATRIX_COLS
#define RGB_PRO_ROWS CONFIG_RGB_PRO_MATRIX_ROWS
#define RGB_PRO_KEYS CONFIG_RGB_PRO_NUM_KEYS

/* Farthest an LED can be from board center, in dist_center() units.
 * Used to normalize radial effects (spiral/out-in) against the real
 * board size instead of a fixed constant, so a 6x14 board and a 4x12
 * board sweep at comparable perceived speed. */
#define RGB_PRO_MAX_DIST ((RGB_PRO_COLS - 1) + 2 * (RGB_PRO_ROWS - 1))

/* Shared "speed" reference: all temporal (phase-based) effects target
 * roughly this many degrees of rotation per tick at state.speed==1, then
 * divide by their own spatial repeat count (arms/bands/mirrors) so the
 * angular speed of a single arm looks the same across effects, instead
 * of the whole-cycle time matching while multi-armed effects appear to
 * spin faster. See src/effects_base.c / effects_animated.c for use. */
#define RGB_PRO_SPEED_REF 6

/* ---- Central effect enum ----
 * Order defines the cycle order for RGBP_EFF/RGBP_EFR. */
enum rgb_pro_effect {
    /* In the order RGBP_EFF / RGBP_EFR step through them, grouped by style so
     * the next effect is a variation of the one before. Favourites store
     * these ids: reordering them needs a FAV_VERSION bump in rgb_pro.c so
     * old favourites are dropped instead of pointing at the wrong effect. */

    /* Calm: one colour, slow */
    RGB_PRO_EFF_SOLID = 0,
    RGB_PRO_EFF_BREATHING,
    RGB_PRO_EFF_HUE_BREATHING,
    RGB_PRO_EFF_STARLIGHT,
    RGB_PRO_EFF_FLAG,

    /* Gradients from the base hue */
    RGB_PRO_EFF_BAND_SAT,
    RGB_PRO_EFF_BAND_VAL,
    RGB_PRO_EFF_BAND_PINWHEEL_SAT,
    RGB_PRO_EFF_BAND_PINWHEEL_VAL,
    RGB_PRO_EFF_BAND_SPIRAL_SAT,
    RGB_PRO_EFF_BAND_SPIRAL_VAL,

    /* Rainbow, sweeping across */
    RGB_PRO_EFF_CYCLE_ALL,
    RGB_PRO_EFF_CYCLE_LEFT_RIGHT,
    RGB_PRO_EFF_CYCLE_UP_DOWN,
    RGB_PRO_EFF_RAINBOW_MOVING_CHEVRON,
    RGB_PRO_EFF_HUE_WAVE,
    RGB_PRO_EFF_HUE_PENDULUM,

    /* Rainbow, round a centre */
    RGB_PRO_EFF_CYCLE_OUT_IN,
    RGB_PRO_EFF_CYCLE_OUT_IN_DUAL,
    RGB_PRO_EFF_CYCLE_PINWHEEL,
    RGB_PRO_EFF_CYCLE_SPIRAL,
    RGB_PRO_EFF_RAINBOW_PINWHEELS,
    RGB_PRO_EFF_RAINBOW_BEACON,
    RGB_PRO_EFF_DUAL_BEACON,

    /* Particles */
    RGB_PRO_EFF_RAINDROPS,
    RGB_PRO_EFF_JELLYBEAN_RAINDROPS,
    RGB_PRO_EFF_PIXEL_RAIN,
    RGB_PRO_EFF_DIGITAL_RAIN,
    RGB_PRO_EFF_PIXEL_FLOW,
    RGB_PRO_EFF_PIXEL_FRACTAL,

    /* Typing */
    RGB_PRO_EFF_SOLID_REACTIVE_SIMPLE,
    RGB_PRO_EFF_SOLID_REACTIVE,
    RGB_PRO_EFF_COMPLEMENT,
    RGB_PRO_EFF_LAYER_COLOR,
    RGB_PRO_EFF_SOLID_REACTIVE_CROSS,
    RGB_PRO_EFF_SPLASH,
    RGB_PRO_EFF_TRAIL,
    RGB_PRO_EFF_TYPING_HEATMAP,
    RGB_PRO_EFF_HEAT_ZONE,
    RGB_PRO_EFF_WPM_AMBIENT,

    RGB_PRO_EFF_NUM,
};

/* ---- Shared global state (defined in rgb_pro.c) ---- */
struct rgb_pro_state {
    bool on;
    enum rgb_pro_effect effect;
    uint16_t hue;   /* 0-359 */
    uint8_t sat;    /* 0-100 */
    uint8_t brt;    /* 0-100 */
    uint8_t speed;  /* 1-10 */
    int8_t  dir;    /* +1 forward, -1 reversed */
    uint16_t phase; /* animation counter */
};

extern struct rgb_pro_state state;
extern struct led_rgb pixels[];
extern uint8_t reactive[];

/* LED mapping tables:
 *   key_to_led[], key_col[], key_row[] — defined by the user's rgb_pro_led_map.h,
 *     indexed by key position (same order as the keymap).
 *   led_col[], led_row[] — built at init by the module, indexed by physical LED
 *     number in the chain. Effects use these, not the key_* tables. */
extern const uint8_t key_to_led[];
extern const uint8_t key_col[];
extern const uint8_t key_row[];
extern uint8_t led_col[];
extern uint8_t led_row[];

/* ---- Shared helpers (defined in rgb_pro.c) ---- */
struct led_rgb rgbp_hsb(uint16_t h, uint8_t s, uint8_t b);
struct led_rgb rgbp_scale(struct led_rgb c, uint8_t factor);

/* 8-bit sine: theta 0-255 maps to one full cycle, output centered at 128
 * with range 0-255. Use in place of a linear triangle ramp for any
 * breathing/oscillating value so it eases in and out like a natural
 * motion instead of moving at constant speed. */
uint8_t rgbp_sin8(uint8_t theta);

/* ---- PRNG (defined in effects_animated.c) ---- */
uint8_t rgbp_rand8(void);

/* ---- Effect renderers ---- */
void rgbp_render_base(enum rgb_pro_effect eff);
void rgbp_render_animated(enum rgb_pro_effect eff);
void rgbp_render_reactive(enum rgb_pro_effect eff);
void rgbp_render_extra(enum rgb_pro_effect eff);

/* Draw status overlays on top of the current effect (overlays.c). */
void rgbp_render_overlays(void);

#if defined(CONFIG_RGB_PRO_LAMP_RENDER)
/* Windows Dynamic Lighting (lamp_array.c over USB, or lamp_remote.c via a dongle). Returns true and fills pixels[]
 * with the last frame Windows sent when it has taken control of the lamps;
 * returns false in autonomous mode, in which case the caller renders the
 * normal effect. */
bool rgbp_lamp_array_render(void);
#endif

#if defined(CONFIG_RGB_PRO_LAMP_ARRAY_REMOTE)
/* Whether the chosen output is the receiver dongle: Bluetooth selected and
 * the active profile is the dongle's address (learned from its first
 * lamp-service write and kept in flash). Used by the status overlay. */
enum { RGBP_DONGLE_NO, RGBP_DONGLE_CONNECTED, RGBP_DONGLE_DISCONNECTED };
int rgbp_lamp_remote_dongle_state(void);

/* True while the PC behind the dongle is asleep (USB suspended) and the
 * dongle's profile is the chosen output: the lights go off. */
bool rgbp_lamp_remote_host_asleep(void);
#endif

/* Record a key press for spatial reactive effects. */
void rgbp_reactive_note_press(uint8_t led);
