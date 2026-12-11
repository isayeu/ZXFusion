#include "zxos.h"

static void draw_frame(void) {
    for (int x = 8; x < 248; ++x) {
        zx_gfx_plot(x, 24);
        zx_gfx_plot(x, 183);
    }
    for (int y = 24; y <= 183; ++y) {
        zx_gfx_plot(8, y);
        zx_gfx_plot(247, y);
    }
}

void zx_main(void) {
    int x = 128, y = 104;
    int color = 10;

    zx_gfx_colors(7, 0);
    if (zx_gfx_mode(1) < 0 || zx_gfx_clear() < 0) {
        static const char error[] = "GRAPHICS MODE UNAVAILABLE";
        zx_write(error, sizeof(error) - 1);
        return;
    }

    static const char title[] = "ZX DRAW: SHIFT+5/6/7/8 OR ARROWS";
    zx_write(title, sizeof(title) - 1);
    static const char controls[] = "SPACE PAINT, C COLOR, ESC EXIT";
    zx_write(controls, sizeof(controls) - 1);
    static const char hint[] = "BLINKING ZX 8X8 CURSOR";
    zx_write(hint, sizeof(hint) - 1);
    draw_frame();
    zx_gfx_colors(color, 0);
    zx_gfx_cursor(x, y, 15);

    for (;;) {
        int key = zx_get_key();
        if (key == 0) {
            __asm__ __volatile__("pause");
            continue;
        }
        if (key == ZX_KEY_ESCAPE || key == 'q' || key == 'Q') return;

        if (key == ZX_KEY_UP && y > 32) y -= 8;
        else if (key == ZX_KEY_DOWN && y < 168) y += 8;
        else if (key == ZX_KEY_LEFT && x > 16) x -= 8;
        else if (key == ZX_KEY_RIGHT && x < 232) x += 8;
        else if (key == ' ') {
            if (zx_gfx_plot(x + 3, y + 3) < 0) continue;
        } else if (key == 'c' || key == 'C') {
            color = color == 15 ? 9 : color + 1;
            zx_gfx_colors(color, 0);
        }
        zx_gfx_cursor(x, y, color == 15 ? 7 : 15);
    }
}
