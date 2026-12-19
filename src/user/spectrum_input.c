#include "zxos.h"

/* PC set-1 scan codes are a host input snapshot. Spectrum port decoding lives
 * here so BASIC and the 48K Z80 process use the same keyboard model. */
static int held(const unsigned char state[ZX_KEYBOARD_STATE_BYTES],
                unsigned int scan) {
    return (state[scan >> 3] & (1u << (scan & 7u))) != 0;
}

int zx_spectrum_in(unsigned int port) {
    if (port > 0xffffu) return -1;
    if (port & 1u) {
        /* Classic Kempston interface partially decodes A5-A7. */
        return (port & 0xe0u) == 0 ? zx_game_controls() : 0xff;
    }

    static const unsigned char keys[8][5] = {
        {0x2a, 0x2c, 0x2d, 0x2e, 0x2f}, /* CAPS, Z X C V */
        {0x1e, 0x1f, 0x20, 0x21, 0x22}, /* A S D F G */
        {0x10, 0x11, 0x12, 0x13, 0x14}, /* Q W E R T */
        {0x02, 0x03, 0x04, 0x05, 0x06}, /* 1 2 3 4 5 */
        {0x0b, 0x0a, 0x09, 0x08, 0x07}, /* 0 9 8 7 6 */
        {0x19, 0x18, 0x17, 0x16, 0x15}, /* P O I U Y */
        {0x1c, 0x26, 0x25, 0x24, 0x23}, /* ENTER L K J H */
        {0x39, 0x1d, 0x32, 0x31, 0x30}  /* SPACE SYM M N B */
    };
    unsigned char state[ZX_KEYBOARD_STATE_BYTES];
    if (zx_keyboard_state(state) < 0) return -1;

    int arrow_left = held(state, 0xcbu);
    int arrow_right = held(state, 0xcdu);
    int arrow_up = held(state, 0xc8u);
    int arrow_down = held(state, 0xd0u);
    unsigned char pressed_rows[8] = {0};
    for (unsigned int row = 0; row < 8; ++row) {
        for (unsigned int column = 0; column < 5; ++column) {
            int pressed = held(state, keys[row][column]);
            if (row == 0 && column == 0)
                pressed |= held(state, 0x36u) |
                           arrow_left | arrow_right | arrow_up | arrow_down;
            if (row == 7 && column == 1) pressed |= held(state, 0x9du);
            /* PC cursor keys reproduce Spectrum CAPS SHIFT + 5/6/7/8. */
            if (row == 3 && column == 4) pressed |= arrow_left;
            if (row == 4 && column == 4) pressed |= arrow_down;
            if (row == 4 && column == 3) pressed |= arrow_up;
            if (row == 4 && column == 2) pressed |= arrow_right;
            if (pressed) pressed_rows[row] |= (unsigned char)(1u << column);
        }
    }

    /* A Spectrum key is a switch between a half-row and a shared data line.
     * Follow all closed switches from address-selected low rows. The low
     * voltage can reach another row through one column and pull down a second
     * column, producing the real keyboard's phantom-key combinations. */
    unsigned int low_rows = (~port >> 8) & 0xffu;
    unsigned int low_columns = 0;
    for (;;) {
        unsigned int next_columns = low_columns;
        for (unsigned int row = 0; row < 8; ++row)
            if (low_rows & (1u << row)) next_columns |= pressed_rows[row];
        unsigned int next_rows = low_rows;
        for (unsigned int row = 0; row < 8; ++row)
            if (pressed_rows[row] & next_columns) next_rows |= 1u << row;
        if (next_columns == low_columns && next_rows == low_rows) break;
        low_columns = next_columns;
        low_rows = next_rows;
    }
    return (int)(0xbfu & ~low_columns);
}
