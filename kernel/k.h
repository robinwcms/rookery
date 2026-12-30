// Rookery kernel - shared declarations
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <stdarg.h>
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef uint64_t u64; typedef int32_t i32; typedef int64_t i64;
#define min(a,b) ((a)<(b)?(a):(b))
#define max(a,b) ((a)>(b)?(a):(b))
#define clampi(x,l,h) max(l,min(x,h))
#define NEL(a) ((int)(sizeof(a)/sizeof*(a)))

// ---- lib.c
void *memcpy(void*,const void*,size_t); void *memmove(void*,const void*,size_t); void *memset(void*,int,size_t); int memcmp(const void*,const void*,size_t);
size_t strlen(const char*); int strcmp(const char*,const char*); int strncmp(const char*,const char*,size_t); int strcasecmp_(const char*,const char*);
char *strstr_(const char*,const char*); const char *strcasestr_(const char*,const char*); char *strchr_(const char*,int);
void strlcpy_(char*d,const char*s,int cap); void strlcat_(char*d,const char*s,int cap); int atoi_(const char*); int lower(int c);
int vsnprintf_(char*b,int cap,const char*f,va_list); int snprintf_(char*b,int cap,const char*f,...) __attribute__((format(printf,3,4)));
void klog(const char*f,...) __attribute__((format(printf,1,2)));
void *kmalloc(u32 n); void kfree(void*); char *kstrdup(const char*); char *kstrndup(const char*,int); u32 heap_used(void); u32 heap_total(void);
typedef struct {char*s;int len,cap;} sbuf; void sb_add(sbuf*,const char*,int); void sb_puts(sbuf*,const char*); void sb_f(sbuf*,const char*,...) __attribute__((format(printf,2,3)));
u32 rnd(void);
void panic(const char*f,...) __attribute__((noreturn,format(printf,1,2)));

// ---- arch.c
static inline void outb(u16 p,u8 v){__asm__ volatile("outb %0,%1"::"a"(v),"Nd"(p));}
static inline u8 inb(u16 p){u8 v;__asm__ volatile("inb %1,%0":"=a"(v):"Nd"(p));return v;}
static inline void outw(u16 p,u16 v){__asm__ volatile("outw %0,%1"::"a"(v),"Nd"(p));}
static inline u16 inw(u16 p){u16 v;__asm__ volatile("inw %1,%0":"=a"(v):"Nd"(p));return v;}
static inline void outl(u16 p,u32 v){__asm__ volatile("outl %0,%1"::"a"(v),"Nd"(p));}
static inline u32 inl(u16 p){u32 v;__asm__ volatile("inl %1,%0":"=a"(v):"Nd"(p));return v;}
static inline u64 rdtsc(void){u64 v;__asm__ volatile("rdtsc":"=A"(v));return v;}
#define cli() __asm__ volatile("cli")
#define sti() __asm__ volatile("sti")
typedef struct {u32 gs,fs,es,ds,edi,esi,ebp,esp_,ebx,edx,ecx,eax,no,err,eip,cs,eflags,esp,ss;} frame;
#define HZ 100
extern volatile u32 ticks; u32 ms_now(void); u32 us_since(u64 tsc0);
void arch_init(u32 magic,u32*mb); void set_kstack(u32 esp0);
extern u32 ram_bytes; extern char cmdline[256]; extern u32 boot_epoch; u32 now_epoch(void); void set_epoch(u32 local);
extern u32 *lfb; extern int scrw,scrh,pitch; void video_init(void);
void com1_putc(char); int com2_get(void); void com2_write(const char*,int); extern int com2_present;
int kbd_get(void); int mouse_get(int*dx,int*dy,int*btn,int*wheel);   // kbd_get: ascii or K_*
enum {K_UP=256,K_DOWN,K_LEFT,K_RIGHT,K_HOME,K_END,K_PGUP,K_PGDN,K_DEL,K_F1}; extern u8 keydown[512]; extern int ctrl_down;
int disk_present(void); int disk_rw(u32 lba,void*buf,int sectors,int write); void reboot(void); void poweroff(void);
u32 *pd_new(void); void pd_free(u32*pd); int map_user(u32*pd,u32 va,int writable); int user_ok(u32 va,u32 len); void load_cr3(u32*);
extern u32 kernel_pd[1024]; u32 pages_free(void); u32 pages_total(void);

// ---- proc.c
#define UBASE 0x40000000u
#define UHEAP 0x44000000u
#define USTACK 0x5fff0000u
#define UEND 0x60000000u
#define PROC_QUOTA (16<<20)
#define NTHREAD 40
enum {T_FREE,T_READY,T_RUN,T_SLEEP,T_ZOMBIE};
struct win;
typedef struct thread {
  int state,id,user,kill,paused; char name[32]; u32 esp; u8*kstack; u32*pd; u32 wake;
  u64 vrt; u64 run_us; int weight;                       // fair-share scheduling
  char*script; u32 heap_end; u32 mem; struct win*win; u32 started;
  int ev[64][3]; int evh,evt; u32 last_show; char err[160]; int errline;
  // what the Warden has learned about this process
  u32 w_hist[16]; int w_n; u64 w_lastus; int w_cpu; int w_hot; int w_told; int w_trust;
  u8 fx[512+16];
} thread;
extern thread th[NTHREAD]; extern thread*cur;
thread *kthread(const char*name,void(*fn)(void*),void*arg,int weight); thread *spawn(const char*name,const char*script);
void schedule(void); void yield(void); void sleep_ms(u32); void thread_exit(void) __attribute__((noreturn)); void wake(thread*); void proc_init(void);
void sched_start(void) __attribute__((noreturn)); thread *find_proc(const char*name); void send_event(thread*,int type,int a,int b); void check_kill(void); void sched_tick(frame*);
void syscall(frame*); extern u32 idle_pct;

// ---- fs.c
#define MAXF 128
typedef struct {char name[48]; char*data; int len; u32 mtime; char by[16]; int used;} file;
extern file files[MAXF]; extern int fs_dirty; extern u32 fs_saved_at; extern int fs_seq;
file *f_find(const char*name); file *f_resolve(const char*name); int f_write(const char*name,const char*data,int len,const char*by); int f_delete(const char*name); int f_rename(const char*a,const char*b);
int fs_load(void); int fs_save(void); int f_count(void); int f_search(const char*q,int*idx,int*score,int cap); int name_ok(const char*);
typedef struct {u32 when; char who[16],tool[20],arg[64],note[64]; int status; int undo; char name[48],old[48]; char*data; int len; char by[16];} jent; // undo:0 none 1 restore content 2 delete created 3 rename back
enum {J_OK,J_DENIED,J_FAILED,J_UNDONE};
#define NJ 128
extern jent jr[NJ]; extern int jn; jent *j_add(const char*who,const char*tool,const char*arg); jent *j_at(int back); int j_undo(char*msg,int cap);

// ---- brain.c
enum {I_OPEN,I_CLOSE,I_LIST,I_READ,I_WRITE,I_APPEND,I_DELETE,I_RENAME,I_SEARCH,I_PROCS,I_STATUS,I_UNDO,I_REMIND,I_AGENT,I_UNAGENT,I_SKY,I_JOURNAL,I_HELP,I_GREET,I_CALC,I_TIME,I_FIX,I_MAKE,I_OTHER,I_ABOUT,I_THANKS,I_BOOST,I_SLOW,I_N};
enum {S_O,S_NAME,S_NAME2,S_TEXT,S_QUERY,S_NUM,S_UNIT,S_N};
typedef struct {int intent; float conf; char slot[S_N][256]; u32 us;} thought;
int brain_init(void); void brain_think(const char*text,thought*out); extern const char*intent_name[I_N]; int brain_pct(const thought*);

// ---- gfx.c
typedef struct {int x0,y0,x1,y1;} rect;
typedef struct {u32*px;int w,h;rect clip;} surf;
enum {F_BODY,F_BOLD,F_TITLE,F_MONO,F_SMALL,F_N};
void fill(surf*,int x,int y,int w,int h,u32 c); void frame_rect(surf*,int x,int y,int w,int h,int t,u32 c); void disc(surf*,int cx,int cy,int r,u32 c); void ring(surf*,int cx,int cy,int r,u32 c);
void round_fill(surf*,int x,int y,int w,int h,int r,u32 c); void line(surf*,int x0,int y0,int x1,int y1,int t,u32 c); void sprite(surf*,int id,int x,int y,u32 c,int flip);
int text(surf*,int f,int x,int y,const char*s,int n,u32 c); int text_w(int f,const char*s,int n); int font_h(int f); int font_asc(int f);
int wrap(surf*s,int f,int x,int y,int w,const char*str,u32 c);         // draws if s!=0, returns height
int wrap_next(int f,int w,const char**p,int*n); void blit(surf*d,int x,int y,surf*s,int dw,int dh); void gfx_init(void); extern const int sprite_w[],sprite_h[];
void hline16(surf*,int(*)(int),u32); rect r_int(rect,rect); rect r_uni(rect,rect); static inline int r_empty(rect r){return r.x0>=r.x1||r.y0>=r.y1;}

// ---- ui.c
enum {W_APP,W_FILES,W_EDIT,W_ACT,W_JOUR};
typedef struct win {int used,kind,x,y,w,h,min; char title[48]; thread*owner; surf s; int scroll,cur; char fname[48]; char*buf; int blen,bcap,dirty; int z; int mx,my,mdown; int sel;} win;
void ui_init(void); void ui_thread(void*); void ui_dirty(void); void ui_dirty_rect(int,int,int,int);
win *win_open(int kind,const char*title,int cw,int ch,thread*owner); void win_close(win*); win *win_find(int kind,const char*fname); void win_raise(win*); void open_editor(const char*fname); void win_present(win*);
enum {C_USER,C_SAY,C_STEP,C_CARD,C_NOTE,C_CHIPS};
typedef struct {int kind; char who[16]; char tag[40]; char*text; int id; char yes[24],no[24]; int answer; int bad;} citem;  // answer 0 pending 1 yes 2 no 3 expired
int chat(int kind,const char*who,const char*tag,const char*fmt,...) __attribute__((format(printf,4,5))); citem *chat_get(int id); void chat_append(int id,const char*more); void chat_set(int id,const char*t); void chat_clear(void);
int ask_user(const char*who,const char*yes,const char*no,const char*fmt,...) __attribute__((format(printf,4,5)));   // blocks; 1 = yes
int sky_set(const char*name); extern char sky_name[12]; void ui_pointer(int x,int y,int b); void ui_wheel(int d); void ui_key(int c); void ui_paste(const char*,int);

// ---- agents.c
enum {CAP_READ=1,CAP_WRITE=2,CAP_DELETE=4,CAP_RUN=8,CAP_SYSTEM=16,CAP_TELL=32,CAP_SPAWN=64,CAP_ALL=127};
enum {A_IDLE,A_THINK,A_ACT,A_WAIT};
#define NAGENT 10
typedef struct agent {int used,core; char name[16],role[40]; int caps; int state; char status[64]; u32 state_at; int attended; int acts,thoughts; u32 period_s,next; char task[160]; int busy; int once;} agent;
extern agent ag[NAGENT]; void agents_init(void); void agent_state(agent*,int st,const char*fmt,...) __attribute__((format(printf,3,4)));
void rook_hear(const char*line); void rook_answer_proc(thread*,const char*q,char*out,int cap); void app_crashed(thread*); void link_pump(void); extern int link_up; extern char link_label[32]; extern int host_pointer;
agent *agent_named(const char*); void link_event(const char*what);
