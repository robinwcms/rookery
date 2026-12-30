// Rookery kernel - shared declarations
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <stdarg.h>
typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;
typedef int32_t i32;
typedef int64_t i64;
#define min(a, b) ((a) < (b) ? (a) : (b))
#define max(a, b) ((a) > (b) ? (a) : (b))
#define clampi(x, l, h) max(l, min(x, h))
#define NEL(a) ((int)(sizeof(a) / sizeof *(a)))

// ---- lib.c
void *memcpy(void *, const void *, size_t);
void *memmove(void *, const void *, size_t);
void *memset(void *, int, size_t);
int memcmp(const void *, const void *, size_t);
size_t strlen(const char *);
int strcmp(const char *, const char *);
int strncmp(const char *, const char *, size_t);
int strcasecmp_(const char *, const char *);
char *strstr_(const char *, const char *);
const char *strcasestr_(const char *, const char *);
char *strchr_(const char *, int);
void strlcpy_(char *d, const char *s, int cap);
void strlcat_(char *d, const char *s, int cap);
int atoi_(const char *);
int lower(int c);
int vsnprintf_(char *b, int cap, const char *f, va_list);
int snprintf_(char *b, int cap, const char *f, ...) __attribute__((format(printf, 3, 4)));
void klog(const char *f, ...) __attribute__((format(printf, 1, 2)));
void *kmalloc(u32 n);     // for the kernel's own fixed needs: stops the machine when nothing is left
void *kmalloc_try(u32 n); // for sizes a person or program controls: returns 0
void kfree(void *);
char *kstrdup(const char *);
char *kstrndup(const char *, int);
u32 heap_used(void);
u32 heap_total(void);

typedef struct {
    char *s;
    int len, cap;
} sbuf;

void sb_add(sbuf *, const char *, int);
void sb_puts(sbuf *, const char *);
void sb_f(sbuf *, const char *, ...) __attribute__((format(printf, 2, 3)));
u32 rnd(void);
void panic(const char *f, ...) __attribute__((noreturn, format(printf, 1, 2)));

// ---- arch.c
static inline void outb(u16 p, u8 v) {
    __asm__ volatile("outb %0,%1" ::"a"(v), "Nd"(p));
}

static inline u8 inb(u16 p) {
    u8 v;
    __asm__ volatile("inb %1,%0" : "=a"(v) : "Nd"(p));
    return v;
}

static inline void outw(u16 p, u16 v) {
    __asm__ volatile("outw %0,%1" ::"a"(v), "Nd"(p));
}

static inline u16 inw(u16 p) {
    u16 v;
    __asm__ volatile("inw %1,%0" : "=a"(v) : "Nd"(p));
    return v;
}

static inline void outl(u16 p, u32 v) {
    __asm__ volatile("outl %0,%1" ::"a"(v), "Nd"(p));
}

static inline u32 inl(u16 p) {
    u32 v;
    __asm__ volatile("inl %1,%0" : "=a"(v) : "Nd"(p));
    return v;
}

static inline u64 rdtsc(void) {
    u64 v;
    __asm__ volatile("rdtsc" : "=A"(v));
    return v;
}

#define cli() __asm__ volatile("cli")
#define sti() __asm__ volatile("sti")

typedef struct {
    u32 gs, fs, es, ds, edi, esi, ebp, esp_, ebx, edx, ecx, eax, no, err, eip, cs, eflags, esp, ss;
} frame;

#define HZ 100
extern volatile u32 ticks;
u32 ms_now(void);
u32 us_since(u64 tsc0);
void arch_init(u32 magic, u32 *mb);
void set_kstack(u32 esp0);
extern u32 ram_bytes;
extern char cmdline[256];
u32 now_epoch(void);
void set_epoch(u32 local);
extern int zone_min;     // minutes added to the hardware clock
extern int clock_synced; // the host has told us the time
extern u32 *lfb;
extern int scrw, scrh, pitch;
void video_init(void);
int video_set(int w, int h);
void com1_putc(char);
int com2_get(void);
void com2_write(const char *, int);
extern int com2_present;
int kbd_get(void);
int mouse_get(int *dx, int *dy, int *btn, int *wheel); // kbd_get: ascii or K_*

enum { K_UP = 256, K_DOWN, K_LEFT, K_RIGHT, K_HOME, K_END, K_PGUP, K_PGDN, K_DEL, K_F1 };

extern u8 keydown[512];
extern int ctrl_down;
int disk_present(void);
u32 disk_sectors(void);
extern int panicking;
void stack_init(void);
u8 *kstack_of(int slot);
#define KSTACK 16384
int disk_rw(u32 lba, void *buf, int sectors, int write);
void reboot(void);
void poweroff(void);
u32 *pd_new(void);
void pd_free(u32 *pd);
int map_user(u32 *pd, u32 va, int writable);
int user_ok(u32 va, u32 len);
void load_cr3(u32 *);
extern u32 kernel_pd[1024];
u32 pages_free(void);
u32 pages_total(void);

// ---- proc.c
#define UBASE 0x40000000u
#define UHEAP 0x44000000u
#define USTACK 0x5fff0000u
#define UEND 0x60000000u
#define PROC_QUOTA (16 << 20)
#define NTHREAD 40

enum { T_FREE, T_READY, T_RUN, T_SLEEP, T_ZOMBIE };
struct win;

typedef struct thread {
    int state, id, user, kill, paused;
    char name[32];
    u32 esp;
    u8 *kstack;
    u32 *pd;
    u32 wake;
    u64 vrt;
    u64 run_us;
    int weight; // fair-share scheduling
    char *script;
    u32 heap_end;
    u32 mem;
    struct win *win;
    u32 started;
    int ev[64][3];
    int evh, evt;
    u32 last_show;
    char err[160];
    int errline;
    // what the Warden has learned about this process
    u32 w_hist[16];
    int w_n;
    u64 w_lastus;
    int w_cpu;
    int w_hot;
    int w_told;
    int w_trust;
    int w_card;
    // the larger model
    int asks, ask_ok; // requests so far, 1 allowed, 2 refused
    u32 ask_at;
    int ask_n;
    u8 fx[512 + 16];
} thread;

extern thread th[NTHREAD];
extern thread *cur;
thread *kthread(const char *name, void (*fn)(void *), void *arg, int weight);
thread *spawn(const char *name, const char *script);
void schedule(void);
void yield(void);
void sleep_ms(u32);
void thread_exit(void) __attribute__((noreturn));
void wake(thread *);
void proc_init(void);
void sched_start(void) __attribute__((noreturn));
thread *find_proc(const char *name);
void send_event(thread *, int type, int a, int b);
void check_kill(void);
void sched_tick(frame *);
extern volatile int need_resched;
void syscall(frame *);
extern u32 idle_pct;

// ---- fs.c
#define MAXF 128

typedef struct {
    char name[48];
    char *data;
    int len;
    u32 mtime;
    char by[16];
    int used;
    int shipped; // the same as the copy inside the kernel
} file;

#define SLOT_SECT 4096
#define FS_MAX ((SLOT_SECT - 1) * 512u) // bytes one snapshot can hold

// What is on the disk. Only up to D_BLANK may it be written.
enum { D_NONE, D_OURS, D_BLANK, D_FOREIGN, D_DAMAGED, D_NEWER, D_LEAVE };

extern int disk_state;
extern int fs_older;       // the newest snapshot was unreadable, an older one was loaded
extern const char *fs_why; // why the last save failed
u32 adler(const void *, u32);
u32 fs_size(file *skip);
int fs_claim(void);
int f_is_shipped(const char *);
int f_original(const char *name, const char **data, int *len);
int prog_name_ok(const char *);

extern file files[MAXF];
extern int fs_dirty;
extern u32 fs_saved_at;
extern int fs_seq;
file *f_find(const char *name);
file *f_resolve(const char *name);
int f_write(const char *name, const char *data, int len, const char *by);
int f_delete(const char *name);
int f_rename(const char *a, const char *b);
int fs_load(void);
int fs_save(void);
int f_count(void);
int f_search(const char *q, int *idx, int *score, int cap);
int name_ok(const char *);

typedef struct {
    u32 when;
    char who[16], tool[20], arg[64], note[64];
    int status;
} jent;

enum { J_OK, J_DENIED, J_FAILED, J_UNDONE, J_ASKED };

#define NJ 128
extern jent jr[NJ];
extern int jn;
jent *j_add(const char *who, const char *tool, const char *arg);
jent *j_at(int back);
jent *j_get(int id);

// ---- undo.c
enum { U_FILE, U_RENAME, U_SKY, U_AGENT };

typedef struct {
    int id, kind, user, jid;
    u32 pid;    // the program that did it, or the serial number of an agent
    int undone; // order in which it was undone, 0 if it wasn't
    int exists; // whether there was something before
    int len;
    u32 when, post; // post: what the file looked like right after
    char who[16], tool[20], by[16], name[48], old[48];
    char *data;
} urec;

typedef struct {
    const char *who, *tool;
    int user; // the user asked for it
    u32 pid;
    int jid;
} uctx;

int uf_write(const uctx *, const char *name, const char *data, int len);
int uf_rename(const uctx *, const char *a, const char *b);
int uf_touched(const char *name, u32 pid);
void u_sky(const uctx *, const char *was, const char *is);
void u_cannot(const char *what);
int undo_last(char *m, int cap, int sure);
int redo_last(char *m, int cap);
u32 undo_pack(char *o, u32 cap);
void undo_unpack(const char *p, u32 n);

// ---- brain.c
enum {
    I_OPEN,
    I_CLOSE,
    I_LIST,
    I_READ,
    I_WRITE,
    I_APPEND,
    I_DELETE,
    I_RENAME,
    I_SEARCH,
    I_PROCS,
    I_STATUS,
    I_UNDO,
    I_REMIND,
    I_AGENT,
    I_UNAGENT,
    I_SKY,
    I_JOURNAL,
    I_HELP,
    I_GREET,
    I_CALC,
    I_TIME,
    I_FIX,
    I_MAKE,
    I_OTHER,
    I_ABOUT,
    I_THANKS,
    I_BOOST,
    I_SLOW,
    I_N
};

enum { S_O, S_NAME, S_NAME2, S_TEXT, S_QUERY, S_NUM, S_UNIT, S_N };

typedef struct {
    int intent;
    float conf;
    char slot[S_N][256];
    u32 us;
    int cut; // the sentence was longer than the model can take in
} thought;

int brain_init(void);
void brain_think(const char *text, thought *out);
extern const char *intent_name[I_N];
int brain_pct(const thought *);
int sum_line(const char *s, char *o, int cap); // 1 answered, -1 divides by zero, 0 not a sum

// ---- gfx.c
typedef struct {
    int x0, y0, x1, y1;
} rect;

typedef struct {
    u32 *px;
    int w, h;
    rect clip;
} surf;

enum { F_BODY, F_BOLD, F_TITLE, F_MONO, F_SMALL, F_N };

void fill(surf *, int x, int y, int w, int h, u32 c);
void frame_rect(surf *, int x, int y, int w, int h, int t, u32 c);
void disc(surf *, int cx, int cy, int r, u32 c);
void ring(surf *, int cx, int cy, int r, u32 c);
void round_fill(surf *, int x, int y, int w, int h, int r, u32 c);
void line(surf *, int x0, int y0, int x1, int y1, int t, u32 c);
void sprite(surf *, int id, int x, int y, u32 c, int flip);
int text(surf *, int f, int x, int y, const char *s, int n, u32 c);
int text_w(int f, const char *s, int n);
int font_h(int f);
int font_asc(int f);
int wrap(surf *s, int f, int x, int y, int w, const char *str, u32 c); // draws if s!=0, returns height
int wrap_next(int f, int w, const char **p, int *n);
void blit(surf *d, int x, int y, surf *s, int dw, int dh);
void gfx_init(void);
extern const int sprite_w[], sprite_h[];
void hline16(surf *, int (*)(int), u32);
rect r_int(rect, rect);
rect r_uni(rect, rect);

static inline int r_empty(rect r) {
    return r.x0 >= r.x1 || r.y0 >= r.y1;
}

// ---- ui.c
enum { W_APP, W_FILES, W_EDIT, W_ACT, W_JOUR };

typedef struct win {
    int used, kind, x, y, w, h, min;
    char title[48];
    thread *owner;
    surf s;
    int scroll, cur;
    char fname[48];
    char *buf;
    int blen, bcap, dirty;
    char *base; // the file as the editor last saw it
    int baselen;
    struct edit *undo; // for Ctrl+Z
    int un, serial;
    int z;
    int mx, my, mdown;
    int sel;
} win;

void ui_init(void);
void ui_thread(void *);
void ui_dirty(void);
void ui_dirty_rect(int, int, int, int);
win *win_open(int kind, const char *title, int cw, int ch, thread *owner);
int win_close(win *); // 0 if it stays open because its changes could not be saved
win *win_find(int kind, const char *fname);
void win_raise(win *);
void win_show(win *, int focus);
int open_editor(const char *fname, int focus);
int ui_focused(const win *);
void ui_file_changed(const char *name, const char *renamed);
int ui_save_all(void); // 0 if an open note could not be saved
int ui_unsaved(void);
void ui_resize(int w, int h);
void ui_say_all(void);
void link_say(int kind, const char *who, const char *text); // for screen readers
void ui_off(const char *title, const char *line);
void win_present(win *);

enum { C_USER, C_SAY, C_STEP, C_CARD, C_NOTE, C_CHIPS };

typedef struct {
    int kind;
    char who[16];
    char tag[40];
    char *text;
    int id;
    char yes[24], no[24];
    int answer;
    int bad;
} citem;

enum { ANS_NONE, ANS_YES, ANS_NO, ANS_LATE, ANS_CANCEL };

int chat(int kind, const char *who, const char *tag, const char *fmt, ...)
    __attribute__((format(printf, 4, 5)));
citem *chat_get(int id);
int card(const char *who, const char *yes, const char *no,
         const char *text); // shows a question, returns its id
int card_pending(void);     // newest unanswered card, or 0
void card_answer(int id, int ans);
int ask_user(const char *who, const char *yes, const char *no, const char *fmt, ...)
    __attribute__((format(printf, 4, 5))); // blocks; 1 = yes
int sky_set(const char *name);
int sky_choose(const char *name); // and remembers it
extern char sky_name[12];
void ui_pointer(int x, int y, int b);
void ui_wheel(int d);
void ui_key(int c);
void ui_keys(const char *, int);
void ui_paste(const char *, int);

// ---- agents.c
enum {
    CAP_READ = 1,
    CAP_WRITE = 2,
    CAP_DELETE = 4,
    CAP_RUN = 8,
    CAP_SYSTEM = 16,
    CAP_TELL = 32,
    CAP_SPAWN = 64,
    CAP_ALL = 127
};

enum { A_IDLE, A_THINK, A_ACT, A_WAIT };

#define NAGENT 28

typedef struct agent {
    int used, core;
    char name[16], role[40];
    int caps;
    int state;
    char status[64];
    u32 state_at;
    int attended;
    int acts, thoughts;
    u32 period_s, next; // next: seconds, on the same clock as now_epoch()
    int fixed;          // next is a time of day, so it doesn't move when the clock is set
    int tell;           // only says its text; no thinking
    u32 serial;
    char task[200];
    char last[64]; // the last trouble it reported
    int busy;
    int waits; // the larger model is working for it and wants to know how a question ends
    int once;
} agent;

extern agent ag[NAGENT];
void agents_init(void);
void agent_state(agent *, int st, const char *fmt, ...) __attribute__((format(printf, 3, 4)));
void rook_hear(const char *line);
void rook_answer_proc(thread *, const char *q, char *out, int cap);
void app_crashed(thread *);
void link_pump(void);
extern int link_up;
extern char link_label[32];
extern int host_pointer;
agent *agent_named(const char *);
void link_event(const char *what);
void prog_changed(const char *file);
int prog_may(thread *, const char *file, int write);
int agent_restore(u32 serial, int back);
int agent_there(u32 serial, int dismissed);
void u_agent(const uctx *, agent *, int gone);
void clock_moved(i32 by);
int settings_get(const char *key, char *out, int cap);
void settings_set(const char *key, const char *value);
