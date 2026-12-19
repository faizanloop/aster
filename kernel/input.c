/* SPDX-License-Identifier: GPL-2.0-only */
#include "kernel.h"
static Event events[128];
static unsigned head, tail;
static int x, y, buttons;
static void send(Event e) {
    /* Coalesce motion without swallowing a button edge. */
    unsigned prev = (tail - 1) & 127;
    if (e.kind == MOTION && head != tail && events[prev].kind == MOTION) {
        events[prev] = e;
        return;
    }
    unsigned next = (tail + 1) & 127;
    if (next == head)
        return;
    events[tail] = e;
    tail = next;
    tasks[DESKTOP].wake = 0;
}
int poll(Event *e) {
    if (head == tail)
        return 0;
    *e = events[head];
    events[head] = (Event){0};
    head = (head + 1) & 127;
    return 1;
}
void input_clear(void) {
    memset(events,0,sizeof events);
    head=tail=0;
}
static void mouse_byte(uint8_t b) {
    static uint8_t m[3];
    static int pos;
    if (!pos && !(b & 8))
        return;
    m[pos++] = b;
    if (pos < 3)
        return;
    pos = 0;
    if (m[0] & 0xc0)
        return;
    int dx = m[1] - ((m[0] & 0x10) ? 256 : 0);
    int dy = m[2] - ((m[0] & 0x20) ? 256 : 0);
    x = clamp(x + dx, 0, sys.w - 1);
    y = clamp(y - dy, 0, sys.h - 1);
    int old = buttons;
    buttons = m[0] & 7;
    send((Event){old == buttons ? MOTION : BUTTON, 0, 0, x, y, buttons});
}
static void key_byte(uint8_t byte) {
    static int ext, shift, alt, ctrl, caps;
    static const char plain[] =
        "\0\0331234567890-=\b\tqwertyuiop[]\n\0asdfghjkl;'\x60\0\\zxcvbnm,./\0*\0 ";
    static const char upper[] =
        "\0\033!@#$%^&*()_+\b\tQWERTYUIOP{}\n\0ASDFGHJKL:\"~\0|ZXCVBNM<>?\0*\0 ";
    if (byte == 0xe0) {
        ext = 1;
        return;
    }
    int sc = byte & 127, down = !(byte & 128), ex = ext;
    ext = 0;
    if (sc == 42 || sc == 54) {
        int bit = sc == 42 ? 1 : 2;
        shift = down ? (shift | bit) : (shift & ~bit);
        return;
    }
    if (sc == 29) {
        ctrl = down;
        return;
    }
    if (sc == 56) {
        alt = down;
        return;
    }
    if (!down)
        return;
    if (sc == 58) {
        caps ^= 1;
        return;
    }
    int k = 0;
    if (sc == 75)
        k = K_LEFT;
    else if (sc == 77)
        k = K_RIGHT;
    else if (sc == 72)
        k = K_UP;
    else if (sc == 80)
        k = K_DOWN;
    else if (sc == 83)
        k = K_DEL;
    else if (sc == 71)
        k = K_HOME;
    else if (sc == 79)
        k = K_END;
    else if (sc == 73)
        k = K_PGUP;
    else if (sc == 81)
        k = K_PGDN;
    else if (sc == 91 || sc == 92)
        k = K_MENU;
    else if (sc >= 59 && sc <= 68)
        k = K_F1 + sc - 59;
    else if (sc == 87 || sc == 88)
        k = K_F11 + sc - 87;
    else if (ex && sc == 53)
        k = '/';
    else if (sc < (int)sizeof plain - 1) {
        int letter = plain[sc] >= 'a' && plain[sc] <= 'z';
        k = (!!shift ^ (caps && letter)) ? upper[sc] : plain[sc];
    }
    if (k)
        send((Event){KEYDOWN, k, (shift ? SHIFT : 0) | (ctrl ? CONTROL : 0) | (alt ? ALT : 0), x, y,
                     buttons});
}
void input_irq(void) {
    for (int i = 0; i < 32; i++) {
        uint8_t status = in8(0x64);
        if (!(status & 1))
            break;
        uint8_t b = in8(0x60);
        if (status & 0x20)
            mouse_byte(b);
        else
            key_byte(b);
    }
}
static int ready(void) {
    for (int i = 0; i < 50000; i++)
        if (!(in8(0x64) & 2))
            return 1;
    return 0;
}
static int receive(void) {
    for (int i = 0; i < 50000; i++)
        if (in8(0x64) & 1)
            return in8(0x60);
    return -1;
}
static void cmd(uint8_t c) {
    if (ready())
        out8(0x64, c);
}
static void data(uint8_t d) {
    if (ready())
        out8(0x60, d);
}
static int mouse_cmd(uint8_t c) {
    cmd(0xd4);
    data(c);
    return receive() == 0xfa;
}
void io_init(void) {
    x = sys.w / 2;
    y = sys.h / 2;
    cmd(0xad);
    cmd(0xa7);
    for (int i = 0; i < 64 && (in8(0x64) & 1); i++)
        (void)in8(0x60);
    cmd(0x20);
    int old = receive();
    if (old < 0)
        old = 0x44;
    cmd(0x60);
    data((old | 0x43) & ~0x30);
    cmd(0xae);
    cmd(0xa8);
    data(0xf4);
    (void)receive();
    sys.mouse = mouse_cmd(0xf6) && mouse_cmd(0xf4);
    logline(sys.mouse ? "PS/2 keyboard + mouse ready" : "PS/2 keyboard only");
}
static int cmos(int reg) {
    out8(0x70, reg);
    return in8(0x71);
}
static int from_bcd(int n, int b) {
    return b ? n : 10 * (n >> 4) + (n & 15);
}
Date realtime(void) {
    for (int i = 0; i < 5000 && (cmos(0xa) & 0x80); i++) {
    }
    int config = cmos(0xb), b = config & 4;
    int hour = cmos(4);
    int h = from_bcd(hour & 127, b);
    if (!(config & 2))
        h = h % 12 + (hour & 128 ? 12 : 0);
    return (Date){2000 + from_bcd(cmos(9), b), from_bcd(cmos(8), b), from_bcd(cmos(7), b), h,
                  from_bcd(cmos(2), b),        from_bcd(cmos(0), b)};
}
