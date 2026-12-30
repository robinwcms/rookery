#include "k.h"

void *memcpy(void *d, const void *s, size_t n) {
    void *r = d;
    size_t w = n >> 2;
    __asm__ volatile("rep movsl" : "+D"(d), "+S"(s), "+c"(w)::"memory");
    n &= 3;
    __asm__ volatile("rep movsb" : "+D"(d), "+S"(s), "+c"(n)::"memory");
    return r;
}

void *memset(void *d, int c, size_t n) {
    void *r = d;
    __asm__ volatile("rep stosb" : "+D"(d), "+c"(n) : "a"(c) : "memory");
    return r;
}

void *memmove(void *d, const void *s, size_t n) {
    if ((u8 *)d <= (u8 *)s || (u8 *)d >= (u8 *)s + n)
        return memcpy(d, s, n);
    u8 *a = (u8 *)d + n;
    const u8 *b = (const u8 *)s + n;
    while (n--)
        *--a = *--b;
    return d;
}

int memcmp(const void *a, const void *b, size_t n) {
    const u8 *x = a, *y = b;
    for (; n--; x++, y++)
        if (*x != *y)
            return *x - *y;
    return 0;
}

size_t strlen(const char *s) {
    size_t n = 0;
    while (s[n])
        n++;
    return n;
}

int strcmp(const char *a, const char *b) {
    while (*a && *a == *b)
        a++, b++;
    return (u8)*a - (u8)*b;
}

int strncmp(const char *a, const char *b, size_t n) {
    while (n && *a && *a == *b)
        a++, b++, n--;
    return n ? (u8)*a - (u8)*b : 0;
}

int lower(int c) {
    c = (u8)c;
    return (c >= 'A' && c <= 'Z') || (c >= 0xc0 && c <= 0xde && c != 0xd7) ? c + 32 : c;
}

int strcasecmp_(const char *a, const char *b) {
    while (*a && lower(*a) == lower(*b))
        a++, b++;
    return lower(*a) - lower(*b);
}

char *strstr_(const char *h, const char *n) {
    size_t l = strlen(n);
    for (; *h; h++)
        if (!strncmp(h, n, l))
            return (char *)h;
    return l ? 0 : (char *)h;
}

const char *strcasestr_(const char *h, const char *n) {
    for (; *h; h++) {
        int i = 0;
        while (n[i] && lower(h[i]) == lower(n[i]))
            i++;
        if (!n[i])
            return h;
    }
    return 0;
}

char *strchr_(const char *s, int c) {
    for (; *s; s++)
        if (*s == c)
            return (char *)s;
    return 0;
}

void strlcpy_(char *d, const char *s, int cap) {
    int i = 0;
    for (; i < cap - 1 && s[i]; i++)
        d[i] = s[i];
    d[i] = 0;
}

void strlcat_(char *d, const char *s, int cap) {
    int n = strlen(d);
    if (n < cap)
        strlcpy_(d + n, s, cap - n);
}

int atoi_(const char *s) {
    int n = 0, g = 1;
    while (*s == ' ')
        s++;
    if (*s == '-')
        g = -1, s++;
    while (*s >= '0' && *s <= '9' && n < 100000000)
        n = n * 10 + *s++ - '0';
    return n * g;
}

// %d %u %x %s %c %% with width, '-' and zero padding, and %.*s
int vsnprintf_(char *b, int cap, const char *f, va_list ap) {
    int n = 0;
#define P(ch)                                                                                                \
    do {                                                                                                     \
        char _c = (ch);                                                                                      \
        if (n < cap - 1)                                                                                     \
            b[n] = _c;                                                                                       \
        n++;                                                                                                 \
    } while (0)
    for (; *f; f++) {
        if (*f != '%') {
            P(*f);
            continue;
        }
        f++;
        int left = 0, z = 0, w = 0, pr = -1;
        if (*f == '-')
            left = 1, f++;
        if (*f == '0')
            z = 1, f++;
        while (*f >= '0' && *f <= '9')
            w = w * 10 + *f++ - '0';
        if (*f == '.') {
            f++;
            if (*f == '*')
                pr = va_arg(ap, int), f++;
            else {
                pr = 0;
                while (*f >= '0' && *f <= '9')
                    pr = pr * 10 + *f++ - '0';
            }
        }
        while (*f == 'l' || *f == 'z')
            f++;
        char t[16];
        const char *s = t;
        int l = 0;
        if (*f == 'd' || *f == 'u' || *f == 'x') {
            u32 v = va_arg(ap, u32);
            int neg = 0;
            if (*f == 'd' && (i32)v < 0)
                neg = 1, v = -v;
            u32 base = *f == 'x' ? 16 : 10;
            char *q = t + 15;
            *q = 0;
            do
                *--q = "0123456789abcdef"[v % base];
            while (v /= base);
            if (neg)
                *--q = '-';
            s = q;
            l = t + 15 - q;
        } else if (*f == 's') {
            s = va_arg(ap, const char *);
            if (!s)
                s = "(null)";
            while (s[l] && (pr < 0 || l < pr))
                l++;
        } else if (*f == 'c') {
            t[0] = va_arg(ap, int);
            t[1] = 0;
            l = 1;
        } else {
            t[0] = *f;
            l = 1;
        }
        if (!left)
            for (int i = l; i < w; i++)
                P(z ? '0' : ' ');
        for (int i = 0; i < l; i++)
            P(s[i]);
        if (left)
            for (int i = l; i < w; i++)
                P(' ');
    }
    if (cap > 0)
        b[min(n, cap - 1)] = 0;
    return min(n, cap - 1);
}

int snprintf_(char *b, int cap, const char *f, ...) {
    va_list a;
    va_start(a, f);
    int n = vsnprintf_(b, cap, f, a);
    va_end(a);
    return n;
}

void klog(const char *f, ...) {
    char b[512];
    va_list a;
    va_start(a, f);
    vsnprintf_(b, 512, f, a);
    va_end(a);
    for (char *p = b; *p; p++)
        com1_putc(*p);
    com1_putc('\n');
}

// first-fit heap with coalescing
typedef struct blk {
    u32 size;
    struct blk *next;
} blk;

extern u8 _end[];
static blk *freel;
static u32 used_, total_;

void heap_init(u32 start, u32 size) {
    freel = (blk *)start;
    freel->size = size;
    freel->next = 0;
    total_ = size;
}

static void *take(u32 n) {
    n = (n + 8 + 15) & ~15;
    for (blk **p = &freel; *p; p = &(*p)->next)
        if ((*p)->size >= n) {
            blk *b = *p;
            if (b->size - n >= 32) {
                blk *r = (blk *)((u8 *)b + n);
                r->size = b->size - n;
                r->next = b->next;
                *p = r;
                b->size = n;
            } else
                *p = b->next;
            used_ += b->size;
            b->next = (blk *)0xa110ca7e;
            return (u8 *)b + 8;
        }
    return 0;
}

void *kmalloc(u32 n) {
    void *p = n < 0x10000000 ? take(n) : 0;
    if (!p)
        panic("kernel heap exhausted (%u bytes wanted)", n);
    return p;
}

// Leaves some room, so that a person or program can never use up what the kernel itself needs.
void *kmalloc_try(u32 n) {
    return n < total_ && used_ + n + (1 << 20) < total_ ? take(n) : 0;
}

void kfree(void *v) {
    if (!v)
        return;
    blk *b = (blk *)((u8 *)v - 8);
    if (b->next != (blk *)0xa110ca7e)
        panic("kfree: bad pointer %x", (u32)v);
    used_ -= b->size;
    blk **p = &freel;
    while (*p && *p < b)
        p = &(*p)->next;
    b->next = *p;
    *p = b;
    if (b->next && (u8 *)b + b->size == (u8 *)b->next) {
        b->size += b->next->size;
        b->next = b->next->next;
    }
    if (p != &freel) {
        blk *a = (blk *)((u8 *)p - offsetof(blk, next));
        if ((u8 *)a + a->size == (u8 *)b) {
            a->size += b->size;
            a->next = b->next;
        }
    }
}

u32 heap_used(void) {
    return used_;
}

u32 heap_total(void) {
    return total_;
}

char *kstrndup(const char *s, int n) {
    char *d = kmalloc(n + 1);
    memcpy(d, s, n);
    d[n] = 0;
    return d;
}

char *kstrdup(const char *s) {
    return kstrndup(s, strlen(s));
}

void sb_add(sbuf *b, const char *s, int n) {
    if (b->len + n + 1 > b->cap) {
        int c = max(256, (b->len + n + 1) * 3 / 2);
        char *d = kmalloc(c);
        memcpy(d, b->s, b->len);
        if (b->s)
            kfree(b->s);
        b->s = d;
        b->cap = c;
    }
    memcpy(b->s + b->len, s, n);
    b->len += n;
    b->s[b->len] = 0;
}

void sb_puts(sbuf *b, const char *s) {
    sb_add(b, s, strlen(s));
}

void sb_f(sbuf *b, const char *f, ...) {
    char t[1024];
    va_list a;
    va_start(a, f);
    int n = vsnprintf_(t, 1024, f, a);
    va_end(a);
    sb_add(b, t, n);
}

static u32 rs;

u32 rnd(void) {
    if (!rs)
        rs = (u32)rdtsc() | 1;
    rs ^= rs << 13;
    rs ^= rs >> 17;
    rs ^= rs << 5;
    return rs;
}
