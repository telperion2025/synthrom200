/* SPDX-License-Identifier: Apache-2.0
 * wimp.h - what the parts of the window manager share.
 *
 * Boxes hold their left and bottom edge but not the right and top one, in OS
 * units.  Memory of a task can only be used while it is mapped: use_task().
 */
#ifndef WIMP_H
#define WIMP_H
#include "sys.h"

typedef signed char s8;
typedef unsigned short u16;
typedef struct { int x0, y0, x1, y1; } box;
typedef const oserror *err;

enum {                                          /* events */
    E_NULL, E_REDRAW, E_OPEN, E_CLOSE, E_LEAVE, E_ENTER, E_CLICK, E_DRAG, E_KEY,
    E_MENU, E_SCROLL, E_LOSE, E_GAIN, E_MESSAGE = 17, E_RECORDED, E_ACK
};
enum {                                          /* window flags */
    W_MOVE = 1 << 1, W_AUTO = 1 << 4, W_PANE = 1 << 5, W_FREE = 1 << 6,
    W_SCROLL = 1 << 8, W_SCROLL_ONCE = 1 << 9, W_BACKDROP = 1 << 11, W_HOT = 1 << 12,
    W_OPEN = 1 << 16, W_TOP = 1 << 17, W_FULL = 1 << 18, W_FOCUS = 1 << 20,
    W_BACK = 1 << 24, W_CLOSE = 1 << 25, W_TITLE = 1 << 26, W_TOGGLE = 1 << 27,
    W_VBAR = 1 << 28, W_SIZE = 1 << 29, W_HBAR = 1 << 30
};
#define W_NEW 0x80000000u
enum {                                          /* icon flags */
    I_TEXT = 1, I_SPRITE = 2, I_BORDER = 4, I_HCENTRE = 8, I_VCENTRE = 16,
    I_FILL = 32, I_FONT = 64, I_HELP = 128, I_INDIRECT = 256, I_RIGHT = 512,
    I_ADJUST = 1 << 10, I_HALF = 1 << 11, I_SELECTED = 1 << 21,
    I_SHADED = 1 << 22, I_DELETED = 1 << 23
};
#define I_TYPE(f)  ((f) >> 12 & 15)
#define I_GROUP(f) ((f) >> 16 & 31)
enum {                                          /* parts of a window */
    P_WORK = -1, P_BACK = -2, P_CLOSE = -3, P_TITLE = -4, P_TOGGLE = -5, P_UP = -6,
    P_VBAR = -7, P_DOWN = -8, P_SIZE = -9, P_LEFT = -10, P_HBAR = -11, P_RIGHT = -12,
    P_CORNER = -13
};
enum { ADJUST = 1, MENU = 2, SELECT = 4 };

typedef struct { box b; u32 flags, data[3]; } icon;

typedef struct task task;
typedef struct window window;

struct window {
    window *next;                               /* the one below it, if open */
    window *all;                                /* list of all */
    task *owner;
    box vis;                                    /* work area on the screen */
    int sx, sy;                                 /* scroll offsets */
    u32 flags;
    u8 colour[8];   /* title text, back; work text, back; bar, slider; title with
                     * the focus, - */
    box extent;
    u32 title_flags, work_flags, sprites;
    u16 min_w, min_h;
    u32 title[3];
    int icons, room;
    icon *icon;
    task **icon_owner;                          /* of the icon bar only */
    box before;                                 /* before it was made large */
    int menu;                                   /* its level + 1, if it is one */
};

typedef struct event {
    struct event *next;
    int reason;
    u32 words;                                  /* size of the data */
    task *from;                                 /* a recorded message */
    int all;                                    /* for all tasks */
    u32 data[1];
} event;

enum { ENV_WORDS = 51, MAX_PAGES = 256 };
struct task {
    task *next;
    u32 handle;
    char name[28];
    int known;                                  /* it called Wimp_Initialise */
    int waiting;                                /* in Wimp_Poll */
    u32 mask, *block, wake;
    event *events, *unanswered;
    void (*code)(void);                         /* a task of the ROM */
    task *parent;                               /* goes on when this one polls */
    u32 pages;
    u8 page[MAX_PAGES];
    int reason;                                 /* what Wimp_Poll returns */
    u32 sp, usr[2];                             /* see task_switch */
    u32 room, *stack;
    u32 env[ENV_WORDS], running, obey, app_end, redirect[3];
    char line[256];
};

enum { MAX_BOXES = 96 };
typedef struct { int n; box b[MAX_BOXES]; } region;

enum { MENUS = 8 };
typedef struct {
    window *w;
    const u32 *data;
    int count, over;                            /* items; the one lit, or -1 */
    int height, gap;
} menu;

typedef struct {
    int dx, dy;                                 /* size of a pixel */
    int width, height;                          /* of the screen */
    int mode, colours;
    u32 colour[16];                             /* GCOL, tint << 8 */
    u32 palette[20];

    task *tasks, *now, *mapped;                 /* mapped: whose memory is there */
    u32 handles;
    u32 page_size, next_slot;
    u32 free;                                   /* pages */
    u8 free_page[MAX_PAGES];

    window *all_windows, *top;                  /* all; the open ones */
    window *bar;                                /* the icon bar */
    u8 bar_left[64];                            /* its icons on the left */
    u32 turn, started;                          /* handles */
    region dirty, list, work, other, kept;
    window *drawing;                            /* between redraw calls */
    int next_box, update;
    box clip;

    int mx, my;                                 /* the mouse */
    u32 mb;
    window *under;                              /* for enter and leave */
    int under_icon;
    struct { window *w; int icon; int x, y; u32 b, time; int count, held, type; } press;
    struct { int type; window *w; box b, limit; int x, y, shown; task *owner; } drag;
    u32 repeat;                                 /* time of the next click */
    window *lit_w;                              /* icon lit while pointed at */
    int lit;

    window *caret;
    int caret_icon, caret_x, caret_y, caret_height, caret_index;

    menu menu[MENUS];
    int menus;
    task *menu_owner;
    int menu_icon;

    u32 refs;                                   /* of messages */
    u32 *sprites;                               /* the pool */
    u32 *art;                                   /* those of the ROM, unpacked */
    int text_window, desktop;                   /* 1: opens when needed, 2: open */
    char text_title[44];
    window *hot;                                /* had the last key */
    int sub_open;
    int exiting;
    const u8 *template;                         /* file read by Wimp_OpenTemplate */
    u32 template_size;
    u32 *look[4], looked;                       /* the desktop's own windows: changed_look() */
} wimp_state;
extern wimp_state *W;
#define ENV       ((u32 *)0x17A0)

/* Offsets of the parts of a window from its work area */
#define BAR 40

/* wimp.c */
void *get_room(u32 n);                          /* freed by any reset */
void  give_back(void *p);
err   problem(u32 number, const char *text);
u32   now(void);
void  use_task(task *t);
void  post(task *t, int reason, const u32 *data, u32 words);
err   send_message(int reason, const u32 *block, u32 to, int icon, u32 *got);
task *task_of(u32 handle);
int   wild(const char *pattern, const char *name);
enum { LOOK_DIRECTORY, LOOK_SAVE, LOOK_TASKS, LOOK_ERROR };
void  changed_look(u32 which, u32 *block, u32 kept);    /* wimp.c */

err   wimp_sprites_command(const char *s);
err   wimp_palette_command(const char *s);
err   start_task(const char *line, u32 *handle);
err   start_code(void (*f)(void), const char *name, int memory);
err   desktop_starts(void);
void  desktop_ends(void);
void  k_put_page(u32 page, u32 address);
u32   k_page_at(u32 address);

/* wimpmod.S */
u32  stack_used(void);
void task_switch(task *from, task *to);
void task_start(task *from, void (*f)(void));
void task_resume(task *to);
void wrch_entry(void);

/* wimpwin.c */
int  empty(const box *b);
box  both(box a, box b);
void subtract(region *r, box b);
void keep_in(region *r, box b);
void add_box(region *r, box b);
box  outline(const window *w);
void visible(const window *w, region *r);
box  screen_box(void);
void spoil(const window *w, box b);             /* b on the screen */
void spoil_work(const window *w, box b);        /* in the work area */
void spoil_part(const window *w, int part);
void open_window(window *w, box vis, int sx, int sy, u32 behind);
void close_window(window *w);
void delete_window(window *w);
window *find_window(u32 handle);
u32  handle_of(const window *w);
int  part_at(const window *w, int x, int y);
box  part_box(const window *w, int part);
int  icon_at(const window *w, int x, int y);
window *window_at(int x, int y);
window *redraw_step(void);
void finish_redraw(void);
err  new_window(const u32 *block, window **out);
err  new_icon(window *w, const u32 *block, int *out);
void arrange_bar(void);
void set_icon(window *w, int i, u32 eor, u32 clear);
void set_clip(box b);
void whole_screen(void);
void caret_moved(void);
void copy_box(box to, int dx, int dy);

void make_bar(void);
void bar_side(int icon, int left);
int  next_rectangle(u32 *b);
void move_part(window *w, box to, int dx, int dy);

/* wimpdraw.c */
#define rom_sprites (W->art)
void wimp_pointer(int on);
err  pixel_table(u32 *r);
void set_text_colour(u32 c);
err  command_window(u32 title);
void fill(box b, u32 colour);
void frame(box b, u32 colour);
void draw_line(int x0, int y0, int x1, int y1, u32 colour);
void text_at(int x, int y, const char *s, int n, u32 colour);
void set_colour(u32 c);
int  text_length(const char *s);
void draw_icon(const window *w, const icon *i, int ox, int oy, box clip);
void draw_border(const window *w);
void read_mode(void);
void set_palette(void);
extern const u32 desktop_palette[20];
u32 *find_sprite(const char *name, const u32 *area);
void icon_text(const icon *i, const char **s, u32 *n);
void plot_sprite(const u32 *sprite, int x, int y, u32 flags);
void sprite_size(const u32 *sprite, u32 flags, int *width, int *height);
const char *validation(const icon *i, char letter);
int  text_start(const window *w, const icon *ic, int width, const char *s, int n);
int  text_width(const icon *ic, const char *s, int n);
void text_line(const icon *ic, int *y, int *height);
void font_colours(u32 back, u32 fore);
box  slider_box(const window *w, int part);
err  sprite_op(u32 *r);

void screen_changed(void);

/* wimpin.c */
void input_step(void);
void draw_menu(int level, box clip);
err  create_menu(const u32 *data, int x, int y, int level);
void close_menus(int from);
void set_caret(window *w, int icon, int x, int y, int height, int index);
void drag_step(void);
void process_key(u32 key);
err  drag_box(const u32 *b);
void show_drag(int on);
int  report_error(const oserror *e, u32 flags, const char *name);
#endif
