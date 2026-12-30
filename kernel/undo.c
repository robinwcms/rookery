// Undo and redo. Each record holds the other version of something; undoing swaps it with the current one, so
// the same record can swap back. Records are separate from the journal: asking questions never uses them up.
#include "k.h"
#define NU 96
#define UCAP (4 << 20) // most bytes of old versions to keep
urec ur[NU];
static int uid = 1, uorder;
static u32 held;
static char cant[80];
static int cant_id;

static u32 stamp(file *f) {
    return f ? adler(f->data, f->len) ^ f->len * 31u ^ 1u : 0;
}

static void drop(urec *r) {
    if (r->data) {
        held -= r->len;
        kfree(r->data);
    }
    memset(r, 0, sizeof *r);
}

// oldest first, and other agents' before the user's
static urec *victim(void) {
    urec *v = 0;
    for (int i = 0; i < NU; i++)
        if (ur[i].id && (!v || ur[i].user < v->user || (ur[i].user == v->user && ur[i].id < v->id)))
            v = &ur[i];
    return v;
}

static urec *fresh(const uctx *c, int kind, const char *name) {
    urec *r = 0;
    for (int i = 0; i < NU && !r; i++)
        if (!ur[i].id)
            r = &ur[i];
    if (!r) {
        r = victim();
        drop(r);
    }
    r->id = uid++;
    r->kind = kind;
    r->user = c->user;
    r->pid = c->pid;
    r->jid = c->jid;
    r->when = now_epoch();
    strlcpy_(r->who, c->who, 16);
    strlcpy_(r->tool, c->tool, 20);
    strlcpy_(r->name, name, 48);
    if (c->user) { // something new was done, so what was undone before can't be redone
        for (int i = 0; i < NU; i++)
            if (ur[i].id && ur[i].undone)
                drop(&ur[i]);
        cant[0] = 0;
    }
    return r;
}

static int same_file(const urec *r, const char *n) {
    return r->kind <= U_RENAME && (!strcasecmp_(r->name, n) || !strcasecmp_(r->old, n));
}

static urec *newest_on(const char *n) {
    urec *b = 0;
    for (int i = 0; i < NU; i++)
        if (ur[i].id && !ur[i].undone && same_file(&ur[i], n) && (!b || ur[i].id > b->id))
            b = &ur[i];
    return b;
}

static int hold(urec *r, const char *d, int len) {
    while (held + len > UCAP) {
        urec *v = victim();
        if (!v || v == r)
            return 0;
        drop(v);
    }
    r->data = kmalloc_try(len + 1);
    if (!r->data)
        return 0;
    memcpy(r->data, d, len);
    r->data[len] = 0;
    r->len = len;
    held += len;
    return 1;
}

// Write or delete (data == 0) a file and remember how to reverse it. 0 if it could not be done.
int uf_write(const uctx *c, const char *name, const char *data, int len) {
    file *f = f_find(name);
    if (data ? f && f->len == len && !memcmp(f->data, data, len) : !f)
        return data != 0;
    // a program that keeps saving the same file gets one record per run: how the file was before it started
    urec *p = c->pid ? newest_on(name) : 0;
    if (p && p->pid == c->pid && p->kind == U_FILE) {
        int ok = data ? f_write(name, data, len, c->who) : f_delete(name);
        if (ok)
            p->post = stamp(f_find(name));
        return ok;
    }
    char nm[48], *old = 0, by[16] = "";
    int ol = 0, had = f != 0;
    strlcpy_(nm, f ? f->name : name, 48);
    if (f) {
        ol = f->len;
        strlcpy_(by, f->by, 16);
        if ((old = kmalloc_try(ol + 1)))
            memcpy(old, f->data, ol);
    }
    int ok = data ? f_write(nm, data, len, c->who) : f_delete(nm);
    if (ok && (old || !had)) {
        urec *r = fresh(c, U_FILE, nm);
        if (had && !hold(r, old, ol))
            drop(r);
        else {
            r->exists = had;
            strlcpy_(r->by, by, 16);
            r->post = stamp(f_find(nm));
        }
    }
    if (old)
        kfree(old);
    return ok;
}

int uf_rename(const uctx *c, const char *a, const char *b) {
    char od[48];
    strlcpy_(od, a, 48);
    if (!f_rename(od, b))
        return 0;
    urec *r = fresh(c, U_RENAME, b);
    strlcpy_(r->old, od, 48);
    return 1;
}

void u_sky(const uctx *c, const char *was, const char *is) {
    if (strcmp(was, is))
        strlcpy_(fresh(c, U_SKY, is)->old, was, 48);
}

void u_agent(const uctx *c, agent *a, int gone) {
    urec *r = fresh(c, U_AGENT, a->name);
    r->pid = a->serial;
    r->exists = gone;
}

// Has this running program already changed this file?
int uf_touched(const char *name, u32 pid) {
    urec *r = newest_on(name);
    return r && r->pid == pid && r->kind == U_FILE;
}

// The user's last command changed something that can't be put back
void u_cannot(const char *what) {
    strlcpy_(cant, what, sizeof cant);
    cant_id = uid;
}

static void describe(const urec *r, char *b, int cap) {
    if (r->kind == U_RENAME)
        snprintf_(b, cap, "renaming %s to %s", r->old, r->name);
    else if (r->kind == U_SKY)
        snprintf_(b, cap, "switching the sky to %s", r->name);
    else if (r->kind == U_AGENT)
        snprintf_(b, cap, "%s %s%s", r->exists ? "removing" : "adding",
                  !strcmp(r->name, "reminder") ? "a " : "the agent ", r->name);
    else
        snprintf_(b, cap, "%s %s",
                  !r->exists        ? "creating"
                  : f_find(r->name) ? "changing"
                                    : "deleting",
                  r->name);
}

static int swap(urec *r, char *m, int cap, int redo) {
    const char *poss = !strcmp(r->who, "you") ? "your" : r->who;
    if (r->kind == U_RENAME) {
        if (!f_rename(r->name, r->old)) {
            snprintf_(m, cap, "I couldn't rename %s back to %s.", r->name, r->old);
            return 0;
        }
        char t[48];
        strlcpy_(t, r->name, 48);
        strlcpy_(r->name, r->old, 48);
        strlcpy_(r->old, t, 48);
        snprintf_(m, cap, "Renamed %s back to %s.", r->old, r->name);
        return 1;
    }
    if (r->kind == U_SKY) {
        char t[48];
        strlcpy_(t, r->name, 48);
        sky_choose(r->old);
        strlcpy_(r->name, r->old, 48);
        strlcpy_(r->old, t, 48);
        snprintf_(m, cap, "The sky is %s again.", r->name);
        return 1;
    }
    if (r->kind == U_AGENT) {
        int back = redo ? !r->exists : r->exists, ok = agent_restore(r->pid, back);
        snprintf_(m, cap,
                  !ok    ? "I can't: the %s isn't there any more."
                  : back ? "The %s is back."
                         : "Removed the %s.",
                  r->name);
        return ok;
    }
    file *f = f_find(r->name);
    if (stamp(f) != r->post) {
        snprintf_(m, cap, "%s has changed since then, so I left it alone.", r->name);
        return 0;
    }
    char *cur_ = 0, by[16] = "";
    int cl = 0, had = f != 0, was = r->exists;
    if (f) {
        cl = f->len;
        strlcpy_(by, f->by, 16);
        if (!(cur_ = kmalloc_try(cl + 1))) {
            strlcpy_(m, "There isn't enough free memory to do that.", cap);
            return 0;
        }
        memcpy(cur_, f->data, cl);
        cur_[cl] = 0;
    }
    int ok = was ? f_write(r->name, r->data, r->len, r->by) : f_delete(r->name);
    if (!ok) {
        if (cur_)
            kfree(cur_);
        snprintf_(m, cap, "There isn't room to put %s back. Delete something else first.", r->name);
        return 0;
    }
    if (r->data) {
        held -= r->len;
        kfree(r->data);
    }
    r->data = cur_;
    r->len = cl;
    held += cl;
    r->exists = had;
    strlcpy_(r->by, by, 16);
    r->post = stamp(f_find(r->name));
    if (redo)
        snprintf_(m, cap, was ? "Changed %s again." : "Deleted %s again.", r->name);
    else if (!was)
        snprintf_(m, cap, "Removed %s, which %s had just created.", r->name, r->who);
    else if (!had)
        snprintf_(m, cap, "Put %s back.", r->name);
    else
        snprintf_(m, cap, "Put %s back the way it was before %s%s %s.", r->name, poss,
                  *poss == 'y' ? "" : "'s",
                  !strcmp(r->tool, "edit")      ? "edit"
                  : !strcmp(r->tool, "program") ? "changes"
                                                : r->tool);
    return 1;
}

// The user's own last change comes first. If something newer touched the same file, that is reversed before
// it.
static urec *next_undo(void) {
    urec *u = 0;
    for (int i = 0; i < NU; i++)
        if (ur[i].id && !ur[i].undone &&
            (!u || ur[i].user > u->user || (ur[i].user == u->user && ur[i].id > u->id)))
            u = &ur[i];
    if (u && u->kind <= U_RENAME) {
        urec *n = newest_on(u->name);
        if (n && n->id > u->id)
            u = n;
    }
    return u;
}

// 1 done, 0 nothing or failed, 2 the last command can't be undone: m is a question about the one before it
int undo_last(char *m, int cap, int sure) {
    urec *u;
    // a reminder that has gone off can't be taken back, and mustn't stand in the way of what came before it
    while ((u = next_undo()) && u->kind == U_AGENT && !agent_there(u->pid, u->exists))
        drop(u);
    char d[128];
    if (cant[0] && !sure && (!u || cant_id > u->id)) {
        if (!u) {
            snprintf_(m, cap, "I can't undo %s, and there is nothing else to undo.", cant);
            cant[0] = 0;
            return 0;
        }
        describe(u, d, sizeof d);
        snprintf_(m, cap, "I can't undo %s. The last thing I can undo is %s. Undo that?", cant, d);
        return 2;
    }
    cant[0] = 0;
    if (!u) {
        strlcpy_(m, "There is nothing left to undo.", cap);
        return 0;
    }
    int ok = swap(u, m, cap, 0);
    if (ok) {
        u->undone = ++uorder;
        jent *j = j_get(u->jid);
        if (j)
            j->status = J_UNDONE;
    }
    return ok;
}

int redo_last(char *m, int cap) {
    urec *u = 0;
    for (int i = 0; i < NU; i++)
        if (ur[i].id && ur[i].undone && (!u || ur[i].undone > u->undone))
            u = &ur[i];
    if (!u) {
        strlcpy_(m, "There is nothing to redo.", cap);
        return 0;
    }
    int ok = swap(u, m, cap, 1);
    if (ok) {
        u->undone = 0;
        jent *j = j_get(u->jid);
        if (j)
            j->status = J_OK;
    }
    return ok;
}

// ---- the user's last few changes are saved with the files, so they can be undone after a restart
#define KEEP 8

static int packable(const urec *r) {
    return r->id && r->user && !r->undone && r->kind <= U_SKY && r->len <= 200000;
}

// Writes the newest records that fit in cap bytes to o, oldest first. With o == 0, returns the size needed.
u32 undo_pack(char *o, u32 cap) {
    int pick[KEEP], n = 0, below = 0x7fffffff;
    u32 size = 0;
    cap = min(cap, 300000u);
    while (n < KEEP) {
        urec *b = 0;
        for (int i = 0; i < NU; i++)
            if (packable(&ur[i]) && ur[i].id < below && (!b || ur[i].id > b->id))
                b = &ur[i];
        if (!b || size + sizeof(urec) + ((b->len + 3) & ~3) > cap)
            break;
        below = b->id;
        size += sizeof(urec) + ((b->len + 3) & ~3);
        pick[n++] = b - ur;
    }
    if (o)
        while (n--) {
            urec r = ur[pick[n]];
            memcpy(o + sizeof r, r.data ? r.data : "", r.len);
            r.data = 0;
            r.jid = -1;
            r.pid = 0;
            memcpy(o, &r, sizeof r);
            o += sizeof r + ((r.len + 3) & ~3);
        }
    return size;
}

void undo_unpack(const char *p, u32 n) {
    while (n >= sizeof(urec)) {
        urec r;
        memcpy(&r, p, sizeof r);
        p += sizeof r;
        n -= sizeof r;
        r.name[47] = r.old[47] = r.who[15] = r.tool[19] = r.by[15] = 0;
        if ((u32)r.kind > U_SKY || r.len < 0 || (u32)r.len > n || !name_ok(r.name))
            return;
        uctx c = {r.who, r.tool, 1, 0, -1};
        urec *k = fresh(&c, r.kind, r.name);
        strlcpy_(k->old, r.old, 48);
        strlcpy_(k->by, r.by, 16);
        k->exists = r.exists;
        k->post = r.post;
        k->when = r.when;
        if (r.exists && !hold(k, p, r.len))
            drop(k);
        u32 a = min(n, ((u32)r.len + 3) & ~3u);
        p += a;
        n -= a;
    }
}
