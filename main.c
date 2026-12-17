/*
 * Yamaha CVP-210 PCM1702-style DAC feed -> I2S for a PCM5102 module (Pico 2).
 *
 * Pico 2 pins (GPIO numbers):
 *   GP2  in   left  DAC data  (your Saleae D1)
 *   GP3  in   right DAC data  (your Saleae D0)
 *   GP4  in   WCLK  (44.1 kHz word clock)
 *   GP5  in   BCK   (bit clock, ~2.82 MHz)  -- also wired straight to the module's BCK
 *             (GP5 is a PWM "B" pin, so the same pin also feeds the BCK frequency meter)
 *   GP6  out  DIN   -> module DIN
 *   GP7  out  LRCK  -> module LCK
 *   GP12 I2C0 SDA  -> 0.96" SSD1306 OLED (status screen)
 *   GP13 I2C0 SCL  -> OLED SCL      (OLED VCC to 3V3(OUT), GND to GND)
 *   GP15 in   push button to GND: menu (internal pull-up)
 *   GND  common with the Yamaha digital ground
 *
 * All inputs must be 3.3 V logic. Do NOT connect 5 V signals.
 *
 * Two PIO state machines capture the 20-bit words of the two data lines (high half of WCLK).
 * Core 1 hands them to a third state machine that shifts out a normal I2S frame.
 *
 * Push button on GP15: short press = next OLED page, hold = the page's action (see ui.h).
 * Core 0 only prints statistics over USB serial, so printing can never
 * stall the audio path.
 */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <math.h>
#include "pico/stdlib.h"
#include "hardware/sync.h"
#include "pico/multicore.h"
#include "hardware/pio.h"
#include "hardware/gpio.h"
#include "hardware/i2c.h"
#include "hardware/pwm.h"
#include "hardware/adc.h"
#include "hardware/clocks.h"
#include "hardware/vreg.h"
#include "hardware/watchdog.h"
#include "hardware/structs/bus_ctrl.h"
#include "ssd1306.h"
#include "ui.h"
#include "games.h"
#include "ymh_i2s.pio.h"
#include "ymh_pack.h"
#include "audio_fx.h"

#define PIN_DATA_L 2
#define PIN_DATA_R 3
#define PIN_BCK    5      /* odd pin: PWM slice 2 channel B, used by the BCK frequency meter */
#define PIN_WCLK   4
#define PIN_DIN    6
#define PIN_LRCK   7
#define PIN_SDA    12     /* I2C0 SDA -> OLED SDA (GP12 = pin 16) */
#define PIN_SCL    13     /* I2C0 SCL -> OLED SCL (GP13 = pin 17) */
#define OLED_I2C   i2c0
#define PIN_BTN    15     /* push button to GND: short = next page, long = page action (see ui.h) */
#define PIN_ENC_A  16     /* rotary encoder CLK (A) -> GP16 (pin 21); its push switch goes on PIN_BTN above */
#define PIN_ENC_B  17     /* rotary encoder DT  (B) -> GP17 (pin 22) */
#define ENC_REVERSE 0     /* 1 = swap the turning direction */
#define ENC_STEPS_PER_DETENT 4   /* quadrature edges per click: 4 for a KY-040 style encoder, 2 for some, 1 for a few */
#define LONG_PRESS_MS 700
#define SAVER_MS      300000u   /* "BLANK 5M": display off after 5 minutes without a button press */
#define VU_REF_DBFS   (-18.0f)   /* the level that reads 0 VU on the VU METER page (-18 dBFS = EBU / AES; use -20 for SMPTE) */
#define CLIP_FLASH    1         /* 1 = the display inverts for 200 ms when a sample reaches full scale */

#if PIN_BCK != ymh_capture_BCK_PIN || PIN_WCLK != ymh_capture_WCLK_PIN || \
    PIN_BCK != ymh_i2s_out_BCK_PIN || PIN_WCLK != ymh_i2s_out_WCLK_PIN
#error "PIN_BCK / PIN_WCLK in main.c must match the .define lines in ymh_i2s.pio"
#endif
#if PIN_LRCK != PIN_DIN + 1
#error "PIN_LRCK must be the pin right after PIN_DIN"
#endif

static PIO  g_pio = pio0;
static uint g_sm_l, g_sm_r, g_sm_o;      /* pio0: left / right captures + output */
static volatile uint32_t g_fifo_pk;      /* worst capture FIFO backlog seen by core 1 (0..8) */

/* statistics (written by core 1, read by core 0; races are harmless) */
static volatile int32_t  g_min_l = INT32_MAX, g_max_l = INT32_MIN;
static volatile int32_t  g_min_r = INT32_MAX, g_max_r = INT32_MIN;
static volatile uint32_t g_frames;
static volatile uint32_t g_clips;                        /* frames where the mix had to be clipped */

/* scope ring: every 4th output sample (11 kHz), written by core 1, snapshotted by core 0 */
#define SCOPE_RING 512
static volatile int32_t  g_scope_l[SCOPE_RING], g_scope_r[SCOPE_RING];
static volatile uint32_t g_scope_idx;

/* extra data for the stream pages (written by core 1, read by core 0; races are harmless) */
static volatile int32_t  g_last_l, g_last_r;             /* latest samples, signed 20 bit */
static volatile uint32_t g_hist[64];                     /* amplitude histogram, 64 bins over the 20-bit range */
static volatile int32_t  g_dc_sum;                       /* sum of (L+R)/32 since core 0 last read it */
static volatile uint32_t g_dc_n;
static volatile uint32_t g_fifo_pk_s;                    /* capture FIFO backlog peak since the FIFO history last read it */
/* signal-quality accumulators (core 1 writes, core 0 reads and restarts them once a second) */
#define GLITCH_THRESH 196608                             /* second difference above this = a spike (0.375 full scale) */
static volatile uint32_t g_or_l, g_or_r, g_and_l = 0xFFFFFu, g_and_r = 0xFFFFFu;   /* bits seen as 1 / always 1 */
static volatile uint32_t g_glitch;                       /* single-sample spikes seen since boot */
static volatile float    g_sx_l, g_sxx_l, g_sx_r, g_sxx_r;   /* sum and sum of squares of the samples */
static volatile float    g_vua_l, g_vua_r;               /* sum of |sample| for the VU meter */
static volatile uint32_t g_vun, g_vupk_l, g_vupk_r;      /* frames in that sum; largest |sample| since core 0 last looked */
static volatile uint32_t g_sn;                           /* frames in those sums */
#define FFT_RING 1024
static volatile int32_t  g_fft_ring[FFT_RING];           /* mono (L+R)/2 at the full 44.1 kHz for the waterfall */
static volatile uint32_t g_fft_idx;

static void input_pin_init(uint pin) {
    pio_gpio_init(g_pio, pin);          /* also clears the RP2350 pad isolation */
    gpio_disable_pulls(pin);
    gpio_set_dir(pin, GPIO_IN);
}

static void capture_init(PIO pio, uint sm, uint offset, uint data_pin) {
    pio_sm_config c = ymh_capture_program_get_default_config(offset);
    sm_config_set_in_pins(&c, data_pin);
    sm_config_set_in_shift(&c, false, true, 32);      /* shift left, autopush at 32 bits */
    sm_config_set_fifo_join(&c, PIO_FIFO_JOIN_RX);
    input_pin_init(data_pin);
    pio_sm_set_consecutive_pindirs(pio, sm, data_pin, 1, false);
    pio_sm_init(pio, sm, offset, &c);
}

static void out_init(uint sm, uint offset) {
    pio_sm_config c = ymh_i2s_out_program_get_default_config(offset);
    sm_config_set_out_pins(&c, PIN_DIN, 2);            /* bit0 -> DIN, bit1 -> LRCK */
    sm_config_set_out_shift(&c, true, true, 32);       /* shift right, autopull at 32 */
    sm_config_set_fifo_join(&c, PIO_FIFO_JOIN_TX);
    pio_gpio_init(g_pio, PIN_DIN);
    pio_gpio_init(g_pio, PIN_LRCK);
    pio_sm_set_consecutive_pindirs(g_pio, sm, PIN_DIN, 2, true);
    pio_sm_init(g_pio, sm, offset, &c);
}

/* ---- rotary encoder: both channels interrupt on every edge (core 0); a state table turns the edges into steps,
 * and ignores the impossible transitions that contact bounce makes ---- */
static volatile int      g_enc_steps;
static volatile uint32_t g_enc_last_us;
static uint8_t           g_enc_state;
static void enc_irq(uint gpio, uint32_t events) {
    (void)gpio; (void)events;
    static const int8_t tab[16] = { 0, 1, -1, 0, -1, 0, 0, 1, 1, 0, 0, -1, 0, -1, 1, 0 };   /* index: previous<<2 | new */
    uint8_t now = (uint8_t)((gpio_get(PIN_ENC_A) << 1) | gpio_get(PIN_ENC_B));
    int8_t d = tab[((g_enc_state << 2) | now) & 15];
    g_enc_state = now;
    if (d) { g_enc_steps += ENC_REVERSE ? d : -d;     /* A falling first = clockwise (the usual KY-040 behaviour) */ g_enc_last_us = time_us_32(); }
}
static void enc_init(void) {
    gpio_init(PIN_ENC_A); gpio_set_dir(PIN_ENC_A, GPIO_IN); gpio_pull_up(PIN_ENC_A);
    gpio_init(PIN_ENC_B); gpio_set_dir(PIN_ENC_B, GPIO_IN); gpio_pull_up(PIN_ENC_B);
    g_enc_state = (uint8_t)((gpio_get(PIN_ENC_A) << 1) | gpio_get(PIN_ENC_B));
    gpio_set_irq_enabled_with_callback(PIN_ENC_A, GPIO_IRQ_EDGE_RISE | GPIO_IRQ_EDGE_FALL, true, &enc_irq);
    gpio_set_irq_enabled(PIN_ENC_B, GPIO_IRQ_EDGE_RISE | GPIO_IRQ_EDGE_FALL, true);
}
/* whole clicks turned since the last call (+ = clockwise); leftover edges are dropped after 300 ms of stillness */
static int enc_take(void) {
    uint32_t irq = save_and_disable_interrupts();
    int acc = g_enc_steps, det = acc / ENC_STEPS_PER_DETENT;
    g_enc_steps = acc - det * ENC_STEPS_PER_DETENT;
    if (g_enc_steps && (uint32_t)(time_us_32() - g_enc_last_us) > 300000u) g_enc_steps = 0;
    restore_interrupts(irq);
    return det;
}

static inline int32_t s20(uint32_t w) { return (int32_t)w >> 12; }          /* back to signed 20-bit */
static inline uint32_t pack20(int32_t v) {                                    /* clip and left-align */
    if (v > 524287) v = 524287;
    if (v < -524288) v = -524288;
    return (uint32_t)v << 12;
}

/* core 1: one frame every ~22.7 us */
static void __not_in_flash_func(service_loop)(void) {   /* runs from RAM: a flash cache miss caused by core 0 would stall the audio */
    bus_ctrl_hw->priority = BUSCTRL_BUS_PRIORITY_PROC1_BITS;   /* core 1 wins bus arbitration against core 0 */
    uint32_t w[4];
    int32_t p1l = 0, p2l = 0, p1r = 0, p2r = 0;          /* the two previous samples, for the spike detector */
    bool gfl = false, gfr = false;
    while (true) {
        int32_t hl = s20(pio_sm_get_blocking(g_pio, g_sm_l));
        uint32_t lvl = pio_sm_get_rx_fifo_level(g_pio, g_sm_l);      /* frames waiting behind this one */
        if (lvl > g_fifo_pk) g_fifo_pk = lvl;
        if (lvl > g_fifo_pk_s) g_fifo_pk_s = lvl;
        int32_t hr = s20(pio_sm_get_blocking(g_pio, g_sm_r));

        /* "clip" = a sample within 288 steps (about -65 dBFS) of full scale: the capture itself cannot exceed 20 bits */
        if (hl >= 524000 || hl <= -524000 || hr >= 524000 || hr <= -524000) g_clips++;
        fx_process(&hl, &hr);                                        /* AUDIO menu: trim / balance / tone (bypassed when flat) */
        uint32_t l = pack20(hl), r = pack20(hr);

        ymh_build_frame(l, r, w);
        for (int i = 0; i < 4; i++) pio_sm_put_blocking(g_pio, g_sm_o, w[i]);

        int32_t sl = s20(l), sr = s20(r);
        g_last_l = sl; g_last_r = sr;
        {
            uint32_t ul = (uint32_t)sl & 0xFFFFFu, ur = (uint32_t)sr & 0xFFFFFu;
            g_or_l |= ul; g_and_l &= ul; g_or_r |= ur; g_and_r &= ur;
            float fl = (float)sl, fr = (float)sr;
            g_sx_l += fl; g_sxx_l += fl * fl; g_sx_r += fr; g_sxx_r += fr * fr; g_sn++;
            g_vua_l += fabsf(fl); g_vua_r += fabsf(fr); g_vun++;
            { uint32_t al2 = (uint32_t)(sl < 0 ? -sl : sl), ar2 = (uint32_t)(sr < 0 ? -sr : sr);
              if (al2 > g_vupk_l) g_vupk_l = al2;
              if (ar2 > g_vupk_r) g_vupk_r = ar2; }
            int32_t dl = sl - 2 * p1l + p2l, dr = sr - 2 * p1r + p2r;       /* second difference: a lone spike shows as 2x */
            if (dl < 0) dl = -dl;
            if (dr < 0) dr = -dr;
            bool xl = dl > GLITCH_THRESH, xr = dr > GLITCH_THRESH;
            if ((xl && !gfl) || (xr && !gfr)) g_glitch++;                    /* count each event once */
            gfl = xl; gfr = xr;
            p2l = p1l; p1l = sl; p2r = p1r; p1r = sr;
        }
        g_hist[(uint32_t)(sl + 524288) >> 14]++;
        g_hist[(uint32_t)(sr + 524288) >> 14]++;
        g_dc_sum += (sl + sr) >> 5; g_dc_n++;
        { uint32_t fi = g_fft_idx; g_fft_ring[fi & (FFT_RING - 1)] = (sl + sr) >> 1; g_fft_idx = fi + 1; }
        if ((g_frames & 3) == 0) {
            uint32_t si = g_scope_idx;
            g_scope_l[si & (SCOPE_RING - 1)] = sl;
            g_scope_r[si & (SCOPE_RING - 1)] = sr;
            g_scope_idx = si + 1;
        }
        if (sl < g_min_l) g_min_l = sl;
        if (sl > g_max_l) g_max_l = sl;
        if (sr < g_min_r) g_min_r = sr;
        if (sr > g_max_r) g_max_r = sr;
        g_frames++;
    }
}

/* BCK frequency meter: PWM slice B input counts BCK rising edges, divided by 16
 * (16-bit counter, so core 0 must read it at least every ~350 ms; we read every 100 ms). */
static uint g_bck_slice;
static void bck_meter_init(void) {
    gpio_set_function(PIN_BCK, GPIO_FUNC_PWM);
    gpio_disable_pulls(PIN_BCK);
    g_bck_slice = pwm_gpio_to_slice_num(PIN_BCK);
    pwm_config c = pwm_get_default_config();
    pwm_config_set_clkdiv_mode(&c, PWM_DIV_B_RISING);
    pwm_config_set_clkdiv(&c, 16.0f);
    pwm_init(g_bck_slice, &c, true);
}

/* copy the last 256 scope samples, find a rising zero crossing of the trigger channel in the
 * first half, and return 128 samples starting there (a steady picture for a steady tone) */
static void scope_snapshot(int32_t *dl, int32_t *dr, int trig_ch) {
    static int32_t tl[256], tr[256];                    /* static: 2 KB must not sit on the core 0 stack */
    uint32_t idx = g_scope_idx;
    for (int i = 0; i < 256; i++) {
        uint32_t k = (idx - 256 + (uint32_t)i) & (SCOPE_RING - 1);
        tl[i] = g_scope_l[k];
        tr[i] = g_scope_r[k];
    }
    const int32_t *t = (trig_ch == 1) ? tr : tl;
    int start = 0;
    for (int i = 1; i < 128; i++) if (t[i - 1] < 0 && t[i] >= 0) { start = i; break; }
    for (int i = 0; i < SCOPE_N; i++) { dl[i] = tl[start + i]; dr[i] = tr[start + i]; }
}

/* ---------------------------------------------------------------------------
 * Data for the stream pages (core 0). Each update is cheap and runs only when its page is on screen
 * (histogram and FIFO history always run, they are tiny).
 * ------------------------------------------------------------------------- */
static uint8_t fifo_rx_h[FIFO_N], fifo_tx_h[FIFO_N];
static uint8_t hist_h[HIST_N];
static float   hist_acc[HIST_N], dc_acc;
static int8_t  ph_x[PH_N], ph_y[PH_N];
static uint8_t fall_h[FALL_ROWS * FALL_COLS];
static int16_t tr_temp_h[TREND_N];
static uint16_t tr_vsys_h[TREND_N];
static int     tr_n_h;

/* ---- signal quality, evaluated once a second ---- */
static uint32_t q_or_l, q_or_r, q_and_l = 0xFFFFFu, q_and_r = 0xFFFFFu;   /* bit activity over the current window */
static int      q_win_s;                                                    /* seconds into the window */
static int32_t  q_win_pk;                                                   /* loudest peak in the window */
static uint32_t q_glitch_base, q_glitch_seen, q_glitch_last_ms;
static uint32_t q_fr0, q_t0;                                                /* clock-error window start */
static bool     q_have_t0;
#define Q_QUIET_PEAK 2000        /* below this (about -48 dBFS) the second counts as quiet: noise floor is measured */
#define Q_LOUD_PEAK  16000       /* above this (about -30 dBFS) the second counts as signal: balance and bits are judged */
#define Q_BIT_WINDOW_S 5

static void quality_reset(ui_t *u) {
    q_glitch_base = g_glitch; q_glitch_seen = g_glitch; u->q_glitch_recent = false;
    u->q_noise_ok = false; u->q_noise_zero = false; u->q_bal_ok = false; u->q_dead = false;
    u->bits_valid = false; u->bits_l = u->bits_r = 0;
    q_or_l = q_or_r = 0; q_and_l = q_and_r = 0xFFFFFu; q_win_s = 0; q_win_pk = 0;
    q_have_t0 = false; u->q_ppm_ok = false;
}

static void quality_update(ui_t *u, uint32_t now_us, uint32_t now_ms, int32_t pk_l, int32_t pk_r, bool locked) {
    float sxl = g_sx_l, sxxl = g_sxx_l, sxr = g_sx_r, sxxr = g_sxx_r; uint32_t n = g_sn;
    g_sx_l = g_sxx_l = g_sx_r = g_sxx_r = 0.0f; g_sn = 0;
    uint32_t ol = g_or_l, or_ = g_or_r, al = g_and_l, ar = g_and_r;
    g_or_l = g_or_r = 0; g_and_l = g_and_r = 0xFFFFFu;

    int32_t pk = pk_l > pk_r ? pk_l : pk_r, lo = pk_l < pk_r ? pk_l : pk_r;
    if (n > 1000) {
        float ml = sxl / (float)n, mr = sxr / (float)n;
        float vl = sxxl / (float)n - ml * ml, vr = sxxr / (float)n - mr * mr;       /* variance = AC power */
        if (vl < 0) vl = 0;
        if (vr < 0) vr = 0;
        const float fs_db = 114.37f;                                               /* 20 log10(524288) */
        if (pk_l < Q_QUIET_PEAK && pk_r < Q_QUIET_PEAK) {                           /* quiet: measure the noise floor */
            u->q_noise_ok = true;
            u->q_noise_zero = (vl < 0.001f && vr < 0.001f);
            float dl = 10.0f * log10f(vl + 1.0e-6f) - fs_db, dr = 10.0f * log10f(vr + 1.0e-6f) - fs_db;
            u->q_noise_l10 = (int)(dl * 10.0f); u->q_noise_r10 = (int)(dr * 10.0f);
        }
        if (pk > Q_LOUD_PEAK) {                                                     /* signal: balance and dead channel */
            u->q_dead = (lo < 64);
            if (!u->q_dead) {
                u->q_bal_ok = true;
                u->q_bal10 = (int)(100.0f * log10f((vl + 1.0e-6f) / (vr + 1.0e-6f)));   /* 10 log10(ratio) in 0.1 dB */
            }
        }
    }
    /* bit activity: judged over 5 s windows, and only if the window held a real signal */
    q_or_l |= ol; q_or_r |= or_; q_and_l &= al; q_and_r &= ar;
    if (pk > q_win_pk) q_win_pk = pk;
    if (++q_win_s >= Q_BIT_WINDOW_S) {
        u->bits_l = q_or_l & ~q_and_l & 0xFFFFFu; u->bits_r = q_or_r & ~q_and_r & 0xFFFFFu;
        u->bits_valid = (q_win_pk > Q_LOUD_PEAK);
        q_or_l = q_or_r = 0; q_and_l = q_and_r = 0xFFFFFu; q_win_s = 0; q_win_pk = 0;
    }
    /* clock error over 10 s windows: frames counted against the Pico's own crystal */
    if (!locked) q_have_t0 = false;
    else if (!q_have_t0) { q_fr0 = g_frames; q_t0 = now_us; q_have_t0 = true; }
    else if (now_us - q_t0 >= 10000000u) {
        float rate = (float)(g_frames - q_fr0) * 1.0e6f / (float)(now_us - q_t0);
        u->q_ppm = (int)((rate - 44100.0f) * (1.0e6f / 44100.0f)); u->q_ppm_ok = true;
        q_fr0 = g_frames; q_t0 = now_us;
    }
    /* glitches */
    uint32_t gl = g_glitch;
    if (gl != q_glitch_seen) { q_glitch_seen = gl; q_glitch_last_ms = now_ms; }
    u->q_glitch = gl - q_glitch_base;
    u->q_glitch_recent = u->q_glitch > 0 && (now_ms - q_glitch_last_ms) < 60000u;
}

/* ---- VU meter: the average of the rectified signal over each 100 ms, smoothed with a 65 ms time constant, which
 * is the classic VU response (the needle reaches 99% of a step in 300 ms). A sine's RMS is 1.11 x its average. ---- */
static float vu_l, vu_r;
static uint32_t vu_pk_hold_l, vu_pk_hold_r;
static int vu_hold_l = -400, vu_hold_r = -400;              /* peak-hold markers, 0.1 VU */
static uint32_t vu_hold_until_l, vu_hold_until_r;
static int vu_to_10(float avg) {
    float db = 20.0f * log10f(avg * 1.1107f / 524288.0f + 1.0e-9f) - VU_REF_DBFS;
    int v = (int)(db * 10.0f);
    return v < -400 ? -400 : v > 100 ? 100 : v;
}
static void vu_update(ui_t *u, uint32_t now_ms) {
    float al = g_vua_l, ar = g_vua_r; uint32_t n = g_vun, pl = g_vupk_l, pr = g_vupk_r;
    g_vua_l = g_vua_r = 0.0f; g_vun = 0; g_vupk_l = g_vupk_r = 0;
    if (n) { vu_l += 0.785f * (al / (float)n - vu_l); vu_r += 0.785f * (ar / (float)n - vu_r); }
    u->vu_l10 = vu_to_10(vu_l); u->vu_r10 = vu_to_10(vu_r);
    if (u->vu_l10 >= vu_hold_l) { vu_hold_l = u->vu_l10; vu_hold_until_l = now_ms + 1500; }        /* hold 1.5 s, then fall 10 VU/s */
    else if ((int32_t)(now_ms - vu_hold_until_l) > 0) { vu_hold_l -= 10; if (vu_hold_l < u->vu_l10) vu_hold_l = u->vu_l10; }
    if (u->vu_r10 >= vu_hold_r) { vu_hold_r = u->vu_r10; vu_hold_until_r = now_ms + 1500; }
    else if ((int32_t)(now_ms - vu_hold_until_r) > 0) { vu_hold_r -= 10; if (vu_hold_r < u->vu_r10) vu_hold_r = u->vu_r10; }
    u->vu_hold_l10 = vu_hold_l; u->vu_hold_r10 = vu_hold_r;
    if (pl >= 370000u) vu_pk_hold_l = now_ms + 1000;               /* 370000 / 524288 = -3 dBFS */
    if (pr >= 370000u) vu_pk_hold_r = now_ms + 1000;
    u->vu_pk_l = (int32_t)(vu_pk_hold_l - now_ms) > 0; u->vu_pk_r = (int32_t)(vu_pk_hold_r - now_ms) > 0;
}

static void fifo_push(uint8_t rx, uint8_t tx) {
    memmove(fifo_rx_h, fifo_rx_h + 1, FIFO_N - 1); fifo_rx_h[FIFO_N - 1] = rx;
    memmove(fifo_tx_h, fifo_tx_h + 1, FIFO_N - 1); fifo_tx_h[FIFO_N - 1] = tx;
}

static void trend_push(int temp_dc, int vsys_mv) {
    memmove(tr_temp_h, tr_temp_h + 1, (TREND_N - 1) * sizeof tr_temp_h[0]);
    memmove(tr_vsys_h, tr_vsys_h + 1, (TREND_N - 1) * sizeof tr_vsys_h[0]);
    tr_temp_h[TREND_N - 1] = (int16_t)temp_dc;
    tr_vsys_h[TREND_N - 1] = (uint16_t)(vsys_mv > 0 ? vsys_mv : 0);
    if (tr_n_h < TREND_N) tr_n_h++;
}

/* histogram: 10 updates a second, old counts fade with a time constant of about 1 s */
static void hist_update(ui_t *u) {
    float mx = 1.0f;
    for (int i = 0; i < HIST_N; i++) {
        uint32_t c = g_hist[i]; g_hist[i] = 0;
        hist_acc[i] = hist_acc[i] * 0.9f + (float)c;
        if (hist_acc[i] > mx) mx = hist_acc[i];
    }
    for (int i = 0; i < HIST_N; i++) hist_h[i] = (uint8_t)(34.0f * sqrtf(hist_acc[i] / mx) + 0.5f);
    int32_t s = g_dc_sum; uint32_t n = g_dc_n; g_dc_sum = 0; g_dc_n = 0;
    if (n) dc_acc = dc_acc * 0.9f + 0.1f * ((float)s / (float)n) * 16.0f;       /* mean of (L+R)/2 */
    u->dc_milli = (int)(dc_acc * 1000.0f / 524288.0f);
}

/* XY points and correlation from the last 256 scope-ring samples (11 kHz); the picture is auto-scaled */
static void phase_update(ui_t *u) {
    uint32_t idx = g_scope_idx;
    float sll = 0, srr = 0, slr = 0;
    int32_t pk = 8192;                                      /* floor: about -36 dBFS, so noise is not blown up */
    static int32_t tl[256], tr[256];                        /* static: keep the core 0 stack small */
    for (int i = 0; i < 256; i++) {
        uint32_t k = (idx - 256 + (uint32_t)i) & (SCOPE_RING - 1);
        int32_t l = g_scope_l[k], r = g_scope_r[k];
        tl[i] = l; tr[i] = r;
        sll += (float)l * (float)l; srr += (float)r * (float)r; slr += (float)l * (float)r;
        int32_t a = l < 0 ? -l : l, b = r < 0 ? -r : r;
        if (i >= 256 - PH_N) { if (a > pk) pk = a; if (b > pk) pk = b; }
    }
    float sc = 24.0f / (float)pk;
    for (int j = 0; j < PH_N; j++) {
        int x = (int)((float)tl[256 - PH_N + j] * sc), y = (int)((float)tr[256 - PH_N + j] * sc);
        ph_x[j] = (int8_t)(x > 24 ? 24 : x < -24 ? -24 : x);
        ph_y[j] = (int8_t)(y > 24 ? 24 : y < -24 ? -24 : y);
    }
    u->ph_ok = (sll + srr) > 1.0e8f;                        /* some signal above the noise floor */
    u->corr_pm = (sll > 0 && srr > 0) ? (int)(1000.0f * slr / sqrtf(sll * srr)) : 0;
}

/* 512-point FFT of the last 512 mono samples, mapped to 64 columns on a bent (quadratic) frequency axis so the
 * low notes get most of the width: column c ends at bin 1 + 255 (c/64)^2, 86 Hz per bin */
#define FFT_N 512
static float fft_re[FFT_N], fft_im[FFT_N], fft_win[FFT_N], fft_cs[FFT_N / 2], fft_sn[FFT_N / 2];

static void fft_init(void) {
    const float tp = 6.28318530718f;
    for (int i = 0; i < FFT_N; i++) fft_win[i] = 0.5f - 0.5f * cosf(tp * (float)i / (float)(FFT_N - 1));
    for (int k = 0; k < FFT_N / 2; k++) { fft_cs[k] = cosf(tp * (float)k / FFT_N); fft_sn[k] = -sinf(tp * (float)k / FFT_N); }
}

static void fft_run(void) {
    for (unsigned i = 1, j = 0; i < FFT_N; i++) {            /* bit-reversal permutation */
        unsigned bit = FFT_N >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) {
            float t = fft_re[i]; fft_re[i] = fft_re[j]; fft_re[j] = t;
            t = fft_im[i]; fft_im[i] = fft_im[j]; fft_im[j] = t;
        }
    }
    for (unsigned len = 2; len <= FFT_N; len <<= 1) {
        unsigned half = len >> 1, step = FFT_N / len;
        for (unsigned i = 0; i < FFT_N; i += len)
            for (unsigned k = 0; k < half; k++) {
                float wr = fft_cs[k * step], wi = fft_sn[k * step];
                unsigned a = i + k, b = a + half;
                float tr = fft_re[b] * wr - fft_im[b] * wi, ti = fft_re[b] * wi + fft_im[b] * wr;
                fft_re[b] = fft_re[a] - tr; fft_im[b] = fft_im[a] - ti;
                fft_re[a] += tr;            fft_im[a] += ti;
            }
    }
}

static void fall_update(void) {
    uint32_t idx = g_fft_idx;
    for (int i = 0; i < FFT_N; i++) {
        fft_re[i] = (float)g_fft_ring[(idx - FFT_N + (uint32_t)i) & (FFT_RING - 1)] * (1.0f / 524288.0f) * fft_win[i];
        fft_im[i] = 0.0f;
    }
    fft_run();
    memmove(fall_h + FALL_COLS, fall_h, FALL_COLS * (FALL_ROWS - 1));        /* scroll down, new row on top */
    int prev = 1;
    for (int c = 0; c < FALL_COLS; c++) {
        float f = (float)(c + 1) / (float)FALL_COLS;
        int b1 = 1 + (int)(255.0f * f * f);
        if (b1 <= prev) b1 = prev + 1;
        if (b1 > FFT_N / 2) b1 = FFT_N / 2;
        float m = 0.0f;
        for (int b = prev; b < b1; b++) { float p = fft_re[b] * fft_re[b] + fft_im[b] * fft_im[b]; if (p > m) m = p; }
        prev = b1;
        float db = 10.0f * log10f(m + 1.0e-18f) - 20.0f * log10f(FFT_N / 4.0f);   /* 0 dB = full-scale sine */
        int v = (int)((db + 90.0f) * (15.0f / 90.0f) + 0.5f);                      /* -90 dB .. 0 dB */
        fall_h[c] = (uint8_t)(v < 0 ? 0 : v > 15 ? 15 : v);
    }
}

/* on-board LED: solid = signal acquired, slow blink = no signal.
 * (Pico 2 plain: LED is GP25. A Pico 2 W has its LED on the wireless chip instead, so it is skipped there.) */
#ifdef PICO_DEFAULT_LED_PIN
#define HAVE_LED 1
static void led_init(void) { gpio_init(PICO_DEFAULT_LED_PIN); gpio_set_dir(PICO_DEFAULT_LED_PIN, GPIO_OUT); gpio_put(PICO_DEFAULT_LED_PIN, 1); }
static void led_set(bool on) { gpio_put(PICO_DEFAULT_LED_PIN, on); }
static void led_toggle(void) { gpio_xor_mask(1u << PICO_DEFAULT_LED_PIN); }
#else
static void led_init(void) {}
static void led_set(bool on) { (void)on; }
static void led_toggle(void) {}
#endif
static bool g_locked;

/* Pico self-measurements: die temperature (ADC temp sensor, about +-3 C absolute accuracy) and
 * VSYS (GP29 = ADC3 reads VSYS / 3 on a Pico 2; on a Pico 2 W that pin is shared, so VSYS reads 0 there). */
/* ---- ADC calibration. Trim these against a multimeter (see README) ---- */
#define ADC_VREF_MV         3300   /* the ADC reference is the 3V3 rail: measure pin 36 and enter it here, in mV */
#define TEMP_OFFSET_DC      0      /* added to the die temperature, in 0.1 C */
#define VSYS_ENABLE         1      /* 0 on boards with no VSYS divider on GP29 (many clones): the page then shows "--" */
#define VSYS_SCALE_PERMILLE 1000   /* 1000 = exact; if the meter says 4.80 V and the page says 4.68 V, use 1026 */

static uint32_t adc_avg(uint input) {
    adc_select_input(input);
    (void)adc_read(); (void)adc_read();             /* let the sample capacitor settle after switching input */
    uint32_t sum = 0;
    for (int i = 0; i < 32; i++) sum += adc_read();
    return sum;                                     /* sum of 32 samples */
}

static void pico_metrics(int *temp_dc, int *vsys_mv) {
    float tv = (adc_avg(ADC_TEMPERATURE_CHANNEL_NUM) / 32.0f) * (ADC_VREF_MV / 1000.0f) / 4096.0f;
    *temp_dc = (int)((27.0f - (tv - 0.706f) / 0.001721f) * 10.0f) + TEMP_OFFSET_DC;
#if VSYS_ENABLE
    float vv = (adc_avg(3) / 32.0f) * (ADC_VREF_MV / 1000.0f) / 4096.0f * 3.0f * 1000.0f;
    int mv = (int)(vv * VSYS_SCALE_PERMILLE / 1000.0f);
    *vsys_mv = (mv >= 1800 && mv <= 5800) ? mv : 0;     /* outside the possible range: pin not wired to VSYS */
#else
    *vsys_mv = 0;
#endif
}

/* start-up screen: shows for about 1.6 s so you can see the OLED works.
 * Runs on core 0 after the audio path is already started, so it delays nothing. */
static void draw_splash(void) {
    /* The SSD1306 needs time after power-up before it accepts commands. If we init it
     * too early on a cold start, it ignores the init and stays blank forever (it only
     * worked after re-flashing because the OLED was already powered). So: wait, then init. */
    sleep_ms(300);
    oled_init(OLED_I2C);
    sleep_ms(50);
    uint32_t t0 = to_ms_since_boot(get_absolute_time());
    uint32_t ms;
    do {                                                   /* animated splash, 5 s including the power-up wait */
        ms = to_ms_since_boot(get_absolute_time()) - t0;
        ui_splash_frame(ms);
        oled_flush(OLED_I2C);
        sleep_ms(10);
    } while (ms < SPLASH_MS);
}

/* ---- CPU clock setting ----
 * The clock is chosen on the CPU page. It cannot be changed safely while the audio state machines are running,
 * so the choice is stored in two watchdog scratch registers and the Pico reboots; main() applies it first thing
 * after the reboot. It is forgotten at the next power cycle or manual reset (back to the 150 MHz default), so a
 * clock that does not work can always be undone by unplugging the Pico. */
#define CPU_MAGIC 0xC10C1D00u
static const uint32_t cpu_choices[] = { 100, 125, 150, 200, 250 };
#define CPU_NCHOICES (sizeof cpu_choices / sizeof cpu_choices[0])
_Static_assert(sizeof cpu_choices / sizeof cpu_choices[0] == UI_NCPU, "the CPU pages in ui.h list UI_NCPU clocks");

static uint32_t cpu_next(uint32_t cur) {                    /* the next setting after the current clock */
    for (unsigned i = 0; i < CPU_NCHOICES; i++)
        if (cpu_choices[i] == cur) return cpu_choices[(i + 1) % CPU_NCHOICES];
    return 150;
}

static void cpu_apply_saved(void) {                         /* call first in main(), before stdio_init_all() */
    if (watchdog_hw->scratch[0] != CPU_MAGIC) return;
    uint32_t mhz = watchdog_hw->scratch[1];
    watchdog_hw->scratch[0] = 0;                            /* one shot: a hang here is cured by a reset */
    bool ok = false;
    for (unsigned i = 0; i < CPU_NCHOICES; i++) if (cpu_choices[i] == mhz) ok = true;
    if (!ok || mhz == 150) return;
    if (mhz > 150) { vreg_set_voltage(VREG_VOLTAGE_1_15); sleep_ms(5); }     /* more core voltage first */
    if (!set_sys_clock_khz(mhz * 1000u, false)) set_sys_clock_khz(150000u, false);
}

static void cpu_request(uint32_t mhz) {                     /* store the choice and reboot */
    watchdog_hw->scratch[0] = CPU_MAGIC;
    watchdog_hw->scratch[1] = mhz;
    watchdog_reboot(0, 0, 20);
    while (true) tight_loop_contents();
}

int main(void) {
    cpu_apply_saved();
    fft_init();
    stdio_init_all();
    ymh_build_table();

    uint cap_off = pio_add_program(g_pio, &ymh_capture_program);
    uint out_off = pio_add_program(g_pio, &ymh_i2s_out_program);
    g_sm_l  = pio_claim_unused_sm(g_pio, true);
    g_sm_r  = pio_claim_unused_sm(g_pio, true);
    g_sm_o  = pio_claim_unused_sm(g_pio, true);

    input_pin_init(PIN_BCK);
    input_pin_init(PIN_WCLK);
    capture_init(g_pio,    g_sm_l,  cap_off, PIN_DATA_L);
    capture_init(g_pio,    g_sm_r,  cap_off, PIN_DATA_R);
    gpio_init(PIN_BTN); gpio_set_dir(PIN_BTN, GPIO_IN); gpio_pull_up(PIN_BTN);
    enc_init();
    out_init(g_sm_o, out_off);

    /* prefill one silent, correctly framed I2S frame so the output never underruns */
    uint32_t silence[4];
    ymh_build_frame(0, 0, silence);
    for (int i = 0; i < 4; i++) pio_sm_put_blocking(g_pio, g_sm_o, silence[i]);

    oled_bus_recover(PIN_SDA, PIN_SCL);     /* free the bus if the OLED was left holding it low */
    i2c_init(OLED_I2C, OLED_I2C_HZ);
    gpio_set_function(PIN_SDA, GPIO_FUNC_I2C);
    gpio_set_function(PIN_SCL, GPIO_FUNC_I2C);
    gpio_pull_up(PIN_SDA);
    gpio_pull_up(PIN_SCL);
    led_init();                         /* LED on while starting */
    bck_meter_init();
    adc_init();
    adc_set_temp_sensor_enabled(true);
#ifdef PICO_DEFAULT_LED_PIN
    adc_gpio_init(29);                  /* Pico 2: GP29 = ADC3 = VSYS / 3 */
#endif

    multicore_launch_core1(service_loop);

    /* start all three state machines on the same cycle; each waits for WCLK */
    pio_enable_sm_mask_in_sync(g_pio, (1u << g_sm_l) | (1u << g_sm_r) | (1u << g_sm_o));

    draw_splash();

    /* ---- user interface: 10 ms button poll, 100 ms level/screen tick, 1 s statistics ---- */
    ui_t ui = { .page = PG_STATUS, .scope_ch = 2, .bright = 0 };
    static int32_t sc_l[SCOPE_N], sc_r[SCOPE_N];
    ui.scope_l = sc_l; ui.scope_r = sc_r;
    ui.fifo_rx = fifo_rx_h; ui.fifo_tx = fifo_tx_h; ui.hist = hist_h; ui.ph_x = ph_x; ui.ph_y = ph_y;
    ui.fall = fall_h; ui.tr_temp = tr_temp_h; ui.tr_vsys = tr_vsys_h;

    uint32_t last_frames = g_frames, clip_base = g_clips;
    uint16_t last_cnt = (uint16_t)pwm_get_counter(g_bck_slice);
    uint32_t t_sec_last = time_us_32();
    uint32_t next_tick = t_sec_last + 100000, next_sec = t_sec_last + 1000000;
    uint32_t bck_acc = 0, led_n = 0;
    int32_t  s_minl = INT32_MAX, s_maxl = INT32_MIN, s_minr = INT32_MAX, s_maxr = INT32_MIN;
    uint32_t lock_losses = 0, stall_rx = 0, stall_tx = 0, stall_base_rx = 0, stall_base_tx = 0;
    int      temp_max_dc = -1000;
    uint32_t fifo_pk_prev = 0;
    g_pio->fdebug = 0xFFFFFFFFu;                        /* clear the start-up stall flags */
    bool     had_lock = false, screen_on = true;
    static games_t gm;                                      /* PONG, BREAKOUT, SNAKE, TETRIS on the GAMES page; static: it is 2 KB, too big for the core 0 stack */
    uint32_t game_last_ms = 0;
    uint32_t clip_seen = g_clips, flash_until = 0;          /* clip flash: the display inverts for a moment */
    uint32_t trend_last = 0;
    int      fifo_cnt = 0; uint32_t fifo_acc_rx = 0, fifo_acc_tx = 8;

    /* button state */
    bool     raw_prev = true, btn_down = false, long_done = false, swallow = false;
    int      same = 0;
    uint32_t press_ms = 0, last_activity_ms = to_ms_since_boot(get_absolute_time());

    /* demo mode: hold the button on the STATUS page to start; any button press or dial turn stops it */
    static const struct { uint8_t page, style, ch; uint16_t secs; } demo_seq[] = {
        {PG_STATUS,0,0,5}, {PG_LEVELS,0,0,5}, {PG_VU,0,0,4}, {PG_VU,1,0,4}, {PG_VU,2,0,4}, {PG_PEAKS,0,0,5},
        {PG_SCOPE,0,0,5}, {PG_SCOPE,0,2,5}, {PG_FALL,0,0,6}, {PG_PHASE,0,0,5}, {PG_HIST,0,0,5}, {PG_TREND,0,0,5},
        {PG_QUAL,0,0,5}, {PG_BITS,0,0,5}, {PG_WORD,0,0,5}, {PG_I2S,0,0,5}, {PG_PIPE,0,0,5}, {PG_FIFO,0,0,5},
        {PG_ERRORS,0,0,5}, {PG_TEMP,0,0,5}, {PG_SUPPLY,0,0,5}, {PG_UPTIME,0,0,5}, {PG_GAME,0,0,5}, {PG_DISPLAY,0,0,5},
        {PG_AUDIO,0,0,5},
    };
    const int demo_n = (int)(sizeof demo_seq / sizeof demo_seq[0]);
    int demo_i = 0; uint32_t demo_t0 = 0;
    uint32_t cpu_now = clock_get_hz(clk_sys) / 1000000u;
    for (int i = 0; i < (int)CPU_NCHOICES; i++) if (cpu_choices[i] == cpu_now) ui.cpu_idx = i;    /* CPU pages start on the running clock */
    ui_locate(&ui);                                           /* menu group and position for the first page */
    uint32_t toast_until = 0;                                 /* group name pop-up after the button switches group */

    while (true) {
        sleep_ms(10);
        uint32_t now = time_us_32();
        uint32_t now_ms = to_ms_since_boot(get_absolute_time());

        /* --- button: debounce (3 equal reads in a row), short / long press --- */
        bool raw = gpio_get(PIN_BTN);                       /* 1 = released (pull-up) */
        same = (raw == raw_prev) ? same + 1 : 0;
        raw_prev = raw;
        bool want_down = !raw;
        if (same >= 3 && want_down != btn_down) {
            btn_down = want_down;
            if (btn_down) {                                 /* pressed */
                press_ms = 0; long_done = false;
                last_activity_ms = now_ms;
                swallow = !screen_on || ui_demo;            /* a press that wakes the screen or stops the demo does nothing else */
                ui_demo = false;
                if (!screen_on) { oled_power(OLED_I2C, 1); screen_on = true; }
            } else if (!long_done && !swallow) {            /* released: it was a short press */
                if (ui.edit) ui.edit = false;                                /* leave value editing */
                else if (gm.active) games_press(&gm, time_us_32());       /* in a game the button is the action key */
                else { ui_next_group(&ui); toast_until = now_ms + 900; }   /* otherwise: next menu group */
            }
        }
        /* --- rotary encoder: turning changes page (clockwise = next); the first click after the screen was
         *     off only wakes it --- */
        int det = enc_take();
        if (det && ui_demo) { ui_demo = false; det = 0; last_activity_ms = now_ms; }     /* the first click only stops the demo */
        if (det) {
            last_activity_ms = now_ms;
            if (!screen_on) {
                oled_power(OLED_I2C, 1); screen_on = true;
            } else if (gm.active) {
                if (btn_down) { games_drop(&gm, det); long_done = true; }     /* push + turn (Tetris: soft drop) */
                else games_move(&gm, det);                      /* while a game runs the dial is the controller */
            } else if (ui.edit) {
                ui_fx_adjust(&ui, det); fx_apply(&ui);          /* AUDIO value page: the dial changes the value */
            } else {
                ui_step(&ui, det);                              /* flip through the pages of this group (the games and clock lists move their highlight) */
            }
        }
        if (btn_down && !long_done) {
            press_ms += 10;
            if (press_ms >= LONG_PRESS_MS) {
                long_done = true;
                if (!swallow && ui.edit) ui.edit = false;
                else if (!swallow) switch (ui.page) {
                case PG_VOL: case PG_BAL: case PG_BASS: case PG_TREB: ui.edit = true; break;
                case PG_AUDIO: ui_fx_reset(&ui); fx_apply(&ui); break;
                case PG_CHAN:  ui.fx_chan = (ui.fx_chan + 1) % UI_NCH; fx_apply(&ui); break;
                case PG_DEMO:   ui_demo = true; demo_i = demo_n - 1; demo_t0 = now_ms - 100000u; break;   /* start the demo */
                case PG_PEAKS:  ui.hold_l = ui.hold_r = 0; clip_base = g_clips; break;
                case PG_SCOPE:  ui.scope_ch = (ui.scope_ch + 1) % 3; break;
                case PG_ERRORS: lock_losses = 0; clip_base = g_clips; stall_base_rx = stall_rx; stall_base_tx = stall_tx; break;
                case PG_WORD:   ui.word_r = !ui.word_r; break;
                case PG_VU:     ui.vu_style = (ui.vu_style + 1) % 3; break;
                case PG_GAME:                                   /* hold = start the highlighted game, or quit the running one */
                    if (gm.active) games_hold(&gm);
                    else { games_start(&gm, ui.game_sel, time_us_32()); game_last_ms = now_ms; }
                    break;
                case PG_HIST:   for (int i = 0; i < HIST_N; i++) hist_acc[i] = 0; dc_acc = 0; break;
                case PG_FALL:   memset(fall_h, 0, sizeof fall_h); break;
                case PG_TREND:  tr_n_h = 0; trend_last = now_ms; break;
                case PG_QUAL:
                case PG_BITS:   quality_reset(&ui); break;
                case PG_CPU: {
                    if (cpu_choices[ui.cpu_idx] == clock_get_hz(clk_sys) / 1000000u) break;      /* already running at the picked clock */
                    ui.cpu_next_mhz = cpu_choices[ui.cpu_idx];
                    ui.rebooting = true;                    /* show a message, then reboot into the new clock */
                    ui_draw(&ui); oled_flush(OLED_I2C);
                    sleep_ms(400);
                    cpu_request(ui.cpu_next_mhz);
                    break;
                }
                case PG_DISPLAY:
                    ui.bright = (ui.bright + 1) % UI_NBRIGHT;
                    oled_contrast(OLED_I2C, ui_bright_val[ui.bright]);
                    break;
                default: break;
                }
            }
        }
        int ch = getchar_timeout_us(0);                     /* serial: 'n' = next page */
        if (ch == 'n') { ui.edit = false; ui_next_group(&ui); toast_until = now_ms + 900; }

        /* --- demo: step through the pages --- */
        if (ui_demo) {
            last_activity_ms = now_ms;                      /* no screen saver while the demo runs */
            if (now_ms - demo_t0 >= (uint32_t)demo_seq[demo_i].secs * 1000u) {
                demo_i = (demo_i + 1) % demo_n; demo_t0 = now_ms;
                ui.page = demo_seq[demo_i].page; ui.vu_style = demo_seq[demo_i].style; ui.scope_ch = demo_seq[demo_i].ch;
                ui.game_sel = 0; ui_locate(&ui);
                if (gm.active) games_hold(&gm);
            }
        }

        if (ui.edit && now_ms - last_activity_ms > 8000) ui.edit = false;     /* forgotten edit mode times out */

        /* --- screen saver --- */
        if (ui.bright >= UI_SAVER_BLANK && screen_on && now_ms - last_activity_ms > SAVER_MS) {
            games_autopause(&gm);
            oled_power(OLED_I2C, 0); screen_on = false;
        }

        bool tick = (int32_t)(now - next_tick) >= 0;
        bool sec  = (int32_t)(now - next_sec) >= 0;

        if (tick) {                                         /* every 100 ms */
            next_tick += 100000;
            uint16_t c = (uint16_t)pwm_get_counter(g_bck_slice);
            bck_acc += (uint16_t)(c - last_cnt);            /* wrap-safe 16-bit difference */
            last_cnt = c;

            int32_t a = g_min_l, b = g_max_l, cc = g_min_r, d = g_max_r;
            g_min_l = g_min_r = INT32_MAX; g_max_l = g_max_r = INT32_MIN;
            int32_t pl = (a > b) ? 0 : ((b > -a) ? b : -a);
            int32_t pr = (cc > d) ? 0 : ((d > -cc) ? d : -cc);
            if (a < s_minl) s_minl = a;
            if (b > s_maxl) s_maxl = b;
            if (cc < s_minr) s_minr = cc;
            if (d > s_maxr) s_maxr = d;
            uint32_t fd = g_pio->fdebug;                    /* sticky stall flags: capture FIFO full / output FIFO empty */
            uint32_t rxm = (1u << (PIO_FDEBUG_RXSTALL_LSB + g_sm_l)) | (1u << (PIO_FDEBUG_RXSTALL_LSB + g_sm_r));
            uint32_t txm = 1u << (PIO_FDEBUG_TXSTALL_LSB + g_sm_o);
            if (fd & rxm) stall_rx++;
            if (fd & txm) stall_tx++;
            g_pio->fdebug = fd & (rxm | txm);               /* write 1 to clear */

            ui.bar_l = (pl > ui.bar_l) ? pl : ui.bar_l - ui.bar_l / 8;      /* fast attack, slow decay */
            ui.bar_r = (pr > ui.bar_r) ? pr : ui.bar_r - ui.bar_r / 8;
            static int hold_t_l, hold_t_r;                                   /* peak hold ~1.5 s, then falls */
            if (pl >= ui.hold_l) { ui.hold_l = pl; hold_t_l = 15; }
            else if (hold_t_l > 0) hold_t_l--; else ui.hold_l -= ui.hold_l / 8;
            if (pr >= ui.hold_r) { ui.hold_r = pr; hold_t_r = 15; }
            else if (hold_t_r > 0) hold_t_r--; else ui.hold_r -= ui.hold_r / 8;

            /* stream pages: FIFO history every 3rd tick (300 ms, 35 s of history), histogram every tick */
            {
                uint32_t txl = pio_sm_get_tx_fifo_level(g_pio, g_sm_o);
                uint32_t pk = g_fifo_pk_s;
                if (pk > fifo_acc_rx) fifo_acc_rx = pk;
                if (txl < fifo_acc_tx) fifo_acc_tx = txl;
                if (++fifo_cnt >= 3) {
                    fifo_push((uint8_t)(fifo_acc_rx > 8 ? 8 : fifo_acc_rx), (uint8_t)(fifo_acc_tx > 8 ? 8 : fifo_acc_tx));
                    fifo_cnt = 0; fifo_acc_rx = 0; fifo_acc_tx = 8; g_fifo_pk_s = 0;
                }
                ui.rx_lvl = pio_sm_get_rx_fifo_level(g_pio, g_sm_l); ui.tx_lvl = txl;
                ui.last_l = g_last_l; ui.last_r = g_last_r;
                hist_update(&ui);
                vu_update(&ui, now_ms);
                if (ui.page == PG_PHASE) phase_update(&ui);
                if (ui.page == PG_FALL) fall_update();
                ui.tr_n = tr_n_h;
            }
            if (CLIP_FLASH && screen_on && !gm.active && g_clips != clip_seen) {   /* invert the display for 200 ms */
                clip_seen = g_clips;
                if (flash_until == 0) oled_cmd(OLED_I2C, 0xA7);
                flash_until = now_ms + 200;
            }

            if (g_locked) led_set(true);
            else if ((led_n++ % 5) == 0) led_toggle();      /* blink about once a second */
        }

        if (sec) {                                          /* every second */
            next_sec += 1000000;
            uint32_t dt = now - t_sec_last;                 /* actual elapsed microseconds */
            t_sec_last = now;
            uint32_t bck_hz = (uint32_t)(((uint64_t)bck_acc * 16u * 1000000u) / dt);
            bck_acc = 0;
            uint32_t fr = g_frames;
            uint32_t fps = (uint32_t)(((uint64_t)(fr - last_frames) * 1000000u) / dt);
            last_frames = fr;
            int temp_dc = 0, vsys_mv = 0;
            pico_metrics(&temp_dc, &vsys_mv);
            if (temp_dc > temp_max_dc) temp_max_dc = temp_dc;
            fifo_pk_prev = g_fifo_pk; g_fifo_pk = 0;
            printf("fs=%lu Hz  bck=%lu Hz  L[%ld..%ld]  R[%ld..%ld]  temp=%d.%d C  vsys=%d mV  fifo_pk=%lu  stalls rx=%lu tx=%lu\n",
                   (unsigned long)fps, (unsigned long)bck_hz, (long)s_minl, (long)s_maxl,
                   (long)s_minr, (long)s_maxr, temp_dc / 10, temp_dc % 10, vsys_mv,
                   (unsigned long)fifo_pk_prev, (unsigned long)stall_rx, (unsigned long)stall_tx);
            bool locked = fps > 43800 && fps < 44400;
            if (had_lock && g_locked && !locked) lock_losses++;
            if (locked) had_lock = true;
            g_locked = locked;
            ui.lock = locked; ui.fps = fps; ui.bck_hz = bck_hz;
            ui.temp_dc = temp_dc; ui.temp_max_dc = temp_max_dc; ui.vsys_mv = vsys_mv;
            ui.cpu_mhz = clock_get_hz(clk_sys) / 1000000u; ui.cpu_next_mhz = cpu_choices[ui.cpu_idx]; ui.fifo_pk = fifo_pk_prev;
            ui.lock_losses = lock_losses;
            ui.uptime_s = now_ms / 1000;
            if (tr_n_h == 0 ? now_ms > 2000 : now_ms - trend_last >= 28125u) {      /* one point per 28 s = 1 hour */
                trend_push(temp_dc, vsys_mv); trend_last = now_ms;
            }
            {
                int32_t pkl = (s_maxl > -s_minl) ? s_maxl : -s_minl, pkr = (s_maxr > -s_minr) ? s_maxr : -s_minr;
                if (s_minl > s_maxl) pkl = 0;                                  /* no samples this second */
                if (s_minr > s_maxr) pkr = 0;
                ui.q_ratio100 = (locked && fps) ? (int)(((uint64_t)bck_hz * 100u + fps / 2) / fps) : 0;
                quality_update(&ui, now, now_ms, pkl, pkr, locked);
            }
            s_minl = s_minr = INT32_MAX; s_maxl = s_maxr = INT32_MIN;
        }

        if (oled_err) {                     /* OLED stopped answering: recover the bus and re-init it, once a second */
            static uint32_t last_try;
            uint32_t now = to_ms_since_boot(get_absolute_time());
            if (now - last_try >= 1000) {
                last_try = now; oled_err = 0;
                i2c_deinit(OLED_I2C);
                oled_bus_recover(PIN_SDA, PIN_SCL);
                i2c_init(OLED_I2C, OLED_I2C_HZ);
                gpio_set_function(PIN_SDA, GPIO_FUNC_I2C); gpio_set_function(PIN_SCL, GPIO_FUNC_I2C);
                gpio_pull_up(PIN_SDA); gpio_pull_up(PIN_SCL);
                oled_init(OLED_I2C);
            }
        }

        if (flash_until && (int32_t)(now_ms - flash_until) >= 0) { oled_cmd(OLED_I2C, 0xA6); flash_until = 0; }

        if (gm.active && screen_on) {
            uint32_t gdt = now_ms - game_last_ms; game_last_ms = now_ms;       /* about 28 frames a second */
            games_step(&gm, gdt);
            games_draw(&gm);
            oled_flush(OLED_I2C);
        } else if ((tick || sec) && screen_on) {
            ui.stalls_rx = stall_rx - stall_base_rx; ui.stalls_tx = stall_tx - stall_base_tx;
            ui.clips = g_clips - clip_base;
            if (ui.page == PG_SCOPE) scope_snapshot(sc_l, sc_r, ui.scope_ch);
            for (int i = 0; i < GM_N; i++) ui.game_hi[i] = gm.hi[i];
            ui_draw(&ui);
            if (now_ms < toast_until) u8_toast(&ui);
            oled_flush(OLED_I2C);
        }
    }
}
