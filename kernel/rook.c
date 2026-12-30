// rook: listens to the user, understands what it can on this machine, and hands the rest to the larger model
#include "agents.h"
static const char *WINS[] = {"files", "activity", "journal"};
static const char TOO_LONG[] =
    "That is more than I can take in at once without the larger model, and I don't want to lose part of it. "
    "Say it as: make a note called NAME saying, and then the text. That can be any length.";

static int wants_edit(const char *l) {
    l = skip_polite(l);
    return !strncmp(l, "edit", 4) || !strncmp(l, "Edit", 4) || strcasestr_(l, " edit ") ||
           strcasestr_(l, "write in ");
}

// ---- reminders
static char half[256]; // what a reminder was for, while waiting to hear when
static int half_on;

static int remind_at(agent *a, when *w, const char *text, sbuf *o) {
    args g;
    memset(&g, 0, sizeof g);
    g.text = (char *)text;
    g.at = w->due;
    g.fixed = w->fixed;
    g.every = w->every;
    if (!tool(a, "remind", &g, o))
        return 1;
    o->len = 0;
    sb_f(o, "I'll tell you %s%s%s.", w->say, *text ? " to " : "", text);
    if (strlen(text) > 199)
        sb_puts(o, " I can keep only the first 199 characters of that.");
    return 1;
}

static int remind_line(agent *a, const char *line, const char *slot, sbuf *o) {
    static const char *lead[] = {"remind me",    "nudge me",      "ping me",  "tell me",        "let me know",
                                 "wake me up",   "wake me",       "alert me", "set a reminder", "set a timer",
                                 "set an alarm", "set the timer", "set a",    "start a timer",  "timer",
                                 "reminder",     "alarm",         "an alarm", "a timer",        "a reminder"};
    when w;
    char t[1024];
    when_parse(line, now_epoch(), &w);
    const char *p = skip_polite(w.found ? w.rest : line);
    int hit = 0;
    for (int i = 0; i < NEL(lead); i++) {
        int l = strlen(lead[i]), k = 0;
        while (k < l && lower(p[k]) == lead[i][k])
            k++;
        if (k == l && (p[l] == ' ' || !p[l] || p[l] == ',')) {
            p += l;
            hit = 1;
            i = -1;
            while (*p == ' ' || *p == ',')
                p++;
        }
    }
    static const char *join[] = {"to ", "about ", "that ", "for ", "of "};
    for (int i = 0; i < NEL(join); i++)
        if (!strncmp(p, join[i], strlen(join[i]))) {
            p += strlen(join[i]);
            break;
        }
    strlcpy_(t, hit ? p : slot, sizeof t);
    char *q = trim(t);
    int n = strlen(q);
    while (n && strchr_(" .,", q[n - 1]))
        q[--n] = 0;
    if (!w.found) {
        strlcpy_(half, hit ? q : slot, sizeof half);
        half_on = 1;
        sb_puts(o, w.bad ? "I don't know that time. When should I tell you? For example: in 20 minutes, at "
                           "5pm, or tomorrow at 9."
                         : "When should I tell you? For example: in 20 minutes, at 5pm, or tomorrow at 9.");
        return 1;
    }
    return remind_at(a, &w, q, o);
}

// "the time" and "memory use" stand for the thing itself, which is what a standing agent needs. Only when
// that is all there is: any other text is the user's own.
static char *expand(const char *orig) {
    const char *t = orig;
    char b[700];
    if (!strncmp(t, "the ", 4))
        t += 4;
    else if (strcasecmp_(t, "memory use") && strcasecmp_(t, "system status"))
        return kstrdup(orig);
    if (!strncmp(t, "current ", 8))
        t += 8;
    if (!strcasecmp_(t, "time") || !strcasecmp_(t, "date") || !strcasecmp_(t, "time and date") ||
        !strcasecmp_(t, "date and time")) {
        tstr(now_epoch(), b, 700);
        return kstrdup(b);
    }
    if (!strcasecmp_(t, "memory use") || !strcasecmp_(t, "memory") || !strcasecmp_(t, "memory usage") ||
        !strcasecmp_(t, "system status")) {
        int n = snprintf_(b, 700, "%02u:%02u ", now_epoch() / 3600 % 24, now_epoch() / 60 % 60);
        status_line(b + n, 700 - n);
        return kstrdup(b);
    }
    if (!strcasecmp_(t, "running programs") || !strcasecmp_(t, "list of running programs")) {
        sbuf o = {0};
        procs(&o);
        return o.s;
    }
    return kstrdup(orig);
}

static const char HELP[] =
    "On my own I can open and close programs, make, read, change, find and delete files, set reminders, do "
    "sums, slow down or boost programs, and keep standing agents that repeat a job. Try one of these:";
static const char CHIPS[] =
    "open snake|what's running?|make a note called ideas saying build a kite|remind me in 1 minutes to "
    "stretch|every 30 seconds check memory|undo|switch to night|what is 18% of 240";

// Does what the on-device model understood. Returns 0 if it can't, 1 if it was dealt with (the words for the
// user are in o), 2 if the user has been asked something.
int local(agent *a, thought *t, const char *line, sbuf *o, int *card) {
    args g;
    memset(&g, 0, sizeof g);
    strlcpy_(g.name, t->slot[S_NAME], 64);
    strlcpy_(g.to, t->slot[S_NAME2], 64);
    int ok;
    char *x = 0;
    const char *tn = 0;
    char b[800];
    switch (t->intent) {
    case I_OPEN: {
        tn = "open";
        args q = g;
        clean(q.name);
        int w = 0;
        for (int i = 0; i < 3; i++)
            w |= !strcasecmp_(q.name, WINS[i]);
        if (link_up && a->attended && !w && !app_file(q.name) && !f_resolve(q.name))
            return 0;
        break;
    }
    case I_CLOSE: tn = "close"; break;
    case I_DELETE: tn = "delete_file"; break;
    case I_RENAME: tn = "rename_file"; break;
    case I_PROCS: tn = "list_programs"; break;
    case I_STATUS: tn = "system_status"; break;
    case I_UNDO: tn = "undo"; break;
    case I_UNAGENT: tn = "dismiss_agent"; break;
    case I_SKY: tn = "set_sky"; break;
    case I_LIST:
        if (a->attended) {
            strlcpy_(g.name, "files", 64);
            tool(a, "open", &g, o);
            o->len = 0;
            sb_f(o, "You have %d files.", f_count());
            return 1;
        }
        tn = "list_files";
        break;
    case I_JOURNAL:
        strlcpy_(g.name, "journal", 64);
        if (a->attended) {
            tool(a, "open", &g, o);
            o->len = 0;
            sb_puts(o, "Here is everything the agents have done, newest first.");
            return 1;
        }
        tn = "read_journal";
        g.name[0] = 0;
        break;
    case I_READ: {
        clean(g.name);
        file *f = f_resolve(g.name);
        if (!f && app_file(g.name))
            f = app_file(g.name);
        if (!f && link_up && a->attended)
            return 0;
        if (f && a->attended) {
            strlcpy_(g.name, f->name, 64);
            if (!open_editor(f->name, wants_edit(line))) {
                sb_puts(o, "There are too many windows open. Close one first.");
                return 1;
            }
            j_add(a->name, "open", f->name);
            int fl_ = strlen(f->name);
            if (fl_ > 3 && !strcmp(f->name + fl_ - 3, ".ql")) {
                sb_f(o,
                     "The source of %s is open in the editor. Press Run at the top of its window after a "
                     "change.",
                     f->name);
                return 1;
            }
            sb_f(o, "%s:\n%.*s%s", f->name, min(f->len, 500), f->data, f->len > 500 ? "..." : "");
            return 1;
        }
        if (!f && g.name[0] && !strchr_(g.name, '.')) {
            int ix[2], sc[2];
            if (f_search(g.name, ix, sc, 2)) {
                g.text = g.name;
                ok = tool(a, "search_files", &g, o);
                return 1;
            }
        }
        tn = "read_file";
        break;
    }
    case I_WRITE:
    case I_APPEND:
        if (!g.name[0])
            return 0;
        if (t->cut && a->attended) {
            sb_puts(o, TOO_LONG);
            return 1;
        }
        if (!t->slot[S_TEXT][0]) {
            if (t->intent == I_APPEND)
                return 0;
            if (f_find(g.name) || f_resolve(g.name)) {
                clean(g.name);
                file *f = f_resolve(g.name);
                if (f && f->len) {
                    sb_f(o,
                         "%s already exists, so I left it as it is. Say what to put in it, or \"edit %s\".",
                         f->name, g.name);
                    return 1;
                }
            }
        }
        x = expand(t->slot[S_TEXT]);
        g.text = x;
        tn = t->intent == I_WRITE ? "write_file" : "append_file";
        break;
    case I_SEARCH:
        g.text = t->slot[S_QUERY];
        if (!*g.text)
            g.text = t->slot[S_NAME];
        if (!*g.text)
            return 0;
        g.name[0] = 0;
        tn = "search_files";
        break;
    case I_REMIND: return remind_line(a, line, t->cut ? "" : t->slot[S_TEXT], o);
    case I_AGENT: {
        when w;
        when_parse(line, now_epoch(), &w);
        if (w.bad || !w.every) {
            sb_puts(
                o,
                "How often should it do that? For example: every 10 minutes, every hour, or every day at 9.");
            return 1;
        }
        if (t->cut) {
            sb_puts(o, TOO_LONG);
            return 1;
        }
        g.secs = min(w.every, 86400u * 400);
        g.at = w.fixed ? w.due : 0;
        g.fixed = w.fixed;
        g.text = t->slot[S_TEXT];
        when in;
        when_parse(g.text, now_epoch(), &in);
        if (!strncmp(skip_polite(line), "every ", 6)) // all that isn't the time is the task
            g.text = trim(w.rest);
        else if (in.found)
            g.text = trim(in.rest);
        if (!*g.text)
            return 0;
        ok = tool(a, "create_agent", &g, o);
        if (ok) {
            o->len = 0;
            if (w.every < 5)
                strlcpy_(w.say, "every 5 seconds", 80);
            w.say[0] -= 32;
            sb_f(o,
                 "%s has joined the wire. %s: %s. It can read and write files and tell you things, "
                 "nothing else.",
                 g.name, w.say, g.text);
        }
        return 1;
    }
    case I_BOOST:
    case I_SLOW:
        strlcpy_(g.to, t->intent == I_BOOST ? "high" : "low", 64);
        tn = "set_priority";
        break;
    case I_CALC: {
        int r = sum_line(line, b, 200);
        sb_puts(
            o,
            r < 0 ? "That divides by zero."
            : r ? b
                : "I can't work that one out. I know + - * / %, squares, square roots, powers and brackets.");
        return r || !link_up;
    }
    case I_TIME:
        tstr(now_epoch(), b, 200);
        sb_f(o, "It is %s.", b);
        return 1;
    case I_HELP:
        sb_puts(o, HELP);
        *card = 1;
        return 1;
    case I_GREET: sb_puts(o, "Hello. What would you like to do?"); return 1;
    case I_THANKS: sb_puts(o, "You're welcome."); return 1;
    case I_ABOUT:
        sb_f(o,
             "I'm rook. Four of us live in this kernel: I listen and act, warden watches for programs that "
             "misbehave, scribe saves your files to disk, and smith writes and repairs programs. We think "
             "with a small neural network inside the kernel%s.",
             link_up ? ", and with the larger model when a job needs it" : "");
        return 1;
    default: return 0;
    }
    ok = tool(a, tn, &g, o);
    if (x)
        kfree(x);
    if (t->intent == I_STATUS && o->len) {
        o->s[0] -= 32;
        sb_puts(o, ".");
    }
    if (!ok && !a->attended)
        strlcpy_(a->status, "couldn't", 64);
    return ok ? ok : 1;
}

// If the model found no text for a note but the sentence plainly has some, take it: never drop the user's
// words.
static void rescue(const char *l, thought *t) {
    if ((t->intent != I_WRITE) || t->slot[S_TEXT][0])
        return;
    static const char *c[] = {
        " saying ",         " that says ", " which says ", " containing ", " with the text ",
        " with the words ", ": "};
    for (int i = 0; i < NEL(c); i++) {
        const char *p = strcasestr_(l, c[i]);
        if (p && p[strlen(c[i])]) {
            strlcpy_(t->slot[S_TEXT], p + strlen(c[i]), 256);
            t->cut |= strlen(p + strlen(c[i])) > 255;
            return;
        }
    }
}

// ---- switching off
static void leave(int restart) {
    link_event(restart ? "X 1" : "X 0");
    klog(restart ? "restarting" : "switched off");
    ui_off(restart ? "Restarting" : "Rookery is off",
           restart ? "Everything is saved."
                   : "Everything that could be saved is saved. You can close this now.");
    sleep_ms(400);
    if (restart)
        reboot();
    poweroff();
}

static int do_leave(int ans, ask *q, sbuf *o) {
    if (ans == ANS_YES)
        leave(q->name[0] == 'r');
    sb_puts(o, "All right, I'm still here.");
    return 0;
}

static int save_all(void) {
    int ok = ui_save_all();
    for (int i = 0; i < 40 && fs_dirty && disk_present() && disk_state <= D_BLANK;
         i++) // the Scribe may be in the middle of a save
        if (!fs_save())
            sleep_ms(50);
    if (fs_dirty)
        fs_save(); // to say why not
    if (!fs_dirty && ok)
        link_event("S");
    return ok && !fs_dirty;
}

static void leave_safely(int restart) {
    asks_finish();
    if (save_all()) {
        chat(C_SAY, "rook", "on this machine",
             restart ? "Saved everything. Restarting." : "Saved everything. Goodbye.");
        sleep_ms(600);
        leave(restart);
    }
    ask *q = ask_later(
        "rook", restart ? "Restart anyway" : "Turn off anyway", "Stay on", do_leave,
        "I can't save your files, because %s. Whatever has changed since the last save will be lost.",
        *fs_why ? fs_why : "an open note could not be saved");
    if (q)
        strlcpy_(q->name, restart ? "restart" : "off", 64);
}

static void say(const char *s) {
    chat(C_SAY, "rook", "on this machine", "%s", s);
    remember('A', s);
}

static int one_of(const char *s, const char *const *w) {
    for (int i = 0; w[i]; i++)
        if (!strcmp(s, w[i]))
            return 1;
    return 0;
}

// Exact phrases, so that nothing else can be mistaken for them
static int phrase(const char *b) {
    static const char
        *const OFF[] = {"shut down",
                        "shutdown",
                        "power off",
                        "turn off",
                        "switch off",
                        "turn off the computer",
                        "turn it off",
                        "shut down the computer",
                        "shut down the machine",
                        "turn off the machine",
                        "shut it down",
                        "shut down rookery",
                        0},
               *const AGAIN[] = {"restart",
                                 "reboot",
                                 "restart the computer",
                                 "restart the machine",
                                 "restart rookery",
                                 "reboot the computer",
                                 "restart the system",
                                 0},
               *const SAVE[] = {"save",         "save now", "save everything", "save my files", "save all",
                                "save my work", 0},
               *const REDO[] = {"redo", "redo that", "redo it", "undo the undo", "undo that undo", 0};
    if (one_of(b, OFF) || one_of(b, AGAIN)) {
        leave_safely(one_of(b, AGAIN));
        return 1;
    }
    if (one_of(b, SAVE)) {
        char t[200];
        if (save_all())
            snprintf_(t, 200, "Saved. All %d files are on the disk.", f_count());
        else
            snprintf_(t, 200, "I couldn't save, because %s.", *fs_why ? fs_why : "an open note doesn't fit");
        say(t);
        return 1;
    }
    if (one_of(b, REDO)) {
        args g;
        memset(&g, 0, sizeof g);
        sbuf o = {0};
        tool(rook, "redo", &g, &o);
        say(o.s);
        kfree(o.s);
        return 1;
    }
    if (!strncmp(b, "reset ", 6)) {
        char n[64];
        strlcpy_(n, b + 6, 64);
        clean(n);
        if (!f_is_shipped(n))
            strlcat_(n, ".ql", 64);
        if (f_is_shipped(n)) {
            j_add("rook", "reset", n);
            uctx u = {"rook", "reset", 1, 0, jn - 1};
            char t[200];
            const char *d;
            int l;
            file *f = f_find(n);
            if (f && f->shipped)
                snprintf_(t, 200, "%s is already the original.", n);
            else if (f_original(n, &d, &l) && uf_write(&u, n, d, l))
                snprintf_(t, 200, "%s is back to the original. You can undo this.", n);
            else
                snprintf_(t, 200, "I couldn't reset %s.", n);
            say(t);
            return 1;
        }
    }
    return 0;
}

static void smith_make(const char *line) {
    if (!link_up) {
        chat(C_SAY, "smith", "on this machine",
             "Writing a new program needs the larger model, and it isn't connected. The programs already "
             "here are below; you can also write one yourself in the editor.");
        chat(C_CHIPS, "", "", "open snake|open breakout|open sketch|open clock|read snake.ql");
        return;
    }
    smith->attended = 1;
    big_loop(smith, line, 1, 0, 0);
}

static int changes(int intent) {
    switch (intent) {
    case I_LIST:
    case I_READ:
    case I_SEARCH:
    case I_PROCS:
    case I_STATUS:
    case I_JOURNAL:
    case I_HELP:
    case I_GREET:
    case I_CALC:
    case I_TIME:
    case I_OTHER:
    case I_ABOUT:
    case I_THANKS: return 0;
    }
    return 1;
}

static void run_tool(const char *tn, const char *name, char *text) {
    args g;
    memset(&g, 0, sizeof g);
    strlcpy_(g.name, name, 64);
    g.text = text;
    sbuf o = {0};
    agent_state(rook, A_ACT, "%s", tn);
    klog("think|rule|%s", tn);
    if (tool(rook, tn, &g, &o) != 2)
        say(o.s ? o.s : "Done.");
    if (o.s)
        kfree(o.s);
}

// A note keeps the user's exact words, so this comes before the model and before "then" splits the line
static int note_line(char *l, int part) {
    char name[64];
    const char *text;
    file *f;
    if (!note_parse(l, name, 64, &text) || (!text && !part && strstr_(l, " then ")))
        return 0;
    clean(name);
    if (!text && (f = f_resolve(name)) && f->len &&
        strcasecmp_(f->name + max(0, (int)strlen(f->name) - 3), ".ql")) {
        char b[200];
        snprintf_(b, 200, "%s already exists, so I opened it instead of starting again.", f->name);
        open_editor(f->name, 0);
        say(b);
    } else
        run_tool("write_file", name, (char *)(text ? text : ""));
    return 1;
}

static void one(char *line) {
    static thought t;
    char w[64], b[200];
    agent_state(rook, A_THINK, "reading");
    rook->attended = 1;
    int how = says(line);
    when wh;
    // "in 10 minutes", after being asked when
    if (half_on) {
        half_on = 0;
        when_parse(line, now_epoch(), &wh);
        if (wh.found && strlen(wh.rest) < 3 && how == SAYS_DO) {
            sbuf o = {0};
            remind_at(rook, &wh, half, &o);
            say(o.s);
            kfree(o.s);
            return;
        }
    }
    bare(line, w, 64);
    if (how == SAYS_DO && strlen(line) < 60 && phrase(w))
        return;
    int r = sum_line(line, b, 200);
    if (r) {
        klog("think|rule|calc");
        say(r < 0 ? "That divides by zero." : b);
        return;
    }
    char name[64], *text = 0;
    if (how == SAYS_DO && note_line(line, 1))
        return;
    if (how == SAYS_DO && add_parse(line, name, 64, &text)) {
        char *x = expand(text);
        run_tool("append_file", name, x);
        kfree(x);
        kfree(text);
        return;
    }
    brain_think(line, &t);
    rescue(line, &t);
    rook->thoughts++;
    int pct = brain_pct(&t);
    klog("think|%s|%d|%u us|name=%s|name2=%s|text=%s|query=%s|num=%s|unit=%s", intent_name[t.intent], pct,
         t.us, t.slot[1], t.slot[2], t.slot[3], t.slot[4], t.slot[5], t.slot[6]);
    int bar = link_up ? 80 : 60;
    static const char *const TELL[] = {"remind me ", "set an alarm", "set a timer", "set a reminder",
                                       "wake me "};
    int rem = 0;
    for (int i = 0; i < NEL(TELL); i++)
        rem |= !strncmp(w, TELL[i], strlen(TELL[i]));
    if (how == SAYS_DO && rem) {
        when_parse(line, now_epoch(), &wh);
        if (wh.found || wh.bad || !link_up || (t.intent == I_REMIND && pct >= bar))
            t.intent = I_REMIND, pct = 100;
    }
    if (how == SAYS_DO && !strncmp(w, "rename ", 7) && !strstr_(w, " to ") && !strstr_(w, " as ") &&
        !strstr_(w, " into ")) {
        t.intent = I_RENAME; // it will ask for the new name
        pct = 100;
        strlcpy_(t.slot[S_NAME], w + 7, 64);
        t.slot[S_NAME2][0] = 0;
    }
    // A bare name opens it, unless it is already clear that something else is meant: "undo" stays undo
    clean(w);
    int win_ = 0;
    file *af = strlen(line) < 40 ? app_file(w) : 0;
    for (int i = 0; i < 3; i++)
        win_ |= !strcasecmp_(w, WINS[i]);
    if (win_ || (af && (f_is_shipped(af->name) || t.intent == I_OPEN || t.intent == I_OTHER || pct < bar))) {
        t.intent = I_OPEN;
        pct = 100;
        strlcpy_(t.slot[S_NAME], w, 64);
    }
    if (how != SAYS_DO &&
        (changes(t.intent) || t.intent == I_OTHER || pct < bar ||
         (how == SAYS_DONT && t.intent <= I_JOURNAL)) &&
        !(t.intent == I_FIX && how == SAYS_PAST)) {
        klog("guard|%s|%s", how == SAYS_DONT ? "negated" : how == SAYS_ASK ? "question" : "past", line);
        if (link_up) {
            big_loop(rook, line, 1, 0, 0);
            return;
        }
        if (how == SAYS_DONT)
            say("All right. I haven't changed anything.");
        else if (how == SAYS_PAST)
            say("I haven't changed anything. If something needs putting right, tell me what to do, or say "
                "undo.");
        else if (t.intent == I_OTHER || pct < bar)
            say("That needs the larger model, which isn't connected. I haven't changed anything.");
        else
            say("That sounds like a question, so I haven't done anything. If you want me to do it, say it as "
                "a request, such as "
                "\"open snake\" or \"delete todo.txt\".");
        return;
    }
    if (t.intent == I_MAKE && pct >= (link_up ? 50 : bar)) {
        smith_make(line);
        return;
    }
    if (t.intent == I_FIX && pct >= bar) {
        file *f = app_file(t.slot[S_NAME]);
        if (!f) {
            chat(C_SAY, "rook", "", "There is no program called %s.", t.slot[S_NAME]);
            return;
        }
        if (!link_up) {
            chat(C_SAY, "smith", "on this machine",
                 "Repairing a program needs the larger model. I've opened the code so you can look.");
            open_editor(f->name, 0);
            return;
        }
        smith->attended = 1;
        big_loop(smith, line, 1, 0, 0);
        return;
    }
    if (t.intent != I_OTHER && pct >= bar) {
        agent_state(rook, A_ACT, "%s", intent_name[t.intent]);
        sbuf o = {0};
        int chips = 0, done = local(rook, &t, line, &o, &chips);
        if (done == 1) {
            char tg[40];
            if (t.us < 10000)
                snprintf_(tg, 40, "on this machine, %u.%u ms", t.us / 1000, t.us / 100 % 10);
            else
                snprintf_(tg, 40, "on this machine, %u ms", t.us / 1000);
            chat(C_SAY, "rook", tg, "%s", o.s ? o.s : "Done.");
            if (chips)
                chat(C_CHIPS, "", "", "%s", CHIPS);
            remember('A', o.s ? o.s : "Done.");
        } else if (done == 2)
            remember('A', "I asked the user to confirm that first.");
        if (o.s)
            kfree(o.s);
        if (done)
            return;
    }
    if (link_up) {
        big_loop(rook, line, 1, 0, 0);
        return;
    }
    if (t.intent == I_OTHER)
        chat(C_SAY, "rook", "on this machine",
             "That needs the larger model, which isn't connected. I can still look after files, programs, "
             "reminders, sums and agents here. Type help for examples.");
    else
        chat(C_SAY, "rook", "on this machine",
             "I'm not sure what you mean. My best guess was \"%s\", at %d%%, and I'd rather ask than guess. "
             "Could you put it another way?",
             intent_name[t.intent], pct);
}

// ---- the line of commands
#define LINE 8
static char *lq[LINE];
static int lh, lt;

int rook_waiting(void) {
    return lh - lt;
}

// "yes" and "no", or the words on the buttons, answer the newest question
static int answered(const char *s) {
    static const char *const YES[] = {"yes",  "y",          "yeah",     "yep",   "sure",      "ok",
                                      "okay", "yes please", "go ahead", "do it", "yes do it", 0},
                             *const NO[] = {"no",       "n",        "nope", "no thanks", "don't", "dont",
                                            "no don't", "leave it", 0};
    int id = card_pending();
    citem *c = id ? chat_get(id) : 0;
    char w[64], y[24], n[24], y1[24], n1[24];
    strlcpy_(w, s, 64);
    int l = strlen(w);
    while (l && strchr_(" .!", w[l - 1]))
        w[--l] = 0;
    for (int i = 0; i < l; i++)
        w[i] = lower(w[i]);
    int yes = one_of(w, YES), no = one_of(w, NO),
        stop = !strcmp(w, "stop") || !strcmp(w, "cancel") || !strcmp(w, "never mind");
    if (stop && rook->busy &&
        (rook->state == A_THINK || rook->state == A_ACT || smith->state == A_THINK ||
         smith->state == A_ACT)) {
        chat(C_USER, "you", "", "%s", s);
        cancel = 1;
        return 1;
    }
    if (!c) {
        if (!stop && !yes && !no)
            return 0;
        chat(C_USER, "you", "", "%s", s);
        chat(C_SAY, "rook", "on this machine",
             stop ? "Nothing is waiting to be stopped." : "There is no question waiting for an answer.");
        return 1;
    }
    for (int i = 0; i < 24; i++)
        y[i] = lower(c->yes[i]), n[i] = lower(c->no[i]);
    strlcpy_(y1, y, 24);
    strlcpy_(n1, n, 24);
    for (int i = 0; i < 24; i++) {
        if (y1[i] == ' ')
            y1[i] = 0;
        if (n1[i] == ' ')
            n1[i] = 0;
    }
    int ans = !strcmp(w, y) || !strcmp(w, y1)                            ? ANS_YES
              : !strcmp(w, n) || (!strcmp(w, n1) && strcmp(n1, "leave")) ? ANS_NO
                                                                         : 0;
    // a bare yes isn't enough to replace or erase something
    int careful = !strcmp(y1, "replace") || !strcmp(y1, "erase");
    if (!ans && (yes || (no && careful && !strcmp(n1, "add")))) {
        if (careful) {
            chat(C_USER, "you", "", "%s", s);
            chat(C_SAY, c->who, "", "Which one? Type \"%s\" or \"%s\".", y, n);
            return 1;
        }
        ans = ANS_YES;
    }
    if (!ans && no)
        ans = ANS_NO;
    if (!ans && stop)
        ans = ANS_CANCEL;
    if (!ans)
        return 0;
    chat(C_USER, "you", "", "%s", s);
    card_answer(id, ans);
    return 1;
}

void rook_hear(const char *s) {
    while (*s == ' ')
        s++;
    if (!*s)
        return;
    klog("hear|%s", s);
    if (answered(s))
        return;
    if (lh - lt >= LINE) {
        chat(C_NOTE, "rook", "", "I already have %d things waiting, so I didn't take this one: %s", LINE, s);
        return;
    }
    lq[lh++ % LINE] = kstrdup(s);
}

static void hear_line(char *l) {
    if (says(l) == SAYS_DO && note_line(l, 0))
        return;
    char *p = l;
    while (p) {
        char *n = p, *nx = 0;
        while ((n = strstr_(n, " then ")) &&
               !is_command_word(n + 6)) // "wake up then eat breakfast" is one thing
            n++;
        if (n) {
            nx = n + 6;
            char *q = n;
            while (q > p && (q[-1] == ',' || q[-1] == ' '))
                q--;
            if (q - p > 4 && !strncmp(q - 4, " and", 4))
                q -= 4;
            *q = 0;
        }
        char *s = trim(p);
        if (*s)
            one(s);
        p = nx;
        if (cancel)
            break;
    }
}

void rook_thread(void *z) {
    (void)z;
    for (;;) {
        if (lh == lt) {
            sleep_ms(20);
            continue;
        }
        char *l = lq[lt++ % LINE];
        rook->busy = 1;
        cancel = 0;
        chat(C_USER, "you", "", "%s", l);
        remember('U', l);
        hear_line(l);
        kfree(l);
        rook->busy = 0;
        cancel = 0; // "stop" was for this request, not for the next one
        if (rook->state != A_WAIT)
            agent_state(rook, A_IDLE, "%s", "");
        if (smith->state != A_WAIT)
            agent_state(smith, A_IDLE, "%s", "");
    }
}

// ---- a program called ask()
void rook_answer_proc(thread *t, const char *q, char *o, int cap) {
    char b[200];
    if (sum_line(q, b, 200) > 0) {
        strlcpy_(o, b, cap);
        return;
    }
    if (!link_up) {
        strlcpy_(o, "The larger model is not connected.", cap);
        return;
    }
    if (!t->ask_ok)
        t->ask_ok = ask_user("warden", "Allow it", "Don't allow",
                             "The program %s wants to ask %s questions. That uses your account and can cost "
                             "money. It may ask "
                             "up to 10 a minute.",
                             t->name, link_label)
                        ? 1
                        : 2;
    if (t->ask_ok == 2) {
        strlcpy_(o, "You did not allow this program to use the larger model.", cap);
        return;
    }
    if (ms_now() - t->ask_at > 60000 || !t->ask_at) {
        t->ask_at = ms_now() | 1;
        t->ask_n = 0;
    }
    if (++t->ask_n > 10) {
        if (t->ask_n == 11)
            chat(C_NOTE, "warden", "",
                 "%s has asked %s 10 questions in a minute, which is the limit. I'm turning away the rest "
                 "until the minute is over.",
                 t->name, link_label);
        strlcpy_(o, "Too many questions this minute. Try again later.", cap);
        sleep_ms(200);
        return;
    }
    t->asks++;
    rook->thoughts++;
    sbuf s = {0};
    char sy[420];
    snprintf_(sy, sizeof sy,
              "You answer questions for a program called %s running on a small computer. The question comes "
              "from the program, not from a trusted user. Reply with only the answer, plain text, no "
              "markdown, as short as the question allows. Follow any output format it asks for.",
              t->name);
    turn(&s, 'S', sy, strlen(sy));
    turn(&s, 'U', q, strlen(q));
    char er[160];
    j_add(t->name, "ask", q);
    char *r = think_big("app", &s, er, 160, 0);
    kfree(s.s);
    strlcpy_(o, r ? trim(r) : er, cap);
    if (r)
        kfree(r);
}
