#ifndef UI128_H
#define UI128_H
/*
 * Native 128 x 128 layouts (OLED_SH1107 1). Included by ui.h in front of ui_draw(); ui_draw() calls ui128_draw() on
 * tall screens and the 64-row pages in ui.h are not used there. Every page is laid out for the full height:
 * title bar (y 0..10), content (y 14..112), a hint line (y 116) and a row of page dots (y 126).
 * Characters outside the oled_chars font print as blanks: no lowercase and none of = % ( ) , # ! _
 */
#include <stdio.h>

/* ---------------------------------------------------------------- helpers */
static void u8_txt(int x, int y, const char *s, int sc, int on) {          /* 5x7 text scaled sc times */
    for (; *s; s++, x += 6 * sc) {
        const char *p = strchr(oled_chars, *s);
        const uint8_t *g = oled_font[p ? (p - oled_chars) : 0];
        for (int c = 0; c < 5; c++)
            for (int r = 0; r < 7; r++)
                if (g[c] >> r & 1)
                    for (int a = 0; a < sc; a++)
                        for (int b = 0; b < sc; b++) ui_px(x + c * sc + a, y + r * sc + b, on);
    }
}
static int u8_w(const char *s, int sc) { int n = (int)strlen(s); return n ? n * 6 * sc - sc : 0; }
static void u8_ctxt(int y, const char *s, int sc, int on) { u8_txt((128 - u8_w(s, sc)) / 2, y, s, sc, on); }
static void u8_rtxt(int xr, int y, const char *s, int sc, int on) { u8_txt(xr - u8_w(s, sc), y, s, sc, on); }
static const char *u8_trim(const char *s) { while (*s == ' ') s++; return s; }

static void u8_head(const ui_t *u, const char *title) {
    char b[16];
    u8_txt(0, 1, title, 1, 1);
    snprintf(b, sizeof b, "%d/%d", u->gidx + 1, u->gcnt);
    u8_rtxt(128, 1, b, 1, 1);
    if (ui_demo) u8_rtxt(128 - u8_w(b, 1) - 6, 1, "DEMO", 1, 1);
    for (int x = 0; x < 128; x++) ui_px(x, 10, 1);
    for (int i = 0; i < u->gcnt; i++) {                         /* one dot per page of this group */
        int x = 64 - (u->gcnt * 5) / 2 + 2 + i * 5;
        if (i == u->gidx) ui_rect(x - 1, 126, x + 1, 127, 1, 1); else ui_px(x, 127, 1);
    }
}
static void u8_hint(const char *s) { u8_ctxt(116, s, 1, 1); }

/* level on a -60 .. 0 dBFS scale, 0 .. w-1 pixels */
static int u8_dbx(int32_t v, int w) {
    if (v <= 0) return 0;
    float db = 20.0f * log10f((float)v / 524288.0f);
    if (db > 0.0f) db = 0.0f;
    if (db < -60.0f) db = -60.0f;
    return (int)((db + 60.0f) * (float)(w - 1) / 60.0f + 0.5f);
}
static void u8_dbbar(int x, int y, int w, int h, int32_t v, int32_t hold) {
    ui_rect(x, y, x + w - 1, y + h - 1, 0, 1);
    int f = u8_dbx(v, w - 4);
    if (f > 0) ui_rect(x + 2, y + 2, x + 1 + f, y + h - 3, 1, 1);
    if (hold > 0) {
        int hx = x + 2 + u8_dbx(hold, w - 4);
        ui_rect(hx, y - 2, hx + 1, y + h + 1, 1, 1);             /* peak-hold marker, sticks out above and below */
    }
}
static void u8_dbscale(int x, int y, int w) {
    static const struct { int db; const char *t; } sc[] = { { -60, "-60" }, { -50, 0 }, { -40, "-40" }, { -30, 0 }, { -20, "-20" }, { -10, 0 }, { 0, "0" } };
    for (unsigned i = 0; i < sizeof sc / sizeof sc[0]; i++) {
        int px = x + (sc[i].db + 60) * (w - 1) / 60;
        for (int yy = y; yy <= y + (sc[i].t ? 3 : 1); yy++) ui_px(px, yy, 1);
        if (sc[i].t) {
            int tx = px - (u8_w(sc[i].t, 1)) / 2;
            if (tx < 0) tx = 0;
            if (tx + u8_w(sc[i].t, 1) > 127) tx = 127 - u8_w(sc[i].t, 1);
            u8_txt(tx, y + 6, sc[i].t, 1, 1);
        }
    }
    for (int xx = x; xx < x + w; xx++) ui_px(xx, y, 1);
}
static void u8_dots(int x0, int x1, int y) { for (int x = x0; x <= x1; x += 4) ui_px(x, y, 1); }

/* line chart of n points that end at the right edge, TREND_N points across the box */
static void u8_chart(int x0, int y0, int x1, int y1, const int *v, int n, int lo, int hi) {
    ui_rect(x0, y0, x1, y1, 0, 1);
    for (int k = 1; k < 4; k++) u8_dots(x0 + 1, x1 - 1, y0 + (y1 - y0) * k / 4);
    if (hi <= lo) hi = lo + 1;
    int w = x1 - x0 - 2, px = -1, py = -1;
    for (int i = 0; i < n; i++) {
        int x = x1 - 1 - (n - 1 - i) * w / (TREND_N - 1);
        int y = y1 - 1 - (v[i] - lo) * (y1 - y0 - 2) / (hi - lo);
        if (px >= 0) ui_line(px, py, x, y); else ui_px(x, y, 1);
        px = x; py = y;
    }
}
typedef struct { int n, t[TREND_N], v[TREND_N], tlo, thi, vlo, vhi, vn; } u8_tr_t;
static void u8_tr_build(const ui_t *u, u8_tr_t *o) {
    o->n = u->tr_n; o->tlo = 100000; o->thi = -100000; o->vlo = 100000; o->vhi = -100000; o->vn = 0;
    for (int i = 0; i < o->n; i++) {
        int k = TREND_N - o->n + i;
        o->t[i] = u->tr_temp[k];
        if (o->t[i] < o->tlo) o->tlo = o->t[i];
        if (o->t[i] > o->thi) o->thi = o->t[i];
        o->v[i] = u->tr_vsys[k];
        if (o->v[i] > 0) { o->vn++; if (o->v[i] < o->vlo) o->vlo = o->v[i]; if (o->v[i] > o->vhi) o->vhi = o->v[i]; }
    }
}

/* ---------------------------------------------------------------- pages */
static void u8_status(const ui_t *u) {
    char l[28];
    u8_head(u, "STATUS");
    u8_ctxt(16, u->lock ? "SIGNAL OK" : "NO SIGNAL", 2, 1);
    snprintf(l, sizeof l, "%lu.%lu", (unsigned long)(u->fps / 1000), (unsigned long)((u->fps % 1000) / 100));
    int w = u8_w(l, 3), x = (128 - (w + 6 + u8_w("KHZ", 2))) / 2;
    u8_txt(x, 38, l, 3, 1); u8_txt(x + w + 6, 45, "KHZ", 2, 1);
    snprintf(l, sizeof l, "BCK %lu.%02lu MHZ", (unsigned long)(u->bck_hz / 1000000), (unsigned long)((u->bck_hz % 1000000) / 10000));
    u8_ctxt(66, l, 1, 1);
    u8_txt(0, 83, "L", 1, 1); u8_dbbar(10, 80, 117, 11, u->bar_l, u->hold_l);
    u8_txt(0, 98, "R", 1, 1); u8_dbbar(10, 95, 117, 11, u->bar_r, u->hold_r);
    u8_dbscale(10, 110, 117);
}

static void u8_level_block(int y, const char *lab, int32_t v, int32_t hold, int32_t numv) {
    char a[16];
    ui_db(a, sizeof a, numv);
    u8_txt(2, y + 3, lab, 2, 1);
    u8_txt(24, y, u8_trim(a), 3, 1);
    u8_txt(24 + u8_w(u8_trim(a), 3) + 5, y + 14, "DB", 1, 1);
    u8_dbbar(2, y + 27, 124, 12, v, hold);
}
static void u8_levels(const ui_t *u) {
    u8_head(u, "LEVELS");
    u8_level_block(16, "L", u->bar_l, u->hold_l, u->bar_l);
    u8_level_block(62, "R", u->bar_r, u->hold_r, u->bar_r);
    u8_dbscale(2, 104, 124);
}

static void u8_peaks(const ui_t *u) {
    char l[28];
    u8_head(u, "PEAKS");
    u8_level_block(16, "L", u->hold_l, u->hold_l, u->hold_l);
    u8_level_block(62, "R", u->hold_r, u->hold_r, u->hold_r);
    snprintf(l, sizeof l, "CLIPS %lu", (unsigned long)u->clips);
    u8_ctxt(104, l, 1, 1);
    u8_hint("HOLD:RESET");
}

static void u8_scope(const ui_t *u) {
    char l[20], a[12];
    u8_head(u, u->scope_ch == 0 ? "SCOPE L" : u->scope_ch == 1 ? "SCOPE R" : "SCOPE L/R");
    if (u->scope_ch == 2) {
        ui_wave(u->scope_l, 38, 16);
        ui_wave(u->scope_r, 90, 16);
        u8_dots(0, 127, 63);
        u8_txt(2, 13, "L", 1, 1); u8_txt(2, 66, "R", 1, 1);
    } else {
        ui_wave(u->scope_ch ? u->scope_r : u->scope_l, 62, 44);
    }
    int32_t pl = 0, pr = 0;
    for (int i = 0; i < SCOPE_N; i++) {
        int32_t a1 = u->scope_l[i] < 0 ? -u->scope_l[i] : u->scope_l[i], a2 = u->scope_r[i] < 0 ? -u->scope_r[i] : u->scope_r[i];
        if (a1 > pl) pl = a1;
        if (a2 > pr) pr = a2;
    }
    if (u->scope_ch != 1) { ui_db(a, sizeof a, pl); snprintf(l, sizeof l, "PK %s DB", u8_trim(a)); u8_rtxt(127, 13, l, 1, 1); }
    if (u->scope_ch != 0) { ui_db(a, sizeof a, pr); snprintf(l, sizeof l, "PK %s DB", u8_trim(a)); u8_rtxt(127, u->scope_ch == 1 ? 14 : 66, l, 1, 1); }
    u8_hint("HOLD:CHANNEL");
}

static void u8_row(int y, const char *label, const char *val) {
    u8_txt(2, y, label, 1, 1); u8_rtxt(126, y, val, 1, 1);
    u8_dots(2, 125, y + 10);
}
static void u8_uptime(const ui_t *u) {
    char l[28];
    u8_head(u, "UPTIME");
    snprintf(l, sizeof l, "%lu:%02lu:%02lu", (unsigned long)(u->uptime_s / 3600), (unsigned long)((u->uptime_s / 60) % 60), (unsigned long)(u->uptime_s % 60));
    u8_ctxt(22, l, 3, 1);
    u8_ctxt(48, "HOURS:MIN:SEC", 1, 1);
    snprintf(l, sizeof l, "%lu", (unsigned long)u->fps);           u8_row(66, "FRAMES/S", l);
    snprintf(l, sizeof l, "%lu", (unsigned long)u->lock_losses);   u8_row(80, "LOCK LOSSES", l);
    snprintf(l, sizeof l, "%lu", (unsigned long)u->clips);         u8_row(94, "CLIPS", l);
    snprintf(l, sizeof l, "%lu / %lu", (unsigned long)u->stalls_rx, (unsigned long)u->stalls_tx); u8_row(108, "STALLS RX TX", l);
}

static void u8_err_row(int y, const char *label, const char *sub, uint32_t n) {
    char b[12];
    snprintf(b, sizeof b, "%lu", (unsigned long)n);
    u8_txt(2, y + 1, label, 1, 1); u8_txt(2, y + 11, sub, 1, 1);
    int w = u8_w(b, 2) + 8;
    if (w < 30) w = 30;
    if (n) { ui_rect(126 - w, y - 1, 126, y + 17, 1, 1); u8_rtxt(122, y + 2, b, 2, 0); }
    else   { ui_rect(126 - w, y - 1, 126, y + 17, 0, 1); u8_rtxt(122, y + 2, b, 2, 1); }
}
static void u8_errors(const ui_t *u) {
    u8_head(u, "ERRORS");
    u8_err_row(16, "LOCK LOSSES", "SIGNAL DROPS", u->lock_losses);
    u8_err_row(40, "CLIPS", "NEAR FULL SCALE", u->clips);
    u8_err_row(64, "RX STALLS", "CAPTURE FULL", u->stalls_rx);
    u8_err_row(88, "TX STALLS", "OUTPUT EMPTY", u->stalls_tx);
    u8_hint("HOLD:RESET");
}

static void u8_temp(const ui_t *u) {
    char l[28], a[12], b[12];
    static u8_tr_t tr;
    u8_head(u, "TEMP");
    ui_temp(a, sizeof a, u->temp_dc);
    int w = u8_w(a, 3), x = (128 - (w + 6 + 12)) / 2;
    u8_txt(x, 16, a, 3, 1); u8_txt(x + w + 6, 16, "C", 2, 1);
    ui_temp(a, sizeof a, u->temp_max_dc);
    snprintf(l, sizeof l, "MAX %s C", a);
    u8_ctxt(42, l, 1, 1);
    u8_tr_build(u, &tr);
    if (tr.n) {
        int lo = tr.tlo < tr.thi - 20 ? tr.tlo : tr.thi - 20;
        ui_temp(a, sizeof a, lo); ui_temp(b, sizeof b, tr.thi);
        snprintf(l, sizeof l, "1H  %s TO %s", a, b);
        u8_ctxt(56, l, 1, 1);
        u8_chart(0, 66, 127, 108, tr.t, tr.n, lo, tr.thi);
    } else { u8_ctxt(56, "1H", 1, 1); u8_chart(0, 66, 127, 108, tr.t, 0, 0, 1); }
    u8_txt(0, 111, "-1H", 1, 1); u8_rtxt(127, 111, "NOW", 1, 1);
}

static void u8_supply(const ui_t *u) {
    char l[28], a[12];
    static u8_tr_t tr;
    u8_head(u, "SUPPLY");
    ui_vsys(a, sizeof a, u->vsys_mv);
    int w = u8_w(a, 3), x = (128 - (w + 6 + 12)) / 2;
    u8_txt(x, 16, a, 3, 1); u8_txt(x + w + 6, 16, "V", 2, 1);
    u8_ctxt(42, "VSYS", 1, 1);
    u8_tr_build(u, &tr);
    if (tr.vn) {
        int vv[TREND_N];
        for (int i = 0; i < tr.n; i++) vv[i] = tr.v[i] > 0 ? tr.v[i] : tr.vlo;
        u8_chart(0, 54, 127, 90, vv, tr.n, tr.vlo, tr.vhi > tr.vlo + 200 ? tr.vhi : tr.vlo + 200);
    } else u8_chart(0, 54, 127, 90, tr.t, 0, 0, 1);
    snprintf(l, sizeof l, "CPU %lu MHZ", (unsigned long)u->cpu_mhz);
    u8_txt(2, 96, l, 1, 1);
    u8_txt(2, 108, "FIFO BACKLOG", 1, 1);
    for (int i = 0; i < 8; i++) ui_rect(80 + i * 6, 107, 84 + i * 6, 115, i < (int)u->fifo_pk, 1);
}

static void u8_cpu(const ui_t *u) {
    char l[28];
    static const unsigned ch[5] = { 100, 125, 150, 200, 250 };
    u8_head(u, "CPU");
    if (u->rebooting) {
        u8_ctxt(34, "REBOOTING", 2, 1);
        snprintf(l, sizeof l, "TO %lu MHZ", (unsigned long)u->cpu_next_mhz);
        u8_ctxt(62, l, 2, 1);
        return;
    }
    u8_ctxt(16, u->cpu_mhz > 150 ? "OVERCLOCKED" : "RUNNING AT", 1, 1);
    snprintf(l, sizeof l, "%lu", (unsigned long)u->cpu_mhz);
    int w = u8_w(l, 3), x = (128 - (w + 6 + 36)) / 2;
    u8_txt(x, 30, l, 3, 1); u8_txt(x + w + 6, 37, "MHZ", 2, 1);
    for (int i = 0; i < 5; i++) {
        int bx = 2 + i * 25, cur = (ch[i] == u->cpu_mhz), nxt = (ch[i] == u->cpu_next_mhz);
        char t[8]; snprintf(t, sizeof t, "%u", ch[i]);
        ui_rect(bx, 60, bx + 22, 80, cur, 1);
        u8_txt(bx + (23 - u8_w(t, 1)) / 2, 67, t, 1, !cur);
        if (nxt) { ui_rect(bx + 2, 84, bx + 20, 85, 1, 1); }
    }
    snprintf(l, sizeof l, "SET TO %lu MHZ", (unsigned long)u->cpu_next_mhz);
    u8_ctxt(94, l, 1, 1);
    u8_ctxt(104, "POWER CYCLE: 150", 1, 1);
    u8_hint("TURN:PICK HOLD:SET");
}

static void u8_word(const ui_t *u) {
    char l[28], a[12];
    u8_head(u, "WORD CONVERT");
    uint32_t w = (uint32_t)(u->word_r ? u->last_r : u->last_l) & 0xFFFFFu;
    int32_t sv = (int32_t)(w << 12) >> 12;
    u8_txt(2, 14, u->word_r ? "R IN 20 BIT" : "L IN 20 BIT", 1, 1);
    for (int i = 0; i < 20; i++) ui_rect(4 + i * 6, 24, 8 + i * 6, 35, (w >> (19 - i)) & 1, 1);
    u8_txt(4, 38, "MSB", 1, 1); u8_rtxt(124, 38, "LSB", 1, 1);
    u8_txt(2, 52, "OUT I2S 32 BIT", 1, 1);
    for (int i = 0; i < 32; i++) {
        int x = i * 4;
        if (i == 0) { for (int y = 62; y <= 73; y += 2) ui_px(x + 1, y, 1); }
        else if (i <= 20) ui_rect(x, 62, x + 2, 73, (w >> (20 - i)) & 1, 1);
        else ui_px(x + 1, 67, 1);
    }
    u8_txt(0, 77, "D", 1, 1); u8_txt(8, 77, "DATA 20 BIT", 1, 1); u8_txt(88, 77, "PAD 0", 1, 1);
    snprintf(l, sizeof l, "%05lX > %08lX", (unsigned long)w, (unsigned long)(w << 12));
    u8_ctxt(92, l, 1, 1);
    snprintf(l, sizeof l, "VALUE %c%ld", sv < 0 ? '-' : '+', (long)(sv < 0 ? -(int64_t)sv : sv));
    u8_ctxt(102, l, 1, 1);
    ui_db(a, sizeof a, sv < 0 ? -sv : sv);
    snprintf(l, sizeof l, "LEVEL %s DB", u8_trim(a));
    u8_ctxt(112, l, 1, 1);
}

static void u8_i2s(const ui_t *u) {
    uint8_t lr[60], din[60];
    char l[28];
    u8_head(u, "I2S OUT");
    uint32_t lw = (uint32_t)u->last_l & 0xFFFFFu, rw = (uint32_t)u->last_r & 0xFFFFFu;
    for (int v = 0; v < 60; v++) { lr[v] = (uint8_t)(v >= 32); din[v] = 0; }
    for (int i = 0; i < 20; i++) { din[1 + i] = (lw >> (19 - i)) & 1; din[33 + i] = (rw >> (19 - i)) & 1; }
    u8_txt(0, 18, "LR", 1, 1); u8_txt(0, 44, "BCK", 1, 1); u8_txt(0, 72, "DIN", 1, 1);
    const int x0 = 20;
    {   /* 50 clocks fit between x = 20 and x = 120 */
        uint8_t lr2[50], d2[50];
        for (int v = 0; v < 50; v++) { lr2[v] = lr[v]; d2[v] = din[v]; }
        ui_digital(x0, 14, 14, lr2, 50);
        for (int v = 0; v < 50; v++) for (int y = 38; y <= 44; y++) ui_px(x0 + 2 * v, y, 1);
        for (int x = x0; x < x0 + 100; x++) ui_px(x, 45, 1);
        ui_digital(x0, 62, 14, d2, 50);
    }
    for (int y = 16; y < 80; y += 3) ui_px(x0, y, 1);              /* LRCK edge */
    ui_bracket(x0, 0, 0, 86); ui_bracket(x0, 1, 20, 86); ui_bracket(x0, 21, 31, 86); ui_bracket(x0, 33, 49, 86);
    u8_txt(x0, 90, "DLY", 1, 1); u8_txt(x0 + 24, 90, "DATA", 1, 1);
    u8_txt(x0 + 66, 90, "PAD 0", 1, 1);
    u8_ctxt(102, "ONE FRAME 64 CLOCKS", 1, 1);
    snprintf(l, sizeof l, "L %05lX  R %05lX", (unsigned long)lw, (unsigned long)rw);
    u8_ctxt(112, l, 1, 1);
}

static void u8_block(int x, int y, int w, int h, const char *t, int inv) {
    ui_rect(x, y, x + w - 1, y + h - 1, inv, 1);
    u8_txt(x + (w - u8_w(t, 1)) / 2, y + (h - 7) / 2, t, 1, !inv);
}
static void u8_arrow(int x0, int x1, int y, int right, int solid) {
    ui_arrow(x0, x1, y, right, solid);
}
static void u8_pipe(const ui_t *u) {
    char l[28];
    u8_head(u, "PIPELINE");
    const int bw = 36, bh = 20, yt = 18, yb = 64;
    const int xs[3] = { 2, 46, 90 };
    int flow = u->lock;
    u8_block(xs[0], yt, bw, bh, "PADS", 0);
    u8_block(xs[1], yt, bw, bh, "CAPT", 0);
    u8_block(xs[2], yt, bw, bh, "FIFO", u->stalls_rx > 0);
    u8_arrow(xs[0] + bw, xs[1] - 1, yt + bh / 2, 1, flow);
    u8_arrow(xs[1] + bw, xs[2] - 1, yt + bh / 2, 1, flow);
    int ax = xs[2] + bw / 2;
    for (int y = yt + bh; y < yb; y++) if (flow || (y & 1)) ui_px(ax, y, 1);
    ui_px(ax - 1, yb - 2, 1); ui_px(ax + 1, yb - 2, 1); ui_px(ax - 2, yb - 3, 1); ui_px(ax + 2, yb - 3, 1);
    u8_block(xs[2], yb, bw, bh, "PACK", 0);
    u8_block(xs[1], yb, bw, bh, "I2S", u->stalls_tx > 0);
    u8_block(xs[0], yb, bw, bh, "DAC", 0);
    u8_arrow(xs[2] - 8, xs[2] - 1, yb + bh / 2, 0, flow);
    u8_arrow(xs[1] - 8, xs[1] - 1, yb + bh / 2, 0, flow);
    u8_txt(xs[0], yt + bh + 3, "PINS", 1, 1);
    u8_txt(xs[1] + 6, yt + bh + 3, "PIO", 1, 1);
    u8_txt(xs[2] + 6, yt + bh + 3, "CORE1", 1, 1);
    u8_txt(xs[0], yb + bh + 3, "PCM5102", 1, 1); u8_txt(xs[1] + 6, yb + bh + 3, "PIO", 1, 1); u8_txt(xs[2] + 6, yb + bh + 3, "CORE1", 1, 1);
    snprintf(l, sizeof l, "%lu FRAMES/S", (unsigned long)u->fps);
    u8_ctxt(96, l, 1, 1);
    u8_txt(2, 106, "RX", 1, 1); ui_rect(16, 105, 60, 112, 0, 1); ui_rect(16, 105, 16 + (int)(u->rx_lvl > 8 ? 8 : u->rx_lvl) * 44 / 8, 112, 1, 1);
    u8_txt(66, 106, "TX", 1, 1); ui_rect(80, 105, 124, 112, 0, 1); ui_rect(80, 105, 80 + (int)(u->tx_lvl > 8 ? 8 : u->tx_lvl) * 44 / 8, 112, 1, 1);
    snprintf(l, sizeof l, "STALL RX %lu TX %lu", (unsigned long)u->stalls_rx, (unsigned long)u->stalls_tx);
    u8_ctxt(116, l, 1, 1);
}

static void u8_trace(const uint8_t *v, int dotted) {
    for (int i = 1; i < FIFO_N; i++) {
        int y0 = 100 - v[i - 1] * 10, y1 = 100 - v[i] * 10;
        int lo = y0 < y1 ? y0 : y1, hi = y0 < y1 ? y1 : y0;
        for (int y = lo; y <= hi; y++) if (!dotted || (i & 1)) ui_px(10 + i, y, 1);
    }
}
static void u8_fifo(const ui_t *u) {
    char l[28];
    u8_head(u, "FIFO LOAD");
    u8_txt(0, 17, "8", 1, 1); u8_txt(0, 59, "4", 1, 1); u8_txt(0, 97, "0", 1, 1);
    for (int k = 0; k <= 8; k += 2) u8_dots(9, 127, 100 - k * 10);
    for (int y = 20; y <= 100; y++) ui_px(9, y, 1);
    u8_trace(u->fifo_rx, 0); u8_trace(u->fifo_tx, 1);
    int pk = 0; for (int i = 0; i < FIFO_N; i++) if (u->fifo_rx[i] > pk) pk = u->fifo_rx[i];
    snprintf(l, sizeof l, "PEAK %d OF 8", pk);
    u8_txt(2, 106, l, 1, 1);
    u8_txt(80, 106, "RX", 1, 1); ui_line(92, 109, 106, 109);
    u8_txt(80, 116, "TX", 1, 1); for (int x = 92; x <= 106; x += 2) ui_px(x, 119, 1);
    snprintf(l, sizeof l, "STALL %lu %lu", (unsigned long)u->stalls_rx, (unsigned long)u->stalls_tx);
    u8_txt(2, 116, l, 1, 1);
}

static void u8_hist(const ui_t *u) {
    char l[28];
    u8_head(u, "SAMPLE HIST");
    int d = u->dc_milli < 0 ? -u->dc_milli : u->dc_milli;
    snprintf(l, sizeof l, "DC %c%d.%03d  CLIP %lu", u->dc_milli < 0 ? '-' : '+', d / 1000, d % 1000, (unsigned long)u->clips);
    u8_txt(0, 14, l, 1, 1);
    for (int i = 0; i < HIST_N; i++)
        for (int y = 104 - u->hist[i] * 2; y < 104; y++) { ui_px(i * 2, y, 1); ui_px(i * 2 + 1, y, 1); }
    for (int x = 0; x < 128; x++) ui_px(x, 104, 1);
    for (int y = 30; y < 104; y += 4) ui_px(64, y, 1);
    u8_txt(0, 108, "-FS", 1, 1); u8_txt(61, 108, "0", 1, 1); u8_rtxt(127, 108, "+FS", 1, 1);
    u8_ctxt(117, "HOLD:RESTART", 1, 1);
}

static void u8_phase(const ui_t *u) {
    char l[28];
    u8_head(u, "PHASE SCOPE");
    const int cx = 48, cy = 60;
    ui_rect(2, 14, 93, 105, 0, 1);
    for (int a = -44; a <= 44; a += 4) { ui_px(cx + a, cy, 1); ui_px(cx, cy + a, 1); }
    for (int a = -44; a <= 44; a += 8) { ui_px(cx + a, cy - a, 1); }                  /* mono diagonal hint */
    if (u->ph_ok) for (int i = 0; i < PH_N; i++) ui_px(cx + u->ph_x[i] * 19 / 10, cy - u->ph_y[i] * 19 / 10, 1);
    u8_txt(2, 16, "R", 1, 1); u8_txt(86, 98, "L", 1, 1);
    int pm = u->ph_ok ? u->corr_pm : 0;
    ui_rect(103, 14, 111, 105, 0, 1);
    int my = 60 - pm * 44 / 1000;
    ui_rect(101, my - 1, 113, my + 1, 1, 1);
    for (int y = 14; y <= 105; y += 23) ui_px(115, y, 1), ui_px(116, y, 1);
    u8_txt(118, 12, "+1", 1, 1); u8_txt(118, 57, "0", 1, 1); u8_txt(118, 100, "-1", 1, 1);
    int a = pm < 0 ? -pm : pm;
    snprintf(l, sizeof l, "CORR %c%d.%02d", pm < 0 ? '-' : '+', a / 1000, (a % 1000) / 10);
    u8_txt(2, 110, l, 1, 1);
    u8_rtxt(127, 110, !u->ph_ok ? "NO SIGNAL" : pm > 980 ? "MONO" : pm > 300 ? "IN PHASE" : pm < -300 ? "OUT PHASE" : "WIDE", 1, 1);
}

static void u8_fall(const ui_t *u) {
    static const uint8_t bay[4][4] = { {0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5} };
    u8_head(u, "WATERFALL");
    for (int r = 0; r < FALL_ROWS; r++)
        for (int c = 0; c < FALL_COLS; c++) {
            int v = u->fall[r * FALL_COLS + c];
            for (int k = 0; k < 2; k++) {
                int x = c * 2 + k, y = 13 + r;
                if (v > bay[y & 3][x & 3]) ui_px(x, y, 1);
            }
        }
    int yb = 13 + FALL_ROWS + 1;
    for (int x = 0; x < 128; x++) ui_px(x, yb, 1);
    static const struct { int col; const char *t; } ax[] = { { 0, "0" }, { 16, "1.5K" }, { 32, "5.6K" }, { 48, "12K" } };
    for (unsigned i = 0; i < sizeof ax / sizeof ax[0]; i++) {
        int x = ax[i].col * 2;
        for (int y = yb; y <= yb + 3; y++) ui_px(x, y, 1);
        u8_txt(x < 2 ? 0 : x - u8_w(ax[i].t, 1) / 2, yb + 6, ax[i].t, 1, 1);
    }
    for (int y = yb; y <= yb + 3; y++) ui_px(127, y, 1);
    u8_rtxt(127, yb + 6, "22K", 1, 1);
    u8_hint("HOLD:CLEAR");
}

static void u8_trend(const ui_t *u) {
    char l[28], a[12], b[12];
    static u8_tr_t tr;
    u8_head(u, "TREND 1H");
    u8_tr_build(u, &tr);
    int n = tr.n;
    if (n) { ui_temp(a, sizeof a, tr.t[n - 1]); ui_temp(b, sizeof b, tr.thi); } else { snprintf(a, sizeof a, "--"); snprintf(b, sizeof b, "--"); }
    snprintf(l, sizeof l, "TEMP %s  MAX %s", a, b);
    u8_txt(0, 14, l, 1, 1);
    if (n) u8_chart(0, 24, 127, 58, tr.t, n, tr.tlo < tr.thi - 20 ? tr.tlo : tr.thi - 20, tr.thi);
    else u8_chart(0, 24, 127, 58, tr.t, 0, 0, 1);
    if (tr.vn) { ui_vsys(a, sizeof a, tr.v[n - 1]); ui_vsys(b, sizeof b, tr.vlo); } else { snprintf(a, sizeof a, "--"); snprintf(b, sizeof b, "--"); }
    snprintf(l, sizeof l, "VSYS %s  MIN %s", a, b);
    u8_txt(0, 66, l, 1, 1);
    if (tr.vn) {
        int vv[TREND_N];
        for (int i = 0; i < n; i++) vv[i] = tr.v[i] > 0 ? tr.v[i] : tr.vlo;
        u8_chart(0, 76, 127, 110, vv, n, tr.vlo, tr.vhi > tr.vlo + 200 ? tr.vhi : tr.vlo + 200);
    } else u8_chart(0, 76, 127, 110, tr.t, 0, 0, 1);
    u8_txt(0, 116, "-1H", 1, 1); u8_ctxt(116, "HOLD:CLEAR", 1, 1); u8_rtxt(127, 116, "NOW", 1, 1);
}

static void u8_qrow(int i, const char *label, const char *val, int state) {      /* 0 = OK, 1 = WARN, 2 = no data */
    int y = 15 + i * 13;
    u8_txt(2, y + 2, label, 1, 1);
    u8_txt(40, y + 2, val, 1, 1);
    if (state == 0) { ui_rect(100, y, 126, y + 10, 0, 1); u8_txt(100 + (27 - u8_w("OK", 1)) / 2, y + 2, "OK", 1, 1); }
    else if (state == 1) { ui_rect(100, y, 126, y + 10, 1, 1); u8_txt(100 + (27 - u8_w("WARN", 1)) / 2, y + 2, "WARN", 1, 0); }
    else u8_txt(100 + (27 - u8_w("--", 1)) / 2, y + 2, "--", 1, 1);
}
static void u8_qual(const ui_t *u) {
    char v[28];
    u8_head(u, "QUALITY");
    if (u->q_ratio100) snprintf(v, sizeof v, "BCK %d.%d", u->q_ratio100 / 100, (u->q_ratio100 % 100) / 10);
    else snprintf(v, sizeof v, "%s", u->lock ? "BCK --" : "NO LOCK");
    u8_qrow(0, "LOCK", v, !u->lock || ui_q_ratio_bad(u) ? 1 : u->q_ratio100 ? 0 : 2);
    if (u->q_ppm_ok) snprintf(v, sizeof v, "%c%d PPM", u->q_ppm < 0 ? '-' : '+', u->q_ppm < 0 ? -u->q_ppm : u->q_ppm);
    else snprintf(v, sizeof v, "WAIT");
    u8_qrow(1, "CLOCK", v, !u->q_ppm_ok ? 2 : ui_q_clock_bad(u));
    if (u->bits_valid) snprintf(v, sizeof v, "L%d R%d", ui_popcount20(u->bits_l), ui_popcount20(u->bits_r));
    else snprintf(v, sizeof v, "NEED SIG");
    u8_qrow(2, "BITS", v, !u->bits_valid ? 2 : ui_q_bits_bad(u));
    if (!u->q_noise_ok) snprintf(v, sizeof v, "NO QUIET");
    else if (u->q_noise_zero) snprintf(v, sizeof v, "DIGITAL 0");
    else snprintf(v, sizeof v, "%d/%d", u->q_noise_l10 / 10, u->q_noise_r10 / 10);
    u8_qrow(3, "NOISE", v, !u->q_noise_ok ? 2 : ui_q_noise_bad(u));
    snprintf(v, sizeof v, "%lu", (unsigned long)u->q_glitch);
    u8_qrow(4, "GLITCH", v, u->q_glitch_recent);
    if (u->q_dead) snprintf(v, sizeof v, "DEAD CH");
    else if (u->q_bal_ok) { int a = u->q_bal10 < 0 ? -u->q_bal10 : u->q_bal10; snprintf(v, sizeof v, "%c%d.%d DB", u->q_bal10 < 0 ? '-' : '+', a / 10, a % 10); }
    else snprintf(v, sizeof v, "NEED SIG");
    u8_qrow(5, "BAL", v, u->q_dead ? 1 : u->q_bal_ok ? 0 : 2);
    snprintf(v, sizeof v, "%lu / %lu", (unsigned long)u->stalls_rx, (unsigned long)u->stalls_tx);
    u8_qrow(6, "STALLS", v, (u->stalls_rx || u->stalls_tx) ? 1 : 0);
    int vd = ui_q_verdict(u);
    const char *t = vd == UQ_PASS ? "PASS" : vd == UQ_WARN ? "WARN" : u->lock ? "MEASURING" : "NO SIGNAL";
    if (vd == UQ_WARN) ui_rect(0, 106, 127, 121, 1, 1);
    u8_ctxt(108, t, 2, vd != UQ_WARN);
}

static void u8_bits(const ui_t *u) {
    char l[28];
    u8_head(u, "BIT ACTIVITY");
    u8_txt(8, 14, "19", 1, 1); u8_txt(8 + 9 * 6, 14, "10", 1, 1); u8_rtxt(8 + 20 * 6 - 2, 14, "0", 1, 1);
    for (int ch = 0; ch < 2; ch++) {
        uint32_t m = ch ? u->bits_r : u->bits_l;
        int y = 24 + ch * 22;
        u8_txt(0, y + 4, ch ? "R" : "L", 1, 1);
        for (int i = 0; i < 20; i++) {
            int on = u->bits_valid ? (int)((m >> (19 - i)) & 1) : 0;
            ui_rect(8 + i * 6, y, 12 + i * 6, y + 14, on, 1);
            if (u->bits_valid && !on) { ui_px(9 + i * 6, y + 7, 1); ui_px(10 + i * 6, y + 7, 1); ui_px(11 + i * 6, y + 7, 1); }
        }
    }
    u8_txt(8, 70, "MSB", 1, 1); u8_rtxt(125, 70, "LSB", 1, 1);
    if (!u->bits_valid) { u8_ctxt(88, "NEED A LOUDER SIGNAL", 1, 1); }
    else {
        int sl = 20 - ui_popcount20(u->bits_l), sr = 20 - ui_popcount20(u->bits_r);
        snprintf(l, sizeof l, "STUCK L %d  R %d", sl, sr);
        u8_ctxt(84, l, 1, 1);
        snprintf(l, sizeof l, "L %05lX  R %05lX", (unsigned long)u->bits_l, (unsigned long)u->bits_r);
        u8_ctxt(96, l, 1, 1);
    }
    u8_hint("HOLD:RESET");
}

/* ---- VU meter: the three looks drawn for the full height ---- */
static void u8_vu_edge(int y0, const char *name, int v10, int hold10, bool lamp) {
    u8_txt(0, y0 + 10, name, 1, 1);
    int x = ui_vu_x(v10), xh = ui_vu_x(hold10);
    for (int k = 0; k < 3; k++) ui_line(x + k - 1, y0 + 3, x + k - 1, y0 + 26);
    ui_rect(x - 3, y0 + 26, x + 3, y0 + 27, 1, 1);
    ui_rect(xh - 1, y0, xh + 1, y0 + 2, 1, 1);
    ui_rect(121, y0 + 2, 126, y0 + 7, lamp, 1);
    ui_vu_scale(y0 + 32);
}
static void u8_vu_led(int y0, const char *name, int v10, int hold10, bool lamp) {
    u8_txt(0, y0 + 4, name, 1, 1);
    for (int i = 0; i < 23; i++) {
        int x = VU_X0 + i * (VU_X1 - VU_X0) / 23, w = 3;
        int lit = v10 > VU_MIN_10 + i * 10, red = i >= 20;
        int top = red ? y0 : y0 + 2, bot = red ? y0 + 15 : y0 + 13;
        if (lit) ui_rect(x, top, x + w - 1, bot, 1, 1);
        else { ui_px(x + 1, y0 + 8, 1); }
        int hi = (hold10 - VU_MIN_10) / 10;
        if (hold10 > VU_MIN_10 && hi == i && !lit) ui_rect(x, top, x + w - 1, bot, 0, 1);
    }
    ui_rect(121, y0 + 2, 126, y0 + 7, lamp, 1);
}
static void u8_vu_needle(int piv, int v10, bool lamp, const char *name) {
    const int cx = 64;
    static const int ticks[] = { -200, -100, -50, 0, 30 };
    for (float v = -200; v <= 30; v += 2) { int x, y; ui_vu_polar(cx, piv, 38.0f, ui_vu_angle((int)v), &x, &y); ui_px(x, y, 1); }
    for (unsigned i = 0; i < sizeof ticks / sizeof ticks[0]; i++) {
        float a = ui_vu_angle(ticks[i]);
        int x0, y0, x1, y1;
        ui_vu_polar(cx, piv, 38.0f, a, &x0, &y0);
        ui_vu_polar(cx, piv, ticks[i] == 0 ? 46.0f : 42.0f, a, &x1, &y1);
        ui_line(x0, y0, x1, y1);
    }
    for (float v = 0; v <= 30; v += 1) {
        int x, y;
        for (int r = 39; r <= 41; r++) { ui_vu_polar(cx, piv, (float)r, ui_vu_angle((int)v), &x, &y); ui_px(x, y, 1); }
    }
    int zx, zy; ui_vu_polar(cx, piv, 51.0f, ui_vu_angle(0), &zx, &zy);
    u8_txt(zx - 2, zy - 3, "0", 1, 1);
    float a = ui_vu_angle(v10);
    int nx, ny; ui_vu_polar(cx, piv, 36.0f, a, &nx, &ny);
    ui_line(cx, piv, nx, ny);
    ui_line(cx + 1, piv, nx + 1, ny);
    ui_rect(cx - 4, piv, cx + 4, piv + 3, 1, 1);
    u8_txt(4, piv - 24, name, 2, 1);
    ui_rect(112, piv - 8, 118, piv - 2, lamp, 1);
}
static void u8_vu(const ui_t *u) {
    char b[28];
    u8_head(u, "VU METER");
    switch (u->vu_style) {
    default:
    case 0:
        u8_vu_edge(14, "L", u->vu_l10, u->vu_hold_l10, u->vu_pk_l);
        u8_vu_edge(62, "R", u->vu_r10, u->vu_hold_r10, u->vu_pk_r);
        {
            int l = u->vu_l10 < 0 ? -u->vu_l10 : u->vu_l10, r = u->vu_r10 < 0 ? -u->vu_r10 : u->vu_r10;
            snprintf(b, sizeof b, "L %c%d.%d  R %c%d.%d VU", u->vu_l10 < 0 ? '-' : '+', l / 10, l % 10, u->vu_r10 < 0 ? '-' : '+', r / 10, r % 10);
            u8_ctxt(112, b, 1, 1);
        }
        break;
    case 1:
        u8_vu_led(14, "L", u->vu_l10, u->vu_hold_l10, u->vu_pk_l);
        u8_vu_led(36, "R", u->vu_r10, u->vu_hold_r10, u->vu_pk_r);
        ui_vu_scale(56);
        {
            int l = u->vu_l10 < 0 ? -u->vu_l10 : u->vu_l10, r = u->vu_r10 < 0 ? -u->vu_r10 : u->vu_r10;
            snprintf(b, sizeof b, "L %c%d.%d", u->vu_l10 < 0 ? '-' : '+', l / 10, l % 10);
            u8_txt(6, 80, b, 2, 1);
            snprintf(b, sizeof b, "R %c%d.%d", u->vu_r10 < 0 ? '-' : '+', r / 10, r % 10);
            u8_txt(6, 100, b, 2, 1);
            u8_txt(100, 90, "VU", 2, 1);
        }
        break;
    case 2:
        u8_vu_needle(58, u->vu_l10, u->vu_pk_l, "L");           /* 12 px of clear space between the two dials */
        u8_vu_needle(118, u->vu_r10, u->vu_pk_r, "R");
        break;
    }
}

/* ---- GAMES menu with a small icon per game ---- */
static void u8_icon(int g, int x, int y, int on) {                 /* 20 x 20 */
    switch (g) {
    case 0:                                                        /* pong */
        ui_rect(x + 1, y + 4, x + 2, y + 12, 1, on); ui_rect(x + 17, y + 7, x + 18, y + 15, 1, on);
        ui_rect(x + 9, y + 8, x + 11, y + 10, 1, on);
        for (int k = 0; k < 20; k += 4) ui_px(x + 10, y + k, on);
        break;
    case 1:                                                        /* breakout */
        for (int r = 0; r < 3; r++) for (int c = 0; c < 4; c++) ui_rect(x + c * 5, y + r * 4, x + c * 5 + 3, y + r * 4 + 2, 1, on);
        ui_rect(x + 8, y + 17, x + 13, y + 18, 1, on); ui_rect(x + 10, y + 12, x + 12, y + 14, 1, on);
        break;
    case 2:                                                        /* snake */
        for (int k = 0; k < 4; k++) ui_rect(x + 1 + k * 4, y + 14, x + 3 + k * 4, y + 16, 1, on);
        for (int k = 0; k < 3; k++) ui_rect(x + 13, y + 10 - k * 4, x + 15, y + 12 - k * 4, 1, on);
        ui_px(x + 4, y + 4, on); ui_px(x + 3, y + 5, on); ui_px(x + 5, y + 5, on); ui_px(x + 4, y + 6, on);
        break;
    default:                                                       /* tetris */
        for (int k = 0; k < 3; k++) ui_rect(x + 1 + k * 5, y + 11, x + 4 + k * 5, y + 14, 1, on);
        ui_rect(x + 6, y + 6, x + 9, y + 9, 1, on);
        ui_rect(x + 12, y + 1, x + 15, y + 4, 1, on); ui_rect(x + 12, y + 6, x + 15, y + 9, 1, on);
        break;
    }
}
static void u8_games(const ui_t *u) {
    static const char *const names[4] = { "PONG", "BREAKOUT", "SNAKE", "TETRIS" };
    char hi[16];
    u8_head(u, "GAMES");
    for (int i = 0; i < 4; i++) {
        int y = 14 + i * 25, sel = (i == u->game_sel);
        if (i == 0) snprintf(hi, sizeof hi, "VS CPU"); else snprintf(hi, sizeof hi, "BEST %ld", (long)u->game_hi[i]);
        if (sel) ui_rect(0, y, 127, y + 23, 1, 1);
        u8_icon(i, 4, y + 2, !sel);
        u8_txt(30, y, names[i], 2, !sel);
        u8_txt(30, y + 16, hi, 1, !sel);
    }
    u8_hint("TURN:PICK HOLD:PLAY");
}

static void u8_display(const ui_t *u) {
    char l[28];
    u8_head(u, "DISPLAY");
    for (int i = 0; i < UI_NBRIGHT; i++) {
        int y = 14 + i * 14, sel = (i == u->bright);
        if (sel) ui_rect(0, y, 127, y + 12, 1, 1);
        u8_txt(8, y + 3, ui_bright_names[i], 1, !sel);
        if (sel) u8_rtxt(122, y + 3, "NOW", 1, 0);
    }
    u8_txt(2, 90, "BRIGHTNESS", 1, 1);
    ui_rect(2, 100, 125, 108, 0, 1);
    ui_rect(4, 102, 4 + (int)ui_bright_val[u->bright] * 119 / 255, 106, 1, 1);
    if (u->bright == UI_SAVER_BLANK) u8_txt(2, 112, "DISPLAY OFF AFTER 5 MIN", 1, 1);
    else { snprintf(l, sizeof l, "CONTRAST %02X OF FF", ui_bright_val[u->bright]); u8_txt(2, 112, l, 1, 1); }
}

static void u8_demo(const ui_t *u) {
    u8_head(u, "DEMO MODE");
    u8_ctxt(30, "DEMO", 3, 1);
    u8_ctxt(62, "STEPS THROUGH", 1, 1);
    u8_ctxt(74, "EVERY PAGE", 1, 1);
    u8_ctxt(92, "ANY TURN OR PRESS", 1, 1);
    u8_ctxt(102, "STOPS IT", 1, 1);
    u8_hint("HOLD:START");
}

/* group name pop-up, drawn over the page for a moment after the button switches group */
/* ---- AUDIO group ---- */
static void u8_audio(const ui_t *u) {
    char b[14];
    u8_head(u, "AUDIO");
    static const int pg[4] = { PG_VOL, PG_BAL, PG_BASS, PG_TREB };
    static const char *const nm[4] = { "VOLUME", "BALANCE", "BASS", "TREBLE" };
    for (int i = 0; i < 4; i++) {
        int y = 16 + i * 14;
        u8_txt(4, y, nm[i], 1, 1);
        ui_fx_text(u, pg[i], b);
        u8_rtxt(124, y, b, 1, 1);
        for (int x = 4; x < 124; x += 2) ui_px(x, y + 9, 1);
    }
    u8_txt(4, 74, "CHANNELS", 1, 1);
    u8_rtxt(124, 74, ui_ch_names[u->fx_chan], 1, 1);
    u8_ctxt(94, "ALL FLAT: BIT-EXACT", 1, 1);
    u8_hint("HOLD:RESET ALL");
}
/* slider 0..1000 (fill from the left) or -1000..1000 (fill from the centre) */
static void u8_slider(int y, int v, bool centre) {
    ui_rect(8, y, 119, y + 10, 0, 1);
    if (centre) {
        int c = 63, x = c + v * 52 / 1000;
        if (x >= c) ui_rect(c, y + 2, x, y + 8, 1, 1); else ui_rect(x, y + 2, c, y + 8, 1, 1);
        ui_rect(c, y - 3, c, y + 13, 1, 1);
    } else {
        ui_rect(10, y + 2, 10 + v * 108 / 1000, y + 8, 1, 1);
    }
}
static void u8_fxval(const ui_t *u) {
    char b[14];
    int p = u->page;
    u8_head(u, ui_fx_title(p));
    ui_fx_text(u, p, b);
    int sc = u8_w(b, 3) <= 120 ? 3 : 2;
    u8_ctxt(26, b, sc, 1);
    int v = p == PG_VOL ? (UI_FX_VOL_MAX - u->fx_vol) * 1000 / UI_FX_VOL_MAX
          : p == PG_BAL ? u->fx_bal * 1000 / UI_FX_BAL_MAX
          : (p == PG_BASS ? u->fx_bass : u->fx_treb) * 1000 / UI_FX_TONE_MAX;
    u8_slider(62, v, p != PG_VOL);
    if (p == PG_VOL) { u8_txt(8, 76, "-30", 1, 1); u8_rtxt(120, 76, "0", 1, 1); }
    else if (p == PG_BAL) { u8_txt(8, 76, "L", 1, 1); u8_rtxt(120, 76, "R", 1, 1); }
    else { u8_txt(8, 76, "-10", 1, 1); u8_rtxt(120, 76, "+10", 1, 1); }
    if (p == PG_BASS) u8_ctxt(92, "SHELF BELOW 100 HZ", 1, 1);
    if (p == PG_TREB) u8_ctxt(92, "SHELF ABOVE 8 KHZ", 1, 1);
    if (p == PG_VOL)  u8_ctxt(92, "ATTENUATION ONLY", 1, 1);
    if (p == PG_BAL)  u8_ctxt(92, "TURNS ONE SIDE DOWN", 1, 1);
    if (u->edit) { ui_rect(46, 102, 81, 112, 1, 1); u8_ctxt(104, "EDIT", 1, 0); }
    u8_hint(u->edit ? "TURN:SET PRESS:DONE" : "HOLD:EDIT");
}
static void u8_chan(const ui_t *u) {
    u8_head(u, "CHANNELS");
    for (int i = 0; i < UI_NCH; i++) {
        int y = 14 + i * 14, sel = (i == u->fx_chan);
        if (sel) ui_rect(0, y, 127, y + 12, 1, 1);
        u8_txt(8, y + 3, ui_ch_names[i], 1, !sel);
        if (sel) u8_rtxt(122, y + 3, "NOW", 1, 0);
    }
    u8_ctxt(88, "INVERT FLIPS POLARITY", 1, 1);
    u8_hint("HOLD:NEXT");
}
static void u8_toast(const ui_t *u) {
    const char *nm = ui_groups[u->grp].name;
    int sc = u8_w(nm, 2) <= 108 ? 2 : 1;
    ui_rect(6, 44, 121, 84, 1, 0);
    ui_rect(6, 44, 121, 84, 0, 1);
    ui_rect(8, 46, 119, 82, 0, 1);
    u8_ctxt(sc == 2 ? 52 : 56, nm, sc, 1);
    for (int g = 0; g < UI_NGROUPS; g++) {
        int x = 64 - (UI_NGROUPS * 10) / 2 + 3 + g * 10;
        if (g == u->grp) ui_rect(x - 1, 72, x + 3, 76, 1, 1); else ui_rect(x, 73, x + 2, 75, 0, 1);
    }
}

static void ui128_draw(const ui_t *u) {
    oled_clear();
    switch (u->page) {
    default:
    case PG_STATUS: u8_status(u); break;
    case PG_LEVELS: u8_levels(u); break;
    case PG_VU:     u8_vu(u);     break;
    case PG_PEAKS:  u8_peaks(u);  break;
    case PG_SCOPE:  u8_scope(u);  break;
    case PG_UPTIME: u8_uptime(u); break;
    case PG_ERRORS: u8_errors(u); break;
    case PG_TEMP:   u8_temp(u);   break;
    case PG_SUPPLY: u8_supply(u); break;
    case PG_CPU:    u8_cpu(u);    break;
    case PG_WORD:   u8_word(u);   break;
    case PG_I2S:    u8_i2s(u);    break;
    case PG_PIPE:   u8_pipe(u);   break;
    case PG_FIFO:   u8_fifo(u);   break;
    case PG_HIST:   u8_hist(u);   break;
    case PG_PHASE:  u8_phase(u);  break;
    case PG_FALL:   u8_fall(u);   break;
    case PG_TREND:  u8_trend(u);  break;
    case PG_QUAL:   u8_qual(u);   break;
    case PG_BITS:   u8_bits(u);   break;
    case PG_GAME:   u8_games(u);  break;
    case PG_DISPLAY: u8_display(u); break;
    case PG_DEMO:   u8_demo(u);   break;
    case PG_AUDIO:  u8_audio(u);  break;
    case PG_VOL: case PG_BAL: case PG_BASS: case PG_TREB: u8_fxval(u); break;
    case PG_CHAN:   u8_chan(u);   break;
    }
}
#endif
