// The link to the host: pointer, clock and the larger model, over the second serial port.
//
// Each message is a line starting with @, some followed by a body whose length ends the line:
//   to the host    @H 2 w h   @Q id who sum len   @C id (stop)   @R id (say it again)   @B (still here)
//                  @D (something isn't saved)   @S (saved)   @X 0|1 (switched off, restart)
//                  @F 0|1 (a program has the keyboard)   @M kind len (a line of the conversation, if asked
//                  for)
//   from the host  @T seconds   @L 0|1 name   @A id [sum] len   @E id [sum] len (error)   @N id (say it
//   again)
//                  @G id (got it)   @B (still here)   @P x y buttons   @W n   @K len (keys)   @V len (pasted)
//                  @Z w h
//                  @M (send the conversation as text, for screen readers)
// Bytes can go missing on a serial line, so bodies carry a checksum and damaged ones are sent again.
#include "agents.h"
int link_up, cancel;
char link_label[32];

static struct {
    int id, st, got;
    char *txt;
} rq[6];

enum { R_FREE, R_WAIT, R_ANSWER, R_ERROR, R_AGAIN };

static int rid = 1;
static u32 heard; // when the host last said it was still here, 0 if it doesn't do that

void link_event(const char *w) {
    char b[80];
    int n = snprintf_(b, 80, "@%s\n", w);
    com2_write(b, n);
}

static int want_text;

void link_say(int kind, const char *who, const char *text) {
    if (!want_text)
        return;
    char h[40];
    int a = strlen(who), b = strlen(text), n = snprintf_(h, 40, "@M %d %d\n", kind, a + b + 1);
    com2_write(h, n);
    com2_write(who, a);
    com2_write("\n", 1);
    com2_write(text, b);
}

static u32 unum(const char *p) {
    u32 v = 0;
    while (*p == ' ')
        p++;
    while (*p >= '0' && *p <= '9')
        v = v * 10 + *p++ - '0';
    return v;
}

static const char *next(const char *p) {
    while (*p == ' ')
        p++;
    while (*p && *p != ' ')
        p++;
    return p;
}

static void went_away(const char *how) {
    link_up = 0;
    chat(C_NOTE, "rook", "", "%s %s. I'll carry on with what I can do on this machine.", link_label, how);
}

static void frame_in(const char *h, char *body, int n) {
    char k = h[1];
    const char *p = h + 2;
    if (k == 'P')
        ui_pointer(atoi_(p), atoi_(next(p)), atoi_(next(next(p))));
    else if (k == 'W')
        ui_wheel(atoi_(p));
    else if (k == 'T') {
        set_epoch(unum(p));
        ui_dirty_rect(0, 0, scrw, 104);
    } else if (k == 'Z')
        ui_resize(atoi_(p), atoi_(next(p)));
    else if (k == 'M') {
        want_text = 1;
        ui_say_all();
    } else if (k == 'B')
        heard = ms_now() | 1;
    else if (k == 'L') {
        int was = link_up;
        while (*p == ' ')
            p++;
        link_up = *p == '1';
        if (link_up)
            strlcpy_(link_label, p[1] ? p + 2 : "Claude", 32);
        if (link_up && !was) {
            heard = 0;
            chat(C_NOTE, "rook", link_label,
                 "%s is connected. I'll use it when a request needs more than I can do alone, such as "
                 "writing a new program.",
                 link_label);
        }
        if (!link_up && was)
            went_away("has disconnected");
    } else if (k == 'K')
        ui_keys(body, n);
    else if (k == 'V')
        ui_paste(body, n);
    else if (k == 'G' || k == 'N') {
        int id = atoi_(p);
        for (int i = 0; i < NEL(rq); i++)
            if (rq[i].id == id && rq[i].st == R_WAIT) {
                if (k == 'G')
                    rq[i].got = 1;
                else
                    rq[i].st = R_AGAIN;
            }
    } else if (k == 'A' || k == 'E') {
        int id = atoi_(p), summed = *next(next(next(p))) == 0 && *next(next(p)) == ' ';
        for (int i = 0; i < NEL(rq); i++)
            if (rq[i].id == id && rq[i].st == R_WAIT) {
                if (summed && unum(next(p)) != adler(body, n)) {
                    char b[32];
                    snprintf_(b, 32, "R %d", id);
                    link_event(b);
                    klog("link|damaged answer %d", id);
                    return;
                }
                rq[i].txt = kmalloc_try(n + 1);
                if (rq[i].txt) {
                    memcpy(rq[i].txt, body, n);
                    rq[i].txt[n] = 0;
                }
                rq[i].st = k == 'A' ? R_ANSWER : R_ERROR;
            }
    }
}

void link_pump(void) {
    static char h[96];
    static int hn, need = -1, got;
    static char *body;
    static u32 hello, beat, last;
    static int seen;
    int c;
    u32 now = ms_now();
    if (!seen && (!hello || now - hello > 1000)) {
        hello = now | 1;
        char b[40];
        snprintf_(b, 40, "H 2 %d %d", scrw, scrh);
        link_event(b);
    }
    if (seen && now - beat > 4000) {
        beat = now;
        link_event("B");
    }
    if (link_up && heard && now - heard > 12000) { // three missed
        heard = 0;
        went_away("has stopped answering, so I count it as disconnected");
    }
    if (need >= 0 && now - last > 1500) { // the rest isn't coming
        klog("link|body cut short, %d of %d", got, need);
        if (h[1] == 'A' || h[1] == 'E') {
            char b[32];
            snprintf_(b, 32, "R %d", atoi_(h + 2));
            link_event(b);
        }
        kfree(body);
        body = 0;
        need = -1;
        hn = 0;
    }
    while ((c = com2_get()) >= 0) {
        seen = 1;
        last = now;
        if (need >= 0) {
            body[got++] = c;
            if (got == need) {
                body[got] = 0;
                need = -1;
                hn = 0;
                frame_in(h, body, got);
                kfree(body);
                body = 0;
            }
            continue;
        }
        if (c != '\n') {
            if ((hn || c == '@') && hn < 95)
                h[hn++] = c;
            continue;
        }
        h[hn] = 0;
        if (hn >= 2 && strchr_("AEKV", h[1])) {
            char *p = h + strlen(h);
            while (p > h && p[-1] != ' ')
                p--;
            int n = atoi_(p);
            if (n > 0 && n < 400000 && (body = kmalloc_try(n + 1))) {
                need = n;
                got = 0;
                continue;
            }
            frame_in(h, "", 0);
        } else if (hn >= 2)
            frame_in(h, 0, 0);
        hn = 0;
    }
}

int turn(sbuf *b, char r, const char *s, int n) {
    char h[24];
    int k = snprintf_(h, 24, "%c %d\n", r, n);
    sb_add(b, h, k);
    sb_add(b, s, n);
    sb_puts(b, "\n");
    return n;
}

// Sends a whole conversation, returns the reply (caller frees) or 0 with *err filled in. `user` is set when
// the user is the one waiting, and then "stop" ends it. Programs and standing agents have requests of their
// own.
char *think_big(const char *who, sbuf *b, char *err, int cap, int user) {
    int s = -1;
    for (int i = 0; i < NEL(rq); i++)
        if (rq[i].st == R_FREE) {
            s = i;
            break;
        }
    if (!link_up || s < 0) {
        strlcpy_(err,
                 link_up ? "Too many questions are already waiting." : "The larger model is not connected.",
                 cap);
        return 0;
    }
    int id = rq[s].id = rid++;
    rq[s].txt = 0;
    u32 sum = adler(b->s, b->len), t0 = ms_now(), sent;
    char h[64];
    int stopped = 0;
    for (int tries = 0;; tries++) {
        rq[s].st = R_WAIT;
        rq[s].got = 0;
        int n = snprintf_(h, 64, "@Q %d %s %u %d\n", id, who, sum, b->len);
        com2_write(h, n);
        com2_write(b->s, b->len);
        sent = ms_now();
        while (rq[s].st == R_WAIT && link_up && !(stopped = (user && cancel) || cur->kill) &&
               ms_now() - t0 < 240000 && !(heard && !rq[s].got && ms_now() - sent > 6000))
            sleep_ms(30);
        int lost =
            rq[s].st == R_AGAIN || (rq[s].st == R_WAIT && link_up && !stopped && ms_now() - t0 < 240000);
        if (!lost || tries == 4)
            break;
        klog("link|sending %d again", id);
    }
    int st = rq[s].st;
    char *t = rq[s].txt;
    rq[s].st = R_FREE;
    rq[s].id = 0;
    if (st == R_ANSWER && t)
        return t;
    if (st == R_WAIT) {
        snprintf_(h, 64, "C %d", id);
        link_event(h);
    }
    snprintf_(err, cap, "%s",
              st == R_ERROR && t ? t
              : st == R_AGAIN    ? "The connection to the larger model keeps losing data."
              : stopped          ? "Stopped."
              : !link_up         ? "The connection to the larger model was lost."
                                 : "The larger model took too long to answer.");
    if (t)
        kfree(t);
    return 0;
}
