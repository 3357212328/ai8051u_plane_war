#include "AI8051U.H"
#include "set_io.h"
#include "set_timer.h"
#include "oled.h"
#include "game.h"
#include "ai_usb.h"

static volatile unsigned int edata g_ms;

static void tick_isr(void)
{
    g_ms++;
}

/* Bounded busy wait: never depends on the timer ISR, so startup
   cannot hang here even if the tick chain is broken. */
static void busy(unsigned int n)
{
    volatile unsigned int i;

    for (i = 0; i < n; i++) {
    }
}

#pragma OPTIMIZE(3)
static void tfpu_init(void)
{
    DMAIR = 0x3F;   /* TFPU clock = PLL */
    DMAIR = 0x31;   /* init coprocessor */
    DMAIR = 0x32;   /* clear exception */
}
#pragma OPTIMIZE(7)

void main(void)
{
    unsigned int last;
    unsigned int now;
    unsigned int acc;
    unsigned char k;

    EAXFR = 1;
    WTST = 0;
    CKCON = 0;
    CLKDIV = 1;

    /* CPU stays on HIRC 40MHz. CKMS=1 (x12), PLL input 40/4=10MHz, x12 = 120MHz for TFPU. */
    CLKSEL = 0x80;
    USBCLK = (unsigned char)((USBCLK & 0x9F) | 0x40);
    USBCLK |= 0x80;
    busy(8000);         /* PLL lock wait, >> 12us spec */
    HSCLKDIV = 1;
    TFPU_CLKDIV = 1;
    tfpu_init();
    usb_init();
    EUSB = 1;
    EA = 1;

    /* Keys P3.2/P3.3 quasi. OLED hardware-I2C pin pair is auto-scanned
       in oled_init() (P2.4/P2.3, P1.5/P1.4 and P3.2/P3.3 are tried). */
    set_io_mode(pu_mode, Pin24, Pin23, Pin32, Pin33, Pin_End);

    /* OLED power-on settle: ~200ms, timer-independent (SSD1306 POR
       window; U8G2 waits 100ms after reset before the first command). */
    for (k = 0; k < 30; k++) {
        busy(40000);
    }
    oled_init();        /* light the screen before any timer/float setup */

    set_timer_fosc(40000000L);
    set_timer_isr(Timer0, tick_isr);
    set_timer_mode(Timer0, "1ms", Timer_End);
    EUSB = 1;
    EA = 1;

    game_init((unsigned int)g_ms);

    EA = 0;
    last = g_ms;
    EA = 1;
    acc = 0;
    while (1) {
        if (bUsbOutReady) {
            usb_OUT_done();
        }
        EA = 0;
        now = g_ms;
        EA = 1;
        acc += (unsigned int)(now - last);
        last = now;
        if (acc > 132) {
            acc = 132;  /* cap catch-up at 4 steps, drop the rest */
        }
        if (acc >= 33) {
            /* Fixed 33ms game step: gameplay speed is independent of
               refresh rate. Faster refresh only shortens wall-clock
               frame time; it no longer speeds up the game itself. */
            while (acc >= 33) {
                acc -= 33;
                game_update();
            }
        }
        game_draw();
        oled_refresh();
    }
}
