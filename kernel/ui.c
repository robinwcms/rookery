// The desktop: agents on the wire, the conversation panel, windows.
#include "k.h"
#define TOP 104
#define NW 14
extern int fs_told;

typedef struct {
    const char *name;
    u32 sky, sun, tree, bird, paper, ink, mut, line_, field, you, alert, btn; // btn has white text on it
} theme;

static const theme TH[] = {{"noon", 0xf2c12e, 0xf9dc7c, 0xdba61a, 0x17130a, 0xfffefa, 0x17130a, 0x6d675a,
                            0xddd8ca, 0xf4f1e6, 0xf2c12e, 0xd2341a, 0xd2341a},
                           {"dusk", 0xe88f84, 0xf7c6a4, 0xc96f6c, 0x2a1220, 0xfffaf8, 0x2a1220, 0x7b6470,
                            0xe8d7d6, 0xf8eceb, 0xf4b9a6, 0xb3261e, 0xb3261e},
                           {"night", 0x1c2352, 0xe9e2c4, 0x2b3470, 0xf3ead0, 0x11152f, 0xf3efe2, 0x9aa0c4,
                            0x323a68, 0x1c2246, 0x38427f, 0xf0603f, 0xd2341a}};
static const theme *T = &TH[0];
char sky_name[12] = "noon";
static surf bb, wall;
static rect dirty_r;
static int narrow, px_, py_, pw_, ph_, in_y;
static int mxp = 200, myp = 300, mbtn;
int host_pointer;
static win W[NW];
static win *foc;
static int ztop;
static win *dragw;
static int dragx, dragy;
static win *presw;
static int ov_id;
static u32 opened_at;
static citem C[80];
static int cn, cid = 1, chh[80], cscroll;
#define INMAX 4096
static char in[INMAX];
static int inn, inc;
static char hist[12][INMAX];
static int hn, hp;

typedef struct {
    rect r;
    int act, id;
    char s[64];
} hot;

static hot hs[40];
static int nh;

enum { H_YES, H_NO, H_CHIP, H_SEND, H_SHELF };

static hot shelf[10];
static int nshelf;

void ui_dirty(void) {
    dirty_r = (rect){0, 0, scrw, scrh};
}

void ui_dirty_rect(int x, int y, int w, int h) {
    dirty_r = r_uni(dirty_r, r_int((rect){x, y, x + w, y + h}, (rect){0, 0, scrw, scrh}));
}

static void dirty_panel(void) {
    ui_dirty_rect(px_, py_, pw_, ph_);
}

static void dirty_win(win *w);
// ---- wallpaper: a bare winter tree with nests
static u32 seed = 77;

static int rr(int n) {
    seed = seed * 1103515245 + 12345;
    return (seed >> 16) % n;
}

static const short SN[] = {0, 39, 77, 112, 144, 172, 195, 211, 222, 225};

static int sn(int d) {
    d = ((d % 360) + 360) % 360;
    int s = 1;
    if (d >= 180)
        d -= 180, s = -1;
    if (d > 90)
        d = 180 - d;
    int i = d / 10, f = d % 10;
    return s * (SN[i] + (i < 9 ? (SN[i + 1] - SN[i]) * f / 10 : 0));
}

static void branch(int x, int y, int a, int len, int t, int dep) {
    int x1 = x + len * sn(a + 90) / 225, y1 = y - len * sn(a) / 225;
    line(&wall, x, y, x1, y1, max(1, t), T->tree);
    if (dep == 3 && rr(3) == 0) {
        for (int i = 0; i < 16; i++) {
            int k = rr(360);
            line(&wall, x1 + sn(k) * 11 / 225, y1 + sn(k + 90) * 6 / 225, x1 - sn(k + 40) * 12 / 225,
                 y1 - sn(k + 130) * 6 / 225, 2, T->tree);
        }
        disc(&wall, x1, y1, 7, T->tree);
    }
    if (!dep)
        return;
    int n = 2 + (rr(4) == 0);
    for (int i = 0; i < n; i++)
        branch(x1, y1, a + (i ? -1 : 1) * (12 + rr(26)) + (i == 2 ? 20 : 0), len * (66 + rr(22)) / 100,
               t * 2 / 3, dep - 1);
}

static void paint_wall(void) {
    fill(&wall, 0, 0, scrw, scrh, T->sky);
    int r = min(scrw, scrh) / 4;
    disc(&wall, scrw * 3 / 4, TOP + r + 40, r, T->sun);
    seed = 77;
    int base = scrh * 38 / 100;
    if (!narrow) {
        branch(scrw * 62 / 100, scrh, 92, base * 60 / 100, 22, 7);
        branch(scrw * 92 / 100, scrh, 86, base * 48 / 100, 15, 6);
        fill(&wall, 0, scrh - 22, scrw, 22, T->tree);
    }
}

int sky_set(const char *n) {
    static const char *al[][3] = {
        {"noon", "day", "light"}, {"dusk", "evening", "sunset"}, {"night", "dark", "midnight"}};
    int k = -1;
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++)
            if (!strcasecmp_(n, al[i][j]))
                k = i;
    if (!strcasecmp_(n, "morning") || !strcasecmp_(n, "yellow"))
        k = 0;
    if (!strcasecmp_(n, "red") || !strcasecmp_(n, "pink") || !strcasecmp_(n, "orange"))
        k = 1;
    if (!strcasecmp_(n, "blue") || !strcasecmp_(n, "black"))
        k = 2;
    if (k < 0)
        return 0;
    T = &TH[k];
    strlcpy_(sky_name, T->name, 12);
    if (wall.px)
        paint_wall();
    ui_dirty();
    return 1;
}

// ---- agents on the wire
static int wy16(int x) {
    return 62 * 16 + x * (scrw - x) / (scrw * scrw / 640 + 1);
}

static int wy(int x) {
    return wy16(x) >> 4;
}

// Reminders sit together: only the first has a bird
static int shares_bird(int i) {
    for (int k = 0; k < i; k++)
        if (ag[i].tell && ag[k].used && ag[k].tell)
            return 1;
    return 0;
}

static int bstep(void) {
    int n = 0;
    for (int i = 0; i < NAGENT; i++)
        n += ag[i].used && !shares_bird(i);
    return clampi((scrw - (narrow ? 72 : 120)) / max(1, n), 34, narrow ? 72 : 168);
}

static void draw_wire(surf *s) {
    hline16(s, wy16, T->bird);
    int st = bstep(), x = narrow ? 8 : 22;
    for (int i = 0; i < NAGENT; i++)
        if (ag[i].used && !shares_bird(i)) {
            agent *a = &ag[i];
            int y = wy(x + 20) - 48, ph = ms_now() / (a->state == A_ACT ? 150 : 420) & 1;
            if (a->state == A_ACT)
                sprite(s, 2 + ph, x - 8, y - 6 + ph * 3, T->bird, 0);
            else
                sprite(s, a->state == A_IDLE ? 0 : ph, x, y, T->bird, 0);
            if (a->state == A_WAIT)
                disc(s, x + 36, y + 2 + 6, 5, T->alert);
            int ly = wy(x + 20) + 12;
            char b[96];
            int many = 0;
            for (int k = i; k < NAGENT; k++)
                many += a->tell && ag[k].used && ag[k].tell;
            if (many > 1)
                snprintf_(b, 96, "%s (%d)", a->name, many);
            else
                strlcpy_(b, a->name, 96);
            int tx = x + (narrow ? 4 : 20);
            if (!narrow || st > 44) {
                text(s, F_SMALL, tx, ly, b, -1, T->bird);
                if (!narrow && a->state != A_IDLE) {
                    int w = text_w(F_SMALL, b, -1) + 6, n = 0, tw = 0;
                    while (a->status[n] && tw < st - w - 30)
                        tw = text_w(F_SMALL, a->status, ++n);
                    text(s, F_SMALL, tx + w, ly, a->status, n, T->sky == 0x1c2352 ? 0xc9c39f : 0x5a3d10);
                }
            }
            x += st;
        }
    u32 e = now_epoch();
    char c[16];
    snprintf_(c, 16, "%02u:%02u", e / 3600 % 24, e / 60 % 60);
    if (narrow)
        text(s, F_BOLD, scrw - text_w(F_BOLD, c, -1) - 12, 14, c, -1, T->bird);
    else
        text(s, F_TITLE, scrw - text_w(F_TITLE, c, -1) - 24, 16, c, -1, T->bird);
}

// ---- conversation
citem *chat_get(int id) {
    for (int i = 0; i < cn; i++)
        if (C[i].id == id)
            return &C[i];
    return 0;
}

static void lay(void) {
    for (int i = 0; i < 80; i++)
        chh[i] = 0;
    dirty_panel();
}

static int addc(int kind, const char *who, const char *tag, char *txt) {
    if (cn == 80) {
        int d = 0;
        while (d < 79 && C[d].kind == C_CARD && !C[d].answer)
            d++;
        kfree(C[d].text);
        for (int i = d; i < 79; i++)
            C[i] = C[i + 1];
        cn--;
    }
    citem *c = &C[cn++];
    memset(c, 0, sizeof *c);
    c->kind = kind;
    strlcpy_(c->who, who, 16);
    strlcpy_(c->tag, tag, 40);
    c->text = txt;
    c->id = cid++;
    cscroll = 0;
    lay();
    if (narrow && (kind == C_SAY || kind == C_NOTE) && ms_now() - opened_at > 1200) {
        for (int i = 0; i < NW; i++)
            if (W[i].used)
                ov_id = c->id;
        ui_dirty();
    }
    return c->id;
}

int chat(int k, const char *who, const char *tag, const char *f, ...) {
    enum { MOST = 12000 };

    char *t = kmalloc(MOST + 64);
    va_list a;
    va_start(a, f);
    int n = vsnprintf_(t, MOST, f, a);
    va_end(a);
    if (n == MOST - 1)
        strlcpy_(t + n, "\n(This was longer, and I've shortened it here.)", 64);
    char *s = kstrdup(t);
    kfree(t);
    klog("chat|%d|%s|%s|%s", k, who, tag, s);
    if (k != C_CHIPS && k != C_CARD)
        link_say(k, who, s);
    return addc(k, who, tag, s);
}

static void say_card(const citem *c) {
    sbuf b = {0};
    sb_f(&b, "%s Type %s, or %s.", c->text, c->yes, c->no);
    link_say(C_CARD, c->who, b.s);
    kfree(b.s);
}

void ui_say_all(void) {
    for (int i = 0; i < cn; i++)
        if (C[i].kind == C_CARD && !C[i].answer)
            say_card(&C[i]);
        else if (C[i].kind != C_CHIPS && C[i].kind != C_CARD)
            link_say(C[i].kind, C[i].who, C[i].text);
}

int card(const char *who, const char *yes, const char *no, const char *t) {
    int id = chat(C_CARD, who, "", "%s", t);
    citem *c = chat_get(id);
    strlcpy_(c->yes, yes, 24);
    strlcpy_(c->no, no, 24);
    klog("ask|%d|%s|%s", id, yes, no);
    say_card(c);
    lay();
    if (narrow)
        ui_dirty();
    return id;
}

int card_pending(void) {
    for (int i = cn - 1; i >= 0; i--)
        if (C[i].kind == C_CARD && !C[i].answer)
            return C[i].id;
    return 0;
}

void card_answer(int id, int ans) {
    citem *c = chat_get(id);
    if (!c || c->answer)
        return;
    c->answer = ans;
    klog("card|%s|%s", c->who,
         ans == ANS_YES    ? "yes"
         : ans == ANS_NO   ? "no"
         : ans == ANS_LATE ? "late"
                           : "cancel");
    lay();
    ui_dirty();
}

int ask_user(const char *who, const char *yes, const char *no, const char *f, ...) {
    char t[1200];
    va_list a;
    va_start(a, f);
    vsnprintf_(t, 1200, f, a);
    va_end(a);
    int id = card(who, yes, no, t);
    for (int k = 0; k < 12000; k++) {
        citem *c = chat_get(id);
        if (!c)
            return 0;
        if (c->answer)
            return c->answer == ANS_YES;
        if (cur->kill)
            break;
        sleep_ms(50);
    }
    card_answer(id, ANS_LATE);
    return 0;
}

static void addhot(int x, int y, int w, int h, int act, int id, const char *s) {
    if (nh < 40) {
        hs[nh] = (hot){{x, y, x + w, y + h}, act, id, {0}};
        strlcpy_(hs[nh].s, s, 64);
        nh++;
    }
}

static int button(surf *s, int x, int y, const char *t, int prim, u32 bg) {
    int w = text_w(F_BOLD, t, -1) + 28;
    round_fill(s, x, y, w, 36, 8, prim ? bg : T->ink);
    if (!prim)
        round_fill(s, x + 2, y + 2, w - 4, 32, 6, T->paper);
    text(s, F_BOLD, x + 14, y + 8, t, -1, prim ? 0xffffff : T->ink);
    return w;
}

// draws item i with its top at y (or only measures when s is 0)
static int item(surf *s, int i, int x, int y, int w) {
    citem *c = &C[i];
    int h = 0, fh = font_h(F_BODY);
    switch (c->kind) {
    case C_USER: {
        int tw = min(text_w(F_BODY, c->text, -1), w * 4 / 5 - 24),
            th_ = wrap(0, F_BODY, 0, 0, tw + 1, c->text, 0);
        if (s) {
            round_fill(s, x + w - tw - 24, y + 10, tw + 24, th_ + 14, 10, T->you);
            wrap(s, F_BODY, x + w - tw - 12, y + 17, tw + 1, c->text, T->sky == 0x1c2352 ? T->ink : 0x17130a);
        }
        return th_ + 32;
    }
    case C_SAY:
    case C_NOTE: {
        if (s) {
            int e = text(s, F_BOLD, x, y + 8, c->who, -1, T->ink);
            text(s, F_SMALL, e + 8, y + 10, c->tag, -1, T->mut);
        }
        h = 8 + fh;
        return h + wrap(s, F_BODY, x, y + h, w, c->text, c->bad ? T->alert : T->ink) + 6;
    }
    case C_STEP: {
        if (s)
            fill(s, x + 2, y + 3, 3, font_h(F_SMALL) + 2, c->bad ? T->alert : T->line_);
        return wrap(s, F_SMALL, x + 14, y + 4, w - 14, c->text, c->bad ? T->alert : T->mut) + 7;
    }
    case C_CARD: {
        int th_ = wrap(0, F_BODY, 0, 0, w - 32, c->text, 0), H = th_ + fh + (c->answer ? 26 : 72);
        if (s) {
            round_fill(s, x, y + 10, w, H, 10, c->answer ? T->line_ : T->alert);
            round_fill(s, x + 2, y + 12, w - 4, H - 4, 8, T->paper);
            int e = text(s, F_BOLD, x + 16, y + 20, c->who, -1, T->ink);
            text(s, F_SMALL, e + 8, y + 22,
                 c->answer == 1   ? c->yes
                 : c->answer == 2 ? c->no
                 : c->answer == 3 ? "no answer"
                 : c->answer == 4 ? "cancelled"
                                  : "is asking you",
                 -1, T->mut);
            wrap(s, F_BODY, x + 16, y + 20 + fh, w - 32, c->text, T->ink);
            if (!c->answer) {
                int by = y + H - 36, b = button(s, x + 16, by, c->yes, 1, T->btn);
                addhot(x + 16, by, b, 36, H_YES, c->id, "");
                int b2 = button(s, x + 26 + b, by, c->no, 0, 0);
                addhot(x + 26 + b, by, b2, 36, H_NO, c->id, "");
            }
        }
        return H + 18;
    }
    case C_CHIPS: {
        int cx = x, cy = y + 8;
        const char *p = c->text;
        while (*p) {
            char t[64];
            int n = 0;
            while (*p && *p != '|') {
                if (n < 63)
                    t[n++] = *p;
                p++;
            }
            t[n] = 0;
            if (*p)
                p++;
            int bw = text_w(F_BODY, t, -1) + 26;
            if (cx + bw > x + w && cx > x)
                cx = x, cy += 44;
            if (s) {
                round_fill(s, cx, cy, bw, 36, 18, T->field);
                text(s, F_BODY, cx + 13, cy + 8, t, -1, T->ink);
                addhot(cx, cy, bw, 36, H_CHIP, c->id, t);
            }
            cx += bw + 8;
        }
        return cy + 44 - y;
    }
    }
    return 0;
}

static void draw_input(surf *s) {
    int y = in_y, x = px_, w = pw_;
    fill(s, x + (narrow ? 0 : 2), y, w - (narrow ? 0 : 4), 1, T->line_);
    int fx = x + 14, fw = w - 88;
    rect o = s->clip;
    s->clip = r_int(o, (rect){fx, y, fx + fw, y + 54});
    if (!inn)
        text(s, F_BODY, fx, y + 18, "Ask, or tell me what to do", -1, T->mut);
    int cw = text_w(F_BODY, in, inc), off = max(0, cw - fw + 4);
    text(s, F_BODY, fx - off, y + 18, in, -1, T->ink);
    if (!foc)
        fill(s, fx - off + cw, y + 16, 2, 22, T->alert);
    s->clip = o;
    int bx = x + w - 66;
    round_fill(s, bx, y + 9, 54, 36, 8, T->ink);
    text(s, F_BOLD, bx + 27 - text_w(F_BOLD, "Go", -1) / 2, y + 17, "Go", -1, T->paper);
    addhot(bx - 6, y, 72, 54, H_SEND, 0, "");
}

static int content_h(int w) {
    int t = 0;
    for (int i = 0; i < cn; i++) {
        if (!chh[i])
            chh[i] = item(0, i, 0, 0, w);
        t += chh[i];
    }
    return t;
}

static int any_win(void) {
    for (int i = 0; i < NW; i++)
        if (W[i].used)
            return 1;
    return 0;
}

static void draw_panel(surf *s) {
    nh = 0;
    int r = narrow ? 0 : 14;
    if (narrow)
        fill(s, px_, py_, pw_, ph_, T->paper);
    else {
        round_fill(s, px_, py_, pw_, ph_, r, T->ink);
        round_fill(s, px_ + 2, py_ + 2, pw_ - 4, ph_ - 4, r - 2, T->paper);
    }
    int x = px_ + 16, w = pw_ - 32, vy = py_ + 8, vh = in_y - vy - 6;
    int tot = content_h(w);
    cscroll = clampi(cscroll, 0, max(0, tot - vh));
    rect o = s->clip;
    s->clip = r_int(o, (rect){px_, vy, px_ + pw_, vy + vh});
    int y = tot < vh ? vy : vy + vh - tot + cscroll;
    for (int i = 0; i < cn; i++) {
        if (y + chh[i] > vy && y < vy + vh)
            item(s, i, x, y, w);
        y += chh[i];
    }
    s->clip = o;
    for (int i = 0; i < nh; i++)
        hs[i].r = r_int(hs[i].r, (rect){0, vy, scrw, vy + vh});
    if (tot > vh) {
        int bh = max(30, vh * vh / tot), by = vy + (vh - bh) * (tot - vh - cscroll) / (tot - vh);
        round_fill(s, px_ + pw_ - 9, by, 4, bh, 2, T->line_);
    }
    draw_input(s);
}

// on a phone a window hides the conversation, so an unanswered question is drawn over it
static void draw_overlay(surf *s) {
    if (!narrow || !any_win())
        return;
    for (int i = cn - 1; i >= 0; i--)
        if (C[i].kind == C_CARD && !C[i].answer) {
            int h = item(0, i, 0, 0, pw_ - 24);
            nh = 0;
            fill(s, 0, in_y - h, scrw, h, T->paper);
            item(s, i, 12, in_y - h - 2, pw_ - 24);
            draw_input(s);
            return;
        }
    for (int i = cn - 1; i >= 0 && ov_id; i--)
        if (C[i].id == ov_id) {
            int h = item(0, i, 0, 0, pw_ - 32) + 6, vh = min(h, (in_y - TOP) / 2);
            rect o = s->clip;
            fill(s, 0, in_y - vh, scrw, vh, T->paper);
            fill(s, 0, in_y - vh, scrw, 2, T->ink);
            s->clip = r_int(o, (rect){0, in_y - vh + 2, scrw, in_y});
            item(s, i, 16, in_y - vh + 2, pw_ - 32);
            s->clip = o;
            return;
        }
}

// ---- windows
#define BAR 36

static void dirty_win(win *w) {
    ui_dirty_rect(w->x - 2, w->y - 2, w->w + 4, w->h + 4);
}

// The one place where the keyboard changes hands. Keys that are down stay with whoever they were meant for.
static void set_focus(win *w) {
    if (foc == w)
        return;
    win *o = foc;
    foc = w;
    static int app; // the web page sends raw keys to programs, and characters to everything else
    if ((w && w->kind == W_APP) != app)
        link_event((app = !app) ? "F 1" : "F 0");
    memset(keydown, 0, sizeof keydown);
    if (o && o->used)
        dirty_win(o);
    if (w)
        dirty_win(w);
    dirty_panel();
}

int ui_focused(const win *w) {
    return foc == w;
}

void win_show(win *w, int focus) {
    if (!w)
        return;
    w->z = ++ztop;
    dirty_win(w);
    if (focus)
        set_focus(w);
}

void win_raise(win *w) {
    win_show(w, 1);
}

// A window that opens by itself never takes the keyboard from somebody who is typing
static int typing(void) {
    return inn > 0 || (foc && foc->used && foc->kind == W_EDIT);
}

win *win_find(int k, const char *fn) {
    for (int i = 0; i < NW; i++)
        if (W[i].used && W[i].kind == k && (!fn || !strcasecmp_(W[i].fname, fn)))
            return &W[i];
    return 0;
}

static void place(win *w, int cw, int ch, int k) {
    int ax = narrow ? 0 : px_ + pw_ + 20, ay = TOP + (narrow ? 0 : 8), aw = scrw - ax - (narrow ? 0 : 20),
        ah = (narrow ? in_y : scrh - 70) - ay;
    int dw = cw, dh = ch, mw = max(60, aw - 4), mh = max(60, ah - BAR - 4);
    if (w->kind == W_APP && (dw > mw || dh > mh)) {
        if (dw * mh > dh * mw) {
            dh = dh * mw / dw;
            dw = mw;
        } else {
            dw = dw * mh / dh;
            dh = mh;
        }
    } else {
        dw = min(dw, mw);
        dh = min(dh, mh);
    }
    if (narrow && w->kind != W_APP)
        dw = mw, dh = mh;
    w->w = dw + 4;
    w->h = dh + BAR + 2;
    w->x = ax + (narrow ? (aw - w->w) / 2 : max(0, (aw - w->w) / 3) + k * 28);
    w->y = ay + (narrow ? 0 : k * 30);
    if (!narrow) {
        w->x = min(w->x, scrw - w->w - 8);
        w->y = min(w->y, max(ay, scrh - w->h - 64));
    }
}

win *win_open(int kind, const char *title, int cw, int ch, thread *ow) {
    win *w = 0;
    for (int i = 0; i < NW; i++)
        if (!W[i].used) {
            w = &W[i];
            break;
        }
    if (!w)
        return 0;
    memset(w, 0, sizeof *w);
    w->used = 1;
    w->kind = kind;
    w->owner = ow;
    static int serial;
    w->serial = ++serial;
    strlcpy_(w->title, title, 48);
    if (kind == W_APP) {
        // leave room for files, undo and the next program
        u32 need = cw * ch * 8, keep = min(8u << 20, heap_total() / 5);
        u32 *a = heap_used() + need + keep < heap_total() ? kmalloc_try(need / 2) : 0;
        char *b = a ? kmalloc_try(need / 2) : 0;
        if (!b) {
            if (a)
                kfree(a);
            w->used = 0;
            klog("window refused, %d by %d", cw, ch);
            return 0;
        }
        w->s = (surf){a, cw, ch, {0, 0, cw, ch}};
        fill(&w->s, 0, 0, cw, ch, 0xffffff);
        w->buf = b;
        memcpy(w->buf, w->s.px, cw * ch * 4);
    }
    int k = -1;
    for (int i = 0; i < NW; i++)
        k += W[i].used;
    place(w, cw, ch, k);
    win_show(w, !typing());
    opened_at = ms_now();
    ov_id = 0;
    return w;
}

// ---- the editor's own undo: each step puts back what one edit replaced
typedef struct edit {
    int pos, added, len; // at pos, `added` characters replaced the `len` in was
    char *was;
} edit;

#define NEDIT 200

static void edits_free(win *w) {
    for (int i = 0; i < w->un; i++)
        if (w->undo[i].was)
            kfree(w->undo[i].was);
    if (w->undo)
        kfree(w->undo);
    w->undo = 0;
    w->un = 0;
}

static void set_base(win *w, const char *d, int n) {
    if (w->base)
        kfree(w->base);
    w->base = kmalloc_try(n + 1);
    w->baselen = w->base ? n : 0;
    if (w->base)
        memcpy(w->base, d, n);
}

static win *saving; // its own save isn't news to it

static int save_editor(win *w) {
    if (!w->dirty)
        return 1;
    j_add("you", "edit", w->fname);
    int jid = jn - 1;
    uctx u = {"you", "edit", 1, 0, jid};
    saving = w;
    int ok = uf_write(&u, w->fname, w->buf, w->blen);
    saving = 0;
    if (!ok) {
        jent *j = j_get(jid);
        j->status = J_FAILED;
        chat(C_NOTE, "scribe", "",
             "I couldn't save %s, because there isn't room for it. It is still open with your changes in it. "
             "Delete something else, then close it again or press Ctrl+S.",
             w->fname);
        win_show(w, 0);
        return 0;
    }
    w->dirty = 0;
    set_base(w, w->buf, w->blen);
    dirty_win(w);
    return 1;
}

int ui_save_all(void) {
    int ok = 1;
    for (int i = 0; i < NW; i++)
        if (W[i].used && W[i].kind == W_EDIT)
            ok &= save_editor(&W[i]);
    return ok;
}

int ui_unsaved(void) {
    for (int i = 0; i < NW; i++)
        if (W[i].used && W[i].kind == W_EDIT && W[i].dirty)
            return 1;
    return 0;
}

static int set_text(win *w, const char *d, int n) {
    char *b = kmalloc_try(n + 512);
    if (!b)
        return 0;
    memcpy(b, d, n);
    kfree(w->buf);
    w->buf = b;
    w->blen = n;
    w->bcap = n + 512;
    w->cur = min(w->cur, n);
    edits_free(w);
    return 1;
}

// A file changed, was renamed, or is gone (then neither name exists any more). An open note must not hide
// that, nor put its old copy back later.
void ui_file_changed(const char *n, const char *now) {
    for (int i = 0; i < NW; i++) {
        win *w = &W[i];
        if (!w->used || w->kind != W_EDIT || w == saving || strcasecmp_(w->fname, n))
            continue;
        if (now) {
            strlcpy_(w->fname, now, 48);
            strlcpy_(w->title, now, 48);
            dirty_win(w);
            continue;
        }
        file *f = f_find(n);
        if (!f) {
            if (!w->dirty)
                win_close(w);
            continue; // with unsaved typing in it, saving makes the file again
        }
        if (!w->dirty) {
            if (set_text(w, f->data, f->len))
                set_base(w, f->data, f->len);
            dirty_win(w);
            continue;
        }
        if (w->base && f->len > w->baselen && !memcmp(f->data, w->base, w->baselen)) {
            // something was added at the end: add it here too
            int add = f->len - w->baselen;
            char *b = kmalloc_try(w->blen + add + 512);
            if (b) {
                memcpy(b, w->buf, w->blen);
                const char *t = f->data + w->baselen;
                if (w->blen && w->buf[w->blen - 1] == '\n' && *t == '\n')
                    t++, add--;
                int nl = w->blen && w->buf[w->blen - 1] != '\n' && *t != '\n';
                if (nl)
                    b[w->blen] = '\n';
                memcpy(b + w->blen + nl, t, add);
                kfree(w->buf);
                w->buf = b;
                w->blen += add + nl;
                w->bcap = w->blen + 512 - nl;
                edits_free(w);
                set_base(w, f->data, f->len);
                dirty_win(w);
                continue;
            }
        }
        // both changed: keep both
        char o[48], b[64];
        strlcpy_(o, w->fname, 48);
        char *dot = 0;
        for (char *p = o; *p; p++)
            if (*p == '.')
                dot = p;
        if (dot)
            *dot++ = 0;
        o[40] = 0;
        for (int k = 2; k < 100; k++) {
            snprintf_(b, 64, "%s-%d%s%s", o, k, dot ? "." : "", dot ? dot : "");
            if (!f_find(b))
                break;
        }
        chat(C_NOTE, "scribe", "",
             "%s was changed by %s while you were typing in it. Your version will be saved as %s, so both "
             "are kept.",
             w->fname, f->by, b);
        strlcpy_(w->fname, b, 48);
        strlcpy_(w->title, b, 48);
        dirty_win(w);
    }
}

int win_close(win *w) {
    if (!w || !w->used)
        return 1;
    if (w->kind == W_EDIT && !save_editor(w))
        return 0;
    dirty_win(w);
    ui_dirty();
    w->used = 0;
    if (w->owner && w->owner->win == w)
        w->owner->win = 0;
    if (w->s.px)
        kfree(w->s.px);
    if (w->buf)
        kfree(w->buf);
    if (w->base)
        kfree(w->base);
    edits_free(w);
    w->s.px = 0;
    w->buf = w->base = 0;
    if (dragw == w)
        dragw = 0;
    if (presw == w)
        presw = 0;
    if (foc == w) {
        win *b = 0;
        for (int i = 0; i < NW; i++)
            if (W[i].used && W[i].kind == W_APP && (!b || W[i].z > b->z))
                b = &W[i];
        set_focus(inn ? 0 : b);
    }
    return 1;
}

static void user_close(win *w) {
    if (w->owner) {
        thread *o = w->owner;
        o->kill = 1;
        o->paused = 0;
        wake(o);
    }
    win_close(w);
}

void win_present(win *w) {
    memcpy(w->buf, w->s.px, w->s.w * w->s.h * 4);
    ui_dirty_rect(w->x + 2, w->y + BAR, w->w - 4, w->h - BAR - 2);
}

int open_editor(const char *fn, int focus) {
    win *w = win_find(W_EDIT, fn);
    if (w) {
        win_show(w, focus);
        return 1;
    }
    file *f = f_find(fn);
    win *had = foc;
    w = win_open(W_EDIT, f ? f->name : fn, 560, 420, 0);
    if (!w)
        return 0;
    strlcpy_(w->fname, f ? f->name : fn, 48);
    w->blen = f ? f->len : 0;
    w->bcap = w->blen + 512;
    w->buf = kmalloc_try(w->bcap);
    if (!w->buf) {
        win_close(w);
        return 0;
    }
    if (f)
        memcpy(w->buf, f->data, f->len);
    set_base(w, w->buf, w->blen);
    // Reading a note leaves the keyboard where it was. Only editing one takes it.
    set_focus(focus ? w : had && had->used ? had : 0);
    return 1;
}

#define EFW text_w(F_MONO, "m", 1)

static int ed_cols(win *w) {
    return max(4, (w->w - 32) / EFW);
}

static void ed_pos(win *w, int k, int *cx, int *cy) {
    int c = ed_cols(w), x = 0, y = 0;
    for (int i = 0; i < k; i++) {
        if (w->buf[i] == '\n')
            x = 0, y++;
        else if (++x >= c)
            x = 0, y++;
    }
    *cx = x;
    *cy = y;
}

static int ed_at(win *w, int tx, int ty) {
    int c = ed_cols(w), x = 0, y = 0, i = 0;
    for (; i < w->blen; i++) {
        if (y > ty || (y == ty && x >= tx))
            break;
        if (w->buf[i] == '\n') {
            if (y == ty)
                break;
            x = 0;
            y++;
        } else if (++x >= c) {
            if (y == ty)
                break;
            x = 0;
            y++;
        }
    }
    return i;
}

static int is_ql(const char *n) {
    int l = strlen(n);
    return l > 3 && !strcmp(n + l - 3, ".ql");
}

static const char *age(u32 t, char *b) {
    u32 d = now_epoch() - t;
    if ((i32)d < 60)
        return "just now";
    if (d < 3600)
        snprintf_(b, 24, "%u min ago", d / 60);
    else if (d < 86400)
        snprintf_(b, 24, "%u h ago", d / 3600);
    else
        snprintf_(b, 24, "%u days ago", d / 86400);
    return b;
}

static int prochas(int k) {
    int n = 0;
    for (int i = 0; i < NTHREAD; i++)
        if (th[i].state != T_FREE && th[i].user && n++ == k)
            return i;
    return -1;
}

static int trunc_(int f, const char *s, int w) {
    int n = 0;
    while (s[n] && text_w(f, s, n + 1) <= w)
        n++;
    return n;
}

static void draw_win(surf *s, win *w) {
    if (r_empty(r_int(s->clip, (rect){w->x, w->y, w->x + w->w, w->y + w->h})))
        return;
    int f = foc == w, x = w->x, y = w->y;
    fill(s, x, y, w->w, w->h, T->paper);
    frame_rect(s, x, y, w->w, w->h, 2, T->ink);
    if (f)
        fill(s, x + 2, y + 2, w->w - 4, BAR - 4, T->you);
    fill(s, x, y + BAR - 2, w->w, 2, T->ink);
    u32 tc = (f && T->sky != 0x1c2352) ? 0x17130a : T->ink;
    int n = trunc_(F_BOLD, w->title, w->w - 150);
    int e = text(s, F_BOLD, x + 14, y + 8, w->title, n, tc);
    if (w->dirty)
        disc(s, e + 10, y + 18, 3, T->alert);
    int cx = x + w->w - 20;
    line(s, cx - 5, y + 13, cx + 5, y + 23, 2, tc);
    line(s, cx + 5, y + 13, cx - 5, y + 23, 2, tc);
    if (w->kind == W_EDIT && is_ql(w->fname))
        text(s, F_BOLD, x + w->w - 82, y + 8, "Run", -1, tc);
    rect o = s->clip;
    rect in_ = {x + 2, y + BAR, x + w->w - 2, y + w->h - 2};
    s->clip = r_int(o, in_);
    int ty = y + BAR + 10 - w->scroll, tx = x + 16, tw = w->w - 32;
    char b[160], a[24];
    if (w->kind == W_APP) {
        surf q = w->s;
        q.px = (u32 *)w->buf;
        blit(s, x + 2, y + BAR, &q, w->w - 4, w->h - BAR - 2);
        if (w->owner && w->owner->paused) {
            s->clip = o;
            round_fill(s, x + w->w - 116, y + 6, 74, 24, 6, T->btn);
            text(s, F_BOLD, x + w->w - 79 - text_w(F_BOLD, "Paused", -1) / 2, y + 8, "Paused", -1, 0xffffff);
        }
    } else if (w->kind == W_EDIT) {
        int c = ed_cols(w), lx = 0, ly = 0, fh = font_h(F_MONO);
        for (int i = 0; i <= w->blen; i++) {
            if (i == w->cur && f)
                fill(s, tx + lx * EFW, ty + ly * fh, 2, fh, T->alert);
            if (i == w->blen)
                break;
            if (w->buf[i] == '\n') {
                lx = 0;
                ly++;
                continue;
            }
            if (ty + ly * fh >= in_.y0 - fh && ty + ly * fh < in_.y1)
                text(s, F_MONO, tx + lx * EFW, ty + ly * fh, w->buf + i, 1, T->ink);
            if (++lx >= c)
                lx = 0, ly++;
        }
    } else if (w->kind == W_FILES) {
        int k = 0;
        for (int i = 0; i < MAXF; i++)
            if (files[i].used) {
                int yy = ty + k++ * 44;
                if (yy > in_.y1 || yy < in_.y0 - 44)
                    continue;
                int ql = is_ql(files[i].name);
                text(s, F_BOLD, tx, yy + 2, files[i].name, trunc_(F_BOLD, files[i].name, tw - 60), T->ink);
                snprintf_(b, 160, "%s, %d bytes, by %s, %s", ql ? "program" : "text", files[i].len,
                          files[i].by, age(files[i].mtime, a));
                text(s, F_SMALL, tx, yy + 20, b, trunc_(F_SMALL, b, tw - 60), T->mut);
                if (ql)
                    text(s, F_BOLD, x + w->w - 60, yy + 9, "Edit", -1, T->ink);
                fill(s, tx, yy + 39, tw, 1, T->line_);
            }
    } else if (w->kind == W_ACT) {
        u32 tot = pages_total() * 4, us = tot - pages_free() * 4;
        snprintf_(b, 160, "Processor %d%% busy    Programs use %u of %u MB", 100 - (int)idle_pct, us / 1024,
                  tot / 1024);
        text(s, F_BODY, tx, ty, b, -1, T->ink);
        round_fill(s, tx, ty + 26, tw, 8, 4, T->field);
        round_fill(s, tx, ty + 26, max(8, (int)(tw * (us / 64) / max(1u, tot / 64))), 8, 4, T->ink);
        ty += 50;
        int k = 0, i;
        for (; (i = prochas(k)) >= 0; k++) {
            thread *t = &th[i];
            int yy = ty + k * 46;
            text(s, F_BOLD, tx, yy, t->name, -1, T->ink);
            snprintf_(b, 160, "%d%% cpu, %u KB%s%s", t->w_cpu, t->mem / 1024, t->paused ? ", paused" : "",
                      t->weight < 100   ? ", slowed"
                      : t->weight > 100 ? ", boosted"
                                        : "");
            int e3 = text(s, F_SMALL, tx, yy + 18, b, -1, t->w_told ? T->alert : T->mut);
            if (t->asks) {
                snprintf_(b, 160, ", asked %s %d time%s", link_label, t->asks, t->asks == 1 ? "" : "s");
                text(s, F_SMALL, e3, yy + 18, b, -1, T->mut);
            }
            for (int j = 0; j < t->w_n; j++) {
                int hh = clampi((int)(t->w_hist[j] * 22 / max(1u, max(t->w_hist[t->w_n - 1], t->w_hist[0]))),
                                1, 24);
                fill(s, x + w->w - 190 + j * 5, yy + 30 - hh, 4, hh, t->w_told ? T->alert : T->tree);
            }
            text(s, F_BOLD, x + w->w - 58, yy + 6, "Stop", -1, T->ink);
            fill(s, tx, yy + 39, tw, 1, T->line_);
        }
        if (!k)
            text(s, F_BODY, tx, ty, "No programs are running.", -1, T->mut), k = 1;
        ty += k * 46 + 6;
        for (int j = 0; j < NAGENT; j++)
            if (ag[j].used) {
                int e2 = text(s, F_BOLD, tx, ty, ag[j].name, -1, T->ink);
                snprintf_(b, 160, "%s, %d actions", ag[j].role, ag[j].acts);
                text(s, F_SMALL, max(e2 + 10, tx + 90), ty + 2, b, trunc_(F_SMALL, b, tw - 90), T->mut);
                ty += 26;
            }
    } else if (w->kind == W_JOUR) {
        static const char *st[] = {"done", "refused", "failed", "undone", "waiting for you"};
        if (!jn)
            text(s, F_BODY, tx, ty, "Nothing yet. Every action an agent takes is listed here.", -1, T->mut);
        for (int k = 0; k < NJ; k++) {
            jent *j = j_at(k);
            if (!j)
                break;
            int yy = ty + k * 44;
            if (yy > in_.y1)
                break;
            if (yy < in_.y0 - 44)
                continue;
            snprintf_(b, 160, "%s  %s  %s", j->who, j->tool, j->arg);
            text(s, F_BODY, tx, yy, b, trunc_(F_BODY, b, tw - 60), j->status == J_UNDONE ? T->mut : T->ink);
            snprintf_(b, 160, "%s%s%s, %s", st[j->status], j->note[0] ? ": " : "", j->note, age(j->when, a));
            text(s, F_SMALL, tx, yy + 19, b, trunc_(F_SMALL, b, tw - 60),
                 j->status == J_DENIED || j->status == J_FAILED ? T->alert : T->mut);
            fill(s, tx, yy + 39, tw, 1, T->line_);
        }
    }
    s->clip = o;
}

static win *win_at(int x, int y) {
    win *b = 0;
    for (int i = 0; i < NW; i++) {
        win *w = &W[i];
        if (w->used && x >= w->x && x < w->x + w->w && y >= w->y && y < w->y + w->h && (!b || w->z > b->z))
            b = w;
    }
    return b;
}

static int row_total(win *w) {
    if (w->kind == W_FILES)
        return f_count() * 44 + 24;
    if (w->kind == W_JOUR)
        return min(jn, NJ) * 44 + 24;
    if (w->kind == W_EDIT) {
        int a, b;
        ed_pos(w, w->blen, &a, &b);
        return (b + 2) * font_h(F_MONO) + 20;
    }
    return 0;
}

static void scroll_win(win *w, int d) {
    w->scroll = clampi(w->scroll + d, 0, max(0, row_total(w) - (w->h - BAR - 4)));
    dirty_win(w);
}

static void run_name(const char *fn) {
    char b[80];
    char n[48];
    strlcpy_(n, fn, 48);
    n[max(0, (int)strlen(n) - 3)] = 0;
    snprintf_(b, 80, "open %s", n);
    rook_hear(b);
}

static void win_click(win *w, int x, int y) {
    int lx = x - w->x, ly = y - w->y;
    if (ly < BAR) {
        if (lx > w->w - 40) {
            user_close(w);
            return;
        }
        if (w->kind == W_EDIT && is_ql(w->fname) && lx > w->w - 96 && lx < w->w - 44) {
            if (!save_editor(w))
                return;
            thread *t = find_proc(w->fname);
            if (t) {
                t->kill = 1;
                t->paused = 0;
                wake(t);
                sleep_ms(30);
            }
            run_name(w->fname);
            return;
        }
        if (!narrow) {
            dragw = w;
            dragx = lx;
            dragy = ly;
        }
        return;
    }
    int cy = ly - BAR - 10 + w->scroll;
    if (w->kind == W_APP) {
        presw = w;
        w->mdown = 1;
    } else if (w->kind == W_EDIT) {
        w->cur = ed_at(w, (lx - 16 + EFW / 2) / EFW, cy / font_h(F_MONO));
        dirty_win(w);
    } else if (w->kind == W_FILES) {
        int k = cy / 44, n = 0;
        for (int i = 0; i < MAXF; i++)
            if (files[i].used && n++ == k) {
                char nm[48];
                strlcpy_(nm, files[i].name, 48);
                if (is_ql(nm) && lx < w->w - 76)
                    run_name(nm);
                else
                    open_editor(nm, 1);
                break;
            }
    } else if (w->kind == W_ACT) {
        int k = (cy - 50) / 46;
        if (cy >= 50 && lx > w->w - 80) {
            int i = prochas(k);
            if (i >= 0) {
                char b[64];
                snprintf_(b, 64, "stop %s", th[i].name);
                rook_hear(b);
            }
        }
    }
}

static void app_xy(win *w, int x, int y) {
    w->mx = clampi((x - w->x - 2) * w->s.w / max(1, w->w - 4), 0, w->s.w - 1);
    w->my = clampi((y - w->y - BAR) * w->s.h / max(1, w->h - BAR - 2), 0, w->s.h - 1);
}

// ---- input
static void submit(void) {
    if (!inn)
        return;
    strlcpy_(hist[hn % 12], in, INMAX);
    char *t = hist[hn % 12];
    hn++;
    hp = hn;
    inn = inc = 0;
    in[0] = 0;
    dirty_panel();
    rook_hear(t);
}

static void press(int x, int y) {
    win *w = win_at(x, y);
    if (narrow)
        for (int i = 0; i < nh; i++) {
            hot *h = &hs[i];
            if ((h->act == H_YES || h->act == H_NO) && x >= h->r.x0 && x < h->r.x1 && y >= h->r.y0 &&
                y < h->r.y1) {
                w = 0;
                break;
            }
        }
    if (w) {
        if (ov_id) {
            ov_id = 0;
            ui_dirty();
            if (y > in_y - 60)
                return;
        }
        win_raise(w);
        if (w->kind == W_APP)
            app_xy(w, x, y);
        win_click(w, x, y);
        if (w->used && presw == w)
            send_event(w->owner, 2, w->mx, w->my);
        return;
    }
    for (int i = 0; i < nh; i++) {
        hot h = hs[i];
        if (x >= h.r.x0 && x < h.r.x1 && y >= h.r.y0 && y < h.r.y1) {
            citem *c = chat_get(h.id);
            if ((h.act == H_YES || h.act == H_NO) && c) {
                card_answer(c->id, h.act == H_YES ? ANS_YES : ANS_NO);
            } else if (h.act == H_CHIP)
                rook_hear(h.s);
            else if (h.act == H_SEND)
                submit();
            return;
        }
    }
    for (int i = 0; i < nshelf; i++)
        if (x >= shelf[i].r.x0 && x < shelf[i].r.x1 && y >= shelf[i].r.y0 && y < shelf[i].r.y1) {
            rook_hear(shelf[i].s);
            return;
        }
    if (x >= px_ && x < px_ + pw_ && y >= py_) {
        set_focus(0);
    }
}

static int pdy, panel_drag;

static void pointer(int x, int y, int b) {
    int ox = mxp, oy = myp;
    mxp = clampi(x, 0, scrw - 1);
    myp = clampi(y, 0, scrh - 1);
    int dn = (b & 1) && !(mbtn & 1), upx = !(b & 1) && (mbtn & 1);
    mbtn = b;
    if (dn) {
        win *w = win_at(mxp, myp);
        panel_drag = (!w && mxp >= px_ && mxp < px_ + pw_ && myp > py_ && myp < in_y) ? 1
                     : (w && w->kind != W_APP && myp > w->y + BAR)                    ? 2
                                                                                      : 0;
        pdy = myp;
        press(mxp, myp);
        return;
    }
    if (b & 1) {
        if (dragw) {
            dirty_win(dragw);
            dragw->x = clampi(mxp - dragx, 60 - dragw->w, scrw - 60);
            dragw->y = clampi(myp - dragy, 0, scrh - BAR);
            dirty_win(dragw);
        } else if (panel_drag == 1 && oy != myp) {
            cscroll += myp - oy;
            dirty_panel();
        } else if (panel_drag == 2 && foc && oy != myp)
            scroll_win(foc, oy - myp);
    }
    if (upx) {
        dragw = 0;
        if (presw && presw->used) {
            presw->mdown = 0;
            app_xy(presw, mxp, myp);
            send_event(presw->owner, 4, presw->mx, presw->my);
        }
        presw = 0;
    }
    if (ox != mxp || oy != myp) {
        win *w = presw ? presw : win_at(mxp, myp);
        if (w && w->used && w->kind == W_APP) {
            app_xy(w, mxp, myp);
            send_event(w->owner, 3, w->mx, w->my);
        }
    }
}

void ui_pointer(int x, int y, int b) {
    host_pointer = 1;
    pointer(x, y, b);
}

void ui_wheel(int d) {
    win *w = win_at(mxp, myp);
    if (w && w->kind != W_APP)
        scroll_win(w, d * 48);
    else if (!w && mxp >= px_ && mxp < px_ + pw_) {
        cscroll -= d * 48;
        dirty_panel();
    }
}

// Everything typed, pasted or deleted goes through here, so that all of it can be undone
static int ed_change(win *w, int pos, int del, const char *s, int n, int keep) {
    static int told;
    if (w->blen + n - del > 190000) {
        if (!told)
            chat(C_NOTE, "scribe", "",
                 "%s is as long as a note can be, about 190,000 characters. What you type now is not added.",
                 w->fname);
        told = 1;
        return 0;
    }
    told = 0;
    if (w->blen + n - del + 1 > w->bcap) {
        int cap = w->blen + n + 1024;
        char *b = kmalloc_try(cap);
        if (!b)
            return 0;
        memcpy(b, w->buf, w->blen);
        kfree(w->buf);
        w->buf = b;
        w->bcap = cap;
    }
    if (keep && !w->undo && !(w->undo = kmalloc_try(NEDIT * sizeof(edit))))
        keep = 0;
    if (keep) {
        edit *e = w->un ? &w->undo[w->un - 1] : 0;
        if (e && !del && n == 1 && !e->len && e->pos + e->added == pos && *s != '\n' && e->added < 40)
            e->added++; // typing on: one step
        else {
            if (w->un == NEDIT) {
                if (w->undo[0].was)
                    kfree(w->undo[0].was);
                memmove(w->undo, w->undo + 1, (NEDIT - 1) * sizeof(edit));
                w->un--;
            }
            e = &w->undo[w->un];
            *e = (edit){pos, n, del, 0};
            if (!del || (e->was = kmalloc_try(del))) {
                if (del)
                    memcpy(e->was, w->buf + pos, del);
                w->un++;
            } else
                edits_free(w); // can't keep this step, so the older ones would no longer fit
        }
    }
    memmove(w->buf + pos + n, w->buf + pos + del, w->blen - pos - del);
    memcpy(w->buf + pos, s, n);
    w->blen += n - del;
    w->cur = pos + n;
    w->dirty = 1;
    return 1;
}

static void ed_ins(win *w, const char *s, int n) {
    ed_change(w, w->cur, 0, s, n, 1);
}

static void ed_undo(win *w) {
    if (!w->un)
        return;
    edit e = w->undo[--w->un];
    ed_change(w, e.pos, e.added, e.was ? e.was : "", e.len, 0);
    if (e.was)
        kfree(e.was);
}

static void ed_key(win *w, int c) {
    int x, y;
    ed_pos(w, w->cur, &x, &y);
    if (c == 19) {
        save_editor(w);
    } else if (c == 26)
        ed_undo(w);
    else if (c == K_LEFT)
        w->cur = max(0, w->cur - 1);
    else if (c == K_RIGHT)
        w->cur = min(w->blen, w->cur + 1);
    else if (c == K_UP)
        w->cur = y ? ed_at(w, x, y - 1) : 0;
    else if (c == K_DOWN)
        w->cur = ed_at(w, x, y + 1);
    else if (c == K_HOME)
        w->cur = ed_at(w, 0, y);
    else if (c == K_END)
        w->cur = ed_at(w, 9999, y);
    else if (c == K_PGUP || c == K_PGDN)
        w->cur = ed_at(w, x, max(0, y + (c == K_PGUP ? -15 : 15)));
    else if (c == '\b') {
        if (w->cur)
            ed_change(w, w->cur - 1, 1, "", 0, 1);
    } else if (c == K_DEL) {
        if (w->cur < w->blen)
            ed_change(w, w->cur, 1, "", 0, 1);
    } else if (c == '\t')
        ed_ins(w, "  ", 2);
    else if (c == '\n' || (c >= 32 && c < 127) || (c >= 160 && c < 256)) {
        char k = c;
        ed_ins(w, &k, 1);
    }
    ed_pos(w, w->cur, &x, &y);
    int fh = font_h(F_MONO), vh = w->h - BAR - 24;
    if (y * fh < w->scroll)
        w->scroll = y * fh;
    if ((y + 1) * fh > w->scroll + vh)
        w->scroll = (y + 1) * fh - vh;
    dirty_win(w);
}

void ui_key(int c) {
    if (c == 27 && foc) {
        set_focus(0);
        return;
    }
    if (foc && foc->used) {
        if (foc->kind == W_APP) {
            send_event(foc->owner, 1, c, 0);
            return;
        }
        if (foc->kind == W_EDIT) {
            ed_key(foc, c);
            return;
        }
        if (c == K_UP || c == K_DOWN) {
            scroll_win(foc, c == K_UP ? -44 : 44);
            return;
        }
        set_focus(0);
    }
    if (c == '\n')
        submit();
    else if (c == '\b') {
        if (inc) {
            memmove(in + inc - 1, in + inc, inn - inc + 1);
            inc--;
            inn--;
        }
    } else if (c == K_DEL) {
        if (inc < inn) {
            memmove(in + inc, in + inc + 1, inn - inc);
            inn--;
        }
    } else if (c == K_LEFT)
        inc = max(0, inc - 1);
    else if (c == K_RIGHT)
        inc = min(inn, inc + 1);
    else if (c == K_HOME)
        inc = 0;
    else if (c == K_END)
        inc = inn;
    else if (c == K_UP || c == K_DOWN) {
        hp = clampi(hp + (c == K_UP ? -1 : 1), max(0, hn - 12), hn);
        if (hp < hn)
            strlcpy_(in, hist[hp % 12], INMAX);
        else
            in[0] = 0;
        inn = inc = strlen(in);
    } else if (c == K_PGUP || c == K_PGDN)
        cscroll += c == K_PGUP ? 200 : -200;
    else if (c == 21)
        inn = inc = in[0] = 0;
    else if (((c >= 32 && c < 127) || (c >= 160 && c < 256)) && inn < INMAX - 2) {
        memmove(in + inc + 1, in + inc, inn - inc + 1);
        in[inc++] = c;
        inn++;
    }
    dirty_panel();
}

void ui_keys(const char *s, int n) {
    for (int i = 0; i < n; i++)
        ui_key((u8)s[i]);
}

// Pasted text is never run by itself: in the ask row its line breaks become spaces
void ui_paste(const char *s, int n) {
    if (foc && foc->used && foc->kind == W_EDIT) {
        ed_ins(foc, s, n);
        ed_key(foc, 0);
        return;
    }
    if (foc && foc->used && foc->kind == W_APP) {
        ui_keys(s, n);
        return;
    }
    int lines = 0, lost = 0, gap = 1;
    while (n && (s[n - 1] == '\n' || s[n - 1] == ' '))
        n--;
    for (int i = 0; i < n; i++) {
        int c = (u8)s[i];
        if (c == '\n' || c == '\r' || c == '\t') {
            lines += c == '\n';
            if (gap)
                continue;
            c = ' ';
        }
        gap = c == ' ';
        if (inn >= INMAX - 2)
            lost++;
        else
            ui_key(c);
    }
    if (lost)
        chat(C_NOTE, "rook", "", "That was too long for one request, so the last %d characters are missing.",
             lost);
    else if (lines)
        chat(C_NOTE, "rook", "",
             "I joined the %d lines you pasted into one. Nothing runs until you press Enter.", lines + 1);
}

// ---- compositor
static const char *cur_px[] = {"X           ", "XX          ", "X.X         ", "X..X        ", "X...X       ",
                               "X....X      ", "X.....X     ", "X......X    ", "X.......X   ", "X........X  ",
                               "X.....XXXXX ", "X..X..X     ", "X.X X..X    ", "XX  X..X    ", "X    X..X   ",
                               "     X..X   ", "      XX    "};

static void flip(rect r) {
    for (int y = r.y0; y < r.y1; y++)
        memcpy(lfb + y * pitch + r.x0, bb.px + y * bb.w + r.x0, (r.x1 - r.x0) * 4);
}

static int off;

static void compose(void) {
    rect r = dirty_r;
    dirty_r = (rect){0, 0, 0, 0};
    if (r_empty(r))
        return;
    bb.clip = r;
    for (int y = r.y0; y < r.y1; y++)
        memcpy(bb.px + y * scrw + r.x0, wall.px + y * scrw + r.x0, (r.x1 - r.x0) * 4);
    if (r.y0 < TOP)
        draw_wire(&bb);
    if (!narrow)
        for (int i = 0; i < nshelf; i++) {
            hot *h = &shelf[i];
            round_fill(&bb, h->r.x0, h->r.y0, h->r.x1 - h->r.x0, h->r.y1 - h->r.y0, 8, T->paper);
            text(&bb, F_BOLD, h->r.x0 + 14, h->r.y0 + 9, h->s + (!strncmp(h->s, "open ", 5) ? 5 : 0), -1,
                 T->ink);
        }
    if (!r_empty(r_int(r, (rect){px_, py_, px_ + pw_, py_ + ph_})))
        draw_panel(&bb);
    win *o[NW];
    int n = 0;
    for (int i = 0; i < NW; i++)
        if (W[i].used) {
            int k = n++;
            while (k && o[k - 1]->z > W[i].z) {
                o[k] = o[k - 1];
                k--;
            }
            o[k] = &W[i];
        }
    for (int i = 0; i < n; i++)
        draw_win(&bb, o[i]);
    draw_overlay(&bb);
    flip(r);
}

static void cursor(void) {
    static int px0 = -99, py0 = -99;
    if (px0 > -50)
        flip(r_int((rect){px0, py0, px0 + 13, py0 + 18}, (rect){0, 0, scrw, scrh}));
    px0 = -99;
    if (host_pointer)
        return;
    for (int y = 0; y < 17; y++)
        for (int x = 0; x < 12; x++) {
            char c = cur_px[y][x];
            if (c != ' ' && mxp + x < scrw && myp + y < scrh)
                lfb[(myp + y) * pitch + mxp + x] = c == 'X' ? 0x17130a : 0xffffff;
        }
    px0 = mxp;
    py0 = myp;
}

static int screens(void) { // memory for the picture and the wallpaper
    if (bb.px)
        kfree(bb.px);
    if (wall.px)
        kfree(wall.px);
    bb.px = wall.px = 0;
    u32 n = scrw * scrh * 4;
    if (!(bb.px = kmalloc_try(n)))
        return 0;
    if (!(wall.px = kmalloc_try(n))) {
        kfree(bb.px);
        bb.px = 0;
        return 0;
    }
    bb = (surf){bb.px, scrw, scrh, {0, 0, scrw, scrh}};
    wall = (surf){wall.px, scrw, scrh, {0, 0, scrw, scrh}};
    return 1;
}

static void layout(void) {
    narrow = scrw < 760;
    if (narrow) {
        px_ = 0;
        py_ = TOP;
        pw_ = scrw;
        ph_ = scrh - TOP;
        in_y = scrh - 54;
    } else {
        px_ = 20;
        py_ = TOP + 8;
        pw_ = clampi(scrw * 36 / 100, 360, 480);
        ph_ = scrh - py_ - 20;
        in_y = py_ + ph_ - 56;
    }
    static const char *sh[] = {"open Snake", "open Breakout", "open Sketch", "open Clock",
                               "Files",      "Activity",      "Journal"};
    int x = scrw - 20;
    nshelf = 0;
    for (int i = 6; i >= 0; i--) {
        const char *t = sh[i] + (i < 4 ? 5 : 0);
        int w = text_w(F_BOLD, t, -1) + 28;
        x -= w;
        if (narrow || x < px_ + pw_ + 10)
            continue;
        shelf[nshelf] = (hot){{x, scrh - 58, x + w, scrh - 20}, H_SHELF, 0, {0}};
        strlcpy_(shelf[nshelf++].s, sh[i], 64);
        x -= 8;
    }
    lay();
    ui_dirty();
}

// The window or phone that shows us changed shape
void ui_resize(int w, int h) {
    int ow = scrw, oh = scrh;
    w = clampi(w, 320, 1920) & ~7;
    h = clampi(h, 320, 1200);
    if (off || (w == ow && h == oh) || !video_set(w, h))
        return;
    if (!screens()) {
        video_set(ow, oh);
        if (!screens())
            panic("no memory for the screen");
    }
    layout();
    paint_wall();
    int k = 0;
    for (int i = 0; i < NW; i++)
        if (W[i].used)
            place(&W[i],
                  W[i].kind == W_APP    ? W[i].s.w
                  : W[i].kind == W_EDIT ? 560
                                        : 440,
                  W[i].kind == W_APP ? W[i].s.h : 420, k++);
    mxp = min(mxp, scrw - 1);
    myp = min(myp, scrh - 1);
    klog("resized to %dx%d", scrw, scrh);
}

void ui_off(const char *t, const char *l) {
    off = 1;
    surf s = {lfb, pitch, scrh, {0, 0, scrw, scrh}};
    fill(&s, 0, 0, scrw, scrh, T->sky);
    int w = min(scrw - 48, 460), x = (scrw - w) / 2;
    text(&s, F_TITLE, x, scrh / 2 - 40, t, -1, T->bird);
    wrap(&s, F_BODY, x, scrh / 2, w, l, T->bird);
}

void ui_init(void) {
    if (!screens())
        panic("no memory for the screen");
    layout();
    char k[12];
    if (!settings_get("sky", k, 12) || !sky_set(k))
        sky_set("noon");
    ui_dirty();
}

void ui_thread(void *a) {
    (void)a;
    u32 lastb = 0, lastm = 0;
    for (;;) {
        int c, dx, dy, b, w, moved = 0;
        if (off) {
            sleep_ms(200);
            continue;
        }
        link_pump();
        if (!fs_told && disk_present() && disk_state <= D_BLANK && (fs_dirty || ui_unsaved())) {
            fs_told = 1;
            link_event("D");
        }
        while ((c = kbd_get()) >= 0)
            ui_key(c);
        while (mouse_get(&dx, &dy, &b, &w)) {
            host_pointer = 0;
            pointer(mxp + dx, myp + dy, b);
            if (w)
                ui_wheel(w);
            moved = 1;
        }
        u32 t = ms_now();
        int busy = 0;
        for (int i = 0; i < NAGENT; i++)
            if (ag[i].used && ag[i].state != A_IDLE)
                busy = 1;
        static int wasb;
        if ((busy || wasb) && t - lastb > 140) {
            lastb = t;
            ui_dirty_rect(0, 0, scrw, TOP);
            wasb = busy;
        }
        if (now_epoch() / 60 != lastm) {
            lastm = now_epoch() / 60;
            ui_dirty_rect(0, 0, scrw, TOP);
        }
        static u32 la;
        if (t - la > 1000) {
            la = t;
            for (int i = 0; i < NW; i++)
                if (W[i].used && W[i].kind == W_ACT)
                    dirty_win(&W[i]);
        }
        int d = !r_empty(dirty_r);
        if (d)
            compose();
        if (d || moved)
            cursor();
        sleep_ms(10);
    }
}
