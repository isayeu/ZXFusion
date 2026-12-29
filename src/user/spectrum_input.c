#include "zxos.h"

/* PC set-1 scan codes are a host input snapshot. Spectrum port decoding lives
 * here so BASIC and the 48K Z80 process use the same keyboard model. */
static int held(const unsigned char state[ZX_KEYBOARD_STATE_BYTES],
                unsigned int scan) {
    return (state[scan >> 3] & (1u << (scan & 7u))) != 0;
}

void zx_spectrum_input_update(zx_spectrum_input *input,
    const unsigned char state[ZX_KEYBOARD_STATE_BYTES], int mode) {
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
    int arrow_left = held(state, 0xcbu);
    int arrow_right = held(state, 0xcdu);
    int arrow_up = held(state, 0xc8u);
    int arrow_down = held(state, 0xd0u);
    /* The Spectrum ROM has no separate Backspace key: DELETE is CAPS SHIFT
     * plus 0.  Map the host PS/2 Backspace scan code to that pair so ROM
     * BASIC editing works just like a real keyboard. */
    int backspace = held(state, 0x0eu);
    if (mode < 0 || mode >= ZX_INPUT_MODE_COUNT) mode = ZX_INPUT_CURSOR;
    /* Matrix indices (row * 5 + column): left, right, down, up, fire.
     * 255 means no synthesized keyboard switch (Kempston-only mode). */
    static const unsigned char mapping[ZX_INPUT_MODE_COUNT][5] = {
        {19, 22, 24, 23, 20}, /* 5 8 6 7 0 */
        {19, 22, 24, 23, 255}, /* ROM cursor plus CAPS */
        {24, 23, 22, 21, 20}, /* 6 7 8 9 0 */
        {15, 16, 17, 18, 19}, /* 1 2 3 4 5 */
        {26, 25, 5, 10, 35},  /* O P A Q SPACE */
        {255, 255, 255, 255, 255}
    };
    unsigned char virtual_rows[8] = {0};
    int actions[5] = {arrow_left, arrow_right, arrow_down, arrow_up,
                     held(state, 0x9du) || held(state, 0x52u)};
    for (unsigned int action = 0; action < 5; ++action) {
        unsigned int key = mapping[mode][action];
        if (actions[action] && key < 40)
            virtual_rows[key / 5] |= (unsigned char)(1u << (key % 5));
    }
    unsigned char pressed_rows[8] = {0};
    for (unsigned int row = 0; row < 8; ++row) {
        for (unsigned int column = 0; column < 5; ++column) {
            int pressed = held(state, keys[row][column]);
            if (row == 0 && column == 0)
                pressed |= held(state, 0x36u) | held(state, 0x2au) |
                           backspace |
                           (mode == ZX_INPUT_ROM_CURSOR && (arrow_left | arrow_right |
                                             arrow_up | arrow_down));
            if (row == 4 && column == 0)
                pressed |= backspace;
            if (row == 7 && column == 1 && mode == ZX_INPUT_ROM_CURSOR)
                /* Right Ctrl is the host Symbol Shift mapping.  Accept left
                 * Ctrl too so QMP can synthesize Spectrum punctuation with a
                 * portable `ctrl+key` chord. */
                pressed |= held(state, 0x9du) || held(state, 0x1du);
            pressed |= (virtual_rows[row] >> column) & 1u;
            if (pressed) pressed_rows[row] |= (unsigned char)(1u << column);
        }
    }

    /* A Spectrum key is a switch between a half-row and a shared data line.
     * Follow all closed switches from address-selected low rows. The low
     * voltage can reach another row through one column and pull down a second
     * column, producing the real keyboard's phantom-key combinations. */
    for (unsigned int selected = 0; selected < 8; ++selected) {
      unsigned int low_rows = 1u << selected;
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
      input->columns[selected] = (unsigned char)low_columns;
    }
    input->controls = 0;
    if (arrow_right || held(state, 0x4du)) input->controls |= ZX_GAME_RIGHT;
    if (arrow_left || held(state, 0x4bu)) input->controls |= ZX_GAME_LEFT;
    if (arrow_down || held(state, 0x50u)) input->controls |= ZX_GAME_DOWN;
    if (arrow_up || held(state, 0x48u)) input->controls |= ZX_GAME_UP;
    if (held(state, 0x39u) || held(state, 0x9du) || held(state, 0x52u))
        input->controls |= ZX_GAME_FIRE;
}

int zx_spectrum_input_read(const zx_spectrum_input *input, unsigned int port) {
    if (port > 0xffffu) return -1;
    if (port & 1u) return (port & 0xe0u) == 0 ? input->controls : 0xff;
    unsigned int columns = 0;
    for (unsigned int row = 0; row < 8; ++row)
        if (!(port & (1u << (row + 8)))) columns |= input->columns[row];
    return (int)(0xbfu & ~columns);
}

int zx_spectrum_in(unsigned int port) {
    if (port > 0xffffu) return -1;
    if (port & 1u) return (port & 0xe0u) == 0 ? zx_game_controls() : 0xff;
    unsigned char state[ZX_KEYBOARD_STATE_BYTES];
    if (zx_keyboard_state(state) < 0) return -1;
    zx_spectrum_input input;
    zx_spectrum_input_update(&input, state, ZX_INPUT_ROM_CURSOR);
    return zx_spectrum_input_read(&input, port);
}
