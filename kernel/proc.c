// Threads, fair-share scheduler, ring-3 processes, system calls
#include "k.h"
thread th[NTHREAD], *cur;
static u32 next_id = 1;
static u64 minv;
static u64 last_tsc;
u32 idle_pct = 100;
static u64 idle_us;
volatile int need_resched;
static u32 boot_esp;
extern void switch_stack(u32 *, u32);
extern void iret_frame(void);
extern u8 quill_bin[], quill_bin_end[];

static u8 *fxp(thread *t) {
    return (u8 *)(((u32)t->fx + 15) & ~15u);
}

static u8 fx0[528];

static thread *slot(const char *name) {
    for (int i = 0; i < NTHREAD; i++)
        if (th[i].state == T_FREE) {
            thread *t = &th[i];
            memset(t, 0, sizeof *t);
            t->id = next_id++;
            strlcpy_(t->name, name, 32);
            t->kstack = kstack_of(i);
            memcpy(fxp(t), (u8 *)(((u32)fx0 + 15) & ~15u), 512);
            t->vrt = minv;
            t->pd = kernel_pd;
            t->started = ms_now();
            return t;
        }
    return 0;
}

static void kstart(void (*fn)(void *), void *a) {
    sti();
    fn(a);
    thread_exit();
}

thread *kthread(const char *name, void (*fn)(void *), void *arg, int w) {
    thread *t = slot(name);
    if (!t)
        return 0;
    u32 *s = (u32 *)(t->kstack + KSTACK);
    *--s = (u32)arg;
    *--s = (u32)fn;
    *--s = 0;
    *--s = (u32)kstart;
    s -= 4;
    memset(s, 0, 16);
    t->esp = (u32)s;
    t->weight = w;
    t->state = T_READY;
    return t;
}

thread *spawn(const char *name, const char *script) {
    thread *t = slot(name);
    if (!t)
        return 0;
    t->user = 1;
    t->weight = 100;
    t->pd = pd_new();
    if (!t->pd)
        goto bad;
    u32 n = quill_bin_end - quill_bin;
    for (u32 a = 0; a < n; a += 4096)
        if (!map_user(t->pd, UBASE + a, 1))
            goto bad;
    for (u32 a = USTACK - 65536; a < USTACK; a += 4096)
        if (!map_user(t->pd, a, 1))
            goto bad;
    load_cr3(t->pd);
    memcpy((void *)UBASE, quill_bin, n);
    load_cr3(cur && cur->pd ? cur->pd : kernel_pd);
    t->heap_end = UHEAP;
    t->mem = n + 65536;
    t->script = kmalloc_try(strlen(script) + 1);
    if (!t->script)
        goto bad;
    memcpy(t->script, script, strlen(script) + 1);
    {
        frame *f = (frame *)(t->kstack + KSTACK) - 1;
        memset(f, 0, sizeof *f);
        f->ds = f->es = f->fs = f->gs = f->ss = 0x23;
        f->cs = 0x1b;
        f->eip = UBASE;
        f->esp = USTACK - 16;
        f->eflags = 0x202;
        u32 *s = (u32 *)f;
        *--s = (u32)iret_frame;
        s -= 4;
        memset(s, 0, 16);
        t->esp = (u32)s;
    }
    t->state = T_READY;
    return t;
bad:
    if (t->pd)
        pd_free(t->pd);
    t->state = T_FREE;
    return 0;
}

static void account(void) {
    u64 n = rdtsc();
    u32 us = last_tsc ? us_since(last_tsc) : 0;
    last_tsc = n;
    if (cur) {
        cur->run_us += us;
        cur->vrt += (u64)us * 100 / max(1, cur->weight);
    }
}

static void reap(void) {
    for (int i = 0; i < NTHREAD; i++) {
        thread *t = &th[i];
        if (t->state == T_ZOMBIE && t != cur) {
            if (t->pd != kernel_pd)
                pd_free(t->pd);
            if (t->script)
                kfree(t->script);
            t->state = T_FREE;
        }
    }
}

// Kernel code is never preempted: this runs when a kernel thread sleeps, or on a tick that interrupted
// ring 3.
void schedule(void) {
    u32 fl;
    __asm__ volatile("pushf;pop %0;cli" : "=r"(fl));
    account();
    thread *p = cur;
    if (p && p->state == T_RUN)
        p->state = T_READY;
    reap();
    for (;;) {
        thread *b = 0;
        for (int i = 0; i < NTHREAD; i++) {
            thread *t = &th[i];
            if (t->state == T_SLEEP && (i32)(ticks - t->wake) >= 0) {
                t->state = T_READY;
                if (t->vrt + 20000 < minv)
                    t->vrt = minv - 20000;
            }
            if (t->state == T_READY && (!t->paused || t->kill) && (!b || t->vrt < b->vrt))
                b = t;
        }
        if (b) {
            minv = max(minv, b->vrt);
            need_resched = 0;
            b->state = T_RUN;
            if (b != p) {
                cur = b;
                set_kstack((u32)b->kstack + KSTACK);
                load_cr3(b->pd);
                if (p)
                    __asm__ volatile("fxsave (%0)" ::"r"(fxp(p)) : "memory");
                __asm__ volatile("fxrstor (%0)" ::"r"(fxp(b)));
                switch_stack(p ? &p->esp : &boot_esp, b->esp);
            }
            break;
        }
        u64 t0 = rdtsc();
        __asm__ volatile("sti;hlt;cli");
        u32 d = us_since(t0);
        idle_us += d;
        last_tsc = rdtsc();
    }
    __asm__ volatile("push %0;popf" ::"r"(fl) : "cc");
}

void yield(void) {
    if (cur && !panicking)
        schedule();
}

void sleep_ms(u32 ms) {
    cur->wake = ticks + max(1u, ms / (1000 / HZ) + (ms % (1000 / HZ) != 0));
    cur->state = T_SLEEP;
    schedule();
}

void wake(thread *t) {
    if (t && t->state == T_SLEEP)
        t->wake = ticks;
}

void thread_exit(void) {
    if (cur->win)
        win_close(cur->win);
    cur->win = 0;
    cli();
    cur->state = T_ZOMBIE;
    schedule();
    for (;;)
        ;
}

void check_kill(void) {
    if (cur && cur->user && (cur->kill)) {
        sti();
        thread_exit();
    }
}

void sched_tick(frame *f) {
    static u32 w;
    if (ticks - w >= HZ) {
        w = ticks;
        idle_pct = min(100u, (u32)(idle_us / 10000));
        idle_us = 0;
    }
    if (!(f->cs & 3)) { // inside the kernel, which is never interrupted: switch when the call is finished
        need_resched = 1;
        return;
    }
    check_kill();
    schedule();
}

void sched_start(void) {
    schedule();
    for (;;)
        ;
}

void proc_init(void) {
    __asm__ volatile("fxsave (%0)" ::"r"(((u32)fx0 + 15) & ~15u) : "memory");
}

thread *find_proc(const char *n) {
    char b[64];
    strlcpy_(b, n, 64);
    int l = strlen(b);
    if (l > 3 && !strcasecmp_(b + l - 3, ".ql"))
        b[l - 3] = 0;
    for (int i = 0; i < NTHREAD; i++)
        if (th[i].state != T_FREE && th[i].state != T_ZOMBIE && th[i].user && !th[i].kill &&
            !strcasecmp_(th[i].name, b))
            return &th[i];
    return 0;
}

void send_event(thread *t, int ty, int a, int b) {
    if (!t)
        return;
    if (ty == 3 && t->evh != t->evt) {
        int *l = t->ev[(t->evh - 1) % 64];
        if (l[0] == 3) {
            l[1] = a;
            l[2] = b;
            return;
        }
    }
    if (t->evh - t->evt >= 64)
        return;
    int *e = t->ev[t->evh++ % 64];
    e[0] = ty;
    e[1] = a;
    e[2] = b;
    wake(t);
}

#define BAD                                                                                                  \
    {                                                                                                        \
        f->eax = -1;                                                                                         \
        return;                                                                                              \
    }

static char *ustr(u32 p, u32 n, u32 cap) {
    if (n > cap || !user_ok(p, n))
        return 0;
    return kstrndup((char *)p, n);
}

void syscall(frame *f) {
    thread *t = cur;
    u32 a = f->ebx, b = f->ecx, c = f->edx, d = f->esi, e = f->edi;
    surf *s = t->win ? &t->win->s : 0;
    switch (f->eax) {
    case 0: thread_exit();
    case 1: {
        char *m = ustr(a, b, 4000);
        if (!m)
            BAD;
        klog("[%s] %s", t->name, m);
        chat(C_NOTE, t->name, "program", "%s", m);
        kfree(m);
        break;
    }
    case 2: {
        if (a > PROC_QUOTA)
            BAD;
        a = (a + 4095) & ~4095u;
        if (t->mem + a > PROC_QUOTA)
            BAD;
        u32 o = t->heap_end;
        for (u32 k = 0; k < a; k += 4096)
            if (!map_user(t->pd, o + k, 1))
                BAD;
        t->heap_end += a;
        t->mem += a;
        f->eax = o;
        break;
    }
    case 3: sleep_ms(min(a, 2000000000u)); break;
    case 4: f->eax = ms_now(); break;
    case 5: {
        char *m = ustr(a, b, 47);
        if (!m)
            BAD;
        if (t->win)
            win_close(t->win);
        t->win = win_open(W_APP, m, clampi((int)c, 80, 1000), clampi((int)d, 60, 800), t);
        kfree(m);
        f->eax = t->win != 0;
        break;
    }
    case 6: {
        if (!user_ok(a, 12))
            BAD;
        if (t->evh == t->evt) {
            f->eax = 0;
            break;
        }
        memcpy((void *)a, t->ev[t->evt++ % 64], 12);
        f->eax = 1;
        break;
    }
    case 7: {
        char *m = ustr(a, b, 47);
        if (!m)
            BAD;
        file *fl = f_find(m);
        if (fl && !prog_may(t, fl->name, 0)) {
            kfree(m);
            f->eax = -2;
            return;
        }
        fl = f_find(m); // the question may have taken a while
        kfree(m);
        if (!fl)
            BAD;
        if (!c) {
            f->eax = fl->len;
            break;
        }
        int n = min((int)d, fl->len);
        if (!user_ok(c, n))
            BAD;
        memcpy((void *)c, fl->data, n);
        f->eax = n;
        break;
    }
    case 8: {
        char *m = ustr(a, b, 47);
        if (!m)
            BAD;
        if (d > 200000 || !user_ok(c, d) || !name_ok(m)) {
            kfree(m);
            BAD;
        }
        if (!prog_may(t, m, 1))
            f->eax = -2;
        else {
            uctx u = {t->name, "program", 0, t->id, -1};
            file *o = f_find(m);
            int same = o && o->len == (int)d && !memcmp(o->data, (char *)c, d);
            if (!same && !uf_touched(m, t->id)) { // once per file and run, however often it saves
                jent *j = j_add(t->name, "write", m);
                strlcpy_(j->note, "a program", 64);
                u.jid = jn - 1;
            }
            f->eax = uf_write(&u, m, (char *)c, d);
        }
        kfree(m);
        break;
    }
    case 9: f->eax = rnd(); break;
    case 10: {
        char *m = ustr(a, b, 150);
        if (!m)
            BAD;
        strlcpy_(t->err, m, 160);
        t->errline = c;
        kfree(m);
        klog("[%s] error line %d: %s", t->name, t->errline, t->err);
        app_crashed(t);
        thread_exit();
    }
    case 11: {
        char *m = ustr(a, b, 1500);
        if (!m)
            BAD;
        char *o = kmalloc(4096);
        *o = 0;
        rook_answer_proc(t, m, o, 4096);
        kfree(m);
        int n = min((int)strlen(o), (int)d);
        if (user_ok(c, n))
            memcpy((void *)c, o, n);
        else
            n = -1;
        kfree(o);
        f->eax = n;
        break;
    }
    case 12: {
        int n = strlen(t->script);
        if (!a) {
            f->eax = n;
            break;
        }
        if (!user_ok(a, b))
            BAD;
        n = min(n, (int)b);
        memcpy((void *)a, t->script, n);
        f->eax = n;
        break;
    }
    case 13: f->eax = a < 512 && t->win && ui_focused(t->win) ? keydown[a] : 0; break;
    case 14:
        if (t->win) {
            f->eax = t->win->mx | (t->win->my & 0xffff) << 16;
        }
        break;
    case 15: f->eax = t->win ? t->win->mdown : 0; break;
    case 16: f->eax = now_epoch(); break;
    case 20:
        if (s)
            fill(s, a, b, c, d, e);
        break;
    case 21:
        if (s)
            disc(s, a, b, min(c, 2000u), d);
        break;
    case 22:
        if (s) {
            int x1 = (i32)(c << 16) >> 16, y1 = (i32)c >> 16;
            line(s, (i32)a, (i32)b, x1, y1, clampi((int)(e >> 24), 1, 40), e & 0xffffff);
        }
        break;
    case 23: {
        if (!s)
            break;
        char *m = ustr(c, d & 0xffff, 2000);
        if (!m)
            BAD;
        static const u8 fm[] = {F_SMALL, F_BODY, F_BOLD, F_TITLE, F_MONO};
        f->eax = text(s, fm[min(d >> 16, 4u)], a, b, m, -1, e);
        kfree(m);
        break;
    }
    case 24:
        if (t->win)
            win_present(t->win);
        t->last_show = ms_now();
        if (ms_now() - t->started > 0)
            yield();
        break;
    case 25: {
        char *m = ustr(a, b, 2000);
        if (!m)
            BAD;
        static const u8 fm[] = {F_SMALL, F_BODY, F_BOLD, F_TITLE, F_MONO};
        f->eax = text_w(fm[min(c, 4u)], m, -1);
        kfree(m);
        break;
    }
    case 26:
        if (s)
            round_fill(s, a, b, c & 0xffff, c >> 16, min(d, 60u), e);
        break;
    default: f->eax = -1;
    }
}
