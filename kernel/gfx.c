#include "k.h"
extern u8 font_bin[];

typedef struct {
    u32 off;
    signed char x, y;
    u8 w, h;
    u16 adv, pad;
} glyph;

typedef struct {
    int asc, h;
    glyph g[191]; // 32 to 126, then 160 to 255
} font;

static font *fo;
static u8 *px;

typedef struct {
    u32 w, h, off;
} spr;

static spr *sp;

void gfx_init(void) {
    fo = (font *)(font_bin + 8);
    u32 *n = (u32 *)(fo + F_N);
    if (*(u32 *)(font_bin + 4) != F_N)
        panic("font pack mismatch");
    sp = (spr *)(n + 1);
    px = (u8 *)(sp + *n);
}

rect r_int(rect a, rect b) {
    return (rect){max(a.x0, b.x0), max(a.y0, b.y0), min(a.x1, b.x1), min(a.y1, b.y1)};
}

rect r_uni(rect a, rect b) {
    if (r_empty(a))
        return b;
    if (r_empty(b))
        return a;
    return (rect){min(a.x0, b.x0), min(a.y0, b.y0), max(a.x1, b.x1), max(a.y1, b.y1)};
}

static inline u32 mix(u32 d, u32 s, u32 a) {
    a += a >> 7;
    u32 r = ((d & 0xff00ff) * (256 - a) + (s & 0xff00ff) * a) >> 8 & 0xff00ff,
        g = ((d & 0xff00) * (256 - a) + (s & 0xff00) * a) >> 8 & 0xff00;
    return r | g;
}

void fill(surf *s, int x, int y, int w, int h, u32 c) {
    if (w <= 0 || h <= 0 || w > 20000 || h > 20000)
        return;
    rect r = r_int(s->clip, (rect){x, y, x + w, y + h});
    if (r_empty(r))
        return;
    for (int j = r.y0; j < r.y1; j++) {
        void *d = s->px + j * s->w + r.x0;
        u32 n = r.x1 - r.x0;
        __asm__ volatile("rep stosl" : "+D"(d), "+c"(n) : "a"(c) : "memory");
    }
}

void frame_rect(surf *s, int x, int y, int w, int h, int t, u32 c) {
    fill(s, x, y, w, t, c);
    fill(s, x, y + h - t, w, t, c);
    fill(s, x, y + t, t, h - 2 * t, c);
    fill(s, x + w - t, y + t, t, h - 2 * t, c);
}

static int isq(int v) {
    int r = 0;
    for (int b = 1 << 14; b; b >>= 1)
        if ((r + b) * (r + b) <= v)
            r += b;
    return r;
}

static inline void dot(surf *s, int x, int y, u32 c, int a) {
    if (a > 0 && x >= s->clip.x0 && x < s->clip.x1 && y >= s->clip.y0 && y < s->clip.y1) {
        u32 *d = s->px + y * s->w + x;
        *d = a >= 255 ? c : mix(*d, c, a);
    }
}

// spans with 1/16 pixel coverage at the edges
static void span16(surf *s, int y, int a, int b, u32 c, int cov) {
    if (b <= a)
        return;
    int x0 = a >> 4, x1 = b >> 4;
    if (x0 == x1) {
        dot(s, x0, y, c, (b - a) * cov >> 4);
        return;
    }
    dot(s, x0, y, c, (16 - (a & 15)) * cov >> 4);
    if (cov >= 255)
        fill(s, x0 + 1, y, x1 - x0 - 1, 1, c);
    else
        for (int x = x0 + 1; x < x1; x++)
            dot(s, x, y, c, cov);
    if (b & 15)
        dot(s, x1, y, c, (b & 15) * cov >> 4);
}

void disc(surf *s, int cx, int cy, int r, u32 c) {
    if (r <= 0 || r > 1900)
        return;
    for (int y = -r; y < r; y++) {
        if (cy + y < s->clip.y0 || cy + y >= s->clip.y1)
            continue;
        int d = 2 * y + 1;
        int q = 4 * r * r - d * d;
        if (q <= 0)
            continue;
        int h = isq(q * 64);
        span16(s, cy + y, cx * 16 - h, cx * 16 + h, c, 255);
    }
}

void ring(surf *s, int cx, int cy, int r, u32 c) {
    for (int y = -r - 1; y <= r + 1; y++)
        for (int x = -r - 1; x <= r + 1; x++) {
            int d = isq((x * x + y * y) * 256) - r * 16;
            if (d < 0)
                d = -d;
            if (d < 16)
                dot(s, cx + x, cy + y, c, 255 - d * 16);
        }
}

void round_fill(surf *s, int x, int y, int w, int h, int r, u32 c) {
    if (w <= 0 || h <= 0)
        return;
    r = min(r, min(w, h) / 2);
    fill(s, x, y + r, w, h - 2 * r, c);
    for (int j = 0; j < r; j++) {
        int d = 2 * (r - j) - 1;
        int q = isq(max(0, 4 * r * r - d * d) * 64);
        int a = (x + r) * 16 - q, b = (x + w - r) * 16 + q;
        span16(s, y + j, a, b, c, 255);
        span16(s, y + h - 1 - j, a, b, c, 255);
    }
}

void line(surf *s, int x0, int y0, int x1, int y1, int t, u32 c) {
    int dx = x1 - x0, dy = y1 - y0, n = max(max(dx, -dx), max(dy, -dy));
    if (n > 4000)
        return;
    if (!dy) {
        fill(s, min(x0, x1), y0 - t / 2, (dx < 0 ? -dx : dx) + 1, t, c);
        return;
    }
    if (!dx) {
        fill(s, x0 - t / 2, min(y0, y1), t, (dy < 0 ? -dy : dy) + 1, c);
        return;
    }
    int st = max(dx, -dx) >= max(dy, -dy);
    int len = isq(dx * dx + dy * dy) + 1, tt = t * 16 * len / max(1, n);
    for (int i = 0; i <= n; i++) {
        int x = x0 * 16 + 8 + dx * 16 * i / n, y = y0 * 16 + 8 + dy * 16 * i / n;
        if (st) {
            int a = y - tt / 2, b = y + tt / 2;
            for (int k = a >> 4; k <= b >> 4; k++) {
                int lo = max(a, k * 16), hi = min(b, k * 16 + 16);
                dot(s, x >> 4, k, c, min(255, (hi - lo) * 16));
            }
        } else
            span16(s, y >> 4, x - tt / 2, x + tt / 2, c, 255);
    }
}

void sprite(surf *s, int id, int x, int y, u32 c, int flip) {
    spr *p = &sp[id];
    u8 *a = px + p->off;
    for (u32 j = 0; j < p->h; j++)
        for (u32 i = 0; i < p->w; i++) {
            u8 v = a[j * p->w + (flip ? p->w - 1 - i : i)];
            if (v)
                dot(s, x + i, y + j, c, v);
        }
}

int font_h(int f) {
    return fo[f].h;
}

int font_asc(int f) {
    return fo[f].asc;
}

static inline glyph *gl(int f, int c) {
    c = (u8)c;
    return &fo[f].g[c >= 160 ? c - 65 : c >= 32 && c < 127 ? c - 32 : '?' - 32];
}

int text_w(int f, const char *s, int n) {
    int w = 0;
    for (int i = 0; s[i] && (n < 0 || i < n); i++)
        w += gl(f, s[i])->adv;
    return w;
}

int text(surf *s, int f, int x, int y, const char *t, int n, u32 c) {
    if (y >= s->clip.y1 || y + fo[f].h + 6 < s->clip.y0)
        return x + text_w(f, t, n);
    for (int i = 0; t[i] && (n < 0 || i < n); i++) {
        glyph *g = gl(f, t[i]);
        int gx = x + g->x, gy = y + g->y;
        if (gx < s->clip.x1 && gx + g->w > s->clip.x0) {
            u8 *a = px + g->off;
            for (int j = 0; j < g->h; j++) {
                int yy = gy + j;
                if (yy < s->clip.y0 || yy >= s->clip.y1) {
                    a += g->w;
                    continue;
                }
                u32 *d = s->px + yy * s->w + gx;
                for (int k = 0; k < g->w; k++) {
                    u8 v = *a++;
                    if (v && gx + k >= s->clip.x0 && gx + k < s->clip.x1)
                        d[k] = v > 250 ? c : mix(d[k], c, v);
                }
            }
        }
        x += g->adv;
    }
    return x;
}

// next wrapped line: returns 0 at the end; *n is its length, *p moves past it
int wrap_next(int f, int w, const char **p, int *n) {
    const char *s = *p;
    if (!*s)
        return 0;
    int x = 0, i = 0, sp_ = -1;
    for (; s[i] && s[i] != '\n'; i++) {
        if (s[i] == ' ')
            sp_ = i;
        x += gl(f, s[i])->adv;
        if (x > w && i > 0) {
            if (sp_ > 0) {
                *n = sp_;
                *p = s + sp_ + 1;
            } else {
                *n = i;
                *p = s + i;
            }
            return 1;
        }
    }
    *n = i;
    *p = s + i + (s[i] == '\n');
    return 1;
}

int wrap(surf *s, int f, int x, int y, int w, const char *t, u32 c) {
    int h = 0, n;
    for (const char *p = t, *q = p; wrap_next(f, w, &p, &n); q = p) {
        if (s)
            text(s, f, x, y + h, q, n, c);
        h += fo[f].h;
    }
    return h;
}

void blit(surf *d, int x, int y, surf *s, int dw, int dh) {
    rect r = r_int(d->clip, (rect){x, y, x + dw, y + dh});
    if (r_empty(r))
        return;
    if (dw == s->w && dh == s->h) {
        for (int j = r.y0; j < r.y1; j++)
            memcpy(d->px + j * d->w + r.x0, s->px + (j - y) * s->w + r.x0 - x, (r.x1 - r.x0) * 4);
        return;
    }
    u32 sx = (s->w << 16) / dw, sy = (s->h << 16) / dh;
    for (int j = r.y0; j < r.y1; j++) {
        u32 *o = d->px + j * d->w, *q = s->px + ((j - y) * sy >> 16) * s->w;
        u32 u = (r.x0 - x) * sx;
        for (int i = r.x0; i < r.x1; i++, u += sx)
            o[i] = q[u >> 16];
    }
}

// a thin curve given as y in sixteenths of a pixel for every x
void hline16(surf *s, int (*f)(int), u32 c) {
    for (int x = s->clip.x0; x < s->clip.x1; x++) {
        int a = f(x), b = a + 32;
        for (int k = a >> 4; k <= b >> 4; k++)
            dot(s, x, k, c, min(255, (min(b, k * 16 + 16) - max(a, k * 16)) * 16));
    }
}
