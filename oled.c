#include "AI8051U.H"
#include "oled.h"
#include "assets.h"

unsigned char xdata oled_buf[1024];

static unsigned char oled_addr = OLED_I2C_ADDR;

/* ---------------- hardware I2C, blocking ---------------- */

/* Bounded wait: returns 0 on timeout so a dead/absent slave or a stuck
   bus can never hang the firmware forever. */
static unsigned char i2c_wait(void)
{
    unsigned int to;

    to = 0;
    while (!(I2CMSST & 0x40)) {
        if (++to >= 60000) {
            I2CMSST = 0x00;
            return 0;
        }
    }
    I2CMSST &= 0xBF;
    return 1;
}

static unsigned char i2c_start(void)
{
    I2CMSCR = 0x01;
    return i2c_wait();
}

static unsigned char i2c_stop(void)
{
    I2CMSCR = 0x06;
    return i2c_wait();
}

/* Official-demo style: send byte (0x02), then receive ACK (0x03). */
static unsigned char i2c_send(unsigned char dat)
{
    I2CTXD = dat;
    I2CMSCR = 0x02;
    if (!i2c_wait()) {
        return 0;
    }
    I2CMSCR = 0x03;
    return i2c_wait();
}

static unsigned char i2c_send_ack(unsigned char dat)
{
    unsigned char ok;

    I2CTXD = dat;
    I2CMSCR = 0x02;
    ok = i2c_wait();
    if (ok) {
        I2CMSCR = 0x03;
        ok = i2c_wait();
    }
    if (!ok) {
        return 0;
    }
    return (I2CMSST & 0x02) ? 0 : 1;  /* 1 = ACK received */
}

static unsigned char oled_probe(unsigned char addr)
{
    unsigned char ok;

    I2CMSST = 0x00;
    ok = i2c_start();
    if (ok) {
        ok = i2c_send_ack(addr);
    }
    i2c_stop();
    return ok;
}

static void oled_cmd(unsigned char cmd)
{
    unsigned char ok;

    ok = i2c_start();
    if (ok) ok = i2c_send(oled_addr);
    if (ok) ok = i2c_send(0x00);
    if (ok) ok = i2c_send(cmd);
    i2c_stop();
}

/* Select one hardware-I2C pin pair and set it quasi-bidirectional:
   mux 0 = SCL P2.4 / SDA P2.3, mux 1 = SCL P1.5 / SDA P1.4,
   mux 3 = SCL P3.2 / SDA P3.3 (the STC demo-board OLED pair). */
static void i2c_pins_quasi(unsigned char mux)
{
    if (mux == 1) {
        P1M0 &= (unsigned char)~0x30;
        P1M1 &= (unsigned char)~0x30;
        I2C_S1 = 0;
        I2C_S0 = 1;
    } else if (mux == 3) {
        P3M0 &= (unsigned char)~0x0C;
        P3M1 &= (unsigned char)~0x0C;
        I2C_S1 = 1;
        I2C_S0 = 1;
    } else {
        P2M0 &= (unsigned char)~0x18;
        P2M1 &= (unsigned char)~0x18;
        I2C_S1 = 0;
        I2C_S0 = 0;
    }
}

/* GPIO bit-bang bus recovery on the selected pair, run before the I2C
   peripheral is enabled: release a slave stuck mid-byte by clocking
   9 pulses out, then STOP. */
static void i2c_bus_recover(unsigned char mux)
{
    unsigned char i;
    volatile unsigned int d;

    if (mux == 1) {
        P14 = 1;
        P15 = 1;
        for (i = 0; i < 9; i++) {
            P15 = 0;
            for (d = 0; d < 200; d++) {
            }
            P15 = 1;
            for (d = 0; d < 200; d++) {
            }
        }
        P14 = 0;
        for (d = 0; d < 200; d++) {
        }
        P15 = 1;
        for (d = 0; d < 200; d++) {
        }
        P14 = 1;
    } else if (mux == 3) {
        P33 = 1;
        P32 = 1;
        for (i = 0; i < 9; i++) {
            P32 = 0;
            for (d = 0; d < 200; d++) {
            }
            P32 = 1;
            for (d = 0; d < 200; d++) {
            }
        }
        P33 = 0;
        for (d = 0; d < 200; d++) {
        }
        P32 = 1;
        for (d = 0; d < 200; d++) {
        }
        P33 = 1;
    } else {
        P23 = 1;
        P24 = 1;
        for (i = 0; i < 9; i++) {
            P24 = 0;
            for (d = 0; d < 200; d++) {
            }
            P24 = 1;
            for (d = 0; d < 200; d++) {
            }
        }
        P23 = 0;
        for (d = 0; d < 200; d++) {
        }
        P24 = 1;
        for (d = 0; d < 200; d++) {
        }
        P23 = 1;
    }
}

static void i2c_periph_on(void)
{
    I2CCFG = 0xCA;      /* enable, master, MSSPEED=10: 40M/(4*10+8)=833kHz */
    I2CPSCR = 0x00;
    I2CMSST = 0x00;
}

/* ---------------- SSD1306 ---------------- */

void oled_init(void)
{
    unsigned char mux;
    unsigned char found;

    /* Auto-scan all three hardware-I2C pin pairs x both SSD1306
       addresses; the first ACK wins. The OLED wiring pins were never
       specified, so do not rely on a single assumed pair. Mux 2 does
       not exist in hardware; mux 3 shares pins with the keys, so it is
       probed last and only used if the display really lives there. */
    found = 0;
    for (mux = 0; mux < 4 && !found; mux++) {
        if (mux == 2) {
            continue;
        }
        I2CMSCR = 0x00;
        I2CCFG = 0x00;              /* peripheral off while switching pins */
        i2c_pins_quasi(mux);
        i2c_bus_recover(mux);
        i2c_periph_on();
        if (oled_probe(0x78)) {
            oled_addr = 0x78;
            found = 1;
        } else if (oled_probe(0x7A)) {
            oled_addr = 0x7A;
            found = 1;
        }
    }
    if (!found) {
        /* No ACK anywhere: fall back to the default pair/address and
           still send the init sequence (harmless if the bus is dead). */
        I2CMSCR = 0x00;
        I2CCFG = 0x00;
        i2c_pins_quasi(0);
        i2c_periph_on();
        oled_addr = OLED_I2C_ADDR;
    }

    oled_cmd(0xAE);     /* display off */
    oled_cmd(0xD5); oled_cmd(0x80);
    oled_cmd(0xA8); oled_cmd(0x3F);
    oled_cmd(0xD3); oled_cmd(0x00);
    oled_cmd(0x40);
    oled_cmd(0x8D); oled_cmd(0x14); /* charge pump on */
    oled_cmd(0x20); oled_cmd(0x00); /* horizontal addressing mode */
    oled_cmd(0xA1);     /* segment remap */
    oled_cmd(0xC8);     /* COM scan reverse */
    oled_cmd(0xDA); oled_cmd(0x12);
    oled_cmd(0x81); oled_cmd(0xCF);
    oled_cmd(0xD9); oled_cmd(0xF1);
    oled_cmd(0xDB); oled_cmd(0x40);
    oled_cmd(0xA4);     /* resume from RAM */
    oled_cmd(0xA6);     /* normal (not inverted) */
    oled_cmd(0x2E);     /* scroll off */
    oled_cmd(0xAF);     /* display on */

    oled_clear();
    oled_refresh();
}

void oled_clear(void)
{
    unsigned int i;

    for (i = 0; i < 1024; i++) {
        oled_buf[i] = 0;
    }
}

void oled_refresh(void)
{
    unsigned char ok;
    unsigned int i;

    /* Horizontal addressing: set the full 128x8 window once, then stream
       the whole framebuffer in a single data transaction. The buffer
       layout is page-major, which matches the window scan order. */
    ok = i2c_start();
    if (ok) ok = i2c_send(oled_addr);
    if (ok) ok = i2c_send(0x00);
    if (ok) ok = i2c_send(0x21);    /* column window 0..127 */
    if (ok) ok = i2c_send(0x00);
    if (ok) ok = i2c_send(0x7F);
    if (ok) ok = i2c_send(0x22);    /* page window 0..7 */
    if (ok) ok = i2c_send(0x00);
    if (ok) ok = i2c_send(0x07);
    i2c_stop();
    if (!ok) return;

    ok = i2c_start();
    if (ok) ok = i2c_send(oled_addr);
    if (ok) ok = i2c_send(0x40);
    if (ok) {
        for (i = 0; i < 1024 && ok; i++) {
            ok = i2c_send_ack(oled_buf[i]);
        }
    }
    i2c_stop();
}

/* ---------------- drawing primitives ---------------- */

void oled_pixel(unsigned char x, unsigned char y, unsigned char on)
{
    unsigned int idx;
    unsigned char mask;

    if (x >= OLED_W || y >= OLED_H) {
        return;
    }
    idx = ((unsigned int)(y >> 3) << 7) + x;
    mask = (unsigned char)(1 << (y & 7));
    if (on) {
        oled_buf[idx] |= mask;
    } else {
        oled_buf[idx] &= (unsigned char)~mask;
    }
}

void oled_hline(unsigned char x0, unsigned char x1, unsigned char y)
{
    unsigned char t;

    if (x0 > x1) {
        t = x0; x0 = x1; x1 = t;
    }
    while (x0 <= x1) {
        oled_pixel(x0, y, 1);
        if (x0 == 255) {
            break;
        }
        x0++;
    }
}

void oled_vline(unsigned char x, unsigned char y0, unsigned char y1)
{
    unsigned char t;

    if (y0 > y1) {
        t = y0; y0 = y1; y1 = t;
    }
    while (y0 <= y1) {
        oled_pixel(x, y0, 1);
        if (y0 == 255) {
            break;
        }
        y0++;
    }
}

void oled_rect(unsigned char x0, unsigned char y0, unsigned char x1, unsigned char y1)
{
    oled_hline(x0, x1, y0);
    oled_hline(x0, x1, y1);
    oled_vline(x0, y0, y1);
    oled_vline(x1, y0, y1);
}

void oled_fill_rect(unsigned char x0, unsigned char y0, unsigned char x1, unsigned char y1)
{
    unsigned char y;

    for (y = y0; y <= y1; y++) {
        oled_hline(x0, x1, y);
        if (y == 255) {
            break;
        }
    }
}

/* Fast column-merge blit: each source column byte is OR-ed into one or
   two framebuffer bytes instead of plotting pixel by pixel. OR-only,
   so it suits the set-only drawing style; sprites that cross the right
   or bottom edge fall back to the clipped per-pixel loop. */
static void draw_cols(unsigned char x, unsigned char y, unsigned char w, unsigned char h,
                      unsigned char code *bmp)
{
    unsigned char i;
    unsigned char j;
    unsigned char b;
    unsigned char page;
    unsigned char shift;
    unsigned int idx;

    if (x >= OLED_W || y >= OLED_H) {
        return;
    }
    if ((unsigned int)x + w > OLED_W || (unsigned int)y + h > OLED_H) {
        for (i = 0; i < w; i++) {
            b = bmp[i];
            for (j = 0; j < h; j++) {
                if (b & (unsigned char)(1 << j)) {
                    oled_pixel((unsigned char)(x + i), (unsigned char)(y + j), 1);
                }
            }
        }
        return;
    }
    page = (unsigned char)(y >> 3);
    shift = (unsigned char)(y & 7);
    for (i = 0; i < w; i++) {
        b = bmp[i];
        b &= (h >= 8) ? 0xFF : (unsigned char)((1 << h) - 1);
        idx = ((unsigned int)page << 7) + x + i;
        oled_buf[idx] |= (unsigned char)(b << shift);
        if (shift && page < 7) {
            oled_buf[idx + 128] |= (unsigned char)(b >> (8 - shift));
        }
    }
}

void oled_bitmap(unsigned char x, unsigned char y, unsigned char w, unsigned char h,
                 unsigned char code *bmp)
{
    draw_cols(x, y, w, h, bmp);
}

/* ---------------- text ---------------- */

void oled_char(unsigned char x, unsigned char y, char c)
{
    unsigned char uc;

    uc = (unsigned char)c;
    if (uc < 32 || uc > 126) {
        uc = '?';
    }
    draw_cols(x, y, 5, 7, font5x7[uc - 32]);
}

void oled_char2(unsigned char x, unsigned char y, char c)
{
    unsigned char i;
    unsigned char j;
    unsigned char b;
    unsigned char uc;

    uc = (unsigned char)c;
    if (uc < 32 || uc > 126) {
        uc = '?';
    }
    for (i = 0; i < 5; i++) {
        b = font5x7[uc - 32][i];
        for (j = 0; j < 7; j++) {
            if (b & (unsigned char)(1 << j)) {
                oled_pixel((unsigned char)(x + i * 2), (unsigned char)(y + j * 2), 1);
                oled_pixel((unsigned char)(x + i * 2 + 1), (unsigned char)(y + j * 2), 1);
                oled_pixel((unsigned char)(x + i * 2), (unsigned char)(y + j * 2 + 1), 1);
                oled_pixel((unsigned char)(x + i * 2 + 1), (unsigned char)(y + j * 2 + 1), 1);
            }
        }
    }
}

void oled_text(unsigned char x, unsigned char y, char code *s)
{
    while (*s) {
        oled_char(x, y, *s);
        x = (unsigned char)(x + 6);
        s++;
    }
}

void oled_text2(unsigned char x, unsigned char y, char code *s)
{
    while (*s) {
        oled_char2(x, y, *s);
        x = (unsigned char)(x + 12);
        s++;
    }
}

void oled_num(unsigned char x, unsigned char y, unsigned long v, unsigned char digits)
{
    unsigned long div;
    unsigned char i;
    unsigned char d;

    if (digits == 0) {
        digits = 1;
    }
    if (digits > 10) {
        digits = 10;
    }
    div = 1;
    for (i = 1; i < digits; i++) {
        div *= 10UL;
    }
    for (i = 0; i < digits; i++) {
        d = (unsigned char)((v / div) % 10UL);
        oled_char(x, y, (char)('0' + d));
        x = (unsigned char)(x + 6);
        div /= 10UL;
    }
}
