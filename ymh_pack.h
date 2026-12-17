#ifndef YMH_PACK_H
#define YMH_PACK_H
/*
 * Builds the four 32-bit words that ymh_i2s_out shifts out for one I2S frame.
 *
 * One BCK clock = one 2-bit "pair":  bit0 = DIN, bit1 = LRCK.
 * Pair j of a word sits at bits [2j+1:2j]; pair 0 goes out first.
 *
 * Standard I2S, 64 clocks per frame (clock n = 0..63):
 *   DIN : n = 0..31  -> left  word bits 31..0   (MSB first)
 *         n = 32..63 -> right word bits 31..0
 *   LRCK: low for left, high for right, changing ONE clock before the MSB:
 *         high for n = 31..62, low for n = 63 and n = 0..30
 *
 * 'left' and 'right' are the 20-bit samples left-aligned in 32 bits
 * (sample << 12), exactly what ymh_capture pushes.
 */
#include <stdint.h>

static uint16_t ymh_tab[256];

/* ymh_tab[b]: 8 clocks of DIN for byte b, MSB first, on even bit positions */
static inline void ymh_build_table(void) {
    for (int b = 0; b < 256; b++) {
        uint16_t v = 0;
        for (int j = 0; j < 8; j++) {
            v |= (uint16_t)(((b >> (7 - j)) & 1) << (2 * j));
        }
        ymh_tab[b] = v;
    }
}

/* 16 data bits (MSB first) -> 16 clocks of DIN in one word, LRCK bits left at 0 */
static inline uint32_t ymh_spread16(uint32_t h) {
    return (uint32_t)ymh_tab[(h >> 8) & 0xFFu] | ((uint32_t)ymh_tab[h & 0xFFu] << 16);
}

static inline void ymh_build_frame(uint32_t left, uint32_t right, uint32_t out[4]) {
    out[0] = ymh_spread16(left >> 16);                       /* n =  0..15, LRCK low            */
    out[1] = ymh_spread16(left & 0xFFFFu)  | 0x80000000u;    /* n = 16..31, LRCK high at n = 31 */
    out[2] = ymh_spread16(right >> 16)     | 0xAAAAAAAAu;   /* n = 32..47, LRCK high           */
    out[3] = ymh_spread16(right & 0xFFFFu) | 0x2AAAAAAAu;    /* n = 48..63, LRCK low at n = 63  */
}

#endif
