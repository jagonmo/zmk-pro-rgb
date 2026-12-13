/*
 * Tanda 3 - Reactive (key-triggered) effects, ported from QMK RGB Matrix.
 *
 * Two mechanisms:
 *   1. reactive[] (per-LED intensity, set to 255 on press, decayed by the
 *      core) - used by the simple reactive effects.
 *   2. A small ring of recent presses (position + age) - used by the
 *      spatial effects (wide/cross/nexus/splash) that radiate from the key.
 */

#include <string.h>

#include <zmk_vfx_pro_rgb/effects.h>

#define NKEYS RGB_PRO_KEYS

/* ---- Recent-press ring (for spatial effects) ---- */
#define HIST 8
struct press { uint8_t led; int64_t ms; bool used; };
static struct press hist[HIST];
static uint8_t hist_head;

static void heat_deposit(uint8_t src); /* fwd, see "Heat zone" below */
static void trail_note(uint8_t led);   /* fwd, see "Trail" below */
static void wpm_note(void);            /* fwd, see "Typing speed" below */

/* Called by the core listener path via this helper (see note in core). */
void rgbp_reactive_note_press(uint8_t led); /* fwd */
void rgbp_reactive_note_press(uint8_t led) {
    /* Only accumulate while the effect is showing, so heat never builds up
     * invisibly in the background and greets you when you switch to it. */
    if (state.effect == RGB_PRO_EFF_HEAT_ZONE) {
        heat_deposit(led);
    }
    if (state.effect == RGB_PRO_EFF_TRAIL) {
        trail_note(led);
    }
    if (state.effect == RGB_PRO_EFF_WPM_AMBIENT) {
        wpm_note();
    }
    hist[hist_head].led = led;
    /* Wall-clock, not state.phase: phase rewinds when the direction is
     * reversed and resets on a random effect change, both of which would
     * corrupt the age of an in-flight wave. */
    hist[hist_head].ms = k_uptime_get();
    hist[hist_head].used = true;
    hist_head = (hist_head + 1) % HIST;
}

/* Manhattan-ish distance between two LEDs in grid units. */
static int grid_dist(uint8_t a, uint8_t b) {
    int dc = (int)led_col[a] - led_col[b];
    int dr = ((int)led_row[a] - led_row[b]) * 2; /* rows taller */
    if (dc < 0) dc = -dc;
    if (dr < 0) dr = -dr;
    return dc + dr;
}

/* ---- Simple reactive (use reactive[] buffer) ---- */

static void e_reactive_simple(void) {
    /* pressed keys light to full, everything else off */
    for (int i = 0; i < NKEYS; i++) {
        uint8_t v = (uint32_t)state.brt * reactive[i] / 255;
        pixels[i] = rgbp_hsb(state.hue, state.sat, v);
    }
}

static void e_reactive(void) {
    /* like simple but hue shifts slightly with intensity */
    for (int i = 0; i < NKEYS; i++) {
        if (reactive[i]) {
            uint16_t h = (state.hue + (255 - reactive[i]) / 4) % 360;
            uint8_t v = (uint32_t)state.brt * reactive[i] / 255;
            pixels[i] = rgbp_hsb(h, state.sat, v);
        } else {
            pixels[i] = (struct led_rgb){0, 0, 0};
        }
    }
}

/* ---- Spatial reactive (radiate from recent presses) ----
 * shape: 0=wide(row), 1=cross, 2=nexus, 3=splash(radial)
 * multi: use all history entries (true) or just the latest (false)
 * solid: keep background at base color (true) or black (false)
 */
static void e_spatial(int shape, bool multi, bool solid) {
    /* background */
    struct led_rgb bg = solid ? rgbp_hsb(state.hue, state.sat, state.brt / 8)
                              : (struct led_rgb){0, 0, 0};
    for (int i = 0; i < NKEYS; i++) {
        pixels[i] = bg;
    }

    int start = multi ? 0 : (HIST - 1);
    for (int h = start; h < HIST; h++) {
        int idx = multi ? h : ((hist_head + HIST - 1) % HIST);
        if (!hist[idx].used) {
            continue;
        }
        /* Age in animation steps, derived from elapsed time so speed and
         * direction changes never distort the spread. */
        int64_t elapsed = k_uptime_get() - hist[idx].ms;
        if (elapsed < 0) continue;
        uint16_t age = (uint16_t)(elapsed / CONFIG_RGB_PRO_TICK_MS);
        if (age > 40) {
            continue; /* faded out */
        }
        uint8_t life = 255 - (age * 6); /* 0..255 as it ages */
        uint8_t src = hist[idx].led;

        for (int i = 0; i < NKEYS; i++) {
            int show = 0;
            int dc = (int)led_col[i] - led_col[src];
            int dr = (int)led_row[i] - led_row[src];
            int adc = dc < 0 ? -dc : dc;
            int adr = dr < 0 ? -dr : dr;

            switch (shape) {
            case 0: /* wide: same row, spreading horizontally */
                if (adr == 0 && adc <= (age / 3)) show = 1;
                break;
            case 1: /* cross: same row or same column, within radius */
                if ((adr == 0 || adc == 0) && (adc + adr) <= (age / 3)) show = 1;
                break;
            case 2: /* nexus: column + a horizontal bar at source row */
                if (adc == 0 || (adr == 0 && adc <= (age / 3))) show = 1;
                break;
            default: { /* splash: radial ring expanding with age */
                int d = grid_dist(i, src);
                int radius = age / 2;
                if (d >= radius - 1 && d <= radius + 1) show = 1;
                break;
            }
            }

            if (show) {
                uint16_t hue = (state.hue + age * 4) % 360;
                uint8_t v = (uint32_t)state.brt * life / 255;
                struct led_rgb c = rgbp_hsb(hue, state.sat, v);
                /* additive-ish: take the brighter */
                if (c.r + c.g + c.b > pixels[i].r + pixels[i].g + pixels[i].b) {
                    pixels[i] = c;
                }
            }
        }

        if (!multi) {
            break;
        }
    }
}

/* Typing heatmap: keys stay warm-colored proportional to reactive[]. */
static void e_typing_heatmap(void) {
    for (int i = 0; i < NKEYS; i++) {
        /* map intensity to hue: blue(240) cold -> red(0) hot */
        uint16_t h = 240 - (240 * reactive[i] / 255);
        uint8_t v = reactive[i] ? state.brt : state.brt / 10;
        pixels[i] = rgbp_hsb(h, state.sat, v);
    }
}

/* ---- Heat zone ----
 * Area heatmap: every press drops a soft round blob of heat centred on the
 * key, so the neighbours warm up too. Heat adds up across presses and cools
 * slowly, so a zone you keep typing on climbs from blue through green and
 * yellow to red; zones you leave alone cool back to blue. Unlike e_typing_heatmap(), which is per key and only shows the last
 * ~0.7 s, this one integrates how much you have been typing in each area.
 *
 * heat[] is 0..HEAT_MAX per LED. Speed controls cooling (higher = faster):
 * at the 33 ms default tick, speed 1 halves in ~23 s, speed 4 in ~6 s,
 * speed 10 in ~2.3 s. */
#define HEAT_MAX   0xFFFFu
#define HEAT_R2    (CONFIG_RGB_PRO_HEAT_RADIUS * CONFIG_RGB_PRO_HEAT_RADIUS)
#define HEAT_GAIN  ((uint32_t)HEAT_MAX * CONFIG_RGB_PRO_HEAT_GAIN / 100)

static uint16_t heat[NKEYS];
static int64_t heat_last_ms;

/* A gap means the effect was switched away, turned off or slept: start
 * cold instead of showing a stale map. Checked from both the press path
 * and the render path, so the press that wakes the board still counts. */
static void heat_check_stale(void) {
    int64_t now = k_uptime_get();
    if (now - heat_last_ms > 1000) {
        memset(heat, 0, sizeof(heat));
    }
    heat_last_ms = now;
}

static void heat_deposit(uint8_t src) {
    heat_check_stale();
    for (int i = 0; i < NKEYS; i++) {
        int dc = (int)led_col[i] - led_col[src];
        int dr = (int)led_row[i] - led_row[src];
        int d2 = dc * dc + dr * dr;
        if (d2 >= HEAT_R2) {
            continue;
        }
        /* 1 - d²/R²: full at the key, smooth falloff to 0 at the radius. */
        uint32_t add = HEAT_GAIN * (uint32_t)(HEAT_R2 - d2) / HEAT_R2;
        uint32_t h = heat[i] + add;
        heat[i] = h > HEAT_MAX ? HEAT_MAX : (uint16_t)h;
    }
}

static void e_heat_zone(void) {
    heat_check_stale();

    for (int i = 0; i < NKEYS; i++) {
        uint32_t h = heat[i];

        /* Exponential cooling plus 1 so it actually reaches zero. */
        if (h) {
            uint32_t d = h * state.speed / 1024 + 1;
            h = h > d ? h - d : 0;
            heat[i] = (uint16_t)h;
        }

        uint32_t t = h * 255 / HEAT_MAX; /* 0..255 */

        /* Hue: blue (240) cold -> red (0) at full heat; red is the top. */
        uint16_t hue = 240 - (240 * t / 255);

        /* Cold background stays dim; brightness ramps up over the first
         * quarter of the heat range so even a lightly warmed zone shows. */
        uint32_t v_min = state.brt / 10;
        uint32_t tv = t < 64 ? t : 64;
        uint8_t v = v_min + (state.brt - v_min) * tv / 64;

        pixels[i] = rgbp_hsb(hue, state.sat, v);
    }
}

/* ---- Trail ----
 * Keys you press leave a comet tail: the newest key glows in the base hue
 * (whiter at the very start), older ones dim and drift round the colour
 * wheel, so a word you type shows as a fading streak. Speed sets how long
 * the tail lasts (~3 s at 1, ~1 s at 10). */
static uint8_t trail[NKEYS];
static int64_t trail_last_ms;

static void trail_note(uint8_t led) {
    if (k_uptime_get() - trail_last_ms > 1000) memset(trail, 0, sizeof(trail));
    trail[led] = 255;
}

static void e_trail(void) {
    int64_t now = k_uptime_get();
    if (now - trail_last_ms > 1000) memset(trail, 0, sizeof(trail));
    trail_last_ms = now;

    const uint8_t dec = 2 + state.speed * 6 / 10;
    for (int i = 0; i < NKEYS; i++) {
        uint8_t l = trail[i];
        if (!l) {
            pixels[i] = (struct led_rgb){0, 0, 0};
            continue;
        }
        uint16_t h = (state.hue + (uint32_t)(255 - l) * 150 / 255) % 360;
        /* First ~0.2 s: desaturated head. */
        uint8_t s = l > 230 ? (uint32_t)state.sat * (255 - l) / 25 : state.sat;
        pixels[i] = rgbp_hsb(h, s, (uint32_t)state.brt * l / 255);
        trail[i] = l > dec ? l - dec : 0;
    }
}

/* ---- Typing speed ----
 * The whole board follows how fast you type: calm cyan at rest, through
 * green and yellow to red at RGB_PRO_WPM_MAX words per minute, a little
 * brighter the faster you go, with a slow shimmer so it is not flat.
 * Presses feed an exponential average with a ~3 s time constant:
 * presses/min = avg / 3 s * 60 s, words = presses / 5, so WPM = avg * 4. */
#define WPM_TAU_MS 3000
static uint32_t wpm_acc_q8;      /* averaged presses, x256 */
static uint32_t wpm_shown_q8;    /* eased display value, WPM x256 */
static int64_t wpm_last_ms;

static void wpm_note(void) { wpm_acc_q8 += 256; }

static void e_wpm_ambient(void) {
    int64_t now = k_uptime_get();
    int64_t dt = now - wpm_last_ms;
    wpm_last_ms = now;
    if (dt > 1000) { /* (re)entered the effect: start at rest */
        wpm_acc_q8 = 0;
        wpm_shown_q8 = 0;
        dt = 0;
    }
    wpm_acc_q8 -= (uint32_t)((uint64_t)wpm_acc_q8 * dt / WPM_TAU_MS);

    uint32_t target_q8 = wpm_acc_q8 * 12000 / WPM_TAU_MS; /* x4 for 3 s */
    wpm_shown_q8 += ((int32_t)target_q8 - (int32_t)wpm_shown_q8) / 8;

    uint32_t wpm = wpm_shown_q8 >> 8;
    if (wpm > CONFIG_RGB_PRO_WPM_MAX) wpm = CONFIG_RGB_PRO_WPM_MAX;
    uint16_t hue = 190 - (uint16_t)(190 * wpm / CONFIG_RGB_PRO_WPM_MAX); /* cyan -> red */
    uint32_t v_base = (uint32_t)state.brt * (40 + 60 * wpm / CONFIG_RGB_PRO_WPM_MAX) / 100;

    for (int i = 0; i < NKEYS; i++) {
        /* +-15 % shimmer drifting left to right. */
        uint8_t w = rgbp_sin8((uint8_t)(led_col[i] * 16 + (state.phase >> 1)));
        uint32_t v = v_base * (217 + (uint32_t)w * 38 / 255) / 255;
        if (v > state.brt) v = state.brt;
        pixels[i] = rgbp_hsb(hue, state.sat, (uint8_t)v);
    }
}

/* Digital rain: green columns with falling bright heads. */
static void e_digital_rain(void) {
    for (int i = 0; i < NKEYS; i++) {
        /* per-column falling head based on phase and a column offset */
        uint8_t col = led_col[i];
        uint8_t head = (state.phase / 2 + col * 7) % (RGB_PRO_ROWS * 2);
        int d = (int)led_row[i] - head;
        uint8_t v;
        if (d == 0) {
            v = state.brt;                 /* bright head */
        } else if (d > 0 && d < 4) {
            v = state.brt / (d + 1);       /* fading tail */
        } else {
            v = 0;
        }
        pixels[i] = rgbp_hsb(120, state.sat, v); /* green */
    }
}

/* ---- Dispatch ---- */
void rgbp_render_reactive(enum rgb_pro_effect eff) {
    switch (eff) {
    case RGB_PRO_EFF_TYPING_HEATMAP:            e_typing_heatmap(); break;
    case RGB_PRO_EFF_DIGITAL_RAIN:              e_digital_rain(); break;
    case RGB_PRO_EFF_SOLID_REACTIVE_SIMPLE:     e_reactive_simple(); break;
    case RGB_PRO_EFF_SOLID_REACTIVE:            e_reactive(); break;
    case RGB_PRO_EFF_SOLID_REACTIVE_CROSS:      e_spatial(1, true,  false); break;
    case RGB_PRO_EFF_SPLASH:                    e_spatial(3, true,  false); break;
    case RGB_PRO_EFF_HEAT_ZONE:                 e_heat_zone(); break;
    case RGB_PRO_EFF_TRAIL:                     e_trail(); break;
    case RGB_PRO_EFF_WPM_AMBIENT:               e_wpm_ambient(); break;
    default: {
        struct led_rgb base = rgbp_hsb(state.hue, state.sat, state.brt / 6);
        for (int i = 0; i < NKEYS; i++) {
            pixels[i] = reactive[i]
                ? rgbp_scale(rgbp_hsb(state.hue, state.sat, state.brt), reactive[i])
                : base;
        }
        break;
    }
    }
}
