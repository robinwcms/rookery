// CPU, memory map and device drivers
#include "k.h"
volatile u32 ticks;
u32 ram_bytes;
char cmdline[256];
static u32 tsc_khz = 1000000;
static u32 boot_epoch;
int zone_min, clock_synced, panicking;
extern void gdt_flush(void *);
extern u32 isr_table[];
extern u8 _end[];
void heap_init(u32, u32);
static u64 gdt[7];

static struct {
    u32 prev, esp0, ss0, rest[22];
    u16 trap, iomap;
} __attribute__((packed)) tss, tss_df;

static struct {
    u16 lo, sel;
    u8 z, fl;
    u16 hi;
} __attribute__((packed)) idt[256];

static u64 seg(u32 base, u32 lim, u8 acc, u8 fl) {
    return (lim & 0xffff) | ((u64)(base & 0xffffff) << 16) | ((u64)acc << 40) |
           ((u64)((lim >> 16) & 15) << 48) | ((u64)fl << 52) | ((u64)(base >> 24) << 56);
}

void set_kstack(u32 e) {
    tss.esp0 = e;
}

// ---- physical pages
u32 kernel_pd[1024] __attribute__((aligned(4096)));
static u32 low_pt[1024] __attribute__((aligned(4096)));
static u32 pg_base, pg_n, pg_free_n, pg_hint;
static u8 *pg_map;

static u32 pg_alloc(void) {
    for (u32 k = 0; k < pg_n; k++) {
        u32 i = (pg_hint + k) % pg_n;
        if (!pg_map[i]) {
            pg_map[i] = 1;
            pg_hint = i + 1;
            pg_free_n--;
            u32 a = pg_base + i * 4096;
            memset((void *)a, 0, 4096);
            return a;
        }
    }
    return 0;
}

static void pg_release(u32 a) {
    pg_map[(a - pg_base) / 4096] = 0;
    pg_free_n++;
}

u32 pages_free(void) {
    return pg_free_n;
}

u32 pages_total(void) {
    return pg_n;
}

// ---- kernel stacks. Each has an unmapped page below it, so running off the end is caught at once instead of
// quietly damaging whatever is next to it.
#define KSBASE 0xc0000000u
static u32 ks_pt[1024] __attribute__((aligned(4096)));
static u8 ks_mem[NTHREAD][KSTACK] __attribute__((aligned(4096)));
static u8 df_stack[8192] __attribute__((aligned(16)));

u8 *kstack_of(int i) {
    return (u8 *)KSBASE + i * (KSTACK + 4096) + 4096;
}

void stack_init(void) {
    for (int i = 0; i < NTHREAD; i++)
        for (int k = 0; k < KSTACK / 4096; k++)
            ks_pt[((u32)kstack_of(i) - KSBASE) / 4096 + k] = ((u32)ks_mem[i] + k * 4096) | 3;
    kernel_pd[KSBASE >> 22] = (u32)ks_pt | 3;
}

void load_cr3(u32 *p) {
    __asm__ volatile("mov %0,%%cr3" ::"r"(p) : "memory");
}

u32 *pd_new(void) {
    u32 *p = (u32 *)pg_alloc();
    if (p)
        memcpy(p, kernel_pd, 4096);
    return p;
}

void pd_free(u32 *pd) {
    for (u32 i = UBASE >> 22; i < UEND >> 22; i++)
        if (pd[i] & 1) {
            u32 *pt = (u32 *)(pd[i] & ~4095u);
            for (int j = 0; j < 1024; j++)
                if (pt[j] & 1)
                    pg_release(pt[j] & ~4095u);
            pg_release((u32)pt);
        }
    pg_release((u32)pd);
}

int map_user(u32 *pd, u32 va, int w) {
    u32 i = va >> 22, j = va >> 12 & 1023;
    if (va < UBASE || va >= UEND)
        return 0;
    if (!(pd[i] & 1)) {
        u32 p = pg_alloc();
        if (!p)
            return 0;
        pd[i] = p | 7;
    }
    u32 *pt = (u32 *)(pd[i] & ~4095u);
    if (pt[j] & 1)
        return 1;
    u32 p = pg_alloc();
    if (!p)
        return 0;
    pt[j] = p | 5 | (w ? 2 : 0);
    __asm__ volatile("invlpg (%0)" ::"r"(va) : "memory");
    return 1;
}

int user_ok(u32 va, u32 len) {
    if (va < UBASE || va >= UEND || len > UEND - va)
        return 0;
    for (u32 a = va & ~4095u; a < va + len; a += 4096) {
        u32 e = cur->pd[a >> 22];
        if (!(e & 1))
            return 0;
        if (!(((u32 *)(e & ~4095u))[a >> 12 & 1023] & 1))
            return 0;
    }
    return 1;
}

static void map_dev(u32 pa, u32 len) {
    for (u32 a = pa & ~0x3fffffu; a - (pa & ~0x3fffffu) < len; a += 0x400000)
        kernel_pd[a >> 22] = a | 0x93;
}

// ---- serial
int com2_present;
static u8 rx[65536];
static volatile u32 rxh, rxt;

void com1_putc(char c) {
    for (int i = 0; i < 20000 && !(inb(0x3fd) & 0x20); i++)
        ;
    outb(0x3f8, c);
}

static void uart(u16 p, int irq) {
    outb(p + 1, 0);
    outb(p + 3, 0x80);
    outb(p, 1);
    outb(p + 1, 0);
    outb(p + 3, 3);
    outb(p + 2, 0xc7);
    outb(p + 4, 0xb);
    if (irq)
        outb(p + 1, 1);
}

static void com2_irq(void) {
    while (inb(0x2fd) & 1) {
        u8 c = inb(0x2f8);
        if (rxh - rxt < sizeof rx)
            rx[rxh++ % sizeof rx] = c;
    }
}

int com2_get(void) {
    if (rxh == rxt)
        return -1;
    return rx[rxt++ % sizeof rx];
}

void com2_write(const char *s, int n) {
    if (!com2_present)
        return;
    for (int k = 0; k < n; k++) {
        for (int i = 0; i < 200000 && !(inb(0x2fd) & 0x20); i++)
            ;
        outb(0x2f8, s[k]);
        if (!(k & 255))
            com2_irq();
    }
}

// ---- keyboard and mouse
static int kq[64];
static volatile u32 kh, kt;
u8 keydown[512];
int ctrl_down;
static int shift, caps, e0;
static const char km[] = "\0\0331234567890-=\b\tqwertyuiop[]\n\0asdfghjkl;'`\0\\zxcvbnm,./\0*\0 ",
                  ks[] = "\0\033!@#$%^&*()_+\b\tQWERTYUIOP{}\n\0ASDFGHJKL:\"~\0|ZXCVBNM<>?\0*\0 ";

static void kpush(int c) {
    if (kh - kt < 64)
        kq[kh++ % 64] = c;
}

int kbd_get(void) {
    return kh == kt ? -1 : kq[kt++ % 64];
}

static void kbd_byte(u8 s) {
    if (s == 0xe0) {
        e0 = 1;
        return;
    }
    int up = s & 0x80;
    s &= 0x7f;
    int c = 0;
    if (s == 0x2a || s == 0x36) {
        if (!e0)
            shift = !up;
        e0 = 0;
        return;
    }
    if (s == 0x1d) {
        ctrl_down = !up;
        e0 = 0;
        return;
    }
    if (e0 || (s >= 0x47 && s <= 0x53)) {
        static const struct {
            u8 s;
            int k;
        } m[] = {{0x48, K_UP},  {0x50, K_DOWN}, {0x4b, K_LEFT}, {0x4d, K_RIGHT}, {0x47, K_HOME},
                 {0x4f, K_END}, {0x49, K_PGUP}, {0x51, K_PGDN}, {0x53, K_DEL}};

        for (int i = 0; i < 9; i++)
            if (m[i].s == s)
                c = m[i].k;
        if (s == 0x1c)
            c = '\n';
        if (s == 0x35)
            c = '/';
        e0 = 0;
        if (c) {
            keydown[c] = !up;
            if (!up)
                kpush(c);
        }
        return;
    }
    if (s == 0x3a) {
        if (!up)
            caps = !caps;
        return;
    }
    if (s == 0x3b) {
        if (!up)
            kpush(K_F1);
        return;
    }
    if (s < sizeof km - 1) {
        int base = km[s];
        c = (shift ? ks : km)[s];
        if (base >= 'a' && base <= 'z' && caps)
            c ^= 32;
        if (base) {
            keydown[base] = !up;
            if (!up)
                kpush(ctrl_down && base >= 'a' && base <= 'z' ? base - 96 : c);
        }
    }
}

static struct {
    i32 dx, dy;
    int b, w;
} mq[128];

static volatile u32 mh, mt;
static u8 mp[4];
static int mi, mwheel;

static void mouse_byte(u8 b) {
    if (!mi && !(b & 8))
        return;
    mp[mi++] = b;
    if (mi < (mwheel ? 4 : 3))
        return;
    mi = 0;
    if (mp[0] & 0xc0)
        return;
    int dx = mp[1] - ((mp[0] & 0x10) ? 256 : 0), dy = mp[2] - ((mp[0] & 0x20) ? 256 : 0);
    if (mh - mt < 128) {
        int i = mh % 128;
        mq[i].dx = dx;
        mq[i].dy = -dy;
        mq[i].b = mp[0] & 7;
        mq[i].w = mwheel ? (signed char)mp[3] : 0;
        mh++;
    }
}

int mouse_get(int *dx, int *dy, int *b, int *w) {
    if (mh == mt)
        return 0;
    int i = mt % 128;
    *dx = mq[i].dx;
    *dy = mq[i].dy;
    *b = mq[i].b;
    *w = mq[i].w;
    mt++;
    return 1;
}

static void ps2_drain(void) {
    for (int k = 0; k < 32; k++) {
        u8 st = inb(0x64);
        if (!(st & 1))
            break;
        u8 b = inb(0x60);
        if (st & 0x20)
            mouse_byte(b);
        else
            kbd_byte(b);
    }
}

static void pw(u16 p, u8 v) {
    for (int i = 0; i < 100000 && (inb(0x64) & 2); i++)
        ;
    outb(p, v);
}

static int pr(void) {
    for (int i = 0; i < 100000; i++)
        if (inb(0x64) & 1)
            return inb(0x60);
    return -1;
}

static int mcmd(u8 c) {
    pw(0x64, 0xd4);
    pw(0x60, c);
    return pr();
}

static void ps2_init(void) {
    pw(0x64, 0xad);
    pw(0x64, 0xa7);
    while (inb(0x64) & 1)
        inb(0x60);
    pw(0x64, 0x20);
    int c = pr();
    if (c < 0)
        c = 0x45;
    c = (c | 0x43) & ~0x30;
    pw(0x64, 0x60);
    pw(0x60, c);
    pw(0x64, 0xae);
    pw(0x64, 0xa8);
    mcmd(0xf6);
    mcmd(0xf3);
    mcmd(200);
    mcmd(0xf3);
    mcmd(100);
    mcmd(0xf3);
    mcmd(80);
    mcmd(0xf2);
    mwheel = pr() == 3;
    mcmd(0xf4);
    pw(0x60, 0xf4);
    pr();
}

// ---- time
static int bcd(int v) {
    return (v & 15) + (v >> 4) * 10;
}

static u8 cmos(int r) {
    outb(0x70, r);
    return inb(0x71);
}

static u32 days(int y, int m, int d) {
    y -= m <= 2;
    int e = y / 400, yo = y - e * 400, dy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    return e * 146097 + yo * 365 + yo / 4 - yo / 100 + dy - 719468;
}

static void rtc(void) {
    for (int i = 0; i < 100000 && (cmos(10) & 0x80); i++)
        ;
    int bin = cmos(11) & 4;
    int v[6], r[6] = {0, 2, 4, 7, 8, 9};
    for (int i = 0; i < 6; i++) {
        v[i] = cmos(r[i]);
        if (!bin)
            v[i] = bcd(v[i]);
    }
    boot_epoch = days(2000 + v[5], v[4], v[3]) * 86400u + v[2] * 3600 + v[1] * 60 + v[0];
}

u32 now_epoch(void) {
    return boot_epoch + zone_min * 60 + ticks / HZ;
}

// The host knows the local time. Remember how far the hardware clock is from it, as a time zone, so that the
// clock is also right when Rookery starts without a host.
void set_epoch(u32 e) {
    i32 by = e - now_epoch();
    if (by > 1 || by < -1 || !clock_synced) {
        i32 z = (i32)(e - ticks / HZ - boot_epoch), q = (z + (z < 0 ? -450 : 450)) / 900 * 15;
        if (q >= -14 * 60 && q <= 14 * 60 && z - q * 60 < 90 && z - q * 60 > -90) {
            if (q != zone_min) {
                char b[16];
                snprintf_(b, 16, "%d", q);
                zone_min = q;
                settings_set("zone", b);
            }
        }
        boot_epoch = e - ticks / HZ - zone_min * 60;
        clock_synced = 1;
        clock_moved(by);
    }
}

u32 ms_now(void) {
    return ticks * (1000 / HZ);
}

u32 us_since(u64 t) {
    u64 d = rdtsc() - t;
    return (u32)(d * 1000 / tsc_khz);
}

// ---- ATA disk (PIO)
static int disk;
static u32 disk_n;

int disk_present(void) {
    return disk;
}

u32 disk_sectors(void) {
    return disk_n;
}

static int ata_wait(int drq) {
    for (int i = 0; i < 4000000; i++) {
        u8 s = inb(0x1f7);
        if (s == 0xff)
            return 0;
        if (!(s & 0x80)) {
            if (s & 0x21)
                return 0;
            if (!drq || (s & 8))
                return 1;
        }
    }
    return 0;
}

static void ata_init(void) {
    outb(0x3f6, 2);
    if (inb(0x1f7) == 0xff)
        return;
    outb(0x1f6, 0xa0);
    for (int i = 0; i < 4; i++)
        inb(0x3f6);
    outb(0x1f2, 0);
    outb(0x1f3, 0);
    outb(0x1f4, 0);
    outb(0x1f5, 0);
    outb(0x1f7, 0xec);
    if (!inb(0x1f7))
        return;
    for (int i = 0; i < 100000 && (inb(0x1f7) & 0x80); i++)
        ;
    if (inb(0x1f4) || inb(0x1f5))
        return;
    if (!ata_wait(1))
        return;
    u16 id[256];
    for (int i = 0; i < 256; i++)
        id[i] = inw(0x1f0);
    u32 n = id[60] | id[61] << 16;
    disk_n = n;
    disk = n >= 8 + 2 * SLOT_SECT + 40;
}

int disk_rw(u32 lba, void *buf, int n, int wr) {
    u16 *p = buf;
    if (!disk)
        return 0;
    for (; n; n--, lba++) {
        if (!ata_wait(0))
            return 0;
        outb(0x1f6, 0xe0 | (lba >> 24 & 15));
        outb(0x1f2, 1);
        outb(0x1f3, lba);
        outb(0x1f4, lba >> 8);
        outb(0x1f5, lba >> 16);
        outb(0x1f7, wr ? 0x30 : 0x20);
        for (int i = 0; i < 4; i++)
            inb(0x3f6);
        if (!ata_wait(1))
            return 0;
        for (int i = 0; i < 256; i++) {
            if (wr)
                outw(0x1f0, *p++);
            else
                *p++ = inw(0x1f0);
        }
        if (!(n & 31))
            yield();
    }
    if (wr) {
        outb(0x1f7, 0xe7);
        return ata_wait(0);
    }
    return 1;
}

// ---- video: the mode GRUB gives us, or the Bochs/QEMU adapter
u32 *lfb;
int scrw, scrh, pitch;
static u32 *mbi;

static u32 pci(int d, int r) {
    outl(0xcf8, 0x80000000u | d << 11 | r);
    return inl(0xcfc);
}

static void vbe(u16 i, u16 v) {
    outw(0x1ce, i);
    outw(0x1cf, v);
}

static int bga;

static void bga_mode(int w, int h) {
    vbe(4, 0);
    vbe(1, w);
    vbe(2, h);
    vbe(3, 32);
    vbe(5, 0);
    vbe(4, 0x41);
    scrw = w;
    scrh = h;
    pitch = w;
}

int video_set(int w, int h) {
    if (!bga)
        return 0;
    bga_mode(clampi(w, 320, 1920) & ~7, clampi(h, 320, 1200));
    return 1;
}

void video_init(void) {
    int w = 1280, h = 800;
    char *v = strstr_(cmdline, "video=");
    if (v) {
        w = atoi_(v + 6);
        char *x = strchr_(v, 'x');
        if (x)
            h = atoi_(x + 1);
    }
    outw(0x1ce, 0);
    u16 id = inw(0x1cf);
    if ((id & 0xfff0) == 0xb0c0) {
        u32 a = 0;
        for (int d = 0; d < 32; d++) {
            u32 c = pci(d, 8);
            if (pci(d, 0) != 0xffffffff && c >> 24 == 3) {
                a = pci(d, 0x10) & ~15u;
                break;
            }
        }
        if (!a)
            a = 0xe0000000;
        bga = 1;
        video_set(w, h);
        lfb = (u32 *)a;
    } else if ((mbi[0] & (1 << 12)) && ((u8 *)mbi)[108] == 32 && ((u8 *)mbi)[109] == 1) {
        lfb = (u32 *)mbi[22];
        scrw = mbi[25];
        scrh = mbi[26];
        pitch = mbi[24] / 4;
    } else {
        klog("no 32-bit linear framebuffer");
        for (;;)
            __asm__("cli;hlt");
    }
    map_dev((u32)lfb, (bga ? 1920 * 1200 : pitch * scrh) * 4 + 0x400000);
    load_cr3(kernel_pd);
}

void reboot(void) {
    cli();
    for (int i = 0; i < 100000 && (inb(0x64) & 2); i++)
        ;
    outb(0x64, 0xfe);
    for (;;)
        __asm__("hlt");
}

void poweroff(void) {
    cli();
    outw(0x604, 0x2000);
    outw(0xb004, 0x2000);
    for (;;)
        __asm__("hlt");
}

static void big_message(const char *title, const char *b) {
    if (!lfb)
        return;
    surf s = {lfb, pitch, scrh, {0, 0, scrw, scrh}};
    int h = 80 + wrap(0, F_BODY, 24, 64, scrw - 48, b, 0);
    fill(&s, 0, 0, scrw, h, 0xc22a12);
    text(&s, F_TITLE, 24, 24, title, -1, 0xffffff);
    wrap(&s, F_BODY, 24, 64, scrw - 48, b, 0xffffff);
}

extern u8 _etext[];

static int trace(char *b, int cap, u32 bp) {
    int n = 0;
    b[0] = 0;
    for (int i = 0; i < 8 && n < cap - 12; i++) {
        int low = bp >= 0x100000 && bp < (u32)_end, st = bp >= KSBASE && bp < KSBASE + 0x400000;
        if ((!low && !st) || (bp & 3) || (st && !(ks_pt[(bp - KSBASE) >> 12] & 1)) ||
            (st && !(ks_pt[(bp + 4 - KSBASE) >> 12] & 1)))
            break;
        u32 *f = (u32 *)bp;
        if (f[1] < 0x100000 || f[1] >= (u32)_etext)
            break;
        n += snprintf_(b + n, cap - n, " %x", f[1]);
        bp = f[0];
    }
    return n;
}

static u32 fault_bp; // where to look when the stack itself was the problem

void panic(const char *f, ...) {
    cli();
    u32 bp;
    __asm__ volatile("mov %%ebp,%0" : "=r"(bp));
    static char b[900];
    char t[128];
    va_list a;
    va_start(a, f);
    int n = vsnprintf_(b, 400, f, a);
    va_end(a);
    klog("PANIC %s", b);
    if (!panicking) {
        panicking = 1;
        trace(t, sizeof t, fault_bp ? fault_bp : bp);
        klog("called from%s", t);
        n += snprintf_(b + n, 900 - n, "\n\nCalled from%s", t);
        big_message("Rookery stopped", b);
        const char *s = !disk_present() ? "There is no disk, so files made since it started are lost."
                        : !fs_dirty     ? "Your files were already saved."
                        : fs_save()     ? "I saved your files just now."
                                        : "I could not save the last changes to your files.";
        klog("%s", s);
        snprintf_(b + n, 900 - n, "\n\n%s\n\nPress R to restart.", s);
        big_message("Rookery stopped", b);
    }
    for (;;) // no interrupts from here on: ask the keyboard directly
        if ((inb(0x64) & 0x21) == 1 && inb(0x60) == 0x13)
            reboot();
}

// Runs on its own stack and task, because the usual one is what went wrong
static void double_fault(void) {
    fault_bp = tss.rest[12];
    panic("kernel stack overflow or double fault in %s: eip %x esp %x", cur ? cur->name : "boot", tss.rest[5],
          tss.rest[11]);
}

void interrupt(frame *f) {
    if (f->no >= 32 && f->no < 48) {
        if (f->no >= 40)
            outb(0xa0, 0x20);
        outb(0x20, 0x20);
        int q = f->no - 32;
        if (q == 0) {
            ticks++;
            if (!com2_present)
                goto t;
            com2_irq();
        t:;
        } else if (q == 1 || q == 12)
            ps2_drain();
        else if (q == 3)
            com2_irq();
        if (q == 0)
            sched_tick(f);
        return;
    }
    if (f->no == 128) {
        sti();
        syscall(f);
        cli();
        check_kill();
        if (need_resched) {
            need_resched = 0;
            schedule();
        }
        return;
    }
    u32 cr2;
    __asm__ volatile("mov %%cr2,%0" : "=r"(cr2));
    static const char *nm[] = {
        "divide error", "debug",          "nmi",         "breakpoint",       "overflow",
        "bounds",       "invalid opcode", "no fpu",      "double fault",     "",
        "bad tss",      "segment",        "stack fault", "protection fault", "page fault"};
    const char *w = f->no < 15 ? nm[f->no] : "exception";
    if ((f->cs & 3) && cur) {
        snprintf_(cur->err, sizeof cur->err, "%s at %x (address %x)", w, f->eip, cr2);
        klog("[%s] killed: %s", cur->name, cur->err);
        sti();
        app_crashed(cur);
        thread_exit();
    }
    panic("%s in %s: eip %x cr2 %x err %x", w, cur ? cur->name : "boot", f->eip, cr2, f->err);
}

void arch_init(u32 magic, u32 *mb) {
    uart(0x3f8, 0);
    outb(0x2ff, 0x5a);
    com2_present = inb(0x2ff) == 0x5a;
    mbi = mb;
    gdt[1] = seg(0, 0xfffff, 0x9a, 0xc);
    gdt[2] = seg(0, 0xfffff, 0x92, 0xc);
    gdt[3] = seg(0, 0xfffff, 0xfa, 0xc);
    gdt[4] = seg(0, 0xfffff, 0xf2, 0xc);
    tss.ss0 = 0x10;
    tss.iomap = sizeof tss;
    gdt[5] = seg((u32)&tss, sizeof tss - 1, 0x89, 0);
    gdt[6] = seg((u32)&tss_df, sizeof tss_df - 1, 0x89, 0);
    tss_df.ss0 = 0x10;
    tss_df.esp0 = (u32)df_stack + sizeof df_stack;
    tss_df.iomap = sizeof tss_df;
    tss_df.rest[4] = (u32)kernel_pd; // cr3, eip, eflags, then the registers
    tss_df.rest[5] = (u32)double_fault;
    tss_df.rest[6] = 2;
    tss_df.rest[11] = (u32)df_stack + sizeof df_stack - 16;
    for (int i = 15; i < 21; i++)
        tss_df.rest[i] = i == 16 ? 0x08 : 0x10;

    struct {
        u16 l;
        u32 b;
    } __attribute__((packed)) g = {sizeof gdt - 1, (u32)gdt}, d = {sizeof idt - 1, (u32)idt};

    gdt_flush(&g);
    for (int i = 0; i < 49; i++) {
        int v = i == 48 ? 128 : i;
        idt[v].lo = isr_table[i];
        idt[v].hi = isr_table[i] >> 16;
        idt[v].sel = 8;
        idt[v].fl = v == 128 ? 0xee : 0x8e;
    }
    idt[8].lo = idt[8].hi = 0;
    idt[8].sel = 0x30; // a task gate
    idt[8].fl = 0x85;
    __asm__ volatile("lidt %0" ::"m"(d));
    outb(0x20, 0x11);
    outb(0xa0, 0x11);
    outb(0x21, 32);
    outb(0xa1, 40);
    outb(0x21, 4);
    outb(0xa1, 2);
    outb(0x21, 1);
    outb(0xa1, 1);
    outb(0x21, 0xe0);
    outb(0xa1, 0xef); // irq 0-4, 12
    if (magic == 0x2badb002 && (mb[0] & 1))
        ram_bytes = (mb[2] + 1024) * 1024;
    else
        ram_bytes = 16u * 1024 * 1024 + (cmos(0x34) | cmos(0x35) << 8) * 65536u;
    if (magic == 0x2badb002 && (mb[0] & 4) && mb[4])
        strlcpy_(cmdline, (char *)mb[4], 256);
    u32 have = (ram_bytes + (1 << 20) - 1) >> 20;
    ram_bytes = min(ram_bytes, 256u << 20) & ~0x3fffffu;
    for (u32 a = 0; a < ram_bytes; a += 0x400000)
        kernel_pd[a >> 22] = a | 0x83;
    for (int i = 0; i < 1024; i++)
        low_pt[i] = i * 4096 | (i ? 3 : 0);
    kernel_pd[0] = (u32)low_pt | 3; // page 0 stays unmapped
    stack_init();
    u32 cr;
    __asm__ volatile("mov %%cr4,%0" : "=r"(cr));
    cr |= 0x10 | 0x600;
    __asm__ volatile("mov %0,%%cr4" ::"r"(cr));
    load_cr3(kernel_pd);
    __asm__ volatile("mov %%cr0,%0" : "=r"(cr));
    cr = (cr & ~4u) | 0x80010002u;
    __asm__ volatile("mov %0,%%cr0;fninit" ::"r"(cr));
    if (ram_bytes < 24u << 20) {
        gfx_init();
        video_init();
        klog("PANIC Rookery needs at least 24 MB of memory. This machine has %u MB.", have);
        snprintf_(
            cmdline, sizeof cmdline,
            "Rookery needs at least 24 MB of memory, and this machine has %u MB. Give the virtual machine "
            "more and start it again.",
            have);
        big_message("Not enough memory", cmdline);
        for (;;)
            __asm__("cli;hlt");
    }
    u32 h = ((u32)_end + 4095) & ~4095u, hs = clampi((ram_bytes - h) / 2, 16u << 20, 48u << 20) & ~4095u;
    heap_init(h, hs);
    pg_base = h + hs;
    pg_n = (ram_bytes - pg_base) / 4096;
    pg_map = kmalloc(pg_n);
    memset(pg_map, 0, pg_n);
    pg_free_n = pg_n;
    u32 dv = 1193182 / HZ;
    outb(0x43, 0x36);
    outb(0x40, dv);
    outb(0x40, dv >> 8);
    if (com2_present)
        uart(0x2f8, 1);
    ps2_init();
    rtc();
    ata_init();
    sti();
    u32 t = ticks;
    while (ticks == t)
        __asm__("hlt");
    u64 a = rdtsc();
    t = ticks;
    while (ticks - t < 5)
        __asm__("hlt");
    tsc_khz = max(1000u, (u32)((rdtsc() - a) / (5 * 1000 / HZ)));
    klog("rookery: %u MB ram, heap %u MB, tsc %u khz, disk %d, link %d", ram_bytes >> 20, hs >> 20, tsc_khz,
         disk, com2_present);
}
