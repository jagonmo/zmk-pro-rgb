/*
 * Tanda 2 - Animated (RNG / stateful) effects, ported from QMK RGB Matrix.
 *
 * These need either a PRNG (raindrops) or a per-frame moving function
 * (hue wave/pendulum, pixel flow). State that must persist across frames
 * lives in file-static buffers.
 */

#include <zmk_vfx_pro_rgb/effects.h>

#define NKEYS RGB_PRO_KEYS

/* ---- xorshift8 PRNG (shared via effects.h) ---- */
static uint8_t rng_state = 0xA3;
uint8_t rgbp_rand8(void) {
    uint8_t x = rng_state;
    x ^= x << 1;
    x ^= x >> 1;
    x ^= x << 2;
    rng_state = x ? x : 0x5B; /* avoid lockup at 0 */
    return rng_state;
}

/* Per-LED hue buffer for raindrop-style effects (persists across frames). */
static uint8_t drop_hue[NKEYS];
static uint8_t drop_val[NKEYS];
static bool drops_init;

static void ensure_drops(void) {
    if (drops_init) {
        return;
    }
    for (int i = 0; i < NKEYS; i++) {
        drop_hue[i] = rgbp_rand8();
        drop_val[i] = 0;
    }
    drops_init = true;
}

/* Raindrops: occasionally light a random key at the base hue, then all fade. */
static void e_raindrops(bool jellybean) {
    ensure_drops();

    /* every few frames, seed a new drop */
    if ((state.phase & 0x03) == 0) {
        uint8_t k = rgbp_rand8() % NKEYS;
        drop_val[k] = 255;
        drop_hue[k] = jellybean ? rgbp_rand8()          /* random hue */
                                : (state.hue * 255 / 360); /* base hue */
    }

    for (int i = 0; i < NKEYS; i++) {
        if (drop_val[i] > 6) {
            drop_val[i] -= 6;
        } else {
            drop_val[i] = 0;
        }
        uint16_t h = drop_hue[i] * 360 / 255;
        uint8_t v = (uint32_t)state.brt * drop_val[i] / 255;
        pixels[i] = rgbp_hsb(h, state.sat, v);
    }
}

/* Hue breathing: whole board one hue, value breathes. */
static void e_hue_breathing(void) {
    /* Same sine-shaped ease as e_breathing() in effects_base.c — see the
     * comment there for why this reads as more organic than a triangle. */
    uint8_t s = rgbp_sin8((uint8_t)(state.phase & 0xFF));
    uint8_t v = (uint32_t)state.brt * s / 255;
    struct led_rgb c = rgbp_hsb(state.hue, state.sat, v);
    for (int i = 0; i < NKEYS; i++) {
        pixels[i] = c;
    }
}

/* Hue pendulum: hue swings back and forth over a range across columns.
 * Sine-shaped swing instead of a linear triangle: a real pendulum
 * accelerates through center and slows at the extremes, so this reads
 * as a natural swing rather than a metronome tick. */
static void e_hue_pendulum(void) {
    int swing = rgbp_sin8((uint8_t)(state.phase & 0xFF));
    for (int i = 0; i < NKEYS; i++) {
        uint16_t h = (state.hue + led_col[i] * 8 + swing) % 360;
        pixels[i] = rgbp_hsb(h, state.sat, state.brt);
    }
}

/* Hue wave: a sine-ish hue wave travelling across columns. The wave
 * repeats every 360/20 = 18 columns of hue -> on most boards that means
 * multiple repeats across the width, so scale the temporal term down by
 * that repeat count, same logic as the radial "arms" effects. */
static void e_hue_wave(void) {
    const int repeats = 1 + (RGB_PRO_COLS * 20) / 360;
    const int k = RGB_PRO_SPEED_REF > repeats ? RGB_PRO_SPEED_REF / repeats : 1;
    for (int i = 0; i < NKEYS; i++) {
        uint16_t h = (state.hue + (led_col[i] * 20) + state.phase * k) % 360;
        pixels[i] = rgbp_hsb(h, state.sat, state.brt);
    }
}

/* Pixel fractal: mirrored moving bands from center columns outward.
 * Mirrored left/right = 2 repeats. */
static void e_pixel_fractal(void) {
    const int k = RGB_PRO_SPEED_REF / 2 > 0 ? RGB_PRO_SPEED_REF / 2 : 1;
    for (int i = 0; i < NKEYS; i++) {
        int dc = led_col[i] * 2 - (RGB_PRO_COLS - 1);
        if (dc < 0) dc = -dc;
        uint8_t band = (dc * 16 + state.phase * k) & 0xFF;
        uint8_t v = (uint32_t)state.brt * band / 255;
        pixels[i] = rgbp_hsb(state.hue, state.sat, v);
    }
}

/* Pixel flow: each LED wanders in brightness pseudo-randomly but smoothly.
 * Not a rotation/sweep -- there's no "arm count" to normalize against, so
 * this keeps its own hand-tuned rate rather than RGB_PRO_SPEED_REF. */
static void e_pixel_flow(void) {
    for (int i = 0; i < NKEYS; i++) {
        uint8_t n = (i * 37 + state.phase * 5) & 0xFF;
        uint8_t tri = (n & 0x80) ? (255 - n) : n;
        uint16_t h = (state.hue + i * 4) % 360;
        uint8_t v = (uint32_t)state.brt * tri / 255;
        pixels[i] = rgbp_hsb(h, state.sat, v);
    }
}

/* Pixel rain: random keys flash on at random hue, then fade (like raindrops
 * but denser and full random hue). */
static void e_pixel_rain(void) {
    ensure_drops();
    if ((state.phase & 0x01) == 0) {
        uint8_t k = rgbp_rand8() % NKEYS;
        drop_val[k] = 255;
        drop_hue[k] = rgbp_rand8();
    }
    for (int i = 0; i < NKEYS; i++) {
        if (drop_val[i] > 10) {
            drop_val[i] -= 10;
        } else {
            drop_val[i] = 0;
        }
        uint16_t h = drop_hue[i] * 360 / 255;
        uint8_t v = (uint32_t)state.brt * drop_val[i] / 255;
        pixels[i] = rgbp_hsb(h, state.sat, v);
    }
}

/* ---- Dispatch ---- */
/* Starlight: a dim base-hue field with stars that fade in and out on random
 * keys, each a little off the base hue. Speed sets how many stars appear and
 * how fast they twinkle. */
static uint8_t star_lvl[NKEYS];
static int8_t star_dir[NKEYS];   /* +1 rising, -1 falling, 0 idle */
static int8_t star_hue[NKEYS];   /* offset from the base hue, degrees */

static void e_starlight(void) {
    const uint8_t rise = 10 + state.speed * 3;  /* 0->255 in ~0.3-0.8 s */
    const uint8_t fall = 4 + state.speed;       /* ~0.6-1.8 s back down */

    /* About 1.5 + speed/2 new stars a second at 30 fps. */
    if (rgbp_rand8() < 12 + state.speed * 6) {
        uint8_t k = rgbp_rand8() % NKEYS;
        if (star_dir[k] == 0) {
            star_dir[k] = 1;
            star_hue[k] = (int8_t)((int)(rgbp_rand8() % 61) - 30);
        }
    }

    const uint8_t v_min = state.brt / 8;
    for (int i = 0; i < NKEYS; i++) {
        if (star_dir[i] > 0) {
            star_lvl[i] = star_lvl[i] > 255 - rise ? 255 : star_lvl[i] + rise;
            if (star_lvl[i] == 255) star_dir[i] = -1;
        } else if (star_dir[i] < 0) {
            star_lvl[i] = star_lvl[i] < fall ? 0 : star_lvl[i] - fall;
            if (star_lvl[i] == 0) star_dir[i] = 0;
        }
        uint16_t h = (uint16_t)((state.hue + 360 + star_hue[i]) % 360);
        uint8_t v = v_min + (uint32_t)(state.brt - v_min) * star_lvl[i] / 255;
        pixels[i] = rgbp_hsb(star_lvl[i] ? h : state.hue, state.sat, v);
    }
}

void rgbp_render_animated(enum rgb_pro_effect eff) {
    switch (eff) {
    case RGB_PRO_EFF_STARLIGHT:            e_starlight(); break;
    case RGB_PRO_EFF_RAINDROPS:            e_raindrops(false); break;
    case RGB_PRO_EFF_JELLYBEAN_RAINDROPS:  e_raindrops(true); break;
    case RGB_PRO_EFF_HUE_BREATHING:        e_hue_breathing(); break;
    case RGB_PRO_EFF_HUE_PENDULUM:         e_hue_pendulum(); break;
    case RGB_PRO_EFF_HUE_WAVE:             e_hue_wave(); break;
    case RGB_PRO_EFF_PIXEL_FRACTAL:        e_pixel_fractal(); break;
    case RGB_PRO_EFF_PIXEL_FLOW:           e_pixel_flow(); break;
    case RGB_PRO_EFF_PIXEL_RAIN:           e_pixel_rain(); break;
    default: {
        struct led_rgb c = rgbp_hsb(state.hue, state.sat, state.brt);
        for (int i = 0; i < NKEYS; i++) pixels[i] = c;
        break;
    }
    }
}
