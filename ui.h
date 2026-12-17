#ifndef UI_H
#define UI_H
/*
 * OLED pages. Pure drawing code: it only needs ssd1306.h, so the same file can be
 * compiled on a PC to preview every screen. These pages are drawn for 128 x 64; with OLED_SH1107 1 ui_draw() uses the
 * native 128 x 128 layouts in ui128.h instead.
 *
 * Big-text layout: each page shows one or two large (2x) values plus a small label line.
 * Button: short press = next page, long press (about 0.7 s) = the page's own action.
 *   1 STATUS   signal OK / NO SIGNAL, sample rate, BCK, stereo bar     (no hold action)
 *   2 LEVELS   L and R level in dBFS with bars                         (no hold action)
 *   3 VU METER three looks: edge meters, LED segments, classic needles  hold: next look
 *   4 PEAKS    peak hold L and R in dBFS, clip count                   hold: reset peaks and clips
 *   5 SCOPE    waveform of what is sent to the DAC                     hold: L -> R -> L/R
 *   6 UPTIME   time since power-up, frames per second                  (no hold action)
 *   7 ERRORS   lock losses, clips, FIFO stalls                         hold: reset counters
 *   8 TEMP     Pico die temperature, maximum since boot                (no hold action)
 *   9 SUPPLY   VSYS voltage, CPU clock, FIFO backlog                   (no hold action)
 *  10 CPU      CPU clock 100/125/150/200/250 MHz                       hold: next clock (reboots)
 *  11 WORD     one sample as 20 bits in, then as the 32-bit I2S slot    hold: L / R
 *  12 I2S OUT  LRCK, BCK and DIN of one I2S frame (drawn from the data) (no hold action)
 *  13 PIPELINE block diagram PADS > CAPT > FIFO > PACK > I2S > DAC       (no hold action)
 *  14 FIFO     capture / output FIFO fill over the last 35 s             (no hold action)
 *  15 HIST     how often each sample amplitude occurs                    hold: restart
 *  16 PHASE    left against right (XY) and correlation                   (no hold action)
 *  17 WATERFALL spectrum scrolling down, newest at the top               hold: clear
 *  18 TREND    die temperature and VSYS over the last hour               hold: clear
 *  19 QUALITY  checklist: lock, clock, bits, noise floor, glitches, balance  hold: restart checks
 *  20 BITS     which of the 20 bits of each channel ever toggle            hold: restart checks
 *  21 GAMES    PONG, BREAKOUT, SNAKE, TETRIS: turn = pick / play          push = play / pause, hold = quit
 *  22 DISPLAY  brightness / screen saver (blank after 5 min)              hold: next setting
 */
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include "ssd1306.h"

#define NUM_PAGES 29
enum { PG_STATUS, PG_LEVELS, PG_VU, PG_PEAKS, PG_SCOPE, PG_UPTIME, PG_ERRORS, PG_TEMP, PG_SUPPLY, PG_CPU,
       PG_WORD, PG_I2S, PG_PIPE, PG_FIFO, PG_HIST, PG_PHASE, PG_FALL, PG_TREND, PG_QUAL, PG_BITS, PG_GAME, PG_DISPLAY, PG_DEMO,
       PG_AUDIO, PG_VOL, PG_BAL, PG_BASS, PG_TREB, PG_CHAN };

static void ui_text2(int x, int y, const char *s);     /* 2x text, defined with the splash below */

#define SCOPE_N 128

#define UI_NBRIGHT 4
static const char *const ui_bright_names[UI_NBRIGHT] = { "HIGH", "MEDIUM", "LOW", "BLANK 5M" };
static const uint8_t ui_bright_val[UI_NBRIGHT] = { 0xCF, 0x7F, 0x1F, 0xCF };
#define UI_SAVER_BLANK 3                 /* bright mode: display off after 5 minutes without a press */

#define FIFO_N     118                   /* FIFO history points (x = 10..127) */
#define HIST_N     64                    /* amplitude histogram bins */
#define PH_N       160                   /* XY points */
#define FALL_ROWS  (OLED_H > 64 ? 82 : 36)   /* waterfall rows (y = 12..47 on 64 rows, 13..94 on 128) */
#define FALL_COLS  64                    /* waterfall columns, 2 px each */
#define TREND_N    128

typedef struct {
    int      page, scope_ch, bright;
    bool     lock;
    uint32_t fps, bck_hz;
    int32_t  bar_l, bar_r, hold_l, hold_r;      /* 0..524288 (20-bit full scale) */
    uint32_t clips, lock_losses, uptime_s;
    uint32_t stalls_rx, stalls_tx;              /* capture FIFO overflows / output FIFO underruns */
    int      temp_dc, temp_max_dc;              /* die temperature in 0.1 C */
    int      vsys_mv;                           /* 0 = not measured */
    uint32_t cpu_mhz, fifo_pk;                  /* system clock, worst capture-FIFO backlog (0..8) */
    uint32_t cpu_next_mhz;                      /* clock the CPU page will switch to */
    bool     rebooting;                         /* CPU page: show the "REBOOTING" message */
    const int32_t *scope_l, *scope_r;           /* SCOPE_N samples each, already trigger-aligned */
    /* ---- stream pages ---- */
    int32_t  last_l, last_r;                    /* latest 20-bit signed samples */
    bool     word_r;                            /* WORD page: show the right channel */
    uint32_t rx_lvl, tx_lvl;                    /* capture / output FIFO levels now (0..8) */
    const uint8_t *fifo_rx, *fifo_tx;           /* FIFO_N history points, oldest first, 0..8 */
    const uint8_t *hist;                        /* HIST_N bar heights 0..34 */
    int      dc_milli;                          /* mean sample value in thousandths of full scale */
    const int8_t *ph_x, *ph_y;                  /* PH_N points, -24..24 */
    int      corr_pm;                           /* left/right correlation, -1000..1000 */
    bool     ph_ok;                             /* there is a signal to draw */
    const uint8_t *fall;                        /* FALL_ROWS x FALL_COLS intensities 0..15, row 0 = newest */
    const int16_t  *tr_temp;                    /* TREND_N, 0.1 C, oldest first */
    const uint16_t *tr_vsys;                    /* TREND_N, mV (0 = not measured) */
    int      tr_n;                              /* valid points at the right end */
    /* ---- signal quality ---- */
    int      q_ratio100;                        /* BCK / frame rate x 100 (6400 = 64.00), 0 = unknown */
    bool     q_ppm_ok;  int q_ppm;              /* frame-rate error against 44.1 kHz, parts per million */
    bool     bits_valid; uint32_t bits_l, bits_r;   /* 20-bit masks of bits that toggled (valid = enough signal to judge) */
    bool     q_noise_ok, q_noise_zero;          /* a quiet window was measured / it was exact digital zero */
    int      q_noise_l10, q_noise_r10;          /* noise floor in 0.1 dBFS */
    bool     q_bal_ok;  int q_bal10;            /* left minus right level in 0.1 dB */
    bool     q_dead;                            /* one channel silent while the other plays */
    uint32_t q_glitch; bool q_glitch_recent;    /* spikes seen / one within the last minute */
    /* ---- VU meter ---- */
    int      vu_l10, vu_r10;                    /* needle position in 0.1 VU (0 VU = VU_REF_DBFS) */
    bool     vu_pk_l, vu_pk_r;                  /* peak lamps */
    int      vu_hold_l10, vu_hold_r10;          /* peak-hold marker in 0.1 VU */
    int      game_sel;                          /* highlighted entry on the GAMES page */
    int      cpu_idx;                           /* highlighted clock on the CPU pages (index into the 5 choices) */
    int      grp, gidx, gcnt;                   /* menu group, position in it and its size (set by ui_locate) */
    int32_t  game_hi[4];                        /* best scores: PONG (unused), BREAKOUT, SNAKE, TETRIS */
    int      vu_style;                          /* 0 edge meters, 1 LED segments, 2 classic needles */
    /* ---- AUDIO group (all neutral = 0 / UI_CH_STEREO) ---- */
    int      fx_vol;                            /* attenuation 0 .. 30 dB */
    int      fx_bal;                            /* -12 .. +12 dB: positive moves the sound right (left is turned down) */
    int      fx_bass, fx_treb;                  /* -10 .. +10 dB shelves */
    int      fx_chan;                           /* UI_CH_* */
    bool     edit;                              /* a value page is being edited: the dial changes the value */
} ui_t;
enum { UI_CH_STEREO, UI_CH_MONO, UI_CH_INV_L, UI_CH_INV_R, UI_CH_INV_B, UI_NCH };
static const char *const ui_ch_names[UI_NCH] = { "STEREO", "MONO", "INVERT L", "INVERT R", "INVERT L+R" };
#define UI_FX_VOL_MAX 30
#define UI_FX_BAL_MAX 12
#define UI_FX_TONE_MAX 10

static bool ui_fx_page(int p) { return p == PG_VOL || p == PG_BAL || p == PG_BASS || p == PG_TREB; }   /* pages with a dial-edited value */
static void ui_fx_adjust(ui_t *u, int det) {      /* dial in edit mode */
    int *v; int lo, hi;
    switch (u->page) {
    case PG_VOL:  v = &u->fx_vol;  lo = 0; hi = UI_FX_VOL_MAX; det = -det; break;      /* clockwise = louder = less attenuation */
    case PG_BAL:  v = &u->fx_bal;  lo = -UI_FX_BAL_MAX;  hi = UI_FX_BAL_MAX;  break;
    case PG_BASS: v = &u->fx_bass; lo = -UI_FX_TONE_MAX; hi = UI_FX_TONE_MAX; break;
    case PG_TREB: v = &u->fx_treb; lo = -UI_FX_TONE_MAX; hi = UI_FX_TONE_MAX; break;
    default: return;
    }
    int n = *v + det;
    *v = n < lo ? lo : n > hi ? hi : n;
}
static void ui_fx_reset(ui_t *u) { u->fx_vol = u->fx_bal = u->fx_bass = u->fx_treb = 0; u->fx_chan = UI_CH_STEREO; }
static const char *ui_fx_title(int p) {
    return p == PG_VOL ? "VOLUME" : p == PG_BAL ? "BALANCE" : p == PG_BASS ? "BASS" : p == PG_TREB ? "TREBLE" : "AUDIO";
}
/* value of a page as text (b needs 14 bytes) */
static void ui_fx_text(const ui_t *u, int p, char *b) {
    switch (p) {
    case PG_VOL:  if (u->fx_vol == 0) strcpy(b, "0 DB"); else snprintf(b, 14, "-%d DB", u->fx_vol); break;
    case PG_BAL:  if (u->fx_bal == 0) strcpy(b, "CENTER"); else snprintf(b, 14, "%c %d DB", u->fx_bal > 0 ? 'R' : 'L', u->fx_bal > 0 ? u->fx_bal : -u->fx_bal); break;
    case PG_BASS: snprintf(b, 14, "%+d DB", u->fx_bass); if (u->fx_bass == 0) strcpy(b, "FLAT"); break;
    case PG_TREB: snprintf(b, 14, "%+d DB", u->fx_treb); if (u->fx_treb == 0) strcpy(b, "FLAT"); break;
    default: strcpy(b, ui_ch_names[u->fx_chan]); break;
    }
}

static bool ui_demo;                            /* demo mode on: headers show DEMO */

/* ---------------------------------------------------------------------------
 * Menu groups. The button steps from group to group, the dial flips through the pages of the
 * current group. The GAMES and CPU pages appear once per entry ("sub"): each variant draws the same
 * list with a different entry highlighted, so flipping the dial moves the highlight.
 * ------------------------------------------------------------------------- */
#define UI_NCPU 5                                /* clock choices on the CPU pages (100 125 150 200 250) */
#define UI_NGROUPS 7
typedef struct { uint8_t page, sub; } ui_ent_t;
static const ui_ent_t ui_g_play[]  = { {PG_STATUS,0}, {PG_LEVELS,0}, {PG_VU,0}, {PG_PEAKS,0} };
static const ui_ent_t ui_g_scope[] = { {PG_SCOPE,0}, {PG_PHASE,0}, {PG_FALL,0}, {PG_HIST,0} };
static const ui_ent_t ui_g_diag[]  = { {PG_QUAL,0}, {PG_ERRORS,0}, {PG_BITS,0}, {PG_FIFO,0}, {PG_TREND,0},
                                       {PG_TEMP,0}, {PG_SUPPLY,0}, {PG_UPTIME,0} };
static const ui_ent_t ui_g_path[]  = { {PG_WORD,0}, {PG_I2S,0}, {PG_PIPE,0} };
static const ui_ent_t ui_g_audio[] = { {PG_AUDIO,0}, {PG_VOL,0}, {PG_BAL,0}, {PG_BASS,0}, {PG_TREB,0}, {PG_CHAN,0} };
static const ui_ent_t ui_g_game[]  = { {PG_GAME,0}, {PG_GAME,1}, {PG_GAME,2}, {PG_GAME,3} };
static const ui_ent_t ui_g_set[]   = { {PG_CPU,0}, {PG_CPU,1}, {PG_CPU,2}, {PG_CPU,3}, {PG_CPU,4},
                                       {PG_DISPLAY,0}, {PG_DEMO,0} };
static const struct { const char *name; const ui_ent_t *e; uint8_t n; } ui_groups[UI_NGROUPS] = {
    { "NOW PLAYING", ui_g_play,  sizeof ui_g_play  / sizeof ui_g_play[0]  },
    { "SCOPES",      ui_g_scope, sizeof ui_g_scope / sizeof ui_g_scope[0] },
    { "DIAGNOSTICS", ui_g_diag,  sizeof ui_g_diag  / sizeof ui_g_diag[0]  },
    { "SIGNAL PATH", ui_g_path,  sizeof ui_g_path  / sizeof ui_g_path[0]  },
    { "AUDIO",       ui_g_audio, sizeof ui_g_audio / sizeof ui_g_audio[0] },
    { "GAMES",       ui_g_game,  sizeof ui_g_game  / sizeof ui_g_game[0]  },
    { "SETTINGS",    ui_g_set,   sizeof ui_g_set   / sizeof ui_g_set[0]   },
};
static uint8_t ui_grp_last[UI_NGROUPS];          /* page last shown in each group */

static void ui_goto(ui_t *u, int g, int i) {      /* show entry i of group g */
    const ui_ent_t *e = &ui_groups[g].e[i];
    u->grp = g; u->gidx = i; u->gcnt = ui_groups[g].n; ui_grp_last[g] = (uint8_t)i;
    u->page = e->page;
    if (e->page == PG_GAME) u->game_sel = e->sub;
    if (e->page == PG_CPU)  u->cpu_idx = e->sub;
}
static void ui_locate(ui_t *u) {                  /* find the group entry that matches u->page and its sub */
    int sub = u->page == PG_GAME ? u->game_sel : u->page == PG_CPU ? u->cpu_idx : 0;
    for (int g = 0; g < UI_NGROUPS; g++)
        for (int i = 0; i < ui_groups[g].n; i++)
            if (ui_groups[g].e[i].page == u->page && ui_groups[g].e[i].sub == sub) { ui_goto(u, g, i); return; }
    ui_goto(u, 0, 0);
}
static void ui_step(ui_t *u, int det) {           /* dial: previous / next page in the group (wraps) */
    int n = u->gcnt;
    ui_goto(u, u->grp, ((u->gidx + det) % n + n) % n);
}
static void ui_next_group(ui_t *u) {              /* button: next group, at the page you last used in it */
    int g = (u->grp + 1) % UI_NGROUPS;
    ui_goto(u, g, ui_grp_last[g]);
}

static void ui_header(const ui_t *u, const char *title) {
    char b[16];
    oled_text(0, 0, title);
    snprintf(b, sizeof b, "%d/%d", u->gidx + 1, u->gcnt);
    if (ui_demo) oled_text(0, 128 - ((int)strlen(b) + 5) * 6, "DEMO");
    oled_text(0, 128 - (int)strlen(b) * 6, b);
}

static void ui_db(char *o, size_t n, int32_t v) {
    if (v <= 0) { snprintf(o, n, "-INF"); return; }
    float db = 20.0f * log10f((float)v / 524288.0f);
    if (db > 0.0f) db = 0.0f;
    if (db < -99.9f) db = -99.9f;
    int t = (int)(-db * 10.0f + 0.5f);          /* tenths of a dB, positive */
    snprintf(o, n, "%s%d.%d", t ? "-" : " ", t / 10, t % 10);
}

static void ui_temp(char *o, size_t n, int dc) {
    snprintf(o, n, "%s%d.%d", dc < 0 ? "-" : "", (dc < 0 ? -dc : dc) / 10, (dc < 0 ? -dc : dc) % 10);
}

static void ui_vsys(char *o, size_t n, int mv) {
    if (mv <= 0) snprintf(o, n, "--");
    else snprintf(o, n, "%d.%02d", mv / 1000, (mv % 1000) / 10);
}

static void ui_meter(int page, const char *lab, int32_t v, int32_t hold) {
    oled_text(page, 0, lab);
    oled_bar(page, 12, 116, (int)(((int64_t)v * 116) >> 19));
    if (hold > 0) {
        int hx = (int)(((int64_t)hold * 116) >> 19);
        if (hx > 115) hx = 115;
        oled_fb[page][12 + hx] = 0xFF;          /* peak-hold marker */
    }
}

/* big (2x) text centred on the screen, y in pixels; at most 10 characters */
static void ui_big(int y, const char *s) {
    int n = (int)strlen(s), x = (128 - (n * 12 - 2)) / 2;
    ui_text2(x < 0 ? 0 : x, y, s);
}

/* small text centred on a page row */
static void ui_small(int page, const char *s) {
    int n = (int)strlen(s), x = (128 - (n * 6 - 1)) / 2;
    oled_text(page, x < 0 ? 0 : x, s);
}

/* full-width bar on one page row */
static void ui_wbar(int page, int32_t v) { oled_bar(page, 6, 116, (int)(((int64_t)v * 116) >> 19)); }

/* two thin bars (L above R) in one page row */
static void ui_stereo(int page, int32_t l, int32_t r) {
    int wl = (int)(((int64_t)l * 116) >> 19), wr = (int)(((int64_t)r * 116) >> 19);
    for (int x = 0; x < 116; x++) {
        uint8_t col = 0;
        col |= (x < wl) ? 0x07 : ((x & 1) ? 0x01 : 0);          /* L: rows 0..2, dotted track */
        col |= (x < wr) ? 0x70 : ((x & 1) ? 0x10 : 0);          /* R: rows 4..6 */
        oled_fb[page][6 + x] = col;
    }
}

static void ui_wave(const int32_t *s, int cy, int amp) {
    int32_t pk = 8192;                          /* floor: about -36 dBFS, so noise is not blown up */
    for (int i = 0; i < SCOPE_N; i++) {
        int32_t a = s[i] < 0 ? -s[i] : s[i];
        if (a > pk) pk = a;
    }
    for (int x = 0; x < SCOPE_N; x += 4) oled_pixel(x, cy);          /* zero line */
    int prev = cy;
    for (int x = 0; x < SCOPE_N; x++) {
        int y = cy - (int)(((int64_t)s[x] * amp) / pk);
        if (x == 0) prev = y;
        int lo = prev < y ? prev : y, hi = prev < y ? y : prev;
        for (int yy = lo; yy <= hi; yy++) oled_pixel(x, yy);
        prev = y;
    }
}


/* ---- pixel helpers for the stream pages ---- */
static inline void ui_px(int x, int y, int on) {
    if (x < 0 || x > 127 || y < 0 || y > OLED_H - 1) return;
    uint8_t m = (uint8_t)(1u << (y & 7));
    if (on) oled_fb[y >> 3][x] |= m; else oled_fb[y >> 3][x] &= (uint8_t)~m;
}
static void ui_line(int x0, int y0, int x1, int y1) {
    int dx = x1 > x0 ? x1 - x0 : x0 - x1, sx = x0 < x1 ? 1 : -1;
    int dy = y1 > y0 ? y0 - y1 : y1 - y0, sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    for (;;) {
        ui_px(x0, y0, 1);
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}
static void ui_rect(int x0, int y0, int x1, int y1, int fill, int on) {
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++)
            if (fill || x == x0 || x == x1 || y == y0 || y == y1) ui_px(x, y, on);
}
static void ui_txt(int x, int y, const char *s, int on) {       /* 5x7 text at any pixel position */
    for (; *s; s++, x += 6) {
        const char *p = strchr(oled_chars, *s);
        const uint8_t *g = oled_font[p ? (p - oled_chars) : 0];
        for (int c = 0; c < 5; c++)
            for (int r = 0; r < 7; r++)
                if (g[c] >> r & 1) ui_px(x + c, y + r, on);
    }
}

/* digital trace, 2 px per entry: high = top row, low = bottom row */
static void ui_digital(int x0, int ytop, int h, const uint8_t *b, int n) {
    int prev = -1;
    for (int i = 0; i < n; i++) {
        int y = b[i] ? ytop : ytop + h;
        ui_px(x0 + 2 * i, y, 1); ui_px(x0 + 2 * i + 1, y, 1);
        if (prev >= 0 && prev != b[i]) ui_line(x0 + 2 * i, ytop, x0 + 2 * i, ytop + h);
        prev = b[i];
    }
}
static void ui_bracket(int x0, int a, int b, int y) {          /* span of clocks a..b, 2 px per clock */
    int xa = x0 + a * 2, xb = x0 + b * 2;
    ui_line(xa, y, xb, y); ui_line(xa, y - 2, xa, y); ui_line(xb, y - 2, xb, y);
}

/* 10 WORD: one sample as the 20 bits that come in, and as the 32-bit slot that goes out */
static void ui_page_word(const ui_t *u) {
    char line[28];
    ui_header(u, "WORD CONVERT");
    uint32_t w = (uint32_t)(u->word_r ? u->last_r : u->last_l) & 0xFFFFFu;
    ui_txt(0, 11, u->word_r ? "R IN 20 BIT" : "L IN 20 BIT", 1);
    for (int i = 0; i < 20; i++) ui_rect(4 + i * 4, 20, 6 + i * 4, 26, (w >> (19 - i)) & 1, 1);
    static const int tk[3] = { 0, 9, 19 };
    for (int k = 0; k < 3; k++) { ui_px(4 + tk[k] * 4 + 1, 28, 1); ui_px(4 + tk[k] * 4 + 1, 30, 1); }
    ui_txt(0, 33, "OUT I2S 32 BIT", 1);
    for (int i = 0; i < 32; i++) {
        int x = i * 4;
        if (i == 0) { for (int y = 41; y <= 47; y += 2) ui_px(x + 1, y, 1); }          /* the one-clock delay */
        else if (i <= 20) ui_rect(x, 41, x + 2, 47, (w >> (20 - i)) & 1, 1);           /* the 20 data bits */
        else ui_px(x + 1, 44, 1);                                                       /* zero padding */
    }
    ui_txt(0, 49, "D", 1); ui_txt(8, 49, "DATA", 1); ui_txt(92, 49, "PAD 0", 1);
    snprintf(line, sizeof line, "%05lX > %08lX", (unsigned long)w, (unsigned long)(w << 12));
    ui_txt(0, 57, line, 1);
}

/* 11 I2S OUT: LRCK, BCK and DIN of one frame, drawn from the latest samples (not probed from the pins) */
static void ui_page_i2s(const ui_t *u) {
    uint8_t lr[60], din[60];
    ui_header(u, "I2S OUT");
    uint32_t l = (uint32_t)u->last_l & 0xFFFFFu, r = (uint32_t)u->last_r & 0xFFFFFu;
    for (int v = 0; v < 60; v++) { lr[v] = (uint8_t)(v >= 32); din[v] = 0; }
    for (int i = 0; i < 20; i++) { din[1 + i] = (l >> (19 - i)) & 1; din[33 + i] = (r >> (19 - i)) & 1; }
    ui_txt(0, 12, "L", 1); ui_txt(0, 24, "B", 1); ui_txt(0, 36, "D", 1);
    ui_digital(8, 12, 7, lr, 60);
    for (int v = 0; v < 60; v++) for (int y = 28; y <= 30; y++) ui_px(8 + 2 * v, y, 1);       /* BCK: one tick per clock */
    for (int x = 8; x < 128; x++) ui_px(x, 31, 1);
    ui_digital(8, 36, 7, din, 60);
    ui_bracket(8, 0, 0, 46); ui_bracket(8, 1, 20, 46); ui_bracket(8, 21, 31, 46); ui_bracket(8, 33, 52, 46);
    ui_txt(8, 49, "DLY", 1); ui_txt(52, 49, "PAD 0", 1);
    ui_txt(10, 56, "L 20 BIT", 1); ui_txt(74, 56, "R 20 BIT", 1);
    for (int x = 8; x <= 72; x += 64) for (int y = 20; y < 44; y += 3) ui_px(x, y, 1);       /* LRCK edges */
}

/* 12 PIPELINE */
static void ui_block(int x, int y, int w, int h, const char *t, int inv) {
    ui_rect(x, y, x + w - 1, y + h - 1, inv, 1);
    int n = (int)strlen(t);
    ui_txt(x + (w - (n * 6 - 1)) / 2, y + (h - 7) / 2, t, !inv);
}
static void ui_arrow(int x0, int x1, int y, int right, int solid) {
    for (int x = x0; x <= x1; x++) if (solid || (x & 1)) ui_px(x, y, 1);
    if (right) { ui_px(x1 - 1, y - 1, 1); ui_px(x1 - 1, y + 1, 1); ui_px(x1 - 2, y - 2, 1); ui_px(x1 - 2, y + 2, 1); }
    else       { ui_px(x0 + 1, y - 1, 1); ui_px(x0 + 1, y + 1, 1); ui_px(x0 + 2, y - 2, 1); ui_px(x0 + 2, y + 2, 1); }
}
static void ui_page_pipe(const ui_t *u) {
    char line[28];
    ui_header(u, "PIPELINE");
    const int bw = 34, bh = 12, yt = 11, yb = 35;
    const int xs[3] = { 2, 43, 84 };
    int flow = u->lock;
    ui_block(xs[0], yt, bw, bh, "PADS", 0);
    ui_block(xs[1], yt, bw, bh, "CAPT", 0);
    ui_block(xs[2], yt, bw, bh, "FIFO", u->stalls_rx > 0);
    ui_arrow(xs[0] + bw, xs[1] - 1, yt + bh / 2, 1, flow);
    ui_arrow(xs[1] + bw, xs[2] - 1, yt + bh / 2, 1, flow);
    int ax = xs[2] + bw - 5;                                    /* down arrow FIFO -> PACK */
    for (int y = yt + bh; y < yb; y++) if (flow || (y & 1)) ui_px(ax, y, 1);
    ui_px(ax - 1, yb - 2, 1); ui_px(ax + 1, yb - 2, 1); ui_px(ax - 2, yb - 3, 1); ui_px(ax + 2, yb - 3, 1);
    ui_block(xs[2], yb, bw, bh, "PACK", 0);
    ui_block(xs[1], yb, bw, bh, "I2S", u->stalls_tx > 0);
    ui_block(xs[0], yb, bw, bh, "DAC", 0);
    ui_arrow(xs[2] - 6, xs[2] - 1, yb + bh / 2, 0, flow);
    ui_arrow(xs[1] - 6, xs[1] - 1, yb + bh / 2, 0, flow);
    snprintf(line, sizeof line, "%lu/S", (unsigned long)u->fps);
    ui_txt(2, yt + bh + 3, line, 1);
    ui_txt(47, yt + bh + 3, "PIO", 1);
    ui_rect(xs[2] + 2, yt + bh + 3, xs[2] + 24, yt + bh + 6, 0, 1);              /* capture FIFO fill */
    ui_rect(xs[2] + 2, yt + bh + 3, xs[2] + 2 + (int)(u->rx_lvl > 8 ? 8 : u->rx_lvl) * 22 / 8, yt + bh + 6, 1, 1);
    ui_txt(0, yb + bh + 2, "PCM5102", 1); ui_txt(47, yb + bh + 2, "PIO", 1); ui_txt(86, yb + bh + 2, "CORE1", 1);
    snprintf(line, sizeof line, "FIFO %lu %lu STALL %lu %lu", (unsigned long)u->rx_lvl, (unsigned long)u->tx_lvl,
             (unsigned long)u->stalls_rx, (unsigned long)u->stalls_tx);
    ui_txt(0, 57, line, 1);
}

/* 13 FIFO LOAD */
static void ui_trace(const uint8_t *v, int dotted) {
    for (int i = 1; i < FIFO_N; i++) {
        int y0 = 46 - v[i - 1] * 4, y1 = 46 - v[i] * 4;
        int lo = y0 < y1 ? y0 : y1, hi = y0 < y1 ? y1 : y0;
        for (int y = lo; y <= hi; y++) if (!dotted || (i & 1)) ui_px(10 + i, y, 1);
    }
}
static void ui_page_fifo(const ui_t *u) {
    char line[28];
    ui_header(u, "FIFO LOAD");
    ui_txt(0, 11, "8", 1); ui_txt(0, 43, "0", 1);
    for (int y = 13; y < 46; y += 4) ui_px(9, y, 1);
    for (int x = 9; x < 128; x++) ui_px(x, 46, 1);
    ui_trace(u->fifo_rx, 0); ui_trace(u->fifo_tx, 1);
    ui_txt(90, 11, "RX", 1); ui_line(106, 14, 120, 14);
    ui_txt(90, 19, "TX", 1); for (int x = 106; x <= 120; x += 2) ui_px(x, 22, 1);
    int pk = 0; for (int i = 0; i < FIFO_N; i++) if (u->fifo_rx[i] > pk) pk = u->fifo_rx[i];
    snprintf(line, sizeof line, "PEAK %d OF 8", pk);
    ui_txt(0, 50, line, 1);
    snprintf(line, sizeof line, "STALL RX %lu TX %lu", (unsigned long)u->stalls_rx, (unsigned long)u->stalls_tx);
    ui_txt(0, 57, line, 1);
}

/* 14 SAMPLE HISTOGRAM */
static void ui_page_hist(const ui_t *u) {
    char line[28];
    ui_header(u, "SAMPLE HIST");
    int d = u->dc_milli < 0 ? -u->dc_milli : u->dc_milli;
    snprintf(line, sizeof line, "DC %c%d.%03d  CLIP %lu", u->dc_milli < 0 ? '-' : '+', d / 1000, d % 1000,
             (unsigned long)u->clips);
    ui_txt(0, 11, line, 1);
    for (int i = 0; i < HIST_N; i++)
        for (int y = 52 - u->hist[i]; y < 52; y++) { ui_px(i * 2, y, 1); ui_px(i * 2 + 1, y, 1); }
    for (int x = 0; x < 128; x++) ui_px(x, 52, 1);
    ui_txt(0, 54, "-FS", 1); ui_txt(61, 54, "0", 1); ui_txt(104, 54, "+FS", 1);
}

/* 15 PHASE SCOPE: left on x, right on y, plus the correlation */
static void ui_page_phase(const ui_t *u) {
    char line[28];
    ui_header(u, "PHASE SCOPE");
    const int cx = 32, cy = 37;
    ui_rect(5, 11, 59, 63, 0, 1);
    for (int a = -26; a <= 26; a += 4) { ui_px(cx + a, cy, 1); ui_px(cx, cy + a, 1); }
    if (u->ph_ok) for (int i = 0; i < PH_N; i++) ui_px(cx + u->ph_x[i], cy - u->ph_y[i], 1);
    ui_txt(66, 12, "CORR", 1);
    ui_rect(66, 22, 122, 28, 0, 1);
    int pm = u->ph_ok ? u->corr_pm : 0;
    int mx = 94 + pm * 27 / 1000;
    ui_rect(mx - 1, 20, mx + 1, 30, 1, 1);
    ui_px(94, 21, 1); ui_px(94, 29, 1);
    ui_txt(66, 32, "-1", 1); ui_txt(92, 32, "0", 1); ui_txt(110, 32, "+1", 1);
    int a = pm < 0 ? -pm : pm;
    snprintf(line, sizeof line, "%c%d.%02d", pm < 0 ? '-' : '+', a / 1000, (a % 1000) / 10);
    ui_txt(66, 44, line, 1);
    ui_txt(66, 54, !u->ph_ok ? "NO SIGNAL" : pm > 980 ? "MONO" : pm > 300 ? "IN PHASE" : pm < -300 ? "OUT PHASE" : "WIDE", 1);
}

/* 16 WATERFALL: 4x4 ordered dither turns 16 intensity levels into dots */
static void ui_page_fall(const ui_t *u) {
    static const uint8_t bay[4][4] = { {0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5} };
    ui_header(u, "WATERFALL");
    for (int r = 0; r < FALL_ROWS; r++)
        for (int c = 0; c < FALL_COLS; c++) {
            int v = u->fall[r * FALL_COLS + c];
            for (int k = 0; k < 2; k++) {
                int x = c * 2 + k, y = 12 + r;
                if (v > bay[y & 3][x & 3]) ui_px(x, y, 1);
            }
        }
    ui_txt(0, 49, "0", 1); ui_txt(58, 49, "5K", 1); ui_txt(106, 49, "22K", 1);
    ui_txt(0, 57, "FREQ AXIS BENT", 1);
}

/* 17 TREND: last hour, one point every 28 s */
static void ui_chart(int y0, int y1, const int *v, int n, int lo, int hi) {
    ui_rect(0, y0, 127, y1, 0, 1);
    if (hi <= lo) hi = lo + 1;
    for (int i = 0; i < n; i++) {
        int x = TREND_N - n + i;
        int y = y1 - 1 - (v[i] - lo) * (y1 - y0 - 2) / (hi - lo);
        ui_px(x, y, 1);
    }
}
static void ui_page_trend(const ui_t *u) {
    char line[28], a[12], b[12];
    ui_header(u, "TREND 1H");
    int n = u->tr_n;
    int t[TREND_N], v[TREND_N], tlo = 100000, thi = -100000, vlo = 100000, vhi = -100000, vn = 0;
    for (int i = 0; i < n; i++) {
        int k = TREND_N - n + i;
        t[i] = u->tr_temp[k];
        if (t[i] < tlo) tlo = t[i];
        if (t[i] > thi) thi = t[i];
        v[i] = u->tr_vsys[k];
        if (v[i] > 0) { vn++; if (v[i] < vlo) vlo = v[i]; if (v[i] > vhi) vhi = v[i]; }
    }
    if (n) { ui_temp(a, sizeof a, t[n - 1]); ui_temp(b, sizeof b, thi); } else { snprintf(a, sizeof a, "--"); snprintf(b, sizeof b, "--"); }
    snprintf(line, sizeof line, "TEMP %s  MAX %s", a, b);
    ui_txt(0, 11, line, 1);
    if (n) ui_chart(19, 32, t, n, tlo < thi - 20 ? tlo : thi - 20, thi);          /* at least 2 C tall */
    else ui_rect(0, 19, 127, 32, 0, 1);
    if (vn) { ui_vsys(a, sizeof a, v[n - 1]); ui_vsys(b, sizeof b, vlo); } else { snprintf(a, sizeof a, "--"); snprintf(b, sizeof b, "--"); }
    snprintf(line, sizeof line, "VSYS %s  MIN %s", a, b);
    ui_txt(0, 36, line, 1);
    if (vn) {
        int vv[TREND_N];
        for (int i = 0; i < n; i++) vv[i] = v[i] > 0 ? v[i] : vlo;
        ui_chart(44, 57, vv, n, vlo, vhi > vlo + 200 ? vhi : vlo + 200);          /* at least 0.2 V tall */
    } else ui_rect(0, 44, 127, 57, 0, 1);
}


/* ---- signal quality ---- */
static int ui_popcount20(uint32_t m) { int n = 0; for (int i = 0; i < 20; i++) n += (m >> i) & 1; return n; }

enum { UQ_PASS, UQ_WARN, UQ_WAIT };                     /* verdict */
#define UQ_HIGH_BITS 0xFFF00u                          /* bits 19..8: a stuck one of these is a fault, not a quiet signal */

static bool ui_q_bits_bad(const ui_t *u)   { return u->bits_valid && (((~u->bits_l | ~u->bits_r) & UQ_HIGH_BITS) != 0); }
static bool ui_q_clock_bad(const ui_t *u)  { return u->q_ppm_ok && (u->q_ppm > 500 || u->q_ppm < -500); }
static bool ui_q_ratio_bad(const ui_t *u)  { return u->q_ratio100 && (u->q_ratio100 < 6390 || u->q_ratio100 > 6410); }
static bool ui_q_noise_bad(const ui_t *u)  { return u->q_noise_ok && !u->q_noise_zero && (u->q_noise_l10 > -800 || u->q_noise_r10 > -800); }

static int ui_q_verdict(const ui_t *u) {
    if (!u->lock) return UQ_WAIT;
    if (!(u->q_ppm_ok || u->bits_valid || u->q_noise_ok || u->q_bal_ok || u->q_dead)) return UQ_WAIT;   /* nothing measured yet */
    if (ui_q_clock_bad(u) || ui_q_ratio_bad(u) || ui_q_bits_bad(u) || ui_q_noise_bad(u) || u->q_glitch_recent || u->q_dead)
        return UQ_WARN;
    return UQ_PASS;
}

static void ui_qrow(int i, const char *label, const char *val, int state) {      /* state 0 = OK, 1 = WARN, 2 = no data */
    int y = 9 + i * 8;
    ui_txt(0, y, label, 1);
    ui_txt(40, y, val, 1);
    ui_txt(state == 1 ? 98 : 110, y, state == 0 ? "OK" : state == 1 ? "WARN" : "--", 1);
}

static void ui_page_qual(const ui_t *u) {
    char v[28];
    ui_header(u, "QUALITY");
    if (u->q_ratio100) snprintf(v, sizeof v, "BCK %d.%d", u->q_ratio100 / 100, (u->q_ratio100 % 100) / 10);
    else snprintf(v, sizeof v, "%s", u->lock ? "BCK --" : "NO LOCK");
    ui_qrow(0, "LOCK", v, !u->lock || ui_q_ratio_bad(u) ? 1 : u->q_ratio100 ? 0 : 2);
    if (u->q_ppm_ok) snprintf(v, sizeof v, "%c%d PPM", u->q_ppm < 0 ? '-' : '+', u->q_ppm < 0 ? -u->q_ppm : u->q_ppm);
    else snprintf(v, sizeof v, "WAIT");
    ui_qrow(1, "CLOCK", v, !u->q_ppm_ok ? 2 : ui_q_clock_bad(u));
    if (u->bits_valid) snprintf(v, sizeof v, "L%d R%d", ui_popcount20(u->bits_l), ui_popcount20(u->bits_r));
    else snprintf(v, sizeof v, "NEED SIG");
    ui_qrow(2, "BITS", v, !u->bits_valid ? 2 : ui_q_bits_bad(u));
    if (!u->q_noise_ok) snprintf(v, sizeof v, "NEED QUIET");
    else if (u->q_noise_zero) snprintf(v, sizeof v, "DIGITAL 0");
    else snprintf(v, sizeof v, "L%d R%d", u->q_noise_l10 / 10, u->q_noise_r10 / 10);
    ui_qrow(3, "NOISE", v, !u->q_noise_ok ? 2 : ui_q_noise_bad(u));
    snprintf(v, sizeof v, "%lu", (unsigned long)u->q_glitch);
    ui_qrow(4, "GLITCH", v, u->q_glitch_recent);
    if (u->q_dead) snprintf(v, sizeof v, "DEAD CH");
    else if (u->q_bal_ok) { int a = u->q_bal10 < 0 ? -u->q_bal10 : u->q_bal10; snprintf(v, sizeof v, "%c%d.%d DB", u->q_bal10 < 0 ? '-' : '+', a / 10, a % 10); }
    else snprintf(v, sizeof v, "NEED SIG");
    ui_qrow(5, "BAL", v, u->q_dead ? 1 : u->q_bal_ok ? 0 : 2);
    int vd = ui_q_verdict(u);
    if (vd == UQ_WARN) { ui_rect(0, 56, 127, 63, 1, 1); ui_txt(2, 57, "VERDICT  WARN", 0); }
    else ui_txt(2, 57, vd == UQ_PASS ? "VERDICT  PASS" : u->lock ? "VERDICT  MEASURING" : "VERDICT  NO SIGNAL", 1);
}

static void ui_page_bits(const ui_t *u) {
    char line[28];
    ui_header(u, "BIT ACTIVITY");
    for (int ch = 0; ch < 2; ch++) {
        uint32_t m = ch ? u->bits_r : u->bits_l;
        int y = 14 + ch * 16;
        ui_txt(0, y + 1, ch ? "R" : "L", 1);
        for (int i = 0; i < 20; i++) {
            int on = u->bits_valid ? (int)((m >> (19 - i)) & 1) : 0;
            ui_rect(10 + i * 5, y, 13 + i * 5, y + 8, on, 1);
            if (u->bits_valid && !on) ui_px(11 + i * 5, y + 4, 1), ui_px(12 + i * 5, y + 4, 1);   /* hollow = never toggled */
        }
    }
    ui_txt(10, 46, "MSB", 1); ui_txt(88, 46, "LSB", 1);
    if (!u->bits_valid) ui_txt(0, 57, "NEED A LOUDER SIGNAL", 1);
    else {
        int sl = 20 - ui_popcount20(u->bits_l), sr = 20 - ui_popcount20(u->bits_r);
        snprintf(line, sizeof line, "STUCK L %d  R %d", sl, sr);
        ui_txt(0, 57, line, 1);
    }
}


/* VU METER: two needle meters. 0 VU is VU_REF_DBFS (main.c); the scale runs -20 .. +3 VU over +-45 degrees. */
#define VU_MIN_10 (-200)
#define VU_MAX_10 (30)
static void ui_vu_polar(int cx, int piv, float r, float a, int *x, int *y) {
    *x = cx + (int)lroundf(r * sinf(a));
    *y = piv - (int)lroundf(r * cosf(a));
}
static float ui_vu_angle(int v10) {                      /* -45 .. +45 degrees in radians; pegs slightly past the ends */
    if (v10 < VU_MIN_10 - 5) v10 = VU_MIN_10 - 5;
    if (v10 > VU_MAX_10 + 5) v10 = VU_MAX_10 + 5;
    return ((float)(v10 - VU_MIN_10) / (float)(VU_MAX_10 - VU_MIN_10) * 90.0f - 45.0f) * 0.0174533f;
}
static void ui_vu_one(int cx, int v10, bool lamp, const char *name) {
    const int piv = 62;
    static const int ticks[] = { -200, -100, -50, 0, 30 };           /* -20 -10 -5 0 +3 VU */
    for (float v = -200; v <= 30; v += 3) {                          /* thin scale arc */
        int x, y; ui_vu_polar(cx, piv, 35.0f, ui_vu_angle((int)v), &x, &y); ui_px(x, y, 1);
    }
    for (unsigned i = 0; i < sizeof ticks / sizeof ticks[0]; i++) {
        float a = ui_vu_angle(ticks[i]);
        int x0, y0, x1, y1;
        ui_vu_polar(cx, piv, 35.0f, a, &x0, &y0);
        ui_vu_polar(cx, piv, ticks[i] == 0 ? 42.0f : 39.0f, a, &x1, &y1);
        ui_line(x0, y0, x1, y1);
    }
    for (float v = 0; v <= 30; v += 1) {                             /* red zone 0 .. +3 VU: a second, heavier arc */
        int x, y;
        ui_vu_polar(cx, piv, 37.0f, ui_vu_angle((int)v), &x, &y); ui_px(x, y, 1);
        ui_vu_polar(cx, piv, 38.0f, ui_vu_angle((int)v), &x, &y); ui_px(x, y, 1);
    }
    int zx, zy; ui_vu_polar(cx, piv, 48.0f, ui_vu_angle(0), &zx, &zy);
    ui_txt(zx - 2, zy - 3, "0", 1);                                  /* the 0 VU mark */
    float a = ui_vu_angle(v10);
    int nx, ny; ui_vu_polar(cx, piv, 33.0f, a, &nx, &ny);
    ui_line(cx, piv, nx, ny);
    ui_rect(cx - 3, piv, cx + 3, 63, 1, 1);                          /* pivot cover */
    ui_txt(cx - 29, 54, name, 1);
    ui_rect(cx - 29, 11, cx - 24, 16, lamp, 1);                      /* peak lamp (within 3 dB of full scale) */
}
/* shared scale for the two straight looks: -20 .. +3 VU over x = 14 .. 116 */
#define VU_X0 14
#define VU_X1 116
static int ui_vu_x(int v10) {
    if (v10 < VU_MIN_10) v10 = VU_MIN_10;
    if (v10 > VU_MAX_10) v10 = VU_MAX_10;
    return VU_X0 + (v10 - VU_MIN_10) * (VU_X1 - VU_X0) / (VU_MAX_10 - VU_MIN_10);
}
static void ui_vu_scale(int ybase) {                      /* ticks and numbers under a bar, 0 .. +3 in a heavier line */
    static const struct { int v; const char *t; int major; } sc[] = {
        { -200, "-20", 1 }, { -150, 0, 0 }, { -100, "-10", 1 }, { -70, 0, 0 }, { -50, "-5", 1 },
        { -30, 0, 0 }, { 0, "0", 1 }, { 30, "+3", 1 } };
    for (int x = VU_X0; x <= VU_X1; x++) ui_px(x, ybase, 1);
    for (int x = ui_vu_x(0); x <= VU_X1; x++) ui_px(x, ybase + 1, 1);            /* red zone */
    for (unsigned i = 0; i < sizeof sc / sizeof sc[0]; i++) {
        int x = ui_vu_x(sc[i].v);
        for (int y = ybase + 1; y <= ybase + (sc[i].major ? 3 : 2); y++) ui_px(x, y, 1);
        if (sc[i].t) ui_txt(x - ((int)strlen(sc[i].t) * 6 - 1) / 2, ybase + 5, sc[i].t, 1);
    }
}
/* look 0: edge meters. A vertical needle slides along a scale; a short marker holds the peak. */
static void ui_vu_edge(int y0, const char *name, int v10, int hold10, bool lamp) {
    ui_txt(0, y0 + 2, name, 1);
    int x = ui_vu_x(v10), xh = ui_vu_x(hold10);
    ui_line(x, y0 + 1, x, y0 + 10); ui_line(x + 1, y0 + 1, x + 1, y0 + 10);
    ui_px(x - 1, y0 + 10, 1); ui_px(x + 2, y0 + 10, 1);                          /* little foot so the needle reads as a pointer */
    ui_line(xh, y0, xh, y0 + 2);
    ui_rect(121, y0 + 1, 125, y0 + 5, lamp, 1);
    ui_vu_scale(y0 + 12);
}
static void ui_vu_look_edge(const ui_t *u) {
    ui_vu_edge(11, "L", u->vu_l10, u->vu_hold_l10, u->vu_pk_l);
    ui_vu_edge(37, "R", u->vu_r10, u->vu_hold_r10, u->vu_pk_r);
}
/* look 1: LED segments, one per dB, the peak-hold segment drawn hollow; readout in VU underneath */
static void ui_vu_led(int y0, const char *name, int v10, int hold10, bool lamp) {
    ui_txt(0, y0 + 1, name, 1);
    for (int i = 0; i < 23; i++) {
        int x = VU_X0 + i * (VU_X1 - VU_X0) / 23, w = 3;
        int lit = v10 > VU_MIN_10 + i * 10, red = i >= 20;
        int top = red ? y0 : y0 + 1, bot = red ? y0 + 8 : y0 + 7;
        if (lit) ui_rect(x, top, x + w - 1, bot, 1, 1);
        else ui_px(x + 1, y0 + 4, 1);
        int hi = (hold10 - VU_MIN_10) / 10;
        if (hold10 > VU_MIN_10 && hi == i && !lit) ui_rect(x, top, x + w - 1, bot, 0, 1);
    }
    ui_rect(121, y0 + 1, 125, y0 + 5, lamp, 1);
}
static void ui_vu_look_led(const ui_t *u) {
    char b[28];
    ui_vu_led(11, "L", u->vu_l10, u->vu_hold_l10, u->vu_pk_l);
    ui_vu_led(24, "R", u->vu_r10, u->vu_hold_r10, u->vu_pk_r);
    ui_vu_scale(37);
    int l = u->vu_l10 < 0 ? -u->vu_l10 : u->vu_l10, r = u->vu_r10 < 0 ? -u->vu_r10 : u->vu_r10;
    snprintf(b, sizeof b, "L %c%d.%d  R %c%d.%d VU", u->vu_l10 < 0 ? '-' : '+', l / 10, l % 10, u->vu_r10 < 0 ? '-' : '+', r / 10, r % 10);
    ui_txt((128 - (int)strlen(b) * 6) / 2, 56, b, 1);
}
/* look 2: the classic two needle meters */
static void ui_vu_look_needles(const ui_t *u) {
    ui_vu_one(32, u->vu_l10, u->vu_pk_l, "L");
    ui_vu_one(96, u->vu_r10, u->vu_pk_r, "R");
}
static void ui_page_vu(const ui_t *u) {
    ui_header(u, "VU METER");
    switch (u->vu_style) {
    default:
    case 0: ui_vu_look_edge(u);    break;
    case 1: ui_vu_look_led(u);     break;
    case 2: ui_vu_look_needles(u); break;
    }
}


/* GAMES menu (the games themselves are drawn by games.h while one runs) */
static void ui_page_game(const ui_t *u) {
    static const char *const names[4] = { "PONG", "BREAKOUT", "SNAKE", "TETRIS" };
    ui_header(u, "GAMES");
    for (int i = 0; i < 4; i++) {
        int y = 14 + i * 11, sel = (i == u->game_sel);
        char hi[12];
        if (i == 0) snprintf(hi, sizeof hi, "VS CPU"); else snprintf(hi, sizeof hi, "HI %ld", (long)u->game_hi[i]);
        if (sel) ui_rect(0, y - 2, 127, y + 8, 1, 1);
        ui_txt(sel ? 4 : 10, y, sel ? ">" : "", !sel);
        if (sel) ui_txt(10, y, names[i], 0); else ui_txt(10, y, names[i], 1);
        ui_txt(128 - 4 - (int)strlen(hi) * 6, y, hi, !sel);
    }
    ui_txt(0, 57, "TURN:PICK HOLD:PLAY", 1);
}

#if OLED_H > 64
#include "ui128.h"                       /* native 128 x 128 layouts of every page */
#else
static void u8_toast(const ui_t *u) { (void)u; }      /* 64-row panels: no group pop-up */
#endif

static void ui_draw(const ui_t *u) {
    char line[28], a[12];
#if OLED_H > 64
    ui128_draw(u);
    return;
#endif
    oled_clear();
    switch (u->page) {
    default:
    case PG_STATUS:
        ui_header(u, "STATUS");
        ui_big(12, u->lock ? "SIGNAL OK" : "NO SIGNAL");
        snprintf(line, sizeof line, "%lu.%lu KHZ", (unsigned long)(u->fps / 1000), (unsigned long)((u->fps % 1000) / 100));
        ui_big(30, line);
        snprintf(line, sizeof line, "BCK %lu.%02lu MHZ", (unsigned long)(u->bck_hz / 1000000),
                 (unsigned long)((u->bck_hz % 1000000) / 10000));
        ui_small(6, line);
        ui_stereo(7, u->bar_l, u->bar_r);
        break;

    case PG_LEVELS:
        ui_header(u, "LEVELS");
        ui_db(a, sizeof a, u->bar_l);
        snprintf(line, sizeof line, "L %s DB", a);
        ui_big(10, line);
        ui_wbar(3, u->bar_l);
        ui_db(a, sizeof a, u->bar_r);
        snprintf(line, sizeof line, "R %s DB", a);
        ui_big(34, line);
        ui_wbar(6, u->bar_r);
        break;

    case PG_PEAKS:
        ui_header(u, "PEAKS");
        ui_db(a, sizeof a, u->hold_l);
        snprintf(line, sizeof line, "PK L %s", a);
        ui_big(10, line);
        ui_db(a, sizeof a, u->hold_r);
        snprintf(line, sizeof line, "PK R %s", a);
        ui_big(28, line);
        snprintf(line, sizeof line, "CLIPS %lu", (unsigned long)u->clips);
        ui_small(6, line);
        ui_small(7, "HOLD:RESET");
        break;

    case PG_SCOPE:
        ui_header(u, u->scope_ch == 0 ? "SCOPE L" : u->scope_ch == 1 ? "SCOPE R" : "SCOPE L/R");
        if (u->scope_ch == 0)      ui_wave(u->scope_l, 36, 26);
        else if (u->scope_ch == 1) ui_wave(u->scope_r, 36, 26);
        else { ui_wave(u->scope_l, 21, 12); ui_wave(u->scope_r, 49, 12); }
        break;

    case PG_UPTIME:
        ui_header(u, "UPTIME");
        snprintf(line, sizeof line, "%lu:%02lu:%02lu", (unsigned long)(u->uptime_s / 3600),
                 (unsigned long)((u->uptime_s / 60) % 60), (unsigned long)(u->uptime_s % 60));
        ui_big(16, line);
        snprintf(line, sizeof line, "FRAMES/S %lu", (unsigned long)u->fps);
        ui_small(5, line);
        break;

    case PG_ERRORS:
        ui_header(u, "ERRORS");
        snprintf(line, sizeof line, "LOSS %lu", (unsigned long)u->lock_losses);
        ui_big(10, line);
        snprintf(line, sizeof line, "CLIPS %lu", (unsigned long)u->clips);
        ui_big(28, line);
        snprintf(line, sizeof line, "STALLS RX %lu TX %lu", (unsigned long)u->stalls_rx, (unsigned long)u->stalls_tx);
        ui_small(6, line);
        ui_small(7, "HOLD:RESET");
        break;

    case PG_TEMP:
        ui_header(u, "TEMP");
        ui_temp(a, sizeof a, u->temp_dc);
        snprintf(line, sizeof line, "%s C", a);
        ui_big(16, line);
        ui_temp(a, sizeof a, u->temp_max_dc);
        snprintf(line, sizeof line, "MAX %s C", a);
        ui_small(5, line);
        break;

    case PG_SUPPLY:
        ui_header(u, "SUPPLY");
        ui_vsys(a, sizeof a, u->vsys_mv);
        snprintf(line, sizeof line, "%s V", a);
        ui_big(12, line);
        ui_small(4, "VSYS");
        snprintf(line, sizeof line, "CPU %lu MHZ", (unsigned long)u->cpu_mhz);
        ui_small(5, line);
        snprintf(line, sizeof line, "FIFO BACKLOG %lu/8", (unsigned long)u->fifo_pk);
        ui_small(6, line);
        break;

    case PG_CPU:
        ui_header(u, "CPU");
        if (u->rebooting) {
            ui_big(16, "REBOOTING");
            snprintf(line, sizeof line, "TO %lu MHZ", (unsigned long)u->cpu_next_mhz);
            ui_big(36, line);
            break;
        }
        ui_small(1, u->cpu_mhz > 150 ? "OVERCLOCKED" : "RUNNING AT");
        snprintf(line, sizeof line, "%lu MHZ", (unsigned long)u->cpu_mhz);
        ui_big(16, line);
        snprintf(line, sizeof line, "SET TO %lu MHZ", (unsigned long)u->cpu_next_mhz);
        ui_small(5, line);
        ui_small(6, "TURN:PICK HOLD:SET");
        ui_small(7, "POWER CYCLE: 150");
        break;

    case PG_WORD:  ui_page_word(u);  break;
    case PG_I2S:   ui_page_i2s(u);   break;
    case PG_PIPE:  ui_page_pipe(u);  break;
    case PG_FIFO:  ui_page_fifo(u);  break;
    case PG_HIST:  ui_page_hist(u);  break;
    case PG_PHASE: ui_page_phase(u); break;
    case PG_FALL:  ui_page_fall(u);  break;
    case PG_TREND: ui_page_trend(u); break;
    case PG_VU:    ui_page_vu(u);    break;
    case PG_GAME:  ui_page_game(u);  break;
    case PG_QUAL:  ui_page_qual(u);  break;
    case PG_BITS:  ui_page_bits(u);  break;

    case PG_DEMO:
        ui_header(u, "DEMO MODE");
        ui_small(2, "STEPS THROUGH");
        ui_small(3, "EVERY PAGE");
        ui_small(5, "ANY PRESS STOPS");
        ui_small(7, "HOLD:START");
        break;

    case PG_AUDIO: {
        char b[14], l[24];
        ui_header(u, "AUDIO");
        ui_fx_text(u, PG_VOL, b);  snprintf(l, sizeof l, "VOL %s", b);  ui_small(1, l);
        ui_fx_text(u, PG_BAL, b);  snprintf(l, sizeof l, "BAL %s", b);  ui_small(2, l);
        ui_fx_text(u, PG_BASS, b); snprintf(l, sizeof l, "BASS %s", b); ui_small(3, l);
        ui_fx_text(u, PG_TREB, b); snprintf(l, sizeof l, "TREB %s", b); ui_small(4, l);
        ui_small(5, ui_ch_names[u->fx_chan]);
        ui_small(7, "HOLD:RESET");
        break;
    }
    case PG_VOL: case PG_BAL: case PG_BASS: case PG_TREB: case PG_CHAN: {
        char b[14];
        ui_header(u, u->page == PG_CHAN ? "CHANNELS" : ui_fx_title(u->page));
        ui_fx_text(u, u->page, b);
        ui_big(24, b);
        ui_small(6, u->edit ? "TURN:ADJUST" : "");
        ui_small(7, u->page == PG_CHAN ? "HOLD:NEXT" : u->edit ? "PRESS:DONE" : "HOLD:EDIT");
        break;
    }

    case PG_DISPLAY:
        ui_header(u, "DISPLAY");
        ui_small(2, "BRIGHTNESS");
        ui_big(28, ui_bright_names[u->bright]);
        ui_small(7, "HOLD:CHANGE");
        break;
    }
}

/* ---------------------------------------------------------------------------
 * Animated start-up splash: the title types itself in at 2x size, the subtitle lines
 * appear, a sine wave sweeps across the screen (noisy at first, then clean) and a
 * progress bar fills. One call draws the frame for "ms" milliseconds into the splash (0..SPLASH_MS),
 * so the timing does not depend on how long the OLED takes to refresh.
 * ------------------------------------------------------------------------- */
#define SPLASH_MS 4650                                   /* + 350 ms power-up wait = 5 s */

static void ui_text2(int x, int y, const char *s) {       /* 5x7 font at 2x, y in pixels */
    for (; *s && x <= 118; s++, x += 12) {
        const char *p = strchr(oled_chars, *s);
        const uint8_t *g = oled_font[p ? (p - oled_chars) : 0];
        for (int c = 0; c < 5; c++)
            for (int r = 0; r < 7; r++)
                if (g[c] >> r & 1)
                    for (int dx = 0; dx < 2; dx++)
                        for (int dy = 0; dy < 2; dy++) oled_pixel(x + c * 2 + dx, y + r * 2 + dy);
    }
}

/* typed-in text: the first n characters of s, laid out as if the whole string were there, centred */
static void ui_splash_typed(int y, const char *s, int n, int sc) {
    char buf[16];
    int len = (int)strlen(s);
    if (n > len) n = len;
    memcpy(buf, s, (size_t)n); buf[n] = 0;
    int x = (128 - (len * 6 * sc - sc)) / 2;
#if OLED_H > 64
    u8_txt(x, y, buf, sc, 1);
#else
    if (sc == 2) ui_text2(x, y, buf); else ui_txt(x, y, buf, 1);
#endif
}

static void ui_splash_frame(uint32_t ms) {
    if (ms > SPLASH_MS) ms = SPLASH_MS;
    float ft = (float)ms * 35.0f / (float)SPLASH_MS;       /* animation clock, 0..35 */
    oled_clear();

    int n1 = ft < 2.0f ? 0 : (int)((ft - 2.0f) * 1.5f) + 1;      /* YAMAHA, then CVP-210, then DAC RETROFIT, typed in */
    int n2 = ft < 7.0f ? 0 : (int)((ft - 7.0f) * 1.5f) + 1;
    int n3 = ft < 12.0f ? 0 : (int)((ft - 12.0f) * 2.0f) + 1;
#if OLED_H > 64
    ui_splash_typed(12, "YAMAHA", n1, 3);
    ui_splash_typed(38, "CVP-210", n2, 3);
    ui_splash_typed(66, "DAC RETROFIT", n3, 1);
    const int cy = 98, amax = 12, jmax = 4, bar_page = 15;
#else
    ui_splash_typed(1, "YAMAHA", n1, 2);
    ui_splash_typed(17, "CVP-210", n2, 2);
    ui_splash_typed(34, "DAC RETROFIT", n3, 1);
    const int cy = 49, amax = 4, jmax = 2, bar_page = 7;
#endif

    int xmax = (int)(ft * 128.0f / 28.0f); if (xmax > 128) xmax = 128;   /* wave revealed left to right */
    float amp = ft < 7.0f ? ft * (float)amax / 7.0f : (float)amax;
    int jit = jmax - (int)(ft / 6.0f); if (jit < 0) jit = 0;             /* noise that fades out */
    unsigned seed = ms / 50;                                             /* noise changes ~20 times a second */
    int prev = cy;
    for (int x = 0; x < xmax; x++) {
        unsigned h = (unsigned)x * 2654435761u + seed * 40503u; h ^= h >> 13; h *= 1274126177u; h ^= h >> 16;
        int noise = jit ? (int)(h % (2u * (unsigned)jit + 1u)) - jit : 0;
        int y = cy - (int)(amp * sinf((float)x * 0.22f - ft * 0.6f)) + noise;
        if (x == 0) prev = y;
        int lo = prev < y ? prev : y, hi = prev < y ? y : prev;
        for (int yy = lo; yy <= hi; yy++) oled_pixel(x, yy);
        prev = y;
    }
    oled_bar(bar_page, 6, 116, (int)((uint64_t)ms * 116u / SPLASH_MS));
}

#endif
