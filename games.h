#ifndef GAMES_H
#define GAMES_H
/*
 * Games for the OLED, played with the rotary encoder: PONG (game.h), BREAKOUT, SNAKE and TETRIS.
 * Pure game logic plus drawing with the ui.h pixel helpers. main.c feeds it encoder clicks, button presses and time.
 * Include after ui.h.
 *
 *   turn = move / steer          short press = pause / resume / play again (Tetris: rotate)
 *   hold = quit                  (Tetris: hold = pause, hold again = quit; push + turn = soft drop)
 *
 * High scores are kept in RAM and are lost at power-off.
 */
#include "game.h"

enum { GM_PONG, GM_BREAKOUT, GM_SNAKE, GM_TETRIS, GM_N };

static uint32_t gm_rand(uint32_t *s) { *s ^= *s << 13; *s ^= *s >> 17; *s ^= *s << 5; return *s; }
static float gm_frand(uint32_t *s, float lo, float hi) { return lo + (hi - lo) * (float)(gm_rand(s) & 0xFFFFu) / 65535.0f; }
static void gm_toggle_pause(int *state, int *prev) {
    if (*state == GS_PLAY || *state == GS_SERVE) { *prev = *state; *state = GS_PAUSE; }
    else if (*state == GS_PAUSE) *state = *prev;
}
static void gm_overlay(const char *l1, const char *l2, const char *l3) {
    int n = l3 ? 3 : 2;
    int y0 = (l3 ? 18 : 22) + (OLED_H - 64) / 2, y1 = y0 + (l3 ? 31 : 22);
    ui_rect(8, y0, 119, y1, 1, 0); ui_rect(8, y0, 119, y1, 0, 1);
    pong_ctext(y0 + 4, l1); pong_ctext(y0 + 14, l2);
    if (n == 3) pong_ctext(y0 + 22, l3);
}
static void gm_ball(int x, int y) { ui_rect(x - 1, y - 1, x + 1, y + 1, 1, 1); }

/* ====================================================================== BREAKOUT ====================================================================== */
#define BRK_ROWS    (OLED_H > 64 ? 11 : 5)
#define BRK_COLS    16
#define BRK_PAD_Y   (OLED_H - 4)
#define BRK_STEP    6               /* paddle pixels per encoder click */
#define BRK_LIVES   3

typedef struct {
    int      state, prev_state;
    uint16_t rows[11];              /* bit c set = brick present (BRK_ROWS used) */
    int      left;                  /* bricks left */
    float    px; int pw;            /* paddle left edge, width */
    float    bx, by, vx, vy, speed;
    int      score, lives, level, removed;
    float    serve_ms;
    uint32_t rng;
} brk_t;

static void brk_fill(brk_t *g) {
    for (int r = 0; r < BRK_ROWS; r++) g->rows[r] = 0xFFFFu;
    g->left = BRK_ROWS * BRK_COLS;
}
static void brk_serve(brk_t *g) {
    g->state = GS_SERVE; g->serve_ms = 900.0f;
    g->vx = g->vy = 0; g->bx = g->px + g->pw / 2.0f; g->by = BRK_PAD_Y - 2.0f;
}
static void brk_speed(brk_t *g) { g->speed = 68.0f + 6.0f * (float)(g->level - 1) + 0.35f * (float)g->removed; if (g->speed > 130.0f) g->speed = 130.0f; }
static void brk_start(brk_t *g, uint32_t seed) {
    if (g->rng == 0) g->rng = seed | 1u;
    g->score = 0; g->lives = BRK_LIVES; g->level = 1; g->removed = 0; g->pw = 24; g->px = (128 - g->pw) / 2.0f;
    brk_fill(g); brk_speed(g); brk_serve(g);
}
static void brk_move(brk_t *g, int clicks) {
    if (g->state == GS_PAUSE || g->state == GS_OVER) return;
    g->px += (float)(clicks * BRK_STEP);
    if (g->px < 0) g->px = 0;
    if (g->px > 128 - g->pw) g->px = (float)(128 - g->pw);
}
static void brk_aim(brk_t *g, float a) {          /* a = angle from straight up, radians */
    g->vx = g->speed * sinf(a); g->vy = -g->speed * cosf(a);
}
static bool brk_hit(brk_t *g, float x, float y) {   /* does the 3x3 ball at x,y touch a brick? removes it */
    for (int k = 0; k < 4; k++) {
        float cx = x + ((k & 1) ? 1.4f : -1.4f), cy = y + ((k & 2) ? 1.4f : -1.4f);
        if (cy < 12.0f || cx < 0) continue;
        int c = (int)(cx / 8.0f), r = (int)((cy - 12.0f) / 5.0f);
        if (c >= BRK_COLS || r >= BRK_ROWS) continue;
        if (g->rows[r] >> c & 1u) {
            g->rows[r] &= (uint16_t)~(1u << c);
            g->left--; g->removed++; g->score += ((BRK_ROWS - r) * 50 + BRK_ROWS / 2) / BRK_ROWS;
            brk_speed(g);
            return true;
        }
    }
    return false;
}
static void brk_renorm(brk_t *g) {
    float m = sqrtf(g->vx * g->vx + g->vy * g->vy);
    if (m > 1.0f) { g->vx *= g->speed / m; g->vy *= g->speed / m; }
}
static void brk_sub(brk_t *g, float dt) {
    float nx = g->bx + g->vx * dt;
    if (nx < 2.5f) { nx = 2.5f; g->vx = fabsf(g->vx); }
    if (nx > 125.5f) { nx = 125.5f; g->vx = -fabsf(g->vx); }
    if (brk_hit(g, nx, g->by)) { g->vx = -g->vx; nx = g->bx; brk_renorm(g); }
    g->bx = nx;
    float ny = g->by + g->vy * dt;
    if (ny < 11.5f) { ny = 11.5f; g->vy = fabsf(g->vy); }
    if (brk_hit(g, g->bx, ny)) { g->vy = -g->vy; ny = g->by; brk_renorm(g); }
    g->by = ny;
    if (g->vy > 0 && g->by + 1.5f >= BRK_PAD_Y && g->by - 1.5f <= BRK_PAD_Y + 2 && g->bx >= g->px - 1.5f && g->bx <= g->px + g->pw + 1.5f) {
        float h = (g->bx - (g->px + g->pw / 2.0f)) / (g->pw / 2.0f + 1.5f);
        if (h < -1) h = -1;
        if (h > 1) h = 1;
        brk_aim(g, h * 1.0f);
        g->by = BRK_PAD_Y - 1.6f;
    }
    if (g->left == 0) {                                       /* cleared: next level, faster, narrower paddle */
        g->level++; g->removed = 0; g->pw = g->pw > 14 ? g->pw - 2 : 14; brk_fill(g); brk_speed(g); brk_serve(g);
        if (g->px > 128 - g->pw) g->px = (float)(128 - g->pw);
    } else if (g->by > (float)OLED_H + 2.0f) {
        if (--g->lives <= 0) { g->state = GS_OVER; g->vx = g->vy = 0; }
        else brk_serve(g);
    }
}
static void brk_step(brk_t *g, uint32_t dt_ms) {
    if (g->state == GS_PAUSE || g->state == GS_OVER) return;
    if (dt_ms > 60) dt_ms = 60;
    if (g->state == GS_SERVE) {
        g->bx = g->px + g->pw / 2.0f; g->by = BRK_PAD_Y - 2.0f;
        g->serve_ms -= (float)dt_ms;
        if (g->serve_ms <= 0) { brk_aim(g, gm_frand(&g->rng, -0.5f, 0.5f)); g->state = GS_PLAY; }
        return;
    }
    float left = (float)dt_ms / 1000.0f;
    while (left > 0 && g->state == GS_PLAY) {
        float dt = left > 0.008f ? 0.008f : left;
        brk_sub(g, dt); left -= dt;
    }
}
static void brk_press(brk_t *g, uint32_t seed) {
    if (g->state == GS_OVER) brk_start(g, seed); else gm_toggle_pause(&g->state, &g->prev_state);
}
static void brk_draw(const brk_t *g) {
    char b[16];
    oled_clear();
    snprintf(b, sizeof b, "SCORE %d", g->score); ui_txt(0, 0, b, 1);
    snprintf(b, sizeof b, "LIVES %d", g->lives); ui_txt(128 - (int)strlen(b) * 6, 0, b, 1);
    for (int x = 0; x < 128; x++) ui_px(x, 9, 1);
    for (int r = 0; r < BRK_ROWS; r++)
        for (int c = 0; c < BRK_COLS; c++)
            if (g->rows[r] >> c & 1u) ui_rect(c * 8 + 1, 12 + r * 5, c * 8 + 6, 12 + r * 5 + 3, 1, 1);
    ui_rect((int)(g->px + 0.5f), BRK_PAD_Y, (int)(g->px + 0.5f) + g->pw - 1, BRK_PAD_Y + 1, 1, 1);
    if (g->state != GS_OVER) gm_ball((int)(g->bx + 0.5f), (int)(g->by + 0.5f));
    if (g->state == GS_PAUSE) gm_overlay("PAUSED", "PUSH:GO HOLD:QUIT", NULL);
    else if (g->state == GS_OVER) { snprintf(b, sizeof b, "SCORE %d", g->score); gm_overlay("GAME OVER", b, "PUSH:AGAIN"); }
}

/* ======================================================================= SNAKE ======================================================================= */
#define SNK_W   31
#define SNK_H   ((OLED_H - 11) / 4)     /* 13 rows on 64, 29 on 128 */
#define SNK_N   (SNK_W * SNK_H)
#define SNK_OX  2                    /* pixel origin of cell 0,0 */
#define SNK_OY  11

typedef struct {
    int      state, prev_state;
    uint8_t  sx[SNK_N], sy[SNK_N];   /* ring buffer, segment i (0 = head) is at index (head - i) mod SNK_N */
    int      head, len, dir, pend;   /* dir: 0 right, 1 down, 2 left, 3 up; turning right = +1 */
    int      fx, fy, score;
    float    acc_ms;
    uint32_t rng;
} snk_t;

static int snk_ix(const snk_t *g, int i) { return (g->head - i + SNK_N * 2) % SNK_N; }
static bool snk_on(const snk_t *g, int x, int y, int upto) {
    for (int i = 0; i < upto; i++) { int k = snk_ix(g, i); if (g->sx[k] == x && g->sy[k] == y) return true; }
    return false;
}
static void snk_food(snk_t *g) {
    for (int tries = 0; tries < 500; tries++) {
        int x = (int)(gm_rand(&g->rng) % SNK_W), y = (int)(gm_rand(&g->rng) % SNK_H);
        if (!snk_on(g, x, y, g->len)) { g->fx = x; g->fy = y; return; }
    }
    for (int y = 0; y < SNK_H; y++) for (int x = 0; x < SNK_W; x++) if (!snk_on(g, x, y, g->len)) { g->fx = x; g->fy = y; return; }
}
static void snk_start(snk_t *g, uint32_t seed) {
    if (g->rng == 0) g->rng = seed | 1u;
    g->len = 3; g->head = 2; g->dir = 0; g->pend = 0; g->score = 0; g->acc_ms = 0; g->state = GS_PLAY;
    for (int i = 0; i < 3; i++) { g->sx[i] = (uint8_t)(10 + i); g->sy[i] = SNK_H / 2; }
    snk_food(g);
}
static void snk_move(snk_t *g, int clicks) {
    if (g->state != GS_PLAY) return;
    g->pend += clicks;
    if (g->pend > 2) g->pend = 2;
    if (g->pend < -2) g->pend = -2;
}
static int snk_interval(const snk_t *g) { int v = 200 - 4 * g->score; return v < 80 ? 80 : v; }
static void snk_tick(snk_t *g) {
    if (g->pend > 0) { g->dir = (g->dir + 1) & 3; g->pend--; }
    else if (g->pend < 0) { g->dir = (g->dir + 3) & 3; g->pend++; }
    static const int dx[4] = { 1, 0, -1, 0 }, dy[4] = { 0, 1, 0, -1 };
    int h = snk_ix(g, 0);
    int nx = g->sx[h] + dx[g->dir], ny = g->sy[h] + dy[g->dir];
    if (nx < 0 || ny < 0 || nx >= SNK_W || ny >= SNK_H) { g->state = GS_OVER; return; }
    bool eat = (nx == g->fx && ny == g->fy);
    if (snk_on(g, nx, ny, eat ? g->len : g->len - 1)) { g->state = GS_OVER; return; }
    g->head = (g->head + 1) % SNK_N;
    g->sx[g->head] = (uint8_t)nx; g->sy[g->head] = (uint8_t)ny;
    if (eat) {
        g->len++; g->score++;
        if (g->len >= SNK_N) { g->state = GS_OVER; return; }
        snk_food(g);
    }
}
static void snk_step(snk_t *g, uint32_t dt_ms) {
    if (g->state != GS_PLAY) return;
    if (dt_ms > 100) dt_ms = 100;
    g->acc_ms += (float)dt_ms;
    int iv = snk_interval(g);
    while (g->acc_ms >= (float)iv && g->state == GS_PLAY) { g->acc_ms -= (float)iv; snk_tick(g); }
}
static void snk_press(snk_t *g, uint32_t seed) {
    if (g->state == GS_OVER) snk_start(g, seed); else gm_toggle_pause(&g->state, &g->prev_state);
}
static void snk_draw(const snk_t *g, int hi) {
    char b[16];
    oled_clear();
    snprintf(b, sizeof b, "SCORE %d", g->score); ui_txt(0, 0, b, 1);
    snprintf(b, sizeof b, "HI %d", hi > g->score ? hi : g->score); ui_txt(128 - (int)strlen(b) * 6, 0, b, 1);
    ui_rect(0, 9, 127, OLED_H - 1, 0, 1);
    for (int i = 0; i < g->len; i++) {
        int k = snk_ix(g, i), x = SNK_OX + g->sx[k] * 4, y = SNK_OY + g->sy[k] * 4;
        ui_rect(x, y, x + 2, y + 2, 1, 1);
        if (i + 1 < g->len) {                                  /* join to the next segment */
            int k2 = snk_ix(g, i + 1);
            int cx = SNK_OX + (g->sx[k] < g->sx[k2] ? g->sx[k] : g->sx[k2]) * 4, cy = SNK_OY + (g->sy[k] < g->sy[k2] ? g->sy[k] : g->sy[k2]) * 4;
            if (g->sy[k] == g->sy[k2]) { for (int d = 0; d < 3; d++) ui_px(cx + 3, cy + d, 1); }
            else { for (int d = 0; d < 3; d++) ui_px(cx + d, cy + 3, 1); }
        }
    }
    int fx = SNK_OX + g->fx * 4 + 1, fy = SNK_OY + g->fy * 4 + 1;
    ui_px(fx, fy - 1, 1); ui_px(fx - 1, fy, 1); ui_px(fx + 1, fy, 1); ui_px(fx, fy + 1, 1);
    if (g->state == GS_PAUSE) gm_overlay("PAUSED", "PUSH:GO HOLD:QUIT", NULL);
    else if (g->state == GS_OVER) { snprintf(b, sizeof b, "SCORE %d", g->score); gm_overlay("GAME OVER", b, "PUSH:AGAIN"); }
}

/* ======================================================================= TETRIS ====================================================================== */
#define TET_COLS 10
#define TET_CELL (OLED_H > 64 ? 6 : 4)
#define TET_ROWS (OLED_H / TET_CELL)     /* 16 on 64, 21 on 128 */
#define TET_BX   (OLED_H > 64 ? 8 : 18)  /* board left edge in pixels */
#define TET_CLEAR_MS 200

typedef struct {
    int      state, prev_state;
    uint16_t rows[TET_ROWS];         /* bit x = filled */
    int      piece, rot, x, y;       /* piece 0..6, rotation 0..3, position of the 4x4 box */
    int      next, bag[7], bag_n;
    float    acc_ms, clear_ms;
    int      score, lines, level;
    uint32_t full;                   /* rows being cleared (bit r), while clear_ms > 0 */
    uint32_t rng;
} tet_t;

static const uint8_t tet_base[7][4][2] = {      /* x, y in a 4x4 box */
    { {0,1}, {1,1}, {2,1}, {3,1} },   /* I */
    { {1,0}, {2,0}, {1,1}, {2,1} },   /* O */
    { {0,1}, {1,1}, {2,1}, {1,0} },   /* T */
    { {1,0}, {2,0}, {0,1}, {1,1} },   /* S */
    { {0,0}, {1,0}, {1,1}, {2,1} },   /* Z */
    { {0,0}, {0,1}, {1,1}, {2,1} },   /* J */
    { {2,0}, {0,1}, {1,1}, {2,1} },   /* L */
};
static void tet_cells(int piece, int rot, int out[4][2]) {
    for (int i = 0; i < 4; i++) {
        int x = tet_base[piece][i][0], y = tet_base[piece][i][1];
        for (int r = 0; r < (piece == 1 ? 0 : rot); r++) { int nx = 3 - y, ny = x; x = nx; y = ny; }
        out[i][0] = x; out[i][1] = y;
    }
}
static bool tet_fits(const tet_t *g, int piece, int rot, int px, int py) {
    int c[4][2]; tet_cells(piece, rot, c);
    for (int i = 0; i < 4; i++) {
        int x = px + c[i][0], y = py + c[i][1];
        if (x < 0 || x >= TET_COLS || y >= TET_ROWS) return false;
        if (y >= 0 && (g->rows[y] >> x & 1u)) return false;
    }
    return true;
}
static int tet_draw_piece(tet_t *g) {               /* next piece from the 7-bag */
    if (g->bag_n == 0) {
        for (int i = 0; i < 7; i++) g->bag[i] = i;
        for (int i = 6; i > 0; i--) { int j = (int)(gm_rand(&g->rng) % (uint32_t)(i + 1)); int t = g->bag[i]; g->bag[i] = g->bag[j]; g->bag[j] = t; }
        g->bag_n = 7;
    }
    return g->bag[--g->bag_n];
}
static void tet_spawn(tet_t *g) {
    g->piece = g->next; g->next = tet_draw_piece(g);
    g->rot = 0; g->x = 3; g->y = 0; g->acc_ms = 0;
    if (!tet_fits(g, g->piece, g->rot, g->x, g->y)) g->state = GS_OVER;
}
static void tet_start(tet_t *g, uint32_t seed) {
    if (g->rng == 0) g->rng = seed | 1u;
    memset(g->rows, 0, sizeof g->rows);
    g->score = 0; g->lines = 0; g->level = 1; g->bag_n = 0; g->clear_ms = 0; g->full = 0;
    g->next = tet_draw_piece(g); g->state = GS_PLAY; tet_spawn(g);
}
static int tet_interval(const tet_t *g) { int v = 800 - 70 * (g->level - 1); return v < 120 ? 120 : v; }
static void tet_move(tet_t *g, int clicks) {
    if (g->state != GS_PLAY || g->clear_ms > 0) return;
    int d = clicks > 0 ? 1 : -1;
    for (int i = 0; i < (clicks > 0 ? clicks : -clicks); i++)
        if (tet_fits(g, g->piece, g->rot, g->x + d, g->y)) g->x += d;
}
static void tet_rotate(tet_t *g) {
    if (g->state != GS_PLAY || g->clear_ms > 0) return;
    int nr = (g->rot + 1) & 3;
    static const int kick[5] = { 0, -1, 1, -2, 2 };
    for (int k = 0; k < 5; k++)
        if (tet_fits(g, g->piece, nr, g->x + kick[k], g->y)) { g->rot = nr; g->x += kick[k]; return; }
}
static void tet_lock(tet_t *g) {
    int c[4][2]; tet_cells(g->piece, g->rot, c);
    for (int i = 0; i < 4; i++) { int y = g->y + c[i][1], x = g->x + c[i][0]; if (y >= 0 && y < TET_ROWS) g->rows[y] |= (uint16_t)(1u << x); }
    g->full = 0;
    for (int r = 0; r < TET_ROWS; r++) if (g->rows[r] == (1u << TET_COLS) - 1u) g->full |= (1u << r);
    if (g->full) g->clear_ms = (float)TET_CLEAR_MS; else tet_spawn(g);
}
static void tet_drop(tet_t *g, int clicks) {         /* push + turn: soft drop one row per click */
    if (g->state != GS_PLAY || g->clear_ms > 0) return;
    for (int i = 0; i < (clicks > 0 ? clicks : -clicks); i++) {
        if (tet_fits(g, g->piece, g->rot, g->x, g->y + 1)) { g->y++; g->score++; g->acc_ms = 0; }
        else { tet_lock(g); break; }
    }
}
static void tet_finish_clear(tet_t *g) {
    int n = 0, w = TET_ROWS - 1;
    uint16_t out[TET_ROWS] = {0};
    for (int r = TET_ROWS - 1; r >= 0; r--) { if (g->full >> r & 1u) n++; else out[w--] = g->rows[r]; }
    memcpy(g->rows, out, sizeof out);
    static const int pts[5] = { 0, 100, 300, 500, 800 };
    g->score += pts[n > 4 ? 4 : n] * g->level; g->lines += n; g->level = g->lines / 10 + 1;
    g->full = 0; tet_spawn(g);
}
static void tet_step(tet_t *g, uint32_t dt_ms) {
    if (g->state != GS_PLAY) return;
    if (dt_ms > 100) dt_ms = 100;
    if (g->clear_ms > 0) { g->clear_ms -= (float)dt_ms; if (g->clear_ms <= 0) { g->clear_ms = 0; tet_finish_clear(g); } return; }
    g->acc_ms += (float)dt_ms;
    int iv = tet_interval(g);
    while (g->acc_ms >= (float)iv && g->state == GS_PLAY && g->clear_ms <= 0) {
        g->acc_ms -= (float)iv;
        if (tet_fits(g, g->piece, g->rot, g->x, g->y + 1)) g->y++; else tet_lock(g);
    }
}
static void tet_press(tet_t *g, uint32_t seed) {      /* short press: rotate; paused: resume; game over: again */
    if (g->state == GS_OVER) tet_start(g, seed);
    else if (g->state == GS_PAUSE) g->state = g->prev_state;
    else tet_rotate(g);
}
static void tet_cell(int cx, int cy) { int x = TET_BX + cx * TET_CELL, y = cy * TET_CELL; ui_rect(x, y, x + TET_CELL - 2, y + TET_CELL - 2, 1, 1); }
static void tet_draw(const tet_t *g) {
    char b[16];
    oled_clear();
    for (int y = 0; y < OLED_H; y++) { ui_px(TET_BX - 2, y, 1); ui_px(TET_BX + TET_COLS * TET_CELL + 1, y, 1); }
    for (int r = 0; r < TET_ROWS; r++)
        for (int c = 0; c < TET_COLS; c++)
            if (g->rows[r] >> c & 1u) {
                if ((g->full >> r & 1u) && g->clear_ms > 0) { int x = TET_BX + c * TET_CELL, y = r * TET_CELL; ui_rect(x, y, x + TET_CELL - 1, y + TET_CELL - 1, 1, 1); }
                else tet_cell(c, r);
            }
    if (g->state != GS_OVER || g->y > 0) {
        int cc[4][2]; tet_cells(g->piece, g->rot, cc);
        for (int i = 0; i < 4; i++) if (g->y + cc[i][1] >= 0) tet_cell(g->x + cc[i][0], g->y + cc[i][1]);
    }
    int px0 = TET_BX + TET_COLS * TET_CELL + 8;
#if OLED_H > 64
    const int ys = 6, yl = 36, yv = 66, yn = 92;      /* text rows of the side panel on a 128 x 128 screen */
    const int nx = px0, ny = 106;                     /* next piece below its label */
#else
    const int ys = 2, yl = 22, yv = 42, yn = 54;
    const int nx = px0 + 32, ny = 52;
#endif
    ui_txt(px0, ys, "SCORE", 1);
    snprintf(b, sizeof b, "%d", g->score); ui_txt(px0, ys + 8, b, 1);
    ui_txt(px0, yl, "LINES", 1);
    snprintf(b, sizeof b, "%d", g->lines); ui_txt(px0, yl + 8, b, 1);
    snprintf(b, sizeof b, "LV %d", g->level); ui_txt(px0, yv, b, 1);
    ui_txt(px0, yn, "NEXT", 1);
    int nc[4][2]; tet_cells(g->next, 0, nc);
    for (int i = 0; i < 4; i++) { int x = nx + nc[i][0] * (OLED_H > 64 ? 6 : 4), y = ny + nc[i][1] * (OLED_H > 64 ? 6 : 4); ui_rect(x, y, x + (OLED_H > 64 ? 4 : 2), y + (OLED_H > 64 ? 4 : 2), 1, 1); }
    if (g->state == GS_PAUSE) gm_overlay("PAUSED", "PUSH:GO HOLD:QUIT", NULL);
    else if (g->state == GS_OVER) { snprintf(b, sizeof b, "SCORE %d", g->score); gm_overlay("GAME OVER", b, "PUSH:AGAIN"); }
}

/* ============================================================== one object for main.c ============================================================== */
typedef struct {
    int     id;
    bool    active;
    pong_t  pong; brk_t brk; snk_t snk; tet_t tet;
    int32_t hi[GM_N];                 /* best scores, RAM only (PONG has none) */
} games_t;

static bool games_active(const games_t *g) { return g->active; }
static void games_start(games_t *g, int id, uint32_t seed) {
    g->id = id; g->active = true;
    switch (id) {
    default:
    case GM_PONG:     pong_start(&g->pong, seed); break;
    case GM_BREAKOUT: brk_start(&g->brk, seed); break;
    case GM_SNAKE:    snk_start(&g->snk, seed); break;
    case GM_TETRIS:   tet_start(&g->tet, seed); break;
    }
}
static void games_move(games_t *g, int clicks) {
    switch (g->id) {
    case GM_PONG:     pong_move(&g->pong, clicks); break;
    case GM_BREAKOUT: brk_move(&g->brk, clicks); break;
    case GM_SNAKE:    snk_move(&g->snk, clicks); break;
    case GM_TETRIS:   tet_move(&g->tet, clicks); break;
    }
}
static void games_drop(games_t *g, int clicks) {            /* turning with the button held */
    if (g->id == GM_TETRIS) tet_drop(&g->tet, clicks); else games_move(g, clicks);
}
static void games_press(games_t *g, uint32_t seed) {
    switch (g->id) {
    case GM_PONG:     pong_press(&g->pong); break;
    case GM_BREAKOUT: brk_press(&g->brk, seed); break;
    case GM_SNAKE:    snk_press(&g->snk, seed); break;
    case GM_TETRIS:   tet_press(&g->tet, seed); break;
    }
}
static void games_hold(games_t *g) {                        /* hold: quit (Tetris: pause first, quit when already paused) */
    if (g->id == GM_TETRIS && g->tet.state == GS_PLAY) { g->tet.prev_state = GS_PLAY; g->tet.state = GS_PAUSE; return; }
    g->active = false;
}
static int *games_state(games_t *g) {
    switch (g->id) {
    case GM_BREAKOUT: return &g->brk.state;
    case GM_SNAKE:    return &g->snk.state;
    case GM_TETRIS:   return &g->tet.state;
    default:          return &g->pong.state;
    }
}
static int *games_prev(games_t *g) {
    switch (g->id) {
    case GM_BREAKOUT: return &g->brk.prev_state;
    case GM_SNAKE:    return &g->snk.prev_state;
    case GM_TETRIS:   return &g->tet.prev_state;
    default:          return &g->pong.prev_state;
    }
}
static void games_autopause(games_t *g) {                   /* the screen saver pauses a running game */
    if (g->active && *games_state(g) == GS_PLAY) { *games_prev(g) = GS_PLAY; *games_state(g) = GS_PAUSE; }
}
static int games_score(const games_t *g) {
    switch (g->id) {
    case GM_BREAKOUT: return g->brk.score;
    case GM_SNAKE:    return g->snk.score;
    case GM_TETRIS:   return g->tet.score;
    default:          return 0;
    }
}
static void games_step(games_t *g, uint32_t dt_ms) {
    switch (g->id) {
    case GM_PONG:     pong_step(&g->pong, dt_ms); break;
    case GM_BREAKOUT: brk_step(&g->brk, dt_ms); break;
    case GM_SNAKE:    snk_step(&g->snk, dt_ms); break;
    case GM_TETRIS:   tet_step(&g->tet, dt_ms); break;
    }
    if (g->id != GM_PONG && games_score(g) > g->hi[g->id]) g->hi[g->id] = games_score(g);
}
static void games_draw(const games_t *g) {
    switch (g->id) {
    case GM_PONG:     pong_draw(&g->pong); break;
    case GM_BREAKOUT: brk_draw(&g->brk); break;
    case GM_SNAKE:    snk_draw(&g->snk, g->hi[GM_SNAKE]); break;
    case GM_TETRIS:   tet_draw(&g->tet); break;
    }
}
#endif
