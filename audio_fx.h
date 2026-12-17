/* audio_fx.h - the AUDIO menu: volume trim, balance, channel mode and bass / treble.
 *
 * Core 0 (menu) turns the settings into a few numbers (fx_apply); core 1 applies them to every
 * frame (fx_process). With everything at its neutral value g_fx_mode is 0 and fx_process returns at
 * once, so the sound is bit-exact. All of it is plain float maths with no calls, so it stays in the
 * RAM-resident audio loop; the cost is about 100 cycles a frame out of ~3400.
 *
 * Order: mono -> bass / treble -> volume, balance and polarity -> clip to 20 bits.
 * Volume is attenuation only (0 .. -30 dB): a boost would clip the 20-bit word. */
#ifndef AUDIO_FX_H
#define AUDIO_FX_H
#include <math.h>
#include "ui.h"

#define FX_MONO  1u
#define FX_TONE  2u
#define FX_GAIN  4u
#define FX_SHELF_FS 44100.0

typedef struct { float b0, b1, b2, a1, a2; } fx_bq_t;
static fx_bq_t g_fx_bq[2][2];                    /* [coefficient set][0 bass, 1 treble] */
static volatile uint8_t g_fx_set;                /* set core 1 reads; core 0 writes the other one, then flips */
static volatile float g_fx_gl = 1.0f, g_fx_gr = 1.0f;
static volatile uint32_t g_fx_mode;              /* FX_* bits, 0 = bypass */
static float g_fx_z[2][2][2];                    /* filter state [channel][filter][2], core 1 only */

static inline void fx_process(int32_t *pl, int32_t *pr) {      /* core 1, once per frame */
    uint32_t m = g_fx_mode;
    if (!m) return;
    float l = (float)*pl, r = (float)*pr;
    if (m & FX_MONO) { l = r = 0.5f * (l + r); }
    if (m & FX_TONE) {
        const fx_bq_t *c = g_fx_bq[g_fx_set];
        for (int f = 0; f < 2; f++) {
            float yl = c[f].b0 * l + g_fx_z[0][f][0];
            g_fx_z[0][f][0] = c[f].b1 * l - c[f].a1 * yl + g_fx_z[0][f][1];
            g_fx_z[0][f][1] = c[f].b2 * l - c[f].a2 * yl;
            l = yl;
            float yr = c[f].b0 * r + g_fx_z[1][f][0];
            g_fx_z[1][f][0] = c[f].b1 * r - c[f].a1 * yr + g_fx_z[1][f][1];
            g_fx_z[1][f][1] = c[f].b2 * r - c[f].a2 * yr;
            r = yr;
        }
    } else {
        g_fx_z[0][0][0] = g_fx_z[0][0][1] = g_fx_z[0][1][0] = g_fx_z[0][1][1] = 0.0f;
        g_fx_z[1][0][0] = g_fx_z[1][0][1] = g_fx_z[1][1][0] = g_fx_z[1][1][1] = 0.0f;
    }
    l *= g_fx_gl; r *= g_fx_gr;
    if (l > 524287.0f) l = 524287.0f; else if (l < -524288.0f) l = -524288.0f;
    if (r > 524287.0f) r = 524287.0f; else if (r < -524288.0f) r = -524288.0f;
    *pl = (int32_t)(l + (l >= 0.0f ? 0.5f : -0.5f));
    *pr = (int32_t)(r + (r >= 0.0f ? 0.5f : -0.5f));
}

/* RBJ shelving filter (slope 1): 100 Hz low shelf for the bass, 8 kHz high shelf for the treble */
static void fx_shelf(fx_bq_t *q, bool high, int db) {
    if (db == 0) { q->b0 = 1.0f; q->b1 = q->b2 = q->a1 = q->a2 = 0.0f; return; }
    double A = pow(10.0, db / 40.0), w = 2.0 * 3.14159265358979 * (high ? 8000.0 : 100.0) / FX_SHELF_FS;
    double cs = cos(w), al = sin(w) / 2.0 * sqrt(2.0), sa = 2.0 * sqrt(A) * al;
    double b0, b1, b2, a0, a1, a2;
    if (!high) {
        b0 = A * ((A + 1) - (A - 1) * cs + sa);  b1 = 2 * A * ((A - 1) - (A + 1) * cs);  b2 = A * ((A + 1) - (A - 1) * cs - sa);
        a0 = (A + 1) + (A - 1) * cs + sa;        a1 = -2 * ((A - 1) + (A + 1) * cs);     a2 = (A + 1) + (A - 1) * cs - sa;
    } else {
        b0 = A * ((A + 1) + (A - 1) * cs + sa);  b1 = -2 * A * ((A - 1) + (A + 1) * cs); b2 = A * ((A + 1) + (A - 1) * cs - sa);
        a0 = (A + 1) - (A - 1) * cs + sa;        a1 = 2 * ((A - 1) - (A + 1) * cs);      a2 = (A + 1) - (A - 1) * cs - sa;
    }
    q->b0 = (float)(b0 / a0); q->b1 = (float)(b1 / a0); q->b2 = (float)(b2 / a0);
    q->a1 = (float)(a1 / a0); q->a2 = (float)(a2 / a0);
}

static void fx_apply(const ui_t *u) {            /* core 0: publish the settings to core 1 */
    uint32_t m = 0;
    uint8_t ns = (uint8_t)(g_fx_set ^ 1u);
    fx_shelf(&g_fx_bq[ns][0], false, u->fx_bass);
    fx_shelf(&g_fx_bq[ns][1], true,  u->fx_treb);
    g_fx_set = ns;
    float vl = (float)pow(10.0, -(u->fx_vol + (u->fx_bal > 0 ?  u->fx_bal : 0)) / 20.0);
    float vr = (float)pow(10.0, -(u->fx_vol + (u->fx_bal < 0 ? -u->fx_bal : 0)) / 20.0);
    if (u->fx_chan == UI_CH_INV_L || u->fx_chan == UI_CH_INV_B) vl = -vl;
    if (u->fx_chan == UI_CH_INV_R || u->fx_chan == UI_CH_INV_B) vr = -vr;
    g_fx_gl = vl; g_fx_gr = vr;
    if (u->fx_chan == UI_CH_MONO) m |= FX_MONO;
    if (u->fx_bass || u->fx_treb) m |= FX_TONE;
    if (u->fx_vol || u->fx_bal || u->fx_chan >= UI_CH_INV_L) m |= FX_GAIN;
    g_fx_mode = m;
}
#endif
