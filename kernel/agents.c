// The agents that work by themselves: smith, warden, scribe and the standing ones. Everything they do to
// files and programs goes through tool() in tools.c.
#include "agents.h"
int supervised(u32 id);

struct crash_t {
    u32 id;
    char name[32], err[160];
    int line;
} crash;

static struct crash_t cq[4];
static int cqh, cqt;

// ---- smith: repairs programs that stopped with an error
void app_crashed(thread *t) {
    crash.id = t->id;
    strlcpy_(crash.name, t->name, 32);
    strlcpy_(crash.err, t->err, 160);
    crash.line = t->errline;
    if (supervised(t->id))
        return;
    if (cqh - cqt < 4)
        cq[cqh++ % 4] = crash;
}

static void smith_thread(void *z) {
    (void)z;
    for (;;) {
        if (cqh == cqt) {
            sleep_ms(60);
            continue;
        }
        struct crash_t c = cq[cqt++ % 4];
        agent_state(smith, A_WAIT, "found a fault");
        char fn[48];
        snprintf_(fn, 48, "%s.ql", c.name);
        j_add("smith", "noticed_crash", c.name);
        int y = ask_user("smith", link_up ? "Repair it" : "Show the code", "Leave it",
                         "%s stopped at line %d: %s", c.name, c.line, c.err);
        if (y && !link_up)
            open_editor(fn, 0);
        else if (y) {
            while (rook->busy)
                sleep_ms(50);
            rook->busy = 1;
            cancel = 0;
            file *f = f_find(fn);
            sbuf g = {0};
            sb_f(&g,
                 "The program %s stopped at line %d with this error: %s\nFind the cause, correct it with the "
                 "smallest change, save it with write_program under the same name, then say in one or two "
                 "sentences what was wrong.\nSource of %s:\n",
                 c.name, c.line, c.err, fn);
            if (f)
                sb_puts(&g, f->data);
            smith->attended = 1;
            big_loop(smith, g.s, 0, 0, 0);
            kfree(g.s);
            rook->busy = 0;
            cancel = 0;
        }
        agent_state(smith, A_IDLE, "%s", "");
    }
}

// ---- warden: learns what each program normally does, steps in when one goes wrong
static struct {
    char name[32];
    u32 peak;
    int runs;
    u32 id;
} hab[16];

static int habit(thread *t) {
    int e = -1;
    for (int i = 0; i < 16; i++) {
        if (!strcmp(hab[i].name, t->name)) {
            if (hab[i].id != (u32)t->id) {
                hab[i].id = t->id;
                hab[i].runs++;
            }
            return i;
        }
        if (!hab[i].name[0] && e < 0)
            e = i;
    }
    if (e < 0)
        e = rnd() % 16;
    strlcpy_(hab[e].name, t->name, 32);
    hab[e].peak = 0;
    hab[e].runs = 1;
    hab[e].id = t->id;
    return e;
}

static int do_paused(int ans, ask *q, sbuf *o) {
    for (int i = 0; i < NTHREAD; i++) {
        thread *t = &th[i];
        if (t->state == T_FREE || t->state == T_ZOMBIE || (u32)t->id != q->pid || t->kill)
            continue;
        if (ans == ANS_NO) {
            t->paused = 0;
            t->w_trust = 1;
            t->w_told = 0;
            t->w_n = 0;
            sb_f(o, "All right, %s is running again.", q->name);
            return 1;
        }
        if (ans == ANS_YES) {
            stop_proc(t);
            jent *j = j_add("warden", "stop", q->name);
            strlcpy_(j->note, "you agreed", 64);
            sb_f(o, "Stopped %s.", q->name);
            return 1;
        }
        sb_f(o, "%s stays paused. Say \"stop %s\" to end it, or \"boost %s\" to let it go on.", q->name,
             q->name, q->name);
        return 0;
    }
    sb_f(o, "%s has already stopped.", q->name);
    return 0;
}

static void warden_thread(void *z) {
    (void)z;
    for (;;) {
        sleep_ms(1000);
        for (int i = 0; i < NTHREAD; i++) {
            thread *t = &th[i];
            if (t->state == T_FREE || t->state == T_ZOMBIE || !t->user || t->kill)
                continue;
            t->w_cpu = min(100u, (u32)((t->run_us - t->w_lastus) / 10000));
            t->w_lastus = t->run_us;
            if (t->paused)
                continue;
            if (t->w_n == 16) {
                memmove(t->w_hist, t->w_hist + 1, 60);
                t->w_n = 15;
            }
            t->w_hist[t->w_n++] = t->mem / 1024;
            int h = habit(t);
            u32 usual = hab[h].runs > 1 ? hab[h].peak : 0;
            // memory: steady growth over the last 8 samples, projected to the limit
            if (t->w_n >= 8 && !t->w_trust) {
                int up = 0;
                u32 *m = t->w_hist + t->w_n - 8;
                for (int k = 1; k < 8; k++)
                    up += m[k] > m[k - 1];
                u32 rate = (m[7] - min(m[0], m[7])) / 7;
                u32 left = rate ? (PROC_QUOTA / 1024 - m[7]) / rate : 9999;
                if (up >= 6 && rate >= 48 && left < 120) {
                    // Pause it, ask, and go on watching the others
                    t->paused = 1;
                    t->w_told = 1;
                    if (t->win)
                        win_present(t->win);
                    jent *j = j_add("warden", "pause", t->name);
                    snprintf_(j->note, 64, "memory growing %u KB/s", rate);
                    warden->acts++;
                    char us[60] = "";
                    if (usual)
                        snprintf_(us, 60, " It normally stays under %u KB.", usual);
                    ask *q =
                        ask_later("warden", "Stop it", "Let it run", do_paused,
                                  "I paused %s. Its memory is growing by %u KB a second and would hit its "
                                  "limit in about %u seconds.%s",
                                  t->name, rate, left, us);
                    if (q) {
                        q->pid = t->id;
                        strlcpy_(q->name, t->name, 64);
                    }
                    continue;
                }
            }
            if (t->w_n >= 8 && !t->w_told)
                hab[h].peak = max(hab[h].peak, t->mem / 1024);
            // processor: flat out for five seconds without drawing or waiting
            if (t->w_cpu > 70 && ms_now() - t->last_show > 3000)
                t->w_hot++;
            else
                t->w_hot = 0;
            if (t->w_hot == 5 && t->weight >= 100) {
                t->weight = 20;
                t->w_told = 1;
                jent *j = j_add("warden", "slow_down", t->name);
                strlcpy_(j->note, "busy without showing anything", 64);
                warden->acts++;
                agent_state(warden, A_ACT, "slowing %s", t->name);
                chat(C_NOTE, "warden", "",
                     "%s has kept the processor %d%% busy for five seconds without showing anything, so I "
                     "gave it a smaller share. Everything else stays quick. Say \"boost %s\" to reverse that "
                     "or \"stop %s\" to end it.",
                     t->name, t->w_cpu, t->name, t->name);
                sleep_ms(900);
                agent_state(warden, A_IDLE, "%s", "");
            }
        }
    }
}

// ---- scribe: gets files onto the disk
int fs_told; // the host has been told that something isn't saved yet

static int do_claim(int ans, ask *q, sbuf *o) {
    (void)q;
    if (ans == ANS_YES && fs_claim()) {
        sb_puts(o, "Thank you. I'll keep your files on this disk from now on.");
        return 1;
    }
    disk_state = D_LEAVE;
    sb_puts(
        o, ans == ANS_YES
               ? "The disk didn't accept the data. Files will last only until the machine is turned off."
               : "I'll leave the disk alone. Files made now will last only until the machine is turned off.");
    return 0;
}

static void scribe_thread(void *z) {
    (void)z;
    static const char *Q[] = {
        [D_FOREIGN] =
            "The disk in this machine already has something on it, and it isn't mine. If I use it, what is "
            "there will be lost.",
        [D_DAMAGED] = "This disk has my files on it, but both copies are damaged and I can't read them. I "
                      "haven't changed "
                      "anything. If I use the disk, there is no way left to recover them.",
        [D_NEWER] = "The files on this disk were saved by a newer version of Rookery, and I can't read them. "
                    "If I use "
                    "the disk, they will be lost."};
    if (disk_state >= D_FOREIGN && disk_state <= D_NEWER)
        ask_later("scribe", "Erase it", "Leave it alone", do_claim,
                  "%s Until you decide, files are only in memory.", Q[disk_state]);
    u32 told = 0;
    int failing = 0;
    for (;;) {
        sleep_ms(100);
        if (!fs_dirty || !disk_present() || disk_state > D_BLANK)
            continue;
        sleep_ms(300); // a few changes often come together
        if (!failing)
            agent_state(scribe, A_ACT, "saving");
        if (fs_save()) {
            scribe->acts++;
            link_event("S");
            fs_told = 0;
            klog("scribe|saved|%d files|seq %d", f_count(), fs_seq);
            if (failing)
                chat(C_NOTE, "scribe", "", "Saving works again. All your files are on the disk.");
            failing = 0;
            sleep_ms(500);
            if (scribe->state == A_ACT || scribe->state == A_WAIT)
                agent_state(scribe, A_IDLE, "%s", "");
            sleep_ms(400);
        } else if (*fs_why) {
            if (!failing || now_epoch() - told >= 120) {
                chat(C_NOTE, "scribe", "",
                     "I can't save, because %s. Your files are only in memory until this is fixed, and I'll "
                     "keep trying.",
                     fs_why);
                told = now_epoch();
            }
            failing = 1;
            agent_state(scribe, A_WAIT, "can't save");
            sleep_ms(5000);
        }
    }
}

// ---- reminders and standing agents
static void trouble(agent *a, const char *s) { // say it once, not every time it happens
    if (!strncmp(a->last, s, 63))
        return;
    strlcpy_(a->last, s, 64);
    chat(C_NOTE, a->name, "standing agent", "%s", s);
}

static void next_time(agent *a) {
    u32 now = now_epoch();
    if (a->fixed) {
        while (a->next <= now)
            a->next += max(1u, a->period_s);
    } else
        a->next = now + a->period_s;
}

static void tell(agent *a, u32 due) {
    char w[64];
    agent_state(a, A_ACT, "telling you");
    const char *t = a->task[0] ? a->task : "Time's up.";
    if (now_epoch() - due > 90 && now_epoch() > due) {
        tstr(due, w, 64);
        chat(C_NOTE, "reminder", "", "While you were away: %s (this was for %s)", t, w);
    } else
        chat(C_NOTE, "reminder", "", "%s", t);
    j_add("reminder", "tell", a->task);
}

static void standing_thread(void *z) {
    (void)z;
    int any = 0;
    for (int i = 0; i < NAGENT; i++)
        any |= ag[i].used && !ag[i].core;
    // The hardware clock may be hours away from the local time, so wait for the host to say what it is
    for (int k = 0; any && k < 30 && com2_present && !clock_synced; k++)
        sleep_ms(100);
    for (;;) {
        sleep_ms(200);
        for (int i = 0; i < NAGENT; i++) {
            agent *a = &ag[i];
            if (!a->used || a->core || (i32)(now_epoch() - a->next) < 0)
                continue;
            u32 due = a->next, serial = a->serial;
            if (a->tell) {
                tell(a, due);
                if (a->once) {
                    a->used = 0;
                    ui_dirty();
                } else
                    next_time(a);
                agents_store();
                sleep_ms(300);
                if (a->used && a->serial == serial)
                    agent_state(a, A_IDLE, "%s", "");
                continue;
            }
            next_time(a);
            static thought t;
            brain_think(a->task, &t);
            a->thoughts++;
            int hard = t.intent == I_OTHER || brain_pct(&t) < 55 || strstr_(a->task, " if ") ||
                       strstr_(a->task, " when ") || strstr_(a->task, " unless ");
            sbuf o = {0};
            int c = 0, done = 0, jn0 = jn;
            agent_state(a, A_ACT, "%s", intent_name[t.intent]);
            if (!hard || !link_up)
                done = local(a, &t, a->task, &o, &c);
            if (!done) {
                if (link_up) {
                    if (a->period_s < 60) {
                        a->period_s = 60;
                        chat(C_NOTE, a->name, "",
                             "This task needs the larger model each time, so I'll do it once a minute at "
                             "most.");
                    }
                    big_loop(a, a->task, 0, 1, &o);
                } else
                    trouble(
                        a, "I can't do this without the larger model, so I'm waiting until it is connected.");
            }
            if (a->used && a->serial == serial && o.s) {
                char *s = trim(o.s);
                jent *j = jn > jn0 ? j_get(jn0) : 0;
                int bad = done && j && j->status != J_OK;
                if (bad)
                    trouble(a, s);
                else if (*s && strcmp(s, "NOTHING") &&
                         !(done && (t.intent == I_APPEND || t.intent == I_WRITE)))
                    chat(C_NOTE, a->name, "standing agent", "%s", s);
            }
            if (o.s)
                kfree(o.s);
            sleep_ms(300);
            if (a->serial == serial)
                agent_state(a, A_IDLE, "%s", "");
        }
    }
}

void agents_init(void) {
    rook = new_agent("rook", "listens to the user and acts for them", CAP_ALL, 1);
    warden = new_agent("warden", "watches programs that misbehave", CAP_READ | CAP_SYSTEM | CAP_TELL, 1);
    scribe = new_agent("scribe", "saves files to disk", CAP_READ | CAP_TELL, 1);
    smith = new_agent("smith", "writes and repairs programs", CAP_READ | CAP_WRITE | CAP_RUN | CAP_TELL, 1);
    for (int i = 0; i < 4; i++)
        ag[i].attended = 1;
    agents_restore_all();
    int n = 0;
    for (int i = 4; i < NAGENT; i++)
        n += ag[i].used;
    char w[64], hello[300];
    if (disk_state != D_OURS)
        strlcpy_(hello, "Hello.", 300);
    else if (fs_older) {
        if (fs_saved_at)
            tstr(fs_saved_at, w, 64);
        snprintf_(hello, 300,
                  "Welcome back. One of the two saved copies of your files was damaged, so I loaded the "
                  "other, saved %s%s. "
                  "Changes made after that may be missing.",
                  fs_saved_at ? "at " : "earlier", fs_saved_at ? w : "");
    } else
        strlcpy_(hello, "Welcome back. Your files are as you left them.", 300);
    if (n) {
        int l = strlen(hello);
        snprintf_(hello + l, 300 - l, " %d reminder%s or standing agent%s carried on.", n, n == 1 ? "" : "s",
                  n == 1 ? "" : "s");
    }
    chat(C_SAY, "rook", "on this machine",
         "%s I'm rook, the agent you talk to. The birds on the wire are the agents running in this kernel; "
         "when one takes off, it is doing something.",
         hello);
    chat(
        C_CHIPS, "", "",
        "open snake|what's running?|what can you do?|make a note called ideas saying build a kite|open leak");
    kthread("rook", rook_thread, 0, 800);
    kthread("answers", asks_thread, 0, 800);
    kthread("warden", warden_thread, 0, 800);
    kthread("scribe", scribe_thread, 0, 400);
    kthread("smith", smith_thread, 0, 600);
    kthread("standing", standing_thread, 0, 400);
}
