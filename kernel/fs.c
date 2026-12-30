// Files live in memory. The Scribe writes a snapshot of all of them to disk, into two alternating slots, so a
// power cut or a damaged sector loses at most the newest one. Nothing is ever written to a disk that holds
// something else until the user has said yes (see disk_state).
#include "k.h"
file files[MAXF];
int fs_dirty, fs_seq, disk_state, fs_older;
u32 fs_saved_at;
const char *fs_why = "";
jent jr[NJ];
int jn;
extern u8 apps_bin[], apps_bin_end[];

// ---- files that ship inside the kernel. They are not written to disk unless the user changes them, so a
// new build brings new versions of the ones that were left alone.
static const char *shipped(int k, const char **data, int *len) {
    u8 *p = apps_bin;
    while (p < apps_bin_end && *p) {
        const char *n = (char *)p;
        p += strlen(n) + 1;
        u32 l;
        memcpy(&l, p, 4);
        *data = (char *)p + 4;
        *len = l;
        if (!k--)
            return n;
        p += 4 + l;
    }
    return 0;
}

static int shipped_find(const char *name, const char **d, int *l) {
    const char *n;
    for (int k = 0; (n = shipped(k, d, l)); k++)
        if (!strcasecmp_(n, name))
            return 1;
    return 0;
}

static void mark(file *f) {
    const char *d;
    int l;
    f->shipped = shipped_find(f->name, &d, &l) && l == f->len && !memcmp(d, f->data, l);
    if (f->shipped)
        strlcpy_(f->by, "system", 16);
}

int f_original(const char *name, const char **d, int *l) {
    return shipped_find(name, d, l);
}

int f_is_shipped(const char *name) {
    const char *d;
    int l;
    return shipped_find(name, &d, &l);
}

static u32 room(int len) {
    return 72 + ((len + 3) & ~3);
}

// bytes a snapshot needs, leaving out one file
u32 fs_size(file *skip) {
    u32 n = 0;
    const char *d, *nm;
    int l;
    for (int i = 0; i < MAXF; i++)
        if (files[i].used && &files[i] != skip && !files[i].shipped)
            n += room(files[i].len);
    for (int k = 0; (nm = shipped(k, &d, &l)); k++)
        if (!f_find(nm))
            n += 72;
    return n;
}

int name_ok(const char *n) {
    int l = strlen(n);
    if (!l || l > 46)
        return 0;
    for (; *n; n++)
        if ((u8)*n < 33 || ((u8)*n > 126 && (u8)*n < 0xa1) || strchr_("<>\"|*?\\", *n))
            return 0;
    return 1;
}

// Programs show their name next to what they say, and a bare name starts them, so a program may not be called
// after an agent or a command. Longer names would not fit where programs are listed.
int prog_name_ok(const char *n) {
    static const char *no[] = {"rook",     "warden",  "scribe",  "smith",   "you",      "system",
                               "reminder", "host",    "claude",  "undo",    "redo",     "help",
                               "stop",     "cancel",  "yes",     "no",      "save",     "files",
                               "activity", "journal", "restart", "rookery", "settings", "agents"};
    char b[64];
    strlcpy_(b, n, 64);
    int l = strlen(b);
    if (l > 3 && !strcasecmp_(b + l - 3, ".ql"))
        b[l - 3] = 0;
    for (int i = 0; i < NEL(no); i++)
        if (!strcasecmp_(b, no[i]))
            return 0;
    return *b && strlen(b) < 32;
}

static int bad_prog(const char *n) {
    int l = strlen(n);
    return l > 3 && !strcasecmp_(n + l - 3, ".ql") && !prog_name_ok(n);
}

file *f_find(const char *n) {
    for (int i = 0; i < MAXF; i++)
        if (files[i].used && !strcasecmp_(files[i].name, n))
            return &files[i];
    return 0;
}

file *f_resolve(const char *n) {
    file *f = f_find(n);
    if (f)
        return f;
    static const char *x[] = {".txt", ".md", ".ql", ".log"};
    char b[64];
    for (int i = 0; i < 4; i++) {
        snprintf_(b, 64, "%s%s", n, x[i]);
        if ((f = f_find(b)))
            return f;
    }
    return 0;
}

int f_count(void) {
    int n = 0;
    for (int i = 0; i < MAXF; i++)
        n += files[i].used;
    return n;
}

// Returns 0 when it doesn't fit, so that nothing is ever accepted that could not be saved.
int f_write(const char *n, const char *d, int len, const char *by) {
    file *f = f_find(n);
    if (f && f->len == len && !memcmp(f->data, d, len))
        return 1;
    const char *sd;
    int sl;
    int same = shipped_find(n, &sd, &sl) && sl == len && !memcmp(sd, d, len);
    if (len < 0 || (!f && bad_prog(n)) || (u32)len > FS_MAX || (!same && fs_size(f) + room(len) > FS_MAX))
        return 0;
    char *c = kmalloc_try(len + 1);
    if (!c)
        return 0;
    memcpy(c, d, len);
    c[len] = 0;
    if (!f) {
        for (int i = 0; i < MAXF && !f; i++)
            if (!files[i].used)
                f = &files[i];
        if (!f) {
            kfree(c);
            return 0;
        }
        memset(f, 0, sizeof *f);
        f->used = 1;
        strlcpy_(f->name, n, 48);
    }
    if (f->data)
        kfree(f->data);
    f->data = c;
    f->len = len;
    f->mtime = now_epoch();
    strlcpy_(f->by, by, 16);
    mark(f);
    fs_dirty = 1;
    prog_changed(f->name);
    ui_file_changed(f->name, 0);
    ui_dirty();
    return 1;
}

int f_delete(const char *n) {
    file *f = f_find(n);
    if (!f)
        return 0;
    char nm[48];
    strlcpy_(nm, f->name, 48);
    kfree(f->data);
    f->data = 0;
    f->used = 0;
    fs_dirty = 1;
    prog_changed(nm);
    ui_file_changed(nm, 0);
    ui_dirty();
    return 1;
}

int f_rename(const char *a, const char *b) {
    file *f = f_find(a);
    if (!f || !name_ok(b) || bad_prog(b) || (f_find(b) && f_find(b) != f))
        return 0;
    char od[48];
    strlcpy_(od, f->name, 48);
    strlcpy_(f->name, b, 48);
    f->mtime = now_epoch();
    mark(f);
    fs_dirty = 1;
    prog_changed(od);
    prog_changed(f->name);
    ui_file_changed(od, f->name);
    ui_dirty();
    return 1;
}

static int stop(const char *w) {
    static const char *s[] = {"the",   "a",    "an",  "my", "of",  "in",  "on",   "to",
                              "about", "for",  "and", "is", "are", "was", "with", "file",
                              "files", "note", "txt", "md", "ql",  "log"};
    for (int i = 0; i < NEL(s); i++)
        if (!strcmp(s[i], w))
            return 1;
    return 0;
}

int f_search(const char *q, int *idx, int *sc, int cap) {
    char w[8][32];
    int nw = 0;
    for (const char *p = q; *p && nw < 8;) {
        while (*p && !((lower(*p) >= 'a' && lower(*p) <= 'z') || (*p >= '0' && *p <= '9')))
            p++;
        int l = 0;
        while (*p && ((lower(*p) >= 'a' && lower(*p) <= 'z') || (*p >= '0' && *p <= '9'))) {
            if (l < 31)
                w[nw][l++] = lower(*p);
            p++;
        }
        w[nw][l] = 0;
        if (l && !stop(w[nw]))
            nw++;
    }
    int n = 0;
    for (int i = 0; i < MAXF; i++)
        if (files[i].used) {
            int s = 0;
            if (*q && strcasestr_(files[i].data, q))
                s += 6;
            for (int k = 0; k < nw; k++) {
                char st[32];
                strlcpy_(st, w[k], 32);
                int l = strlen(st);
                if (l > 4 && st[l - 1] == 's')
                    st[l - 1] = 0;
                if (strcasestr_(files[i].data, st))
                    s += 2;
                if (strcasestr_(files[i].name, st))
                    s += 3;
            }
            int need = nw > 2 ? 2 * (nw / 2 + 1) : 2;
            if (s < need)
                continue;
            int l = strlen(files[i].name);
            if (l > 3 && !strcmp(files[i].name + l - 3, ".ql"))
                s -= 1;
            int j = n < cap ? n++ : cap - 1;
            while (j > 0 && sc[j - 1] < s) {
                idx[j] = idx[j - 1];
                sc[j] = sc[j - 1];
                j--;
            }
            idx[j] = i;
            sc[j] = s;
        }
    return n;
}

// ---- snapshots
typedef struct {
    char magic[4];
    u32 ver, seq, len, sum, count; // version 1 ends here
    u32 saved, ulen, hsum;         // when it was saved, bytes of undo history, checksum of this header
} hdr;

#define VER 2
#define GONE 0xffffffffu // a shipped file the user deleted

u32 adler(const void *v, u32 n) {
    const u8 *p = v;
    u32 a = 1, b = 0;
    while (n) {
        u32 k = min(n, 3800u);
        n -= k;
        while (k--)
            b += a += *p++;
        a %= 65521;
        b %= 65521;
    }
    return b << 16 | a;
}

static u8 *rec(u8 *p, const char *name, const char *by, u32 mtime, u32 len, const char *data) {
    memset(p, 0, 72);
    strlcpy_((char *)p, name, 48);
    strlcpy_((char *)p + 48, by, 16);
    memcpy(p + 64, &mtime, 4);
    memcpy(p + 68, &len, 4);
    p += 72;
    if (len != GONE) {
        memcpy(p, data, len);
        p += (len + 3) & ~3u;
    }
    return p;
}

int fs_save(void) {
    static int saving;
    if (!disk_present() || disk_state > D_BLANK) {
        fs_why = !disk_present() ? "there is no disk" : "I don't have your permission to use this disk";
        return 0;
    }
    if (saving)
        return 0;
    u32 n = fs_size(0), un = undo_pack(0, n < FS_MAX ? FS_MAX - n : 0);
    if (n > FS_MAX) {
        fs_why = "your files are larger than the space for them";
        return 0;
    }
    int ns = (n + un + 511) / 512;
    u8 *p = kmalloc_try(ns * 512 + 512), *q = p;
    if (!p) {
        fs_why = "there isn't enough free memory";
        return 0;
    }
    saving = 1;
    memset(p, 0, ns * 512 + 512);
    int c = 0, l;
    const char *d, *nm;
    for (int i = 0; i < MAXF; i++)
        if (files[i].used && !files[i].shipped) {
            q = rec(q, files[i].name, files[i].by, files[i].mtime, files[i].len, files[i].data);
            c++;
        }
    for (int k = 0; (nm = shipped(k, &d, &l)); k++)
        if (!f_find(nm)) {
            q = rec(q, nm, "", 0, GONE, 0);
            c++;
        }
    undo_pack((char *)q, un);
    fs_dirty = 0;
    int s = fs_seq + 1;
    u8 h[512];
    memset(h, 0, 512);
    hdr *H = (hdr *)h;
    memcpy(H->magic, "RKFS", 4);
    H->ver = VER;
    H->seq = s;
    H->len = n;
    H->count = c;
    H->ulen = un;
    H->sum = adler(p, n + un);
    H->saved = now_epoch();
    H->hsum = adler(h, offsetof(hdr, hsum));
    u32 base = 8 + (s & 1) * SLOT_SECT;
    int ok = (!ns || disk_rw(base + 1, p, ns, 1)) && disk_rw(base, h, 1, 1);
    kfree(p);
    if (ok) {
        fs_seq = s;
        fs_saved_at = now_epoch();
        disk_state = D_OURS;
        fs_why = "";
    } else {
        fs_dirty = 1;
        fs_why = "the disk didn't accept the data";
    }
    saving = 0;
    return ok;
}

static void drop_all(void) {
    for (int i = 0; i < MAXF; i++)
        if (files[i].used) {
            kfree(files[i].data);
            files[i].used = 0;
            files[i].data = 0;
        }
}

// Unpacks a snapshot. Every length is checked against what is left, because a disk can hold anything.
static int unpack(const u8 *p, const hdr *H, u32 *gone) {
    u32 o = 0, len;
    const char *d;
    int l, n = 0;
    for (u32 i = 0; i < H->count; i++) {
        if (H->len - o < 72 || H->len < o)
            goto bad;
        char name[48], by[16];
        memcpy(name, p + o, 48);
        memcpy(by, p + o + 48, 16);
        name[47] = by[15] = 0;
        u32 mt;
        memcpy(&mt, p + o + 64, 4);
        memcpy(&len, p + o + 68, 4);
        o += 72;
        if (len == GONE) {
            const char *sn;
            for (int k = 0; (sn = shipped(k, &d, &l)); k++)
                if (!strcasecmp_(sn, name))
                    *gone |= 1u << k;
            continue;
        }
        if (len > H->len - o)
            goto bad;
        const u8 *data = p + o;
        o = min(H->len, (o + len + 3) & ~3u);
        // version 1 stored untouched copies of the shipped programs; use the ones in this build instead
        if (H->ver == 1 && !strcmp(by, "system") && f_is_shipped(name))
            continue;
        if (n >= MAXF || !name_ok(name) || f_find(name))
            continue;
        file *f = &files[n++];
        memset(f, 0, sizeof *f);
        f->data = kmalloc_try(len + 1);
        if (!f->data)
            goto bad;
        memcpy(f->data, data, len);
        f->data[len] = 0;
        strlcpy_(f->name, name, 48);
        strlcpy_(f->by, by, 16);
        f->mtime = mt;
        f->len = len;
        f->used = 1;
        mark(f);
    }
    if (H->ver == 1) { // no record of deletions: a shipped file that is missing was deleted
        const char *sn;
        for (int k = 0; (sn = shipped(k, &d, &l)); k++) {
            int have = 0;
            for (u32 i = 0, q = 0; i < H->count && q + 72 <= H->len; i++) {
                have |= !strncmp((char *)p + q, sn, 47);
                memcpy(&len, p + q + 68, 4);
                q += 72 + ((len + 3) & ~3u);
            }
            if (!have)
                *gone |= 1u << k;
        }
    }
    return 1;
bad:
    drop_all();
    *gone = 0;
    return 0;
}

static int zeros(u32 s, u32 end) {
    static u32 b[32 * 128];
    for (; s < end; s += 32) {
        int n = min(32u, end - s);
        if (!disk_rw(s, b, n, 0))
            return 0;
        for (int i = 0; i < n * 128; i++)
            if (b[i])
                return 0;
    }
    return 1;
}

// Is everything Rookery would write to still empty, and is there no partition table at either end?
static int area_is_zero(void) {
    u32 n = disk_sectors();
    return zeros(n - 34, n) && zeros(0, 8 + 2 * SLOT_SECT);
}

// The user said this disk may be used: take away any older headers, then it counts as empty
int fs_claim(void) {
    u8 z[512];
    memset(z, 0, 512);
    if (!disk_rw(8, z, 1, 1) || !disk_rw(8 + SLOT_SECT, z, 1, 1))
        return 0;
    disk_state = D_BLANK;
    fs_dirty = 1;
    return 1;
}

static int load(void) {
    if (!disk_present())
        return disk_state = D_NONE, 0;
    u8 h[2][512];
    u32 q[2] = {0, 0}, top = 0, gone = 0;
    int magic = 0, newer = 0, bad = 0;
    for (int k = 0; k < 2; k++) {
        hdr *H = (hdr *)h[k];
        if (!disk_rw(8 + k * SLOT_SECT, h[k], 1, 0)) {
            bad = 1;
            continue;
        }
        if (memcmp(H->magic, "RKFS", 4)) {
            for (int i = 0; i < 512; i++)
                bad |= h[k][i] != 0;
            continue;
        }
        magic = 1;
        if (H->ver == 1)
            H->saved = H->ulen = 0;
        else if (adler(h[k], offsetof(hdr, hsum)) != H->hsum) {
            bad = 1;
            continue;
        }
        newer |= H->ver > VER;
        if (H->ver && H->ver <= VER && H->seq && H->len <= FS_MAX && H->ulen <= FS_MAX - H->len)
            q[k] = H->seq;
        else
            bad = 1;
        top = max(top, H->seq);
    }
    if (newer)
        return disk_state = D_NEWER, 0;
    for (int t = 0; t < 2; t++) {
        int k = q[1] > q[0];
        if (!q[k])
            break;
        hdr *H = (hdr *)h[k];
        u32 n = H->len + H->ulen;
        int ns = (n + 511) / 512;
        u8 *p = kmalloc_try(ns * 512 + 512);
        if (p && (!ns || disk_rw(9 + k * SLOT_SECT, p, ns, 0)) && adler(p, n) == H->sum &&
            unpack(p, H, &gone)) {
            undo_unpack((char *)p + H->len, H->ulen);
            kfree(p);
            disk_state = D_OURS;
            fs_seq = q[k];
            fs_saved_at = H->saved;
            fs_older = bad;
            const char *d, *nm;
            int l;
            for (int i = 0; (nm = shipped(i, &d, &l)); i++)
                if (!(gone >> i & 1) && !f_find(nm))
                    f_write(nm, d, l, "system");
            fs_dirty = 0;
            return 1;
        }
        if (p)
            kfree(p);
        q[k] = 0;
        bad = 1;
    }
    fs_seq = magic ? top : 0; // so that a fresh start outranks what is there
    disk_state = magic ? D_DAMAGED : area_is_zero() ? D_BLANK : D_FOREIGN;
    return 0;
}

int fs_load(void) {
    if (load())
        return 1;
    const char *d, *nm;
    int l;
    for (int i = 0; (nm = shipped(i, &d, &l)); i++)
        f_write(nm, d, l, "system");
    fs_dirty = 0;
    return 0;
}

// ---- journal: every agent action, in order
jent *j_add(const char *who, const char *tool, const char *arg) {
    jent *j = &jr[jn++ % NJ];
    memset(j, 0, sizeof *j);
    j->when = now_epoch();
    strlcpy_(j->who, who, 16);
    strlcpy_(j->tool, tool, 20);
    strlcpy_(j->arg, arg, 64);
    for (char *p = j->arg; *p; p++)
        if (*p == '\n')
            *p = ' ';
    return j;
}

jent *j_at(int back) {
    return back < jn && back < NJ ? &jr[(jn - 1 - back) % NJ] : 0;
}

// Entry number id, if it hasn't been overwritten by later ones
jent *j_get(int id) {
    return id >= 0 && id < jn && jn - id <= NJ ? &jr[id % NJ] : 0;
}
