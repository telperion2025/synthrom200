/* SPDX-License-Identifier: Apache-2.0
 * palette.c - the palette utility: an icon at the right of the icon bar and a
 * window to change the colours of the desktop, of the border and the pointer.
 * A task of the ROM, as the task manager is.
 *
 * Written from the public RISC OS 2 descriptions only: the User Guide for what
 * it does, *WimpPalette for its files and Message_DataSave to save them.
 */
#include "kernel.h"
#include "desktop.h"

/* The window: three sliders, the 16 colours and four more, in OS units */
enum { LEFT = 48, STEP = 20, LEVELS = 16, WIDE = 400, SLIDER = 44, CELL = 48,
       CELLS_Y = 3 * SLIDER + 56, MORE_Y = CELLS_Y + 2 * CELL + 8, HIGH = MORE_Y + 60 };
enum { GUNS = 3, COLOURS = 20, ENTRY = 6, PALETTE_FILE = 0xFED };
enum { OK, NAME, FILE };                        /* icons of the save box */
typedef struct {
    u32 block[64];
    u32 window, save;
    int icon;                                   /* on the icon bar */
    int colour, held;                           /* held: the gun, or -1 */
    u32 menu[64], modes[96];
    char mode[4], name[212];
} utility;
static utility *P __attribute__((section(".kernel_bss")));

static const u8 usual[] = { 0, 8, 12, 15, 18, 19, 20, 21, 24, 26, 27, 28 };

static int level(int gun) { return W->palette[P->colour] >> (12 + 8 * gun) & 15; }

static void draw(void)
{
    static const char names[4][4] = { "Bor", "Ms1", "Ms2", "Ms3" };
    static const char guns[] = "RGB";
    static const u8 bars[GUNS] = { 11, 10, 8 };
    u32 *b = P->block, more;
    b[0] = P->window;
    for (more = wimp(8, 0, b, 0, 0); more && more != ~0u; more = wimp(10, 0, b, 0, 0)) {
        int x = b[1] - b[5], y = b[4] - b[6], i;
        char text[16];
        for (i = 0; i < GUNS; i++) {
            int top = y - 8 - i * SLIDER, end = x + LEFT + (level(i) + 1) * STEP;
            text_at(x + 16, top, guns + i, 1, 7);
            fill((box){ x + LEFT, top - 32, end, top }, bars[i]);
            fill((box){ end, top - 32, x + LEFT + LEVELS * STEP, top }, 0);
            frame((box){ x + LEFT, top - 32, x + LEFT + LEVELS * STEP, top }, 7);
        }
        if (P->colour < 16) add_number(add(text, "Colour "), P->colour);
        else add(text, names[P->colour - 16]);
        text_at(x + 16, y - 3 * SLIDER - 12, text, str_len(text), 7);
        for (i = 0; i < COLOURS; i++) {
            int wide = i < 16 ? CELL : 2 * CELL;
            int x0 = x + 8 + (i < 16 ? i % 8 : i - 16) * wide;
            int top = y - (i < 16 ? CELLS_Y + i / 8 * CELL : MORE_Y);
            box c = { x0, top - CELL, x0 + wide, top };
            fill(c, i < 16 ? i : 0);
            if (i >= 16) text_at(x0 + 24, top - 8, names[i - 16], 3, 7);
            frame(c, 7);
            if (i == P->colour) {
                c.x0 += 4; c.y0 += 4; c.x1 -= 4; c.y1 -= 4;
                frame(c, 7);
                c.x0 += 4; c.y0 += 4; c.x1 -= 4; c.y1 -= 4;
                frame(c, 0);
            }
        }
    }
}
static void draw_again(void)
{
    u32 r[11] = { P->window, 0, -HIGH, WIDE, 0 };
    swi(0x400C0 + 0x11, r);
}
/* The colours have new values.  With fewer or more than 16 on the screen others
 * can stand for them now. */
static void changed(void)
{
    u32 m[5] = { 20, 0, 0, 0, 9 };              /* Message_PaletteChange */
    set_palette();
    wimp(0x27, E_MESSAGE, m, 0, 0);
    if (W->colours != 16) spoil(0, screen_box());
    draw_again();
}
/* The greys between white and black */
static void match_greys(void)
{
    u32 white = W->palette[0], black = W->palette[7];
    for (int i = 1; i < 7; i++) {
        u32 c = 0;
        for (int at = 8; at < 32; at += 8) {
            int w = white >> at & 0xFF, b = black >> at & 0xFF;
            c |= (u32)(((w * (7 - i) + b * i + 3) / 7 & 0xF0) * 17 >> 4) << at;
        }
        W->palette[i] = c;
    }
}
/* While Select is held in a slider */
static void pull(void)
{
    window *w = find_window(P->window);
    u32 p[5], at = 8 + 8 * P->held, c = W->palette[P->colour];
    int v;
    wimp(0x0F, 0, p, 0, 0);
    v = ((int)p[0] - (w->vis.x0 - w->sx) - LEFT) / STEP;
    if (v < 0) v = 0;
    if (v >= LEVELS) v = LEVELS - 1;
    c = (c & ~(0xFFu << at)) | (u32)v * 17 << at;
    if (c != W->palette[P->colour]) {
        W->palette[P->colour] = c;
        set_palette();
        draw_again();
    }
    if (p[2] & (SELECT | ADJUST)) return;
    P->held = -1;
    if (P->colour == 0 || P->colour == 7) match_greys();
    changed();
}
static void clicked(int x, int y)
{
    window *w = find_window(P->window);
    int i;
    x -= w->vis.x0 - w->sx;
    y = w->vis.y1 - w->sy - y;
    if (y < 3 * SLIDER + 4) {
        if (y >= 8 && x >= LEFT - STEP) P->held = (y - 8) / SLIDER;
        return;
    }
    x = (x - 8) / CELL;
    if (x < 0 || x > 7) return;
    if (y >= MORE_Y && y < MORE_Y + CELL) i = 16 + x / 2;
    else if (y >= CELLS_Y && y < CELLS_Y + 2 * CELL) i = x + (y - CELLS_Y) / CELL * 8;
    else return;
    P->colour = i;
    draw_again();
}

/* ---- the menu ---- */

static void open_menu(int x)
{
    maker m, s;
    char text[8];
    menu_start(&s, P->modes, 96, "Mode");
    for (u32 i = 0; i < sizeof usual; i++) {
        u32 r[11] = { usual[i] };
        swi(0x3F, r);                           /* OS_CheckModeValid */
        if (r[10] & CARRY) continue;
        add_number(text, usual[i]);
        menu_item(&s, W->mode == usual[i], 0, text);
    }
    add_number(P->mode, W->mode);
    menu_writable(&s, P->mode, 4, "A0-9");
    menu_start(&m, P->menu, 64, "Palette");
    menu_item(&m, 0, P->modes, "Mode");
    menu_item(&m, 0, 0, "Invert");
    menu_item(&m, 0, (void *)P->save, "Save");
    menu_item(&m, 0, 0, "Default palette");
    wimp(0x14, 0, P->menu, x, 96 + 4 * 44);
}
static void menu_choice(const u32 *b)
{
    u32 r[11], i;
    switch (b[0]) {
    case 0:
        if ((int)b[1] < 0) return;
        r[0] = 10;
        r[1] = P->modes[7 + 6 * b[1] + 3];      /* the text of the item */
        if (swi(OS_ReadUnsigned, r)) return;
        change_mode(r[2]);
        break;
    case 1:
        for (i = 0; i < 4; i++) {
            u32 c = W->palette[i];
            W->palette[i] = W->palette[7 - i];
            W->palette[7 - i] = c;
        }
        changed();
        break;
    case 3: mem_copy(W->palette, desktop_palette, sizeof W->palette); changed(); break;
    }
}

/* ---- its files ---- */

static err save(const char *name)
{
    u8 data[COLOURS * ENTRY];
    u32 r[11] = { 10, (u32)name, PALETTE_FILE, 0, (u32)data, (u32)data + sizeof data };
    for (int i = 0; i < COLOURS; i++) {
        u32 c = W->palette[i];
        u8 *d = data + i * ENTRY;
        d[0] = 19;
        d[1] = i < 16 ? i : i - 16;
        d[2] = i < 16 ? 16 : i == 16 ? 24 : 25;
        d[3] = c >> 8;
        d[4] = c >> 16;
        d[5] = c >> 24;
    }
    return swi(OS_File, r);
}
static void close_menu(void) { wimp(0x14, 0, (void *)~0u, 0, 0); }
static void save_there(void)
{
    ROM_ERROR(drag, 0, "To save, drag the icon to a directory display");
    const char *s = P->name;
    err e = drag;
    while (*s && *s != '.') s++;
    if (*s && !(e = save(P->name))) close_menu();
    complain(e);
}
static void dropped(void)
{
    u32 p[5], *m = P->block;
    const char *s, *leaf = P->name;
    wimp(0x0F, 0, p, 0, 0);
    if (p[3] == ~0u) return;
    mem_set(m, 0, 64);
    for (s = leaf; *s; s++) if (*s == '.' || *s == ':') leaf = s + 1;
    m[4] = 1;                                   /* Message_DataSave */
    m[5] = p[3];
    m[6] = p[4];
    m[7] = p[0];
    m[8] = p[1];
    m[9] = COLOURS * ENTRY;
    m[10] = PALETTE_FILE;
    m[0] = (add((char *)(m + 11), leaf) + 4 - (char *)m) & ~3;
    wimp(0x27, E_MESSAGE, m, p[3], p[4]);
}
static void message(u32 *b)
{
    err e;
    if (b[4] == 2) {                            /* DataSaveAck */
        if ((e = save((char *)(b + 11)))) { complain(e); return; }
        close_menu();
        b[3] = b[2];
        b[4] = 3;                               /* DataLoad */
        wimp(0x27, E_RECORDED, b, b[1], 0);
    } else if (b[4] == 3 && b[10] == PALETTE_FILE) {
        complain(wimp_palette_command((char *)(b + 11)));
        b[3] = b[2];
        b[4] = 4;                               /* DataLoadAck */
        wimp(0x27, E_MESSAGE, b, b[1], 0);
    } else if (b[4] == 9 && P->held < 0) draw_again();
}

static void make_windows(void)
{
    static const u32 colours[22] = { 700, 300, 700 + WIDE, 300 + HIGH, 0, 0, ~0u,
        W_NEW | W_MOVE | W_BACK | W_CLOSE | W_TITLE, 0x01070207, 0x000C0103, 0, -HIGH, WIDE, 0,
        I_TEXT | I_HCENTRE | I_VCENTRE, 3 << 12, 0, 0, 0x656C6150, 0x657474, 0, 0 };    /* "Palette" */
    u32 b[22 + 3 * 8] = { 400, 400, 664, 596, 0, 0, ~0u, W_NEW | W_MOVE | W_AUTO | W_TITLE,
        0x01070207, 0x000C0103, 0, -196, 264, 0, I_TEXT | I_HCENTRE | I_VCENTRE, 0, 0, 0,
        0x65766153, 0x736120, 0, 3,             /* "Save as" */
        196, -180, 256, -132, I_TEXT | I_HCENTRE | I_VCENTRE | I_BORDER | I_FILL | 3 << 12
            | 7 << 24 | 1u << 28, 0x4B4F, 0, 0,                 /* "OK" */
        8, -180, 188, -132, I_TEXT | I_BORDER | I_VCENTRE | I_INDIRECT | 15 << 12 | 7u << 24,
            (u32)P->name, (u32)"A~ ", sizeof P->name,
        98, -92, 166, -24, I_SPRITE | I_HCENTRE | I_VCENTRE | 6 << 12 | 7 << 24,
            0x656C6966, 0x6465665F, 0 };        /* "file_fed" */
    static const u32 on_bar[9] = { ~0u, 0, 16, 68, 84, I_SPRITE | 3 << 12,
        0x656C6170, 0x657474, 0 };              /* "palette" */
    add(P->name, "Palette");
    P->window = wimp(1, 0, (void *)colours, 0, 0);
    changed_look(LOOK_SAVE, b, 1 << (NAME + 1) | 1 << (FILE + 1));
    P->save = wimp(1, 0, b, 0, 0);
    P->icon = wimp(2, 0, (void *)on_bar, 0, 0);
}
static void click(const u32 *b)
{
    if (b[3] == P->save) {
        if (b[4] == FILE && b[2] > 15) {
            const window *w = find_window(P->save);
            const box *f = &w->icon[FILE].b;
            u32 q[10] = { 0, 5, w->vis.x0 + f->x0, w->vis.y1 + f->y0, w->vis.x0 + f->x1, w->vis.y1 + f->y1 };
            wimp(0x10, 0, q, 0, 0);
        } else if (b[4] == OK) save_there();
    } else if (b[2] == MENU) open_menu(b[0] - 64);
    else if (b[3] == P->window) clicked(b[0], b[1]);
    else {
        u32 *o = P->block;
        o[0] = P->window;
        wimp(0x0B, 0, o, 0, 0);
        o[7] = ~0u;
        wimp(5, 0, o, 0, 0);
    }
}

void palette_task(void)
{
    u32 *b, q[11] = { 200, 0x4B534154, (u32)"Palette Utility" };
    P = get_room(sizeof *P);
    if (!P) return;
    mem_set(P, 0, sizeof *P);
    b = P->block;
    swi(0x400C0, q);
    P->held = -1;
    make_windows();
    for (;;) {
        switch (wait_event(P->held < 0, b, 5)) {
        case E_NULL: if (P->held >= 0) pull(); break;
        case E_REDRAW: draw(); break;
        case E_OPEN: wimp(5, 0, b, 0, 0); break;
        case E_CLOSE: wimp(6, 0, b, 0, 0); break;
        case E_CLICK: click(b); break;
        case E_DRAG: dropped(); break;
        case E_MENU: menu_choice(b); break;
        case E_KEY:
            if (b[0] == P->save && b[6] == 13) save_there();
            else wimp(0x1C, b[6], 0, 0, 0);
            break;
        case E_MESSAGE: case E_RECORDED:
            if (b[4] == 0) {
                give_back(P);
                P = 0;
                return;
            }
            message(b);
        }
    }
}
