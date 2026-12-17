#ifndef SSD1306_H
#define SSD1306_H
/*
 * Minimal SSD1306 128x64 I2C driver (header only) with a tiny 5x7 font.
 * Font holds only the characters the status screen needs; anything else
 * prints as a blank.
 */
#include <stdint.h>
#include <string.h>
#include "hardware/i2c.h"
#include "hardware/gpio.h"
#include "pico/stdlib.h"

#define OLED_ADDR 0x3C          /* some modules use 0x3D (see the solder pads on the back) */

/* Display chip. Default 1 = SH1107 128x128, the EstarDyn 1.5 inch 4-pin I2C module (VCC GND SCL SDA): ui128.h draws
 * every page natively for 128 rows and the games use the whole screen. 0 = SSD1306 128x64 (0.96 inch), with the
 * 64-row layouts in ui.h. */
#ifndef OLED_SH1107
#define OLED_SH1107 1
#endif
#ifndef OLED_SH1106
#define OLED_SH1106 0           /* 1 = SH1106 128x64 (common 1.3" module): 132-column RAM, picture starts at column 2.
                                 * Only used when OLED_SH1107 is 0. Set 0 for a real SSD1306 (0.96"). */
#endif
#define OLED_I2C_HZ 400000      /* I2C clock; 1000000 refreshes about twice as fast if the module and wiring allow it (short wires, 4.7k pull-ups) */
#define OLED_FLIP   0           /* 1 = rotate the picture 180 degrees (upside down / mirrored) */
#define OLED_DISP_OFFSET 0x00   /* SH1107 display offset; try 0x60 (or 0x20) if the picture is shifted or wrapped */
#define OLED_SH1107_DCDC 0x8B   /* SH1107 DC-DC: 0x8B = internal DC-DC on (power-on default; use this if the screen is dark),
                                 * 0x8A = off (for modules that have their own boost converter) */
#define OLED_COL_OFFSET (OLED_SH1106 && !OLED_SH1107 ? 2 : 0)  /* if the picture is shifted 2 px, change this 2 <-> 0 */
#define OLED_PAGES (OLED_SH1107 ? 16 : 8)   /* 8-row pages: 16 for 128 rows, 8 for 64 rows */
#define OLED_H     (OLED_PAGES * 8)

static uint8_t oled_fb[OLED_PAGES][128]; /* [page][column], 1 = pixel on */
static uint8_t oled_shadow[OLED_PAGES][128];   /* what the panel currently shows: oled_flush only sends pages that changed */
static bool    oled_force = true;              /* send every page on the next flush (after init, wake-up or an I2C error) */

static const char oled_chars[] = " 0123456789-:.ACEFGIKLNORSDMPTVQUHZBJWXY/+>";
static const uint8_t oled_font[][5] = {
    {0x00,0x00,0x00,0x00,0x00}, /* space */
    {0x3E,0x51,0x49,0x45,0x3E}, {0x00,0x42,0x7F,0x40,0x00}, {0x42,0x61,0x51,0x49,0x46},
    {0x21,0x41,0x45,0x4B,0x31}, {0x18,0x14,0x12,0x7F,0x10}, {0x27,0x45,0x45,0x45,0x39},
    {0x3C,0x4A,0x49,0x49,0x30}, {0x01,0x71,0x09,0x05,0x03}, {0x36,0x49,0x49,0x49,0x36},
    {0x06,0x49,0x49,0x29,0x1E}, /* 0-9 */
    {0x08,0x08,0x08,0x08,0x08}, /* - */
    {0x00,0x36,0x36,0x00,0x00}, /* : */
    {0x00,0x60,0x60,0x00,0x00}, /* . */
    {0x7E,0x11,0x11,0x11,0x7E}, /* A */
    {0x3E,0x41,0x41,0x41,0x22}, /* C */
    {0x7F,0x49,0x49,0x49,0x41}, /* E */
    {0x7F,0x09,0x09,0x09,0x01}, /* F */
    {0x3E,0x41,0x49,0x49,0x7A}, /* G */
    {0x00,0x41,0x7F,0x41,0x00}, /* I */
    {0x7F,0x08,0x14,0x22,0x41}, /* K */
    {0x7F,0x40,0x40,0x40,0x40}, /* L */
    {0x7F,0x04,0x08,0x10,0x7F}, /* N */
    {0x3E,0x41,0x41,0x41,0x3E}, /* O */
    {0x7F,0x09,0x19,0x29,0x46}, /* R */
    {0x46,0x49,0x49,0x49,0x31}, /* S */
    {0x7F,0x41,0x41,0x22,0x1C}, /* D */
    {0x7F,0x02,0x0C,0x02,0x7F}, /* M */
    {0x7F,0x09,0x09,0x09,0x06}, /* P */
    {0x01,0x01,0x7F,0x01,0x01}, /* T */
    {0x1F,0x20,0x40,0x20,0x1F}, /* V */
    {0x3E,0x41,0x51,0x21,0x5E}, /* Q */
    {0x3F,0x40,0x40,0x40,0x3F}, /* U */
    {0x7F,0x08,0x08,0x08,0x7F}, /* H */
    {0x61,0x51,0x49,0x45,0x43}, /* Z */
    {0x7F,0x49,0x49,0x49,0x36}, /* B */
    {0x20,0x40,0x41,0x3F,0x01}, /* J */
    {0x3F,0x40,0x38,0x40,0x3F}, /* W */
    {0x63,0x14,0x08,0x14,0x63}, /* X */
    {0x07,0x08,0x70,0x08,0x07}, /* Y */
    {0x20,0x10,0x08,0x04,0x02}, /* / */
    {0x08,0x08,0x3E,0x08,0x08}, /* + */
    {0x00,0x41,0x22,0x14,0x08}, /* > */
};

static volatile int oled_err;   /* set when an I2C write fails or times out; main.c then recovers the bus */
#define OLED_TMO_US 5000

static inline void oled_cmd(i2c_inst_t *i2c, uint8_t c) {
    uint8_t b[2] = {0x00, c};
    if (i2c_write_timeout_us(i2c, OLED_ADDR, b, 2, false, OLED_TMO_US) < 0) oled_err = 1;
}

/* Frees an I2C bus that the OLED is holding low (it can get stuck mid-byte after a glitch or an
 * interrupted transfer, and a Pico reset does not reset the OLED). Clocks SCL up to 9 times until SDA
 * is released, then issues a STOP. Call with the I2C peripheral de-initialised. */
static inline void oled_bus_recover(uint sda, uint scl) {
    gpio_init(sda); gpio_set_dir(sda, GPIO_IN); gpio_pull_up(sda);
    gpio_init(scl); gpio_set_dir(scl, GPIO_OUT); gpio_put(scl, 1);
    sleep_us(10);
    for (int i = 0; i < 9 && !gpio_get(sda); i++) {
        gpio_put(scl, 0); sleep_us(10);
        gpio_put(scl, 1); sleep_us(10);
    }
    gpio_set_dir(sda, GPIO_OUT); gpio_put(sda, 0); sleep_us(10);   /* STOP: SDA low->high while SCL high */
    gpio_put(scl, 1); sleep_us(10);
    gpio_put(sda, 1); sleep_us(10);
    gpio_set_dir(sda, GPIO_IN);
}

#if OLED_SH1107
static inline void oled_blank_all(i2c_inst_t *i2c);
static inline void oled_init(i2c_inst_t *i2c) {
    static const uint8_t seq[] = {
        0xAE,                   /* display off */
        0xD5, 0x80,             /* clock divide / oscillator: a faster oscillator raises the panel's own refresh rate */
        0xDC, 0x00,             /* display start line 0 */
        0x81, 0x4F,             /* contrast */
        0x20,                   /* page addressing mode */
        OLED_FLIP ? 0xA1 : 0xA0,/* segment remap */
        OLED_FLIP ? 0xC8 : 0xC0,/* COM scan direction */
        0xA8, 0x7F,             /* multiplex 128 */
        0xD3, OLED_DISP_OFFSET, /* display offset */
        0xD9, 0x22,             /* pre/discharge */
        0xDB, 0x35,             /* VCOM deselect */
        0xAD, OLED_SH1107_DCDC, /* DC-DC control */
        0xA4, 0xA6 };
    oled_cmd(i2c, 0xAE);
    for (unsigned i = 1; i < sizeof seq; i++) oled_cmd(i2c, seq[i]);
    oled_blank_all(i2c);
    oled_force = true;
    oled_cmd(i2c, 0xAF);
}
#else
static inline void oled_init(i2c_inst_t *i2c) {
    static const uint8_t seq[] = {
        0xAE, 0xD5, 0x80, 0xA8, 0x3F, 0xD3, 0x00, 0x40,
#if OLED_SH1106
        0xAD, 0x8B,             /* SH1106: internal DC-DC on (no horizontal addressing mode on this chip) */
#else
        0x8D, 0x14,             /* internal charge pump */
        0x20, 0x00,             /* horizontal addressing */
#endif
        0xA1, 0xC8,             /* flip both axes: 0xA0/0xC0 if the image is upside down */
        0xDA, 0x12, 0x81, 0xCF, 0xD9, 0xF1, 0xDB, 0x40,
        0xA4, 0xA6, 0xAF };
    for (unsigned i = 0; i < sizeof seq; i++) oled_cmd(i2c, seq[i]);
    oled_force = true;
}
#endif

static inline void oled_clear(void) { memset(oled_fb, 0, sizeof oled_fb); }

/* panel brightness (0x00..0xFF) and display on/off (the panel keeps its picture while off) */
static inline void oled_contrast(i2c_inst_t *i2c, uint8_t v) { oled_cmd(i2c, 0x81); oled_cmd(i2c, v); }
static inline void oled_power(i2c_inst_t *i2c, int on) { if (on) oled_force = true; oled_cmd(i2c, on ? 0xAF : 0xAE); }

/* single pixel, x 0..127, y 0..63 (out of range is ignored) */
static inline void oled_pixel(int x, int y) {
    if (x < 0 || x > 127 || y < 0 || y > OLED_H - 1) return;
    oled_fb[y >> 3][x] |= (uint8_t)(1u << (y & 7));
}

/* text on page row 'page' (0..7), x in pixels */
static inline void oled_text(int page, int x, const char *s) {
    for (; *s && x <= 122; s++, x += 6) {
        const char *p = strchr(oled_chars, *s);
        const uint8_t *g = oled_font[p ? (p - oled_chars) : 0];
        for (int i = 0; i < 5; i++) oled_fb[page][x + i] = g[i];
        oled_fb[page][x + 5] = 0;
    }
}

/* horizontal bar over two pages, 'w' pixels wide from x0, with a thin outline */
static inline void oled_bar(int page, int x0, int maxw, int w) {
    if (w > maxw) w = maxw;
    for (int x = 0; x < maxw; x++) {
        uint8_t col = (x == 0 || x == maxw - 1) ? 0x7E : 0x42;  /* outline */
        if (x < w) col = 0x7E;                                   /* fill */
        oled_fb[page][x0 + x] = col;
    }
}

#if OLED_SH1107
/* clears all 16 hardware pages so nothing random shows at power-up */
static inline void oled_blank_all(i2c_inst_t *i2c) {
    uint8_t buf[129] = {0x40};
    for (int pg = 0; pg < 16; pg++) {
        oled_cmd(i2c, 0xB0 + pg); oled_cmd(i2c, 0x00); oled_cmd(i2c, 0x10);
        if (i2c_write_timeout_us(i2c, OLED_ADDR, buf, 129, false, 20000) < 0) { oled_err = 1; return; }
    }
}
#endif
#define OLED_HW_PAGE(pg) (pg)

static inline void oled_flush(i2c_inst_t *i2c) {
    /* Only pages whose pixels changed are sent, so a still picture costs no I2C time and a moving bar or number
     * touches just its own rows (less tearing and flicker). Page address and data go out in one I2C transaction. */
    for (int pg = 0; pg < OLED_PAGES; pg++) {
        if (!oled_force && memcmp(oled_shadow[pg], oled_fb[pg], 128) == 0) continue;
        uint8_t buf[7 + 128];
        buf[0] = 0x80; buf[1] = (uint8_t)(0xB0 + OLED_HW_PAGE(pg));                 /* page address */
        buf[2] = 0x80; buf[3] = (uint8_t)(0x00 | (OLED_COL_OFFSET & 0x0F));         /* column low nibble */
        buf[4] = 0x80; buf[5] = (uint8_t)(0x10 | (OLED_COL_OFFSET >> 4));           /* column high nibble */
        buf[6] = 0x40;                                                              /* data follows */
        memcpy(buf + 7, oled_fb[pg], 128);
        if (i2c_write_timeout_us(i2c, OLED_ADDR, buf, sizeof buf, false, 20000) < 0) { oled_err = 1; oled_force = true; return; }
        memcpy(oled_shadow[pg], oled_fb[pg], 128);
    }
    oled_force = false;
}

#endif
