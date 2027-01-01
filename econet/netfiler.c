/* SPDX-License-Identifier: Apache-2.0
 * netfiler.c - the module NetFiler: the network's icon in the desktop.
 *
 * Written from the public descriptions of RISC OS 2 only.  Select opens the
 * user's directory on the file server, or a box to log on; the menu does the
 * rest.  The windows with files are those of the filer.
 */
#include "net.h"

enum { NetFS = 0x40040, Wimp = 0x400C0, TASK = 0x4B534154, ROWS = 32, ROW = 40, WIDE = 560,
       NOTE_WIDE = 800 };
enum { Service_StartFiler = 0x4B, Service_StartedFiler, Service_FilerDying = 0x4F };
enum { ADJUST = 1, MENU = 2, SELECT = 4 };
enum { TEXT = 1, SPRITE = 2, BORDER = 4, HCENTRE = 8, VCENTRE = 0x10, FILLED = 0x20, INDIRECT = 0x100,
       CLICK = 3 << 12, WRITABLE = 15 << 12, BLACK = 7 << 24, BAR = 1u << 28 };
enum { LOGON, LIST, ROOT, NOTIFY, FREE, BYE, ITEMS };           /* of the menu */
enum { SERVER = 3, USER, PASSWORD, OK_BUTTON };         /* icons of the box */
enum { STATION = 2, MESSAGE, SEND_BUTTON };             /* of the one for Notify */
enum { Message_Notify = 0x40040, EVENT_V = 0x10, OS_CALL = 5, FROM_NOTIFY = 0 };
enum { SENDERS = 4, LONGEST = 200, QUIET = 100 };
enum { NOTHING, ARRIVING, COMPLETE };

/* What comes from *Notify or the menu of another station, a letter at a time */
typedef struct {
    volatile u32 state;
    u32 station, net, n, time;
    char text[LONGEST + 1];
} message;

static struct {
    u32 handle, bar, box, note, list, changed, rows, asking;
    u32 menu[7 + 6 * ITEMS];
    char label[20], server[24], user[24], password[24], station[8], text[84];
    char row[ROWS][32];
    u8 found[ROWS][20];
    struct { u32 number; char text[200]; } error;
    u32 block[64], window[22 + 8 * ROWS];
    message from[SENDERS];
    u32 stack[1024];
} W;

static u32 wimp(u32 n, u32 r0, void *b, u32 r2, u32 r3)
{
    u32 r[11] = { r0, (u32)b, r2, r3 };
    return swi(Wimp + n, r) ? ~0u : r[0];
}
static void complain(err e)
{
    u32 r[11] = { (u32)&W.error, 1, (u32)"Network" };
    if (!e) return;
    W.error.number = e->number;                 /* the next SWI may use its place */
    put_text(W.error.text, e->text);
    swi(Wimp + 0x1F, r);
}
static err command(const char *a, const char *b, const char *c)
{
    char line[120];
    u32 r[11] = { (u32)line };
    put_text(put_text(put_text(line, a), b), c);
    return swi(OS_CLI, r);
}

extern const u32 netfiler_event_v[] __attribute__((visibility("hidden")));

/* ---- the server ---- */

/* Is somebody logged on to the current server? -> its name in W.label */
static int logged_on(void)
{
    u32 now[11] = { 0 }, r[11];
    int is = 0;
    if (!swi(NetFS, now)) {
        mem_set(r, 0, sizeof r);
        while (r[0] != ~0u) {
            r[1] = (u32)W.block; r[2] = 20; r[3] = 1;
            if (swi(NetFS + 9, r) || !r[3]) break;
            if (((u8 *)W.block)[0] != now[0] || ((u8 *)W.block)[1] != now[1]) continue;
            put_text(W.label, (char *)W.block + 3);
            is = 1;
        }
    }
    if (!is) put_text(W.label, "Net");
    return is;
}
/* The icon has the name of the server below it. */
static void show(void)
{
    u32 b[9], old[2] = { ~1u, W.bar }, n;
    W.changed = 0;
    logged_on();
    n = str_len(W.label) * 16;
    b[0] = ~1u; b[1] = b[2] = 0; b[3] = n > 68 ? n : 68; b[4] = 100;
    b[5] = TEXT | SPRITE | HCENTRE | INDIRECT | CLICK | BLACK | BAR;
    b[6] = (u32)W.label; b[7] = (u32)"Sfileserver"; b[8] = sizeof W.label;
    if (W.bar != ~0u) wimp(4, 0, old, 0, 0);
    W.bar = wimp(2, 0, b, 0, 0);
}
static void open_directory(const char *which)
{
    char name[40];
    put_text(put_text(put_text(name, "Net::"), W.label), which);
    complain(command("Filer_OpenDir ", name, ""));
}

/* ---- logging on ---- */

static void put_icon(u32 *p, int x0, int y0, int x1, int y1, u32 flags, const char *text, const char *valid, u32 size)
{
    p[0] = x0; p[1] = y0; p[2] = x1; p[3] = y1;
    p[4] = flags | VCENTRE | INDIRECT | BLACK;
    p[5] = (u32)text; p[6] = (u32)valid; p[7] = size;
}
/* A window with n icons, which are at W.window + 22 already */
static u32 make_window(const char *title, u32 length, u32 flags, int wide, int high, int most, u32 n)
{
    u32 *b = W.window;
    b[0] = 400; b[1] = 500; b[2] = 400 + wide; b[3] = 500 + high;
    b[4] = b[5] = 0; b[6] = ~0u;
    b[7] = flags;
    b[8] = 0x01070207; b[9] = 0x000C0103;
    b[10] = 0; b[11] = -most; b[12] = wide; b[13] = 0;
    b[14] = TEXT | HCENTRE | VCENTRE | INDIRECT; b[15] = 0; b[16] = 0; b[17] = 0;
    b[18] = (u32)title; b[19] = ~0u; b[20] = length; b[21] = n;
    return wimp(1, 0, b, 0, 0);
}
static void make_box(void)
{
    static const char ask[3][12] = { "File server", "User name", "Password" };
    u32 i, *p = W.window + 22;
    for (i = 0; i < 3; i++, p += 8)
        put_icon(p, 16, -64 - (int)i * 64, 200, -16 - (int)i * 64, TEXT, ask[i], (char *)~0u, 12);
    for (i = 0; i < 3; i++, p += 8)
        put_icon(p, 208, -64 - (int)i * 64, WIDE - 16, -16 - (int)i * 64, TEXT | BORDER | FILLED | WRITABLE,
                 i ? i == 1 ? W.user : W.password : W.server, i == 2 ? "D-;A~ " : "A~ ", 22);
    put_icon(p, WIDE - 136, -264, WIDE - 16, -208, TEXT | BORDER | FILLED | HCENTRE | CLICK | BAR, "OK", (char *)~0u, 3);
    W.box = make_window("Log on", 7, 0x84000012, WIDE, 280, 280, 7);
}
static void caret(u32 window, u32 icon, const char *text)
{
    u32 r[11] = { window, icon, 0, 0, ~0u, str_len(text) };
    swi(Wimp + 0x12, r);
}
/* To the first field that has to be filled in */
static void first_field(u32 window)
{
    if (window == W.note) caret(window, STATION, W.station);
    else if (W.server[0]) caret(window, USER, W.user);
    else caret(window, SERVER, W.server);
}
static int is_open(u32 window)
{
    u32 b[9] = { 0 };
    b[0] = window;
    return wimp(0x0B, 0, b, 0, 0) != ~0u && b[8] >> 16 & 1;
}
/* When a box has come from the menu, the caret goes to it. */
static void look_at_boxes(void)
{
    u32 open = is_open(W.box) ? W.box : is_open(W.note) ? W.note : 0;
    if (open && open != W.asking) first_field(open);
    W.asking = open;
}
/* The fields before the box is opened: the server is the current one */
static void fill_box(const char *server)
{
    u32 r[11] = { 0 };
    W.password[0] = 0;
    if (server) put_text(W.server, server);
    else if (!swi(NetFS, r)) put_station(W.server, r[0], r[1]);
}
static void open_at_pointer(u32 window)
{
    u32 *b = W.block;
    wimp(0x0F, 0, b, 0, 0);
    wimp(0x14, 0, (void *)window, b[0] - 64, b[1] < 140 ? 440 : b[1] + 160);
    W.asking = window;
    first_field(window);
}
static void open_box(const char *server)
{
    fill_box(server);
    open_at_pointer(W.box);
}
static void log_on(void)
{
    char line[80], *p = line;
    err e;
    const char *server = W.server;
    if (!W.user[0]) { caret(W.box, USER, W.user); return; }
    if (server[0]) {
        if (server[0] != ':' && (u32)(server[0] - '0') > 9) *p++ = ':';
        p = put_text(p, server);
        *p++ = ' ';
    }
    p = put_text(p, W.user);
    if (W.password[0]) {
        *p++ = ' ';
        p = put_text(p, W.password);
    }
    *p = 0;
    e = command("-Net-Logon ", line, "");
    W.password[0] = 0;
    wimp(0x14, 0, (void *)~0u, 0, 0);
    if (e) { complain(e); return; }
    show();
    open_directory(".&");
}

/* ---- Notify ---- */

static void make_note(void)
{
    u32 *p = W.window + 22;
    put_icon(p, 16, -64, 200, -16, TEXT, "Station", (char *)~0u, 8);
    put_icon(p + 8, 16, -128, 200, -80, TEXT, "Message", (char *)~0u, 8);
    put_icon(p + 16, 208, -64, 368, -16, TEXT | BORDER | FILLED | WRITABLE, W.station, "A0-9.", sizeof W.station);
    put_icon(p + 24, 208, -128, NOTE_WIDE - 16, -80, TEXT | BORDER | FILLED | WRITABLE, W.text, (char *)~0u, sizeof W.text);
    put_icon(p + 32, NOTE_WIDE - 136, -200, NOTE_WIDE - 16, -144, TEXT | BORDER | FILLED | HCENTRE | CLICK | BAR,
             "OK", (char *)~0u, 3);
    W.note = make_window("Notify", 7, 0x84000012, NOTE_WIDE, 216, 216, 5);
}
/* Each letter is an operating system procedure call there.  Without a desktop
 * it goes to the keyboard buffer, so the text says who sent it. */
static err notify(u32 station, u32 net, const char *text)
{
    char line[sizeof W.text + 24], *p;
    u32 r[11] = { 0 };
    err e = swi(Econet_ReadLocalStationAndNet, r);
    if (e) return e;
    p = put_station(put_text(line, "-- "), r[0], r[1]);
    put_text(put_text(put_text(p, ": "), text), " --");
    for (p = line; *p; p++) {
        u32 q[11] = { OS_CALL, FROM_NOTIFY, station, net, (u32)p, 1, 51, 10 };     /* for 5 seconds */
        if ((e = swi(Econet_DoImmediate, q))) return e;
        if (q[0] != TRANSMITTED) {
            r[0] = q[0]; r[1] = (u32)W.block; r[2] = sizeof W.block; r[3] = station; r[4] = net;
            return swi(Econet_ConvertStatusToError, r);
        }
    }
    return 0;
}
static void send_note(void)
{
    u32 r[11] = { 0, (u32)W.station };
    err e;
    if (!W.station[0]) { caret(W.note, STATION, W.station); return; }
    if (!W.text[0]) { caret(W.note, MESSAGE, W.text); return; }
    e = swi(Econet_ReadStationNumber, r);
    if (!e && r[2] == ~0u) { caret(W.note, STATION, W.station); return; }
    wimp(0x14, 0, (void *)~0u, 0, 0);
    complain(e ? e : notify(r[2], r[3] == ~0u ? 0 : r[3], W.text));
}

/* From EventV, perhaps in an interrupt: a letter has come -> 1 if it is dealt with */
u32 netfiler_heard(const u32 *arguments, u32 station, u32 net)
{
    message *m, *to = 0;
    u32 c = arguments[0] ? ((const u8 *)(arguments + 1))[0] : 0;
    if ((int)W.handle <= 0) return 0;
    for (m = W.from; m < W.from + SENDERS; m++) {
        if (m->state == ARRIVING && m->station == station && m->net == net) { to = m; break; }
        if (m->state == NOTHING && !to) to = m;
    }
    if (!to) return 1;                          /* too many at once: it is lost */
    if (to->state == NOTHING) {
        to->station = station;
        to->net = net;
        to->n = 0;
    }
    to->time = os(OS_ReadMonotonicTime, 0, 0, 0, 0);
    if (c >= ' ' && c != 127 && to->n < LONGEST) to->text[to->n++] = c;
    to->state = ARRIVING;
    return 1;
}
/* "-- 21: text --" is how it is sent; the box says the station itself. */
static const char *bare(char *s, u32 n)
{
    char *p = s;
    s[n] = 0;
    if (p[0] != '-' || p[1] != '-') return s;
    for (p += 2; *p == ' '; p++) ;
    if ((u32)(*p - '0') > 9) return s;
    while ((u32)(*p - '0') < 10 || *p == '.') p++;
    if (*p++ != ':') return s;
    if (*p == ' ') p++;
    for (n = str_len(p); n && p[n - 1] == ' '; n--) ;
    if (n && p[n - 1] == '-') n--;
    if (n && p[n - 1] == '-') n--;
    if (n && p[n - 1] == ' ') n--;
    p[n] = 0;
    return p;
}
/* A message is complete when nothing has come for a while.  Any task can show
 * it; if none does, it comes back and is shown here. */
static void look_at_messages(void)
{
    message *m;
    for (m = W.from; m < W.from + SENDERS; m++) {
        u32 *b = W.block, t[11] = { 14, (u32)b + 22 };
        const char *text;
        if (m->state != ARRIVING || os(OS_ReadMonotonicTime, 0, 0, 0, 0) - m->time < QUIET) continue;
        m->state = COMPLETE;                    /* no more is added to it */
        text = bare(m->text, m->n);
        if (text[0]) {
            mem_set(b, 0, sizeof W.block);
            ((u8 *)b)[22] = 3;                  /* the time, 5 bytes */
            swi(OS_Word, t);
            b[0] = (27 + str_len(text) + 4) & ~3u;
            b[4] = Message_Notify;
            ((u8 *)b)[20] = m->station;
            ((u8 *)b)[21] = m->net;
            put_text((char *)b + 27, text);
            wimp(0x27, 18, b, 0, 0);
        }
        m->state = NOTHING;
    }
}
static void show_message(const u32 *b)
{
    const u8 *m = (const u8 *)b;
    char title[32];
    u32 r[11] = { (u32)&W.error, 0x11, (u32)title };   /* without "Error from" */
    put_station(put_text(title, "Message from station "), m[20], m[21]);
    W.error.number = 0;
    put_text(W.error.text, (const char *)m + 27);
    swi(Wimp + 0x1F, r);
}

/* ---- the list of servers ---- */

static void open_list(void)
{
    u32 r[11] = { 0 }, i, k, *p = W.window + 22, *b = W.block;
    err e = command("-Net-ListFS { > null: }", "", "");      /* that looks for them */
    if (e) { complain(e); return; }
    r[1] = (u32)W.found; r[2] = sizeof W.found; r[3] = ROWS;
    if ((e = swi(NetFS + 10, r))) { complain(e); return; }
    W.rows = r[3];
    for (i = 0; i < W.rows; i++, p += 8) {
        char *q = put_text(W.row[i], (char *)W.found[i] + 3);
        for (k = q - W.row[i]; k < 20; k++) *q++ = ' ';
        put_station(q, W.found[i][0], W.found[i][1]);
        put_icon(p, 8, -(int)(i + 1) * ROW - 4, WIDE - 8, -(int)i * ROW - 4, TEXT | CLICK, W.row[i], (char *)~0u, 32);
    }
    if (W.list) {
        u32 old[1] = { W.list };
        wimp(3, 0, old, 0, 0);
    }
    k = (W.rows ? W.rows : 1) * ROW + 8;
    W.list = make_window("File servers", 13, 0x97000012, WIDE, k < 400 ? k : 400, k, W.rows);
    b[0] = W.list;
    wimp(0x0B, 0, b, 0, 0);
    b[7] = ~0u;
    wimp(5, 0, b, 0, 0);
}

/* ---- the task ---- */

static void open_menu(u32 x)
{
    static const char text[ITEMS][12] = { "Logon", "FS list", "Open $", "Notify", "Free", "Bye" };
    u32 *m = W.menu, i, on = logged_on();
    fill_box(0);
    W.station[0] = W.text[0] = 0;
    mem_set(m, 0, sizeof W.menu);
    put_text((char *)m, on && str_len(W.label) < 12 ? W.label : "Net");
    m[3] = 0x00070207;                          /* its colours */
    m[4] = 128; m[5] = 44; m[6] = 0;
    for (i = 0, m += 7; i < ITEMS; i++, m += 6) {
        m[0] = i == ITEMS - 1 ? 0x80 : 0;
        m[1] = i == LOGON ? W.box : i == NOTIFY ? W.note : ~0u;
        m[2] = TEXT | FILLED | BLACK | (i > LIST && i != NOTIFY && !on ? 1 << 22 : 0);
        put_text((char *)(m + 3), text[i]);
    }
    wimp(0x14, 0, W.menu, x - 64, 136 + ITEMS * 44);
}
static void choose(u32 item)
{
    char name[24];
    if (item == LOGON) { open_box(0); return; }
    if (item == LIST) { open_list(); return; }
    if (item == NOTIFY) { open_at_pointer(W.note); return; }
    if (!logged_on()) return;
    if (item == ROOT) open_directory(".$");
    if (item == FREE) wimp(0x1E, (u32)"-Net-Free", 0, 0, 0);
    if (item == BYE) {
        put_text(name, W.label);
        command("Filer_CloseDir Net::", name, ".&");
        command("Filer_CloseDir Net::", name, ".$");
        complain(command("-Net-Bye", "", ""));
        show();
    }
}
static void clicked(const u32 *b)
{
    if (b[3] == ~1u) {
        if (b[2] == MENU) open_menu(b[0]);
        else if (logged_on()) open_directory(b[2] == ADJUST ? ".$" : ".&");
        else open_box(0);
    } else if (b[3] == W.box && b[4] == OK_BUTTON) log_on();
    else if (b[3] == W.note && b[4] == SEND_BUTTON) send_note();
    else if (b[3] == W.list && b[2] != MENU && b[4] < W.rows) {
        char text[8];                           /* two may have the same name */
        put_station(text, W.found[b[4]][0], W.found[b[4]][1]);
        open_box(text);
    }
}
static void key(const u32 *b)
{
    if (b[0] == W.box && b[6] == 13) {
        if (b[1] == PASSWORD) log_on();
        else if (b[1] == SERVER) caret(W.box, USER, W.user);
        else caret(W.box, PASSWORD, W.password);
    } else if (b[0] == W.note && b[6] == 13) {
        if (b[1] == MESSAGE) send_note();
        else caret(W.note, MESSAGE, W.text);
    } else wimp(0x1C, b[6], 0, 0, 0);
}
u32 netfiler_stack(void) { return (u32)(W.stack + 1024); }
/* Before the module Econet, which gives the letters to the keyboard */
static void listen(int yes)
{
    u32 r[11] = { EVENT_V, (u32)netfiler_event_v, 0 }, q[11];
    mem_copy(q, r, sizeof q);
    swi(OS_Release, q);
    if (yes) swi(OS_Claim, r);
}
void netfiler_task(void)
{
    u32 *b = W.block, r[11] = { 200, TASK, (u32)"Net Filer" }, t;
    err e = swi(Wimp, r);
    if (e) return;
    W.handle = r[1];
    W.bar = ~0u;
    W.list = 0;
    {
        u32 q[11] = { 11, 0, (u32)"Net#Icons:Sprites" };
        swi(Wimp + 0x29, q);                    /* its sprite goes to the pool */
    }
    make_box();
    make_note();
    mem_set(W.from, 0, sizeof W.from);
    listen(1);
    show();
    for (;;) {
        t = os(OS_ReadMonotonicTime, 0, 0, 0, 0);
        switch (wimp(0x21, 0x30, b, t + 20, 0)) {       /* not about the pointer */
        case 0:
            if (W.changed) show();
            look_at_boxes();
            look_at_messages();
            break;
        case 2: wimp(5, 0, b, 0, 0); break;
        case 3: wimp(6, 0, b, 0, 0); break;
        case 6: clicked(b); break;
        case 8: key(b); break;
        case 9: choose(b[0]); break;
        case 17: case 18:
            if (b[4]) break;                    /* 0: it has to end */
            t = W.handle;
            W.handle = 0;
            wimp(0x1D, t, (void *)TASK, 0, 0);
            return;
        case 19: if (b[4] == Message_Notify) show_message(b); break;
        }
    }
}

err netfiler_command(const char *s, u32 n, u32 which)
{
    u32 r[11] = { 2, (u32)"NetFiler", (u32)"" };        /* it becomes the application */
    (void)s; (void)n; (void)which;
    return swi(OS_Module, r);
}
void netfiler_service(u32 which, u32 *r)
{
    switch (which) {
    case Service_StartFiler:
        if (W.handle) break;
        W.handle = ~0u;                         /* it is not asked again if this fails */
        r[0] = (u32)"Desktop_NetFiler";
        r[1] = 0;
        break;
    case Service_StartedFiler: if (W.handle == ~0u) W.handle = 0; break;
    case Service_Reset: W.handle = 0; break;
    case Service_FilerDying: {
        u32 t = W.handle;
        W.handle = 0;
        if ((int)t > 0) wimp(0x1D, t, (void *)TASK, 0, 0);
        break;
    }
    case Service_NetFS: W.changed = 1; break;
    }
}
err netfiler_start(u32 *b, u32 card)
{
    (void)b; (void)card;
    mem_set(&W, 0, sizeof W);
    return 0;
}
err netfiler_finish(void)
{
    listen(0);
    if ((int)W.handle > 0) wimp(0x1D, W.handle, (void *)TASK, 0, 0);
    return 0;
}
