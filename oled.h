#ifndef __OLED_H__
#define __OLED_H__

#include "AI8051U.H"

/* SSD1306 128x64, hardware I2C on P2.4(SCL) / P2.3(SDA) */
#define OLED_W 128
#define OLED_H 64
#define OLED_I2C_ADDR 0x78

extern unsigned char xdata oled_buf[1024];

void oled_init(void);
void oled_clear(void);
void oled_refresh(void);

void oled_pixel(unsigned char x, unsigned char y, unsigned char on);
void oled_hline(unsigned char x0, unsigned char x1, unsigned char y);
void oled_vline(unsigned char x, unsigned char y0, unsigned char y1);
void oled_rect(unsigned char x0, unsigned char y0, unsigned char x1, unsigned char y1);
void oled_fill_rect(unsigned char x0, unsigned char y0, unsigned char x1, unsigned char y1);
void oled_bitmap(unsigned char x, unsigned char y, unsigned char w, unsigned char h,
                 unsigned char code *bmp);

void oled_char(unsigned char x, unsigned char y, char c);
void oled_char2(unsigned char x, unsigned char y, char c);
void oled_text(unsigned char x, unsigned char y, char code *s);
void oled_text2(unsigned char x, unsigned char y, char code *s);
void oled_num(unsigned char x, unsigned char y, unsigned long v, unsigned char digits);

#endif
