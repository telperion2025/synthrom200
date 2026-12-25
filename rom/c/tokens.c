/* SPDX-License-Identifier: Apache-2.0
 * tokens.c - BASIC's keywords: typed lines to tokens and back.
 */
#include "basic.h"

/* Flags of a keyword:
 * 1 not one if a letter or digit follows        2 the next thing is no statement
 * 4 the next thing starts a statement           8 FN, PROC: a name follows
 * 16 line numbers may follow                   32 the rest of the line is text
 * 64 as a statement it is another token, &40 on */
#define W(name, token, flags) { name, token, flags },
#define FNS 0xC600
#define COM 0xC700
#define STM 0xC800
static const struct word { char name[10]; unsigned short token; u8 flags; } words[] = {
    W("AND", T_AND, 0) W("ABS", T_ABS, 0) W("ACS", T_ACS, 0) W("ADVAL", T_ADVAL, 0)
    W("ASC", T_ASC, 0) W("ASN", T_ASN, 0) W("ATN", T_ATN, 0)
    W("AUTO", COM | C_AUTO, 16) W("APPEND", COM | C_APPEND, 0)
    W("BGET", T_BGET, 1) W("BPUT", T_BPUT, 3) W("BEATS", STM | S_BEATS, 2)
    W("BEAT", FNS | F_BEAT, 1)
    W("COLOUR", T_COLOUR, 2) W("COLOR", T_COLOUR, 2) W("CALL", T_CALL, 2)
    W("CASE", STM | S_CASE, 2) W("CHAIN", T_CHAIN, 2) W("CHR$", T_CHRS, 0)
    W("CLEAR", T_CLEAR, 1) W("CLOSE", T_CLOSE, 3) W("CLG", T_CLG, 1)
    W("CLS", T_CLS, 1) W("COS", T_COS, 0) W("COUNT", T_COUNT, 1)
    W("CIRCLE", STM | S_CIRCLE, 2) W("CRUNCH", COM | C_CRUNCH, 0)
    W("DATA", T_DATA, 32) W("DEG", T_DEG, 0) W("DEF", T_DEF, 0)
    W("DELETE", COM | C_DELETE, 16) W("DIV", T_DIV, 0) W("DIM", T_DIM, 2)
    W("DRAW", T_DRAW, 2)
    W("ENDPROC", T_ENDPROC, 1) W("ENDWHILE", T_ENDWHILE, 1)
    W("ENDCASE", T_ENDCASE, 1) W("ENDIF", T_ENDIF, 1) W("END", T_END, 1)
    W("ENVELOPE", T_ENVELOPE, 2) W("ELSE", T_ELSE, 20) W("EVAL", T_EVAL, 0)
    W("ERL", T_ERL, 1) W("ERROR", T_ERROR, 4) W("EOF", T_EOF, 1)
    W("EOR", T_EOR, 0) W("ERR", T_ERR, 1) W("EXP", T_EXP, 0) W("EXT", T_EXT, 1)
    W("EDIT", COM | C_EDIT, 0) W("ELLIPSE", STM | S_ELLIPSE, 2)
    W("FOR", T_FOR, 2) W("FALSE", T_FALSE, 1) W("FN", T_FN, 8)
    W("FILL", STM | S_FILL, 2)
    W("GOTO", T_GOTO, 18) W("GET$", T_GETS, 0) W("GET", T_GET, 0)
    W("GOSUB", T_GOSUB, 18) W("GCOL", T_GCOL, 2)
    W("HIMEM", T_HIMEM, 67) W("HELP", COM | C_HELP, 0)
    W("INPUT", T_INPUT, 2) W("IF", T_IF, 2) W("INKEY$", T_INKEYS, 0)
    W("INKEY", T_INKEY, 0) W("INT", T_INT, 0) W("INSTR(", T_INSTR, 0)
    W("INSTALL", COM | C_INSTALL, 2)
    W("LIST", COM | C_LIST, 16) W("LINE", T_LINE, 0) W("LOAD", COM | C_LOAD, 2)
    W("LOMEM", T_LOMEM, 67) W("LOCAL", T_LOCAL, 2) W("LEFT$(", T_LEFTS, 0)
    W("LEN", T_LEN, 0) W("LET", T_LET, 4) W("LOG", T_LOG, 0) W("LN", T_LN, 0)
    W("LIBRARY", STM | S_LIBRARY, 2) W("LVAR", COM | C_LVAR, 0)
    W("MID$(", T_MIDS, 0) W("MODE", T_MODE, 2) W("MOD", T_MOD, 0)
    W("MOVE", T_MOVE, 2) W("MOUSE", STM | S_MOUSE, 2)
    W("NEXT", T_NEXT, 2) W("NEW", COM | C_NEW, 1) W("NOT", T_NOT, 0)
    W("OLD", COM | C_OLD, 1) W("ON", T_ON, 2) W("OFF", T_OFF, 0)
    W("OF", T_OF, 0) W("ORIGIN", STM | S_ORIGIN, 2) W("OR", T_OR, 0)
    W("OPENIN", T_OPENIN, 0) W("OPENOUT", T_OPENOUT, 0) W("OPENUP", T_OPENUP, 0)
    W("OSCLI", T_OSCLI, 2) W("OTHERWISE", T_OTHERWISE, 4)
    W("OVERLAY", STM | S_OVERLAY, 2)
    W("PRINT", T_PRINT, 2) W("PAGE", T_PAGE, 67) W("PTR", T_PTR, 67)
    W("PI", T_PI, 1) W("PLOT", T_PLOT, 2) W("POINT(", T_POINT, 0)
    W("POINT", STM | S_POINT, 2) W("PROC", T_PROC, 10) W("POS", T_POS, 1)
    W("QUIT", STM | S_QUIT, 1)
    W("RETURN", T_RETURN, 1) W("REPEAT", T_REPEAT, 0) W("REPORT", T_REPORT, 1)
    W("READ", T_READ, 2) W("REM", T_REM, 32) W("RUN", T_RUN, 1)
    W("RAD", T_RAD, 0) W("RESTORE", T_RESTORE, 18) W("RIGHT$(", T_RIGHTS, 0)
    W("RND", T_RND, 1) W("RENUMBER", COM | C_RENUMBER, 16)
    W("RECTANGLE", STM | S_RECTANGLE, 2)
    W("STEP", T_STEP, 0) W("SAVE", COM | C_SAVE, 2) W("SGN", T_SGN, 0)
    W("SIN", T_SIN, 0) W("SQR", T_SQR, 0) W("SPC", T_SPC, 0) W("STR$", T_STRS, 0)
    W("STRING$(", T_STRINGS, 0) W("STOP", T_STOP, 1) W("SOUND", T_SOUND, 2)
    W("STEREO", STM | S_STEREO, 2) W("SUM", FNS | F_SUM, 0)
    W("SWAP", STM | S_SWAP, 2) W("SYS", STM | S_SYS, 2)
    W("TAN", T_TAN, 0) W("THEN", T_THEN, 20) W("TO", T_TO, 0) W("TAB(", T_TAB, 0)
    W("TRACE", T_TRACE, 18) W("TIME", T_TIME, 67) W("TRUE", T_TRUE, 1)
    W("TEMPO", STM | S_TEMPO, 2) W("TEXTLOAD", COM | C_TEXTLOAD, 2)
    W("TEXTSAVE", COM | C_TEXTSAVE, 2) W("TINT", STM | S_TINT, 2)
    W("TWINO", COM | C_TWINO, 0) W("TWIN", COM | C_TWIN, 0)
    W("UNTIL", T_UNTIL, 2) W("USR", T_USR, 0)
    W("VDU", T_VDU, 2) W("VAL", T_VAL, 0) W("VPOS", T_VPOS, 1)
    W("VOICES", STM | S_VOICES, 2) W("VOICE", STM | S_VOICE, 2)
    W("WIDTH", T_WIDTH, 2) W("WHILE", STM | S_WHILE, 2) W("WAIT", STM | S_WAIT, 1)
    W("WHEN", T_WHEN, 2)
};
#define NWORDS (sizeof words / sizeof words[0])

int name_char(int c)
{
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
           (c >= '0' && c <= '9') || c == '_' || c == '`';
}

void put_line_ref(u8 *p, int n)
{
    int lo = n & 255, hi = n >> 8;
    p[0] = (u8)(((lo & 0xC0) >> 2 | (hi & 0xC0) >> 4) ^ 0x54);
    p[1] = (u8)((lo & 0x3F) | 0x40);
    p[2] = (u8)((hi & 0x3F) | 0x40);
}

int line_ref(const u8 *p)
{
    return ((p[0] << 2 & 0xC0) ^ p[1]) | ((p[0] << 4 & 0xC0) ^ p[2]) << 8;
}

/* The keyword at s, or 0; *used = its length there. */
static const struct word *find_word(const char *s, int *used)
{
    unsigned i;
    int first = *s;
    if (first < 'A' || first > 'W')
        return 0;
    for (i = 0; i < NWORDS; i++) {
        const char *w = words[i].name;
        int n = 0;
        if (w[0] != first)
            continue;
        while (n < 10 && w[n] && w[n] == s[n])
            n++;
        if (n < 10 && w[n] && s[n] != '.')
            continue;
        if (n == 10 || !w[n]) {
            *used = n;
            if (words[i].flags & 1 && name_char(s[n]))
                return 0;               /* part of a name */
        } else {
            *used = n + 1;
        }
        return &words[i];
    }
    return 0;
}

int tokenise(const char *from, u8 *to)
{
    u8 *start = to;
    const char *s = from;
    int begin = 1, numbers = 0, first = 1;
    while (*s && *s != 13) {
        int c = *s, used;
        const struct word *w;
        if (to - start > 247)
            error(0, "Line too long");
        if (c == ' ') { *to++ = (u8)*s++; continue; }
        if (c == '"') {
            do *to++ = (u8)*s++; while (*s && *s != 13 && *s != '"');
            if (*s == '"') *to++ = (u8)*s++;
            begin = numbers = first = 0;
            continue;
        }
        if (c == '*' && begin) {
            while (*s && *s != 13) *to++ = (u8)*s++;
            break;
        }
        if (c == ':') { *to++ = (u8)*s++; begin = 1; numbers = 0; first = 0; continue; }
        if (c == '&') {
            do *to++ = (u8)*s++;
            while ((*s >= '0' && *s <= '9') || (*s >= 'A' && *s <= 'F'));
            begin = numbers = first = 0;
            continue;
        }
        if ((c >= '0' && c <= '9') || c == '.') {
            if (numbers && c != '.') {
                int n = 0;
                const char *t = s;
                while (*t >= '0' && *t <= '9' && n < 6528)
                    n = n * 10 + *t++ - '0';
                if (n <= 65279 && !(*t >= '0' && *t <= '9')) {
                    *to++ = T_LINENO;
                    put_line_ref(to, n);
                    to += 3;
                    s = t;
                    begin = first = 0;
                    continue;
                }
            }
            do *to++ = (u8)*s++;
            while ((*s >= '0' && *s <= '9') || *s == '.' ||
                   (*s == 'E' && ((s[1] >= '0' && s[1] <= '9') || s[1] == '-')));
            begin = first = 0;
            continue;
        }
        if (c == ',') { *to++ = (u8)*s++; continue; }
        w = find_word(s, &used);
        if (w) {
            int t = w->token;
            s += used;
            if (t == T_ELSE && first)
                t = T_BELSE;
            if (w->flags & 64 && begin)
                t += 0x40;
            if (t > 255)
                *to++ = (u8)(t >> 8);
            *to++ = (u8)t;
            if (w->flags & 32) {
                while (*s && *s != 13) *to++ = (u8)*s++;
                break;
            }
            if (w->flags & 8)
                while (name_char(*s)) *to++ = (u8)*s++;
            if (w->flags & 2) begin = 0;
            if (w->flags & 4) begin = 1;
            if (t == T_REPEAT) begin = 1;
            numbers = (w->flags & 16) != 0;
            first = 0;
            continue;
        }
        if (name_char(c)) {
            while (name_char(*s)) *to++ = (u8)*s++;
        } else {
            *to++ = (u8)*s++;
        }
        begin = numbers = first = 0;
    }
    while (to > start && to[-1] == ' ' && start[0] != T_REM)
        to--;
    *to++ = 13;
    return (int)(to - start);
}

static const struct word *token_word(int t)
{
    unsigned i;
    for (i = 0; i < NWORDS; i++) {
        if (words[i].token == t)
            return &words[i];
        if (words[i].flags & 64 && words[i].token + 0x40 == t)
            return &words[i];
    }
    return t == T_BELSE ? token_word(T_ELSE) : 0;
}

int skip_token(const u8 *p)
{
    int n = 1;
    if (*p == T_LINENO)
        return 4;
    if (*p >= T_ESCFN && *p <= T_ESCST && p[1] >= 0x8E)
        return 2;
    if (*p == '"') {
        while (p[n] != '"' && p[n] != 13) n++;
        return p[n] == '"' ? n + 1 : n;
    }
    if (*p == T_REM || *p == T_DATA)
        while (p[n] != 13) n++;
    return n;
}

/* Options as LISTO: 1 a space after the number, 4 keywords in lower case */
void list_line(const u8 *p, int len, int options)
{
    const u8 *end = p + len;
    int quote = 0;
    while (p < end && *p != 13) {
        int c = *p++;
        if (quote || c < 0x7F) {
            if (c == '"') quote = !quote;
            put(c);
        } else if (c == T_LINENO) {
            put_int(line_ref(p));
            p += 3;
        } else {
            const struct word *w;
            int i;
            if (c >= T_ESCFN && c <= T_ESCST && p < end)
                c = c << 8 | *p++;
            w = token_word(c);
            if (!w) { put('?'); continue; }
            for (i = 0; i < 10 && w->name[i]; i++)
                put(options & 4 && w->name[i] >= 'A' ? w->name[i] | 32 : w->name[i]);
            if (c == T_REM || c == T_DATA)
                while (p < end && *p != 13) put(*p++);
        }
    }
}

int token_text(int t, char *to)
{
    const struct word *w = token_word(t);
    int n = 0;
    while (w && n < 10 && w->name[n]) { to[n] = w->name[n]; n++; }
    return n;
}
