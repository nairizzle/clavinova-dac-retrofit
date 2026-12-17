#ifndef GAME_H
#define GAME_H
/*
 * PONG for the OLED, played with the rotary encoder. Pure game logic plus drawing with the ui.h pixel helpers;
 * main.c feeds it encoder clicks, button presses and the time.
 *
 *   turn = move your paddle (left), short press = pause / resume / play again, hold = quit
 *   you play the left paddle against the computer; first to PONG_WIN_SCORE wins
 */
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <stdio.h>

#define PONG_WIN_SCORE 7
#define PONG_SC        (OLED_H / 64)   /* 1 on a 128 x 64 screen, 2 on 128 x 128: scales paddle, steps and vertical speeds */
#define PONG_STEP      (4 * PONG_SC)   /* paddle pixels per encoder click */
#define PONG_INVERT    0          /* 1 = clockwise moves the paddle up */
#define PONG_PAD_H     (12 * PONG_SC)
#define PONG_FY0       9          /* playfield top (the line above is y = 8) */
#define PONG_FY1       (OLED_H - 2)    /* playfield bottom (the line below is the last row) */
#define PONG_PX_R      6.0f       /* player paddle front edge */
#define PONG_CX_L      122.0f     /* computer paddle front edge */

enum { GS_SERVE, GS_PLAY, GS_PAUSE, GS_OVER };

typedef struct {
    bool     active;
    int      state, prev_state;
    float    bx, by, vx, vy;              /* ball centre (px) and velocity (px/s) */
    float    ply, cpy;                    /* top of the player paddle / computer paddle */
    float    cp_aim;                      /* where on its paddle the computer tries to meet the ball */
    int      sp, sc, rally, serve_dir;    /* scores, hits in this rally, direction of the next serve (+1 = towards the computer) */
    float    serve_left_ms;
    uint32_t rng;
} pong_t;

static uint32_t pong_rand(pong_t *g) { g->rng ^= g->rng << 13; g->rng ^= g->rng >> 17; g->rng ^= g->rng << 5; return g->rng; }
static float pong_frand(pong_t *g, float lo, float hi) { return lo + (hi - lo) * (float)(pong_rand(g) & 0xFFFFu) / 65535.0f; }
static float pong_clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }

static void pong_serve(pong_t *g, int dir) {
    g->bx = 64.0f; g->by = (PONG_FY0 + PONG_FY1) / 2.0f; g->vx = 0; g->vy = 0;
    g->rally = 0; g->serve_dir = dir; g->serve_left_ms = 900.0f; g->state = GS_SERVE;
    g->cp_aim = pong_frand(g, -4.0f, 4.0f);
}

static void pong_start(pong_t *g, uint32_t seed) {
    if (g->rng == 0) g->rng = seed | 1u;
    g->active = true; g->sp = g->sc = 0;
    g->ply = g->cpy = (PONG_FY0 + PONG_FY1 + 1 - PONG_PAD_H) / 2.0f;
    pong_serve(g, (pong_rand(g) & 1) ? 1 : -1);
}

static void pong_move(pong_t *g, int clicks) {
    if (g->state == GS_PAUSE || g->state == GS_OVER) return;
    g->ply = pong_clampf(g->ply + (float)(PONG_INVERT ? -clicks : clicks) * PONG_STEP, PONG_FY0, PONG_FY1 + 1 - PONG_PAD_H);
}

static void pong_press(pong_t *g) {           /* short press */
    if (g->state == GS_PLAY || g->state == GS_SERVE) { g->prev_state = g->state; g->state = GS_PAUSE; }
    else if (g->state == GS_PAUSE) g->state = g->prev_state;
    else if (g->state == GS_OVER) { g->sp = g->sc = 0; pong_serve(g, (pong_rand(g) & 1) ? 1 : -1); }
}

static void pong_point(pong_t *g, bool player_scored) {
    if (player_scored) g->sp++; else g->sc++;
    if (g->sp >= PONG_WIN_SCORE || g->sc >= PONG_WIN_SCORE) { g->state = GS_OVER; g->vx = g->vy = 0; return; }
    pong_serve(g, player_scored ? 1 : -1);   /* the ball goes to the side that conceded */
}

static void pong_sub(pong_t *g, float dt) {  /* one physics step, dt in seconds, at most about 8 ms */
    g->bx += g->vx * dt; g->by += g->vy * dt;
    if (g->by - 1.5f < PONG_FY0)     { g->by = PONG_FY0 + 1.5f;     g->vy = fabsf(g->vy); }
    if (g->by + 1.5f > PONG_FY1 + 1) { g->by = PONG_FY1 + 1 - 1.5f; g->vy = -fabsf(g->vy); }

    /* computer paddle: follows the ball while it is coming, drifts to the middle otherwise; speed grows with the rally */
    float want = (g->vx > 0 && g->bx > 40.0f) ? g->by + g->cp_aim : (PONG_FY0 + PONG_FY1) / 2.0f;
    float spd = (44.0f + 1.5f * (float)(g->rally > 10 ? 10 : g->rally)) * dt * (float)PONG_SC;
    float d = pong_clampf(want - (g->cpy + PONG_PAD_H / 2.0f), -spd, spd);
    g->cpy = pong_clampf(g->cpy + d, PONG_FY0, PONG_FY1 + 1 - PONG_PAD_H);

    if (g->vx < 0 && g->bx - 1.5f <= PONG_PX_R && g->bx - 1.5f > PONG_PX_R - 5.0f &&
        g->by + 1.5f >= g->ply && g->by - 1.5f <= g->ply + PONG_PAD_H) {                    /* player hit */
        float h = pong_clampf((g->by - (g->ply + PONG_PAD_H / 2.0f)) / (PONG_PAD_H / 2.0f), -1.2f, 1.2f);
        float sp = pong_clampf(fabsf(g->vx) + 5.0f, 60.0f, 130.0f);
        g->vx = sp; g->vy = h * 60.0f * (float)PONG_SC; g->bx = PONG_PX_R + 1.5f; g->rally++;
        float miss = 0.06f + 0.015f * (float)g->rally;                   /* the computer sometimes misjudges, more so in long rallies */
        if (miss > 0.35f) miss = 0.35f;
        if (pong_frand(g, 0.0f, 1.0f) < miss) g->cp_aim = ((pong_rand(g) & 1) ? 1.0f : -1.0f) * (PONG_PAD_H / 2.0f + 4.0f);
        else g->cp_aim = pong_frand(g, -5.0f, 5.0f);
    } else if (g->vx > 0 && g->bx + 1.5f >= PONG_CX_L && g->bx + 1.5f < PONG_CX_L + 5.0f &&
               g->by + 1.5f >= g->cpy && g->by - 1.5f <= g->cpy + PONG_PAD_H) {            /* computer hit */
        float h = pong_clampf((g->by - (g->cpy + PONG_PAD_H / 2.0f)) / (PONG_PAD_H / 2.0f), -1.2f, 1.2f);
        float sp = pong_clampf(fabsf(g->vx) + 5.0f, 60.0f, 130.0f);
        g->vx = -sp; g->vy = h * 60.0f * (float)PONG_SC; g->bx = PONG_CX_L - 1.5f; g->rally++;
    } else if (g->bx < -2.0f) pong_point(g, false);
    else if (g->bx > 130.0f)  pong_point(g, true);
}

static void pong_step(pong_t *g, uint32_t dt_ms) {
    if (g->state == GS_PAUSE || g->state == GS_OVER) return;
    if (dt_ms > 60) dt_ms = 60;
    if (g->state == GS_SERVE) {
        g->serve_left_ms -= (float)dt_ms;
        if (g->serve_left_ms <= 0) {
            g->vx = 60.0f * (float)g->serve_dir; g->vy = pong_frand(g, -35.0f, 35.0f) * (float)PONG_SC; g->state = GS_PLAY;
        }
        return;
    }
    float left = (float)dt_ms / 1000.0f;
    while (left > 0 && g->state == GS_PLAY) {
        float dt = left > 0.008f ? 0.008f : left;
        pong_sub(g, dt); left -= dt;
    }
}

static void pong_box(int x0, int y0, int x1, int y1) {
    ui_rect(x0, y0, x1, y1, 1, 0); ui_rect(x0, y0, x1, y1, 0, 1);
}
static void pong_ctext(int y, const char *s) { ui_txt((128 - ((int)strlen(s) * 6 - 1)) / 2, y, s, 1); }

static void pong_draw(const pong_t *g) {
    char b[12];
    oled_clear();
    for (int x = 0; x < 128; x++) { ui_px(x, 8, 1); ui_px(x, OLED_H - 1, 1); }
    snprintf(b, sizeof b, "YOU %d", g->sp); ui_txt(2, 0, b, 1);
    snprintf(b, sizeof b, "CPU %d", g->sc); ui_txt(128 - 2 - (int)strlen(b) * 6, 0, b, 1);
    for (int y = PONG_FY0 + 1; y < PONG_FY1; y += 5) { ui_px(64, y, 1); ui_px(64, y + 1, 1); }
    ui_rect(3, (int)(g->ply + 0.5f), 5, (int)(g->ply + 0.5f) + PONG_PAD_H - 1, 1, 1);
    ui_rect(122, (int)(g->cpy + 0.5f), 124, (int)(g->cpy + 0.5f) + PONG_PAD_H - 1, 1, 1);
    if (g->state != GS_OVER) ui_rect((int)(g->bx + 0.5f) - 1, (int)(g->by + 0.5f) - 1, (int)(g->bx + 0.5f) + 1, (int)(g->by + 0.5f) + 1, 1, 1);
    if (g->state == GS_PAUSE) {
        pong_box(8, 22 + (OLED_H - 64) / 2, 119, 44 + (OLED_H - 64) / 2);
        pong_ctext(26 + (OLED_H - 64) / 2, "PAUSED"); pong_ctext(35 + (OLED_H - 64) / 2, "PUSH:GO HOLD:QUIT");
    } else if (g->state == GS_OVER) {
        pong_box(14, 20 + (OLED_H - 64) / 2, 113, 50 + (OLED_H - 64) / 2);
        pong_ctext(24 + (OLED_H - 64) / 2, g->sp > g->sc ? "YOU WIN" : "CPU WINS");
        pong_ctext(33 + (OLED_H - 64) / 2, "PUSH:AGAIN"); pong_ctext(41 + (OLED_H - 64) / 2, "HOLD:QUIT");
    }
}
#endif
