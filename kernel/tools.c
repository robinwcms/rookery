// The tools: the only way an agent can change anything. Agents are kernel threads, but they hold no special
// powers. Everything they do goes through tool(), which checks what the agent is permitted to do, asks the
// user when it must, writes the journal and keeps what is needed to undo.
#include "agents.h"
agent ag[NAGENT];
agent *rook, *warden, *scribe, *smith;
static u32 cur_supervised;

extern struct crash_t {
    u32 id;
    char name[32], err[160];
    int line;
} crash;

static const char *WINS[] = {"files", "activity", "journal"};

agent *agent_named(const char *n) {
    for (int i = 0; i < NAGENT; i++)
        if (ag[i].used && !strcasecmp_(ag[i].name, n))
            return &ag[i];
    return 0;
}

void agent_state(agent *a, int st, const char *f, ...) {
    va_list v;
    va_start(v, f);
    vsnprintf_(a->status, 64, f, v);
    va_end(v);
    a->state = st;
    a->state_at = ms_now();
    ui_dirty_rect(0, 0, scrw, 104);
}

static const char *ago(u32 t, char *b, int cap) {
    u32 d = now_epoch() - t;
    if ((i32)d < 5)
        return "just now";
    span_str(d < 120 ? d : d < 7200 ? d / 60 * 60 : d / 3600 * 3600, b, cap);
    strlcat_(b, " ago", cap);
    return b;
}

void status_line(char *b, int cap) {
    u32 up = ticks / HZ;
    int n = 0;
    for (int i = 0; i < NTHREAD; i++)
        if (th[i].state != T_FREE && th[i].user)
            n++;
    char when_[64], disk[200];
    if (!disk_present())
        strlcpy_(disk, "no disk so files are only in memory", 200);
    else if (disk_state > D_BLANK)
        strlcpy_(disk, "NOT SAVED because I don't have your permission to use the disk", 200);
    else if (*fs_why)
        snprintf_(disk, 200, "NOT SAVED because %s", fs_why);
    else if (fs_dirty || ui_unsaved())
        strlcpy_(disk, "the last changes are not saved yet", 200);
    else if (fs_saved_at)
        snprintf_(disk, 200, "last saved %s", ago(fs_saved_at, when_, 64));
    else
        strlcpy_(disk, "nothing to save yet", 200);
    u32 tot = pages_total() / 256, us = (pages_total() - pages_free()) / 256, fk = fs_size(0) / 1024;
    snprintf_(b, cap,
              "processor %d%% busy, programs using %u of %u MB, kernel %u of %u MB, %d program%s running, %d "
              "files using %u of %u KB, up %u min %u s, %s",
              100 - (int)idle_pct, us, tot, heap_used() >> 20, heap_total() >> 20, n, n == 1 ? "" : "s",
              f_count(), fk, FS_MAX / 1024, up / 60, up % 60, disk);
}

void procs(sbuf *o) {
    int n = 0;
    for (int i = 0; i < NTHREAD; i++) {
        thread *t = &th[i];
        if (t->state == T_FREE || t->state == T_ZOMBIE || !t->user || t->kill)
            continue;
        sb_f(o, "%s%s: %d%% cpu, %u KB%s", n++ ? "\n" : "", t->name, t->w_cpu, t->mem / 1024,
             t->paused ? ", paused" : "");
    }
    if (!n)
        sb_puts(o, "No programs are running.");
}

const tdef TD[] = {
    {"list_files", CAP_READ, "", "every file with its size"},
    {"read_file", CAP_READ, "<name>", "the contents of a file"},
    {"search_files", CAP_READ, "<text>", "files that mention some words"},
    {"write_file", CAP_WRITE, "<name><text>",
     "create a text file or replace its contents; the user is asked before existing text is replaced"},
    {"append_file", CAP_WRITE, "<name><text>", "add a line to the end of a file"},
    {"rename_file", CAP_WRITE, "<name><to>", "rename a file"},
    {"delete_file", CAP_DELETE, "<name>", "delete a file; the user is asked first"},
    {"list_programs", CAP_READ, "", "running programs with processor and memory use"},
    {"system_status", CAP_READ, "", "processor, memory, uptime, when files were last saved"},
    {"read_journal", CAP_READ, "", "recent actions by all agents"},
    {"open", CAP_RUN, "<name>",
     "run a program, open a file in the editor, or show files, activity or journal"},
    {"close", CAP_RUN, "<name>", "stop a program or close a window"},
    {"write_program", CAP_WRITE | CAP_RUN, "<name><text>",
     "save Quill source as name.ql and run it; reports any error with its line"},
    {"set_priority", CAP_SYSTEM, "<name><to>", "to is low, normal or high"},
    {"set_sky", CAP_SYSTEM, "<name>", "desktop theme: noon, dusk or night"},
    {"remind", CAP_SPAWN, "<seconds><text>", "tell the user something later, once"},
    {"create_agent", CAP_SPAWN, "<name><seconds><text>",
     "a standing agent that repeats a task; it can read, write and tell, but not delete, run or spawn"},
    {"dismiss_agent", CAP_SPAWN, "<name>", "remove a standing agent, or reminder for all reminders"},
    {"undo", CAP_WRITE, "", "reverse the user's most recent change"},
    {"redo", CAP_WRITE, "", "do again what was just undone"}};
const int NTD = NEL(TD);

void clean(char *n) {
    char b[64];
    const char *p = n;
    for (;;) {
        while (*p == ' ' || *p == '"' || *p == '\'')
            p++;
        if (!strncmp(p, "the ", 4) || !strncmp(p, "The ", 4))
            p += 4;
        else if (!strncmp(p, "my ", 3))
            p += 3;
        else
            break;
    }
    strlcpy_(b, p, 64);
    int l = strlen(b);
    while (l && strchr_(" .,!?\"':", b[l - 1]))
        b[--l] = 0;
    for (int i = 0; i < l; i++)
        if (b[i] == ' ')
            b[i] = '-';
    strlcpy_(n, b, 64);
}

file *app_file(const char *n) {
    char b[64];
    file *f = f_find(n);
    int l = strlen(n);
    if (f && l > 3 && !strcmp(n + l - 3, ".ql"))
        return f;
    snprintf_(b, 64, "%s.ql", n);
    return f_find(b);
}

static thread *launch(file *f) {
    char n[48];
    strlcpy_(n, f->name, 48);
    n[strlen(n) - 3] = 0;
    return spawn(n, f->data);
}

void stop_proc(thread *t) {
    t->kill = 1;
    t->paused = 0;
    wake(t);
}

agent *new_agent(const char *n, const char *role, int caps, int core) {
    for (int i = 0; i < NAGENT; i++)
        if (!ag[i].used) {
            agent *a = &ag[i];
            static u32 serial;
            memset(a, 0, sizeof *a);
            a->used = 1;
            a->serial = ++serial;
            a->core = core;
            strlcpy_(a->name, n, 16);
            strlcpy_(a->role, role, 40);
            a->caps = caps;
            ui_dirty();
            return a;
        }
    return 0;
}

// ---- settings: lines of name=value in settings.txt
int settings_get(const char *k, char *o, int cap) {
    file *f = f_find("settings.txt");
    int l = strlen(k);
    for (const char *p = f ? f->data : 0; p && *p;) {
        const char *e = strchr_(p, '\n');
        int n = e ? e - p : (int)strlen(p);
        if (n > l && !strncmp(p, k, l) && p[l] == '=') {
            strlcpy_(o, p + l + 1, min(cap, n - l));
            return 1;
        }
        p = e ? e + 1 : 0;
    }
    return 0;
}

void settings_set(const char *k, const char *v) {
    file *f = f_find("settings.txt");
    int l = strlen(k);
    sbuf b = {0};
    for (const char *p = f ? f->data : 0; p && *p;) {
        const char *e = strchr_(p, '\n');
        int n = e ? e - p : (int)strlen(p);
        if (n && !(n > l && !strncmp(p, k, l) && p[l] == '=')) {
            sb_add(&b, p, n);
            sb_puts(&b, "\n");
        }
        p = e ? e + 1 : 0;
    }
    sb_f(&b, "%s=%s\n", k, v);
    f_write("settings.txt", b.s, b.len, "system");
    kfree(b.s);
}

int sky_choose(const char *n) {
    if (!sky_set(n))
        return 0;
    settings_set("sky", sky_name);
    return 1;
}

// ---- reminders and standing agents are kept in agents.txt, so they survive a restart
#define AGENTS "agents.txt"
static agent gone[12]; // dismissed or undone, so that they can come back
static int gn;

void agents_store(void) {
    sbuf b = {0};
    for (int i = 0; i < NAGENT; i++) {
        agent *a = &ag[i];
        if (!a->used || a->core)
            continue;
        if (!b.s)
            sb_puts(&b, "Reminders and standing agents, read when Rookery starts.\n");
        char d[32], e[24] = "once";
        date_str(a->next, d, 32);
        if (!a->once)
            snprintf_(e, 24, "every %u s", a->period_s);
        for (char *p = a->task; *p; p++)
            if (*p == '\n')
                *p = ' ';
        sb_f(&b, "%s | %s | %s | %s\n", d, e, a->name, a->task);
    }
    if (b.s)
        f_write(AGENTS, b.s, b.len, "system"), kfree(b.s);
    else
        f_delete(AGENTS);
}

static agent *standing(const char *name, const char *task, u32 next, u32 every, int once, int tell) {
    agent *n =
        new_agent(name, tell ? once ? "tells you once" : "tells you again and again" : "standing agent",
                  tell ? CAP_TELL : CAP_READ | CAP_WRITE | CAP_TELL, 0);
    if (!n)
        return 0;
    n->tell = tell;
    n->once = once;
    n->period_s = every;
    n->next = next;
    strlcpy_(n->task, task, sizeof n->task);
    return n;
}

void agents_restore_all(void) {
    file *f = f_find(AGENTS);
    if (!f)
        return;
    char *t = kstrndup(f->data, f->len), *p = t;
    while (*p) {
        char *e = strchr_(p, '\n'), *a, *b, *c;
        if (e)
            *e = 0;
        if ((a = strstr_(p, " | ")) && (b = strstr_(a + 3, " | ")) && (c = strstr_(b + 3, " | "))) {
            *a = *b = *c = 0;
            u32 d = date_parse(p),
                ev = strncmp(a + 3, "every ", 6) ? 0 : clampi(atoi_(a + 9), 1, 86400 * 400);
            int tell = !strcmp(b + 3, "reminder");
            if (d && name_ok(b + 3) && (ev || tell) && (tell || !agent_named(b + 3))) {
                agent *n = standing(b + 3, c + 3, d, ev, !ev, tell);
                if (n)
                    n->fixed = 1; // the date in the file is right, however the clock is set
            }
        }
        p = e ? e + 1 : p + strlen(p);
    }
    kfree(t);
}

static void dismiss(agent *a) {
    gone[gn++ % NEL(gone)] = *a;
    a->used = 0;
    ui_dirty();
}

int agent_there(u32 serial, int dismissed) {
    for (int i = 0; i < (dismissed ? NEL(gone) : NAGENT); i++) {
        agent *a = dismissed ? &gone[i] : &ag[i];
        if (a->used && a->serial == serial)
            return 1;
    }
    return 0;
}

int agent_restore(u32 serial, int back) {
    if (!back) {
        for (int i = 0; i < NAGENT; i++)
            if (ag[i].used && ag[i].serial == serial) {
                dismiss(&ag[i]);
                agents_store();
                return 1;
            }
        return 0;
    }
    for (int i = 0; i < NEL(gone); i++)
        if (gone[i].used && gone[i].serial == serial)
            for (int k = 0; k < NAGENT; k++)
                if (!ag[k].used) {
                    ag[k] = gone[i];
                    gone[i].used = 0;
                    ag[k].state = A_IDLE;
                    agents_store();
                    ui_dirty();
                    return 1;
                }
    return 0;
}

// The host set the clock. A reminder "in 10 minutes" keeps its distance; one "at 17:00" keeps its time.
void clock_moved(i32 by) {
    int n = 0;
    for (int i = 0; i < NAGENT; i++)
        if (ag[i].used && !ag[i].core && !ag[i].fixed) {
            ag[i].next += by;
            n++;
        }
    if (n && (by > 5 || by < -5))
        agents_store();
}

// ---- what programs may do with files
static struct {
    char prog[32], file[48];
    int write, ok;
    u32 pid;
} grant[64];

static int gr;

static int system_file(const char *n) {
    return !strcasecmp_(n, "settings.txt") || !strcasecmp_(n, AGENTS);
}

// Called when a file changes. A program that is no longer the same has to ask again.
void prog_changed(const char *fn) {
    int l = strlen(fn);
    if (l < 4 || strcasecmp_(fn + l - 3, ".ql"))
        return;
    for (int i = 0; i < NEL(grant); i++)
        if ((int)strlen(grant[i].prog) == l - 3 && !strncmp(grant[i].prog, fn, l - 3))
            grant[i].prog[0] = 0;
}

// A program may use files that start with its own name, such as snake-best.txt. For any other it needs a yes.
int prog_may(thread *t, const char *fn, int wr) {
    int l = strlen(t->name), fl = strlen(fn), ql = fl > 3 && !strcasecmp_(fn + fl - 3, ".ql");
    if (!ql && !strncmp(fn, t->name, l) && fn[l] && strchr_("-_.", fn[l]))
        return 1;
    if (wr && (system_file(fn) || !strcasecmp_(fn, "memory.txt") || (ql && !prog_name_ok(fn)))) {
        jent *j = j_add(t->name, "write", fn);
        j->status = J_DENIED;
        strlcpy_(j->note, "programs can't change this file", 64);
        klog("prog|%s|refused|%s", t->name, fn);
        return 0;
    }
    for (int i = 0; i < NEL(grant); i++)
        if (!strcmp(grant[i].prog, t->name) && grant[i].write == wr) {
            if (!grant[i].ok && grant[i].pid == (u32)t->id)
                return 0; // it was told no: it doesn't get to go on asking
            if (grant[i].ok && !strcasecmp_(grant[i].file, fn))
                return 1;
        }
    u32 pid = t->id;
    int y =
        ql && wr
            ? ask_user(
                  "warden", "Allow it", "Don't allow",
                  "The program %s wants to write another program, %s. Whatever it puts there can run later.",
                  t->name, fn)
        : wr ? ask_user("warden", "Allow it", "Don't allow",
                        "The program %s wants to %s %s, which isn't one of its own files.%s", t->name,
                        f_find(fn) ? "change" : "create", fn,
                        f_find(fn) ? " You could undo it afterwards." : "")
             : ask_user("warden", "Allow it", "Don't allow",
                        "The program %s wants to read %s, which isn't one of its own files.", t->name, fn);
    int i = gr++ % NEL(grant);
    strlcpy_(grant[i].prog, t->name, 32);
    strlcpy_(grant[i].file, fn, 48);
    grant[i].write = wr;
    grant[i].ok = y;
    grant[i].pid = pid;
    jent *j = j_add("warden", y ? "allow" : "refuse", t->name);
    snprintf_(j->note, 64, "%s %s", wr ? "write" : "read", fn);
    return y;
}

// ---- files the larger model wrote while working on the present request: it may rewrite those without asking
static char wrote[16][48];
static int wn;
static char goal_[400];

void wrote_reset(const char *goal) {
    wn = 0;
    strlcpy_(goal_, goal, sizeof goal_);
}

static void wrote_add(const char *n) {
    strlcpy_(wrote[wn++ % 16], n, 48);
}

static int wrote_it(const char *n) {
    for (int i = 0; i < min(wn, 16); i++)
        if (!strcasecmp_(wrote[i], n))
            return 1;
    return 0;
}

static int has_ext(const char *n) {
    const char *d = 0;
    for (const char *p = n; *p; p++)
        if (*p == '.')
            d = p;
    if (!d || d == n)
        return 0;
    int l = 0, let = 0;
    for (d++; *d; d++, l++)
        let |= lower(*d) >= 'a';
    return let && l >= 1 && l <= 4;
}

// The file a note called n goes to. Never a program, unless its full name was given.
static void note_name(const char *n, char *o) {
    char b[64];
    strlcpy_(o, n, 64);
    if (has_ext(n))
        return;
    snprintf_(b, 64, "%s.md", n);
    snprintf_(o, 64, "%s.txt", n);
    if (!f_find(o) && f_find(b))
        strlcpy_(o, b, 64);
}

static const char *full(void) {
    return "There isn't room for that. Files can use about 2 MB in total, so delete something first.";
}

static int mark_j(int jid, const char *who, const char *tn, const char *name, int st, const char *note) {
    jent *j = j_get(jid);
    if (!j) { // the journal has moved on since the question was asked
        j = j_add(who, tn, name);
        jid = jn - 1;
    }
    j->status = st;
    strlcpy_(j->note, note, 64);
    return jid;
}

static int append(uctx *u, const char *nm, const char *tx, sbuf *o) {
    file *f = f_find(nm);
    sbuf b = {0};
    int l = strlen(tx), n = (f ? f->len : 0) + l + 3;
    if ((u32)n > FS_MAX || !(b.s = kmalloc_try(n))) {
        sb_puts(o, full());
        return 0;
    }
    b.cap = n;
    b.s[0] = 0;
    if (f) {
        sb_add(&b, f->data, f->len);
        if (f->len && f->data[f->len - 1] != '\n')
            sb_add(&b, "\n", 1);
    }
    sb_add(&b, tx, l);
    sb_add(&b, "\n", 1);
    int ok = uf_write(u, nm, b.s, b.len);
    kfree(b.s);
    if (ok)
        sb_f(o, "Added to %s.", nm);
    else
        sb_puts(o, full());
    return ok;
}

static const char *no_words(int ans) {
    return ans == ANS_LATE ? "you didn't answer" : ans == ANS_CANCEL ? "you cancelled it" : "you said no";
}

static int do_delete(int ans, ask *q, sbuf *o) {
    if (ans != ANS_YES) {
        mark_j(q->jid, q->who, "delete_file", q->name, J_DENIED, no_words(ans));
        sb_f(o, "Kept %s: %s.", q->name, no_words(ans));
        return 0;
    }
    int jid = mark_j(q->jid, q->who, "delete_file", q->name, J_OK, "you agreed");
    win *w = win_find(W_EDIT, q->name);
    if (w) {
        w->dirty = 0;
        win_close(w);
    }
    uctx u = {q->who, "delete_file", 1, 0, jid};
    if (!uf_write(&u, q->name, 0, 0)) {
        j_get(jid)->status = J_FAILED;
        sb_f(o, "%s is already gone.", q->name);
        return 0;
    }
    sb_f(o, "Deleted %s.", q->name);
    return 1;
}

static int do_replace(int ans, ask *q, sbuf *o) {
    if (ans == ANS_CANCEL) {
        mark_j(q->jid, q->who, "write_file", q->name, J_DENIED, no_words(ans));
        sb_f(o, "I left %s as it was and didn't save the new text.", q->name);
        return 0;
    }
    int jid =
            mark_j(q->jid, q->who, "write_file", q->name, J_OK, ans == ANS_YES ? "replaced" : "added to it"),
        ok;
    uctx u = {q->who, "write_file", 1, 0, jid};
    if (ans == ANS_YES) {
        ok = uf_write(&u, q->name, q->text, strlen(q->text));
        if (ok)
            sb_f(o, "Replaced %s, %d bytes.", q->name, (int)strlen(q->text));
        else
            sb_puts(o, full());
    } else
        ok = append(&u, q->name, q->text, o);
    if (!ok)
        j_get(jid)->status = J_FAILED;
    return ok;
}

static int do_undo_older(int ans, ask *q, sbuf *o) {
    char b[200];
    if (ans != ANS_YES) {
        sb_puts(o, "I left everything as it is.");
        return 0;
    }
    int ok = undo_last(b, 200, 1);
    mark_j(q->jid, q->who, "undo", "", ok ? J_OK : J_FAILED, "");
    sb_puts(o, b);
    return ok;
}

// Saves a program and starts it. Returns 1 if it is running.
static int program(const char *who, const char *nm, const char *tx, int jid, sbuf *o) {
    thread *t = find_proc(nm);
    if (t) {
        stop_proc(t);
        sleep_ms(60);
    }
    win *w = win_find(W_EDIT, nm);
    if (w) {
        w->dirty = 0;
        win_close(w);
    }
    uctx u = {who, "write_program", 1, 0, jid};
    if (!uf_write(&u, nm, tx, strlen(tx))) {
        sb_puts(o, full());
        return 0;
    }
    wrote_add(nm);
    t = launch(f_find(nm));
    if (!t) {
        sb_f(o, "Saved %s, but there is not enough memory to run it.", nm);
        return 0;
    }
    u32 id = t->id;
    crash.id = 0;
    cur_supervised = id;
    for (int k = 0; k < 30 && crash.id != id; k++)
        sleep_ms(50);
    cur_supervised = 0;
    if (crash.id == id) {
        sb_f(o, "Saved %s, but it stopped at line %d: %s", nm, crash.line, crash.err);
        return 0;
    }
    sb_f(o, "Saved %s and it is running.", nm);
    return 1;
}

static int do_program(int ans, ask *q, sbuf *o) {
    if (ans != ANS_YES) {
        mark_j(q->jid, q->who, "write_program", q->name, J_DENIED, no_words(ans));
        sb_f(o, "Kept %s as it was: %s.", q->name, no_words(ans));
        return 0;
    }
    int jid = mark_j(q->jid, q->who, "write_program", q->name, J_OK, "you agreed");
    return program(q->who, q->name, q->text, jid, o);
}

int supervised(u32 id) {
    return id == cur_supervised;
}

static int asked(ask *q, jent *j, int jid, const char *nm, const char *tx, sbuf *o) {
    if (!q) {
        j->status = J_FAILED;
        sb_puts(o, "Too many questions are already waiting for an answer.");
        return 0;
    }
    j->status = J_ASKED;
    strlcpy_(j->note, "waiting for your answer", 64);
    q->jid = jid;
    strlcpy_(q->name, nm, 64);
    if (tx && !(q->text = kmalloc_try(strlen(tx) + 1))) {
        card_answer(q->card, ANS_CANCEL);
        return 2;
    }
    if (tx)
        memcpy(q->text, tx, strlen(tx) + 1);
    return q->a && q->a->waits ? ask_result(q, o) : 2;
}

#define FAIL(...)                                                                                            \
    do {                                                                                                     \
        sb_f(o, __VA_ARGS__);                                                                                \
        j->status = J_FAILED;                                                                                \
        strlcpy_(j->note, o->s ? o->s : "", 64);                                                             \
        return 0;                                                                                            \
    } while (0)

int tool(agent *a, const char *tn, args *g, sbuf *o) {
    const tdef *d = 0;
    for (int i = 0; i < NTD; i++)
        if (!strcmp(TD[i].name, tn))
            d = &TD[i];
    if (!d) {
        sb_f(o, "There is no tool called %s.", tn);
        return 0;
    }
    clean(g->name);
    clean(g->to);
    const char *tx = g->text ? g->text : "";
    jent *j = j_add(a->name, tn, g->name[0] ? g->name : tx);
    int jid = jn - 1;
    klog("act|%s|%s|%s", a->name, tn, j->arg);
    if ((a->caps & d->cap) != d->cap) {
        j->status = J_DENIED;
        strlcpy_(j->note, "not permitted for this agent", 64);
        sb_f(o, "Refused: %s is not permitted to use %s.", a->name, tn);
        return 0;
    }
    static u32 minute;
    static int n_un;
    if (!a->attended) {
        if (now_epoch() / 60 != minute) {
            minute = now_epoch() / 60;
            n_un = 0;
        }
        if (++n_un > 60) {
            j->status = J_DENIED;
            strlcpy_(j->note, "too many unattended actions", 64);
            sb_puts(o, "Refused: too many unattended actions this minute.");
            return 0;
        }
    }
    a->acts++;
    uctx u = {a->name, tn, a->attended, 0, jid};
    file *f;
    char nm[64];
#define T(s) if (!strcmp(tn, s))
    // These hold what the system itself acts on
    if ((d->cap & (CAP_WRITE | CAP_DELETE)) && a != rook) {
        static const char *own[] = {"memory.txt", "memory", "settings.txt", "settings", AGENTS, "agents"};
        for (int i = 0; i < NEL(own); i++)
            if (!strcasecmp_(g->name, own[i]) || !strcasecmp_(g->to, own[i])) {
                j->status = J_DENIED;
                strlcpy_(j->note, "only you and rook can change this", 64);
                sb_f(o, "Refused: only the user and rook can change %s.", own[i]);
                return 0;
            }
    }
    T("list_files") {
        for (int i = 0; i < MAXF; i++)
            if (files[i].used)
                sb_f(o, "%s%s (%d bytes)", o->len ? "\n" : "", files[i].name, files[i].len);
        return 1;
    }
    T("read_file") {
        f = f_resolve(g->name);
        if (!f)
            FAIL("There is no file called %s.", g->name);
        sb_add(o, f->data, min(f->len, 24000));
        return 1;
    }
    T("search_files") {
        int ix[8], sc[8], n = f_search(tx[0] ? tx : g->name, ix, sc, 8);
        if (!n)
            FAIL("Nothing mentions \"%s\".", tx[0] ? tx : g->name);
        const char *q = tx[0] ? tx : g->name;
        for (int i = 0; i < n; i++) {
            f = &files[ix[i]];
            const char *h = strcasestr_(f->data, q);
            if (!h) {
                char w[32];
                const char *p = q;
                while (*p && !h) {
                    int l = 0;
                    while (*p == ' ')
                        p++;
                    while (*p && *p != ' ') {
                        if (l < 31)
                            w[l++] = *p;
                        p++;
                    }
                    w[l] = 0;
                    if (l > 3)
                        h = strcasestr_(f->data, w);
                }
            }
            if (!h)
                h = f->data;
            const char *s = h;
            while (s > f->data && s[-1] != '\n' && h - s < 40)
                s--;
            int l = 0;
            while (s[l] && s[l] != '\n' && l < 90)
                l++;
            sb_f(o, "%s%s: %.*s", i ? "\n" : "", f->name, l, s);
        }
        return 1;
    }
    T("write_file") {
        note_name(g->name, nm);
        if ((f = f_find(nm)))
            strlcpy_(nm, f->name, 64);
        if (!name_ok(nm))
            FAIL("\"%s\" can't be used as a file name.", g->name);
        int l = strlen(nm);
        if (l > 3 && !strcasecmp_(nm + l - 3, ".ql") && !prog_name_ok(nm))
            FAIL("A program can't be called %s.", nm);
        strlcpy_(g->name, nm, 64);
        if (f && f->len && strcmp(f->data, tx) && !(a->waits && wrote_it(nm))) {
            if (!a->attended) {
                if (strcasecmp_(f->by, a->name))
                    FAIL("%s already has something in it that %s didn't write, so I left it alone.", nm,
                         a->name);
            } else {
                int lines = 0;
                for (int i = 0; i < f->len; i++)
                    lines += f->data[i] == '\n' || i == f->len - 1;
                return asked(
                    ask_later(
                        a->name, "Replace it", "Add to it", do_replace,
                        "%s already has %d line%s in it. Replace what is there with the new text, or add the "
                        "new text to the end?",
                        nm, lines, lines == 1 ? "" : "s"),
                    j, jid, nm, tx, o);
            }
        }
        if (!uf_write(&u, nm, tx, strlen(tx)))
            FAIL("%s", full());
        wrote_add(nm);
        sb_f(o, "Saved %s, %d bytes.", nm, (int)strlen(tx));
        return 1;
    }
    T("append_file") {
        note_name(g->name, nm);
        if (!f_find(nm) && (f = f_resolve(g->name)) &&
            strcasecmp_(f->name + max(0, (int)strlen(f->name) - 3), ".ql"))
            strlcpy_(nm, f->name, 64);
        if ((f = f_find(nm)))
            strlcpy_(nm, f->name, 64);
        if (!name_ok(nm))
            FAIL("\"%s\" can't be used as a file name.", g->name);
        strlcpy_(g->name, nm, 64);
        if (!append(&u, nm, tx, o)) {
            j->status = J_FAILED;
            return 0;
        }
        return 1;
    }
    T("rename_file") {
        f = f_resolve(g->name);
        if (!f)
            FAIL("There is no file called %s.", g->name);
        strlcpy_(nm, g->to, 64);
        if (!nm[0])
            FAIL("What should %s be called? Say \"rename %s to\" and the new name.", f->name, f->name);
        char *x = 0;
        for (char *p = f->name; *p; p++)
            if (*p == '.')
                x = p;
        if (!has_ext(nm) && x)
            strlcat_(nm, x, 64);
        char od[48];
        strlcpy_(od, f->name, 48);
        if (f_find(nm) && f_find(nm) != f)
            FAIL("There is already a file called %s.", nm);
        if (!uf_rename(&u, od, nm))
            FAIL("%s can't be renamed to %s.", od, nm);
        sb_f(o, "Renamed %s to %s.", od, nm);
        return 1;
    }
    T("delete_file") {
        f = f_resolve(g->name);
        if (!f)
            FAIL("There is no file called %s.", g->name);
        strlcpy_(nm, f->name, 64);
        if (!a->attended) {
            j->status = J_DENIED;
            strlcpy_(j->note, "nobody there to approve it", 64);
            sb_f(o, "Kept %s: %s.", nm, j->note);
            return 0;
        }
        char pv[72];
        int l = 0;
        while (l < 60 && f->data[l] && f->data[l] != '\n') {
            pv[l] = f->data[l];
            l++;
        }
        pv[l] = 0;
        return asked(ask_later(a->name, "Delete it", "Keep it", do_delete,
                               f->len
                                   ? "Delete %s? It is %d bytes and begins \"%s\". You can still undo this."
                                   : "Delete %s? It is empty.",
                               nm, f->len, pv),
                     j, jid, nm, 0, o);
    }
    T("list_programs") {
        procs(o);
        return 1;
    }
    T("system_status") {
        char b[400];
        status_line(b, 400);
        sb_puts(o, b);
        return 1;
    }
    T("read_journal") {
        static const char *st[] = {"done", "refused", "failed", "undone", "waiting for you"};
        for (int k = 1; k < 25; k++) {
            jent *q = j_at(k);
            if (!q)
                break;
            sb_f(o, "%s%s %s %s (%s)", k > 1 ? "\n" : "", q->who, q->tool, q->arg, st[q->status]);
        }
        if (!o->len)
            sb_puts(o, "Nothing yet.");
        return 1;
    }
    T("open") {
        for (int i = 0; i < 3; i++)
            if (!strcasecmp_(g->name, WINS[i])) {
                static const char *tt[] = {"Files", "Activity", "Journal"};
                win *w = win_find(W_FILES + (i ? i + 1 : 0), 0);
                if (w)
                    win_raise(w);
                else
                    w = win_open(i == 0 ? W_FILES : i == 1 ? W_ACT : W_JOUR, tt[i], 440, 430, 0);
                if (!w)
                    FAIL("There are too many windows open. Close one first.");
                sb_f(o, "Showing %s.", WINS[i]);
                return 1;
            }
        f = app_file(g->name);
        if (f) {
            strlcpy_(nm, f->name, 64);
            thread *t = find_proc(nm);
            if (t) {
                if (t->win)
                    win_raise(t->win);
                sb_f(o, "%s is already open.", t->name);
                return 1;
            }
            t = launch(f);
            if (!t)
                FAIL("There is not enough memory to run %s.", nm);
            u32 id = t->id;
            cur_supervised = id;
            crash.id = 0;
            for (int k = 0; k < 14 && crash.id != id; k++) {
                sleep_ms(50);
                if (k > 6 && (t->id != (int)id || t->win))
                    break;
            }
            cur_supervised = 0;
            if (crash.id == id)
                FAIL("%s stopped: line %d: %s", nm, crash.line, crash.err);
            nm[strlen(nm) - 3] = 0;
            sb_f(o, "Opened %s.", nm);
            return 1;
        }
        f = f_resolve(g->name);
        if (f) {
            strlcpy_(nm, f->name, 64);
            if (!open_editor(nm, 0))
                FAIL("There are too many windows open. Close one first.");
            sb_f(o, "Opened %s.", nm);
            return 1;
        }
        FAIL("There is no program or file called %s.", g->name);
    }
    T("close") {
        thread *t = find_proc(g->name);
        if (t) {
            strlcpy_(nm, t->name, 64);
            stop_proc(t);
            if (a->attended) {
                char w[80];
                snprintf_(w, 80, "closing %s", nm);
                u_cannot(w);
            }
            sb_f(o, "Closed %s.", nm);
            return 1;
        }
        for (int i = 0; i < 3; i++)
            if (!strcasecmp_(g->name, WINS[i])) {
                win *w = win_find(W_FILES + (i ? i + 1 : 0), 0);
                if (w) {
                    win_close(w);
                    sb_f(o, "Closed %s.", WINS[i]);
                    return 1;
                }
            }
        f = f_resolve(g->name);
        if (f) {
            win *w = win_find(W_EDIT, f->name);
            if (w) {
                strlcpy_(nm, f->name, 64);
                if (!win_close(w))
                    FAIL("%s is still open, because its changes could not be saved.", nm);
                sb_f(o, "Closed %s.", nm);
                return 1;
            }
        }
        FAIL("%s is not open.", g->name[0] ? g->name : "That");
    }
    T("write_program") {
        strlcpy_(nm, g->name, 60);
        int l = strlen(nm);
        if (l < 4 || strcmp(nm + l - 3, ".ql"))
            strlcat_(nm, ".ql", 64);
        if (!name_ok(nm) || !prog_name_ok(nm))
            FAIL("\"%s\" can't be used as a program name. Use up to 31 characters, and not the name of an "
                 "agent or a command.",
                 g->name);
        char base[64];
        strlcpy_(base, nm, 64);
        base[strlen(base) - 3] = 0;
        // replacing a program needs a yes, unless the user's own request was about it
        if ((f = f_find(nm)) && f->len && !wrote_it(nm) && !strcasestr_(goal_, base))
            return asked(ask_later(a->name, "Replace it", "Keep it", do_program,
                                   "%s wants to replace the program %s with a new version.", a->name, nm),
                         j, jid, nm, tx, o);
        int ok = program(a->name, nm, tx, jid, o);
        if (!ok && (j = j_get(jid)))
            strlcpy_(j->note, o->s, 64);
        return ok;
    }
    T("set_priority") {
        thread *t = find_proc(g->name);
        if (!t)
            FAIL("%s is not running.", g->name);
        int hi = !strcmp(g->to, "high"), lo = !strcmp(g->to, "low");
        t->weight = hi ? 300 : lo ? 20 : 100;
        t->w_told = 0;
        sb_f(o, "%s now gets %s processor time.", t->name, hi ? "more" : lo ? "less" : "a normal share of");
        if (a->attended) {
            char w[80];
            snprintf_(w, 80, "the change to how fast %s runs", t->name);
            u_cannot(w);
        }
        return 1;
    }
    T("set_sky") {
        char was[12];
        strlcpy_(was, sky_name, 12);
        if (!sky_choose(g->name))
            FAIL("The skies I know are noon, dusk and night.");
        u_sky(&u, was, sky_name);
        sb_f(o, "The sky is set to %s.", sky_name);
        return 1;
    }
    T("remind") {
        u32 at = g->at ? g->at : now_epoch() + clampi(g->secs, 1, 86400 * 3660);
        agent *n = standing("reminder", tx, at, g->every, !g->every, 1);
        if (!n)
            FAIL("Every perch is taken. Dismiss an agent first.");
        n->fixed = g->fixed;
        if (a->attended)
            u_agent(&u, n, 0);
        agents_store();
        sb_puts(o, "Reminder set.");
        return 1;
    }
    T("create_agent") {
        static const char *bn[] = {"wren",  "finch", "robin", "tern",   "swift", "jay",   "lark",
                                   "heron", "dove",  "crane", "martin", "teal",  "plover"};
        strlcpy_(nm, g->name, 16);
        if (!nm[0] || agent_named(nm) || !name_ok(nm))
            for (int i = 0; i < NEL(bn); i++)
                if (!agent_named(bn[i])) {
                    strlcpy_(nm, bn[i], 16);
                    break;
                }
        if (agent_named(nm) || !prog_name_ok(nm))
            FAIL("An agent can't be called %s. That name is taken.", nm);
        u32 every = clampi(g->secs, 5, 86400 * 400);
        agent *n = standing(nm, tx, g->at ? g->at : now_epoch() + 1, every, 0, 0);
        if (!n)
            FAIL("Every perch is taken. Dismiss an agent first.");
        n->fixed = g->fixed;
        if (a->attended)
            u_agent(&u, n, 0);
        agents_store();
        char sp[64];
        span_str(every, sp, 64);
        sb_f(o, "%s is on the wire and will do this every %s: %s", nm, sp, n->task);
        strlcpy_(g->name, nm, 64);
        return 1;
    }
    T("dismiss_agent") {
        int n = 0;
        if (!strcasecmp_(g->name, "reminders"))
            strlcpy_(g->name, "reminder", 64);
        for (int i = 0; i < NAGENT; i++)
            if (ag[i].used && !ag[i].core &&
                (!g->name[0] || !strcasecmp_(g->name, "all") || !strcasecmp_(ag[i].name, g->name))) {
                sb_f(o, "%s%s has left.", n++ ? " " : "", ag[i].name);
                if (a->attended)
                    u_agent(&u, &ag[i], 1);
                dismiss(&ag[i]);
            }
        if (n) {
            agents_store();
            return 1;
        }
        agent *c = agent_named(g->name);
        if (c)
            FAIL("%s is part of the system and stays.", c->name);
        FAIL("There is no standing agent called %s.", g->name);
    }
    T("undo") {
        char b[260];
        int ok = undo_last(b, 260, 0);
        if (ok == 2)
            return asked(ask_later(a->name, "Undo that", "Leave it", do_undo_older, "%s", b), j, jid, "", 0,
                         o);
        sb_puts(o, b);
        if (!ok)
            j->status = J_FAILED;
        return ok;
    }
    T("redo") {
        char b[200];
        int ok = redo_last(b, 200);
        sb_puts(o, b);
        if (!ok)
            j->status = J_FAILED;
        return ok;
    }
    FAIL("%s is not implemented.", tn);
}
