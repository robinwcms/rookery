// Quill: the interpreter every program runs in. Lives in ring 3 with its own address space.
#include <stdint.h>
#include <stddef.h>
typedef uint32_t u32;
typedef uint8_t u8;

static inline int sys(int n, int a, int b, int c, int d, int e) {
    int r;
    __asm__ volatile("int $0x80" : "=a"(r) : "a"(n), "b"(a), "c"(b), "d"(c), "S"(d), "D"(e) : "memory");
    return r;
}

void *memcpy(void *d, const void *s, size_t n) {
    void *r = d;
    __asm__ volatile("rep movsb" : "+D"(d), "+S"(s), "+c"(n)::"memory");
    return r;
}

void *memset(void *d, int c, size_t n) {
    void *r = d;
    __asm__ volatile("rep stosb" : "+D"(d), "+c"(n) : "a"(c) : "memory");
    return r;
}

static int slen(const char *s) {
    int n = 0;
    while (s[n])
        n++;
    return n;
}

static int seq(const char *a, const char *b, int n) {
    for (int i = 0; i < n; i++)
        if (a[i] != b[i])
            return 0;
    return b[n] == 0;
}

enum { NIL, BOOL, NUM, STR, ARR, MAP, FN, BI, UNDEF };

static const char *TN[] = {"nil",   "a true/false value", "a number",   "a string", "an array",
                           "a map", "a function",         "a function", "undefined"};

typedef struct obj {
    struct obj *next;
    u8 type, mark;
    u32 size;
} obj;

typedef struct {
    int t;

    union {
        double n;
        obj *o;
        int b;
    };
} val;

typedef struct {
    obj h;
    int len;
    char s[];
} str;

typedef struct {
    obj h;
    int n, cap;
    val *v;
} arr;

typedef struct {
    str *k;
    val v;
} ent;

typedef struct {
    obj h;
    int n, cap;
    ent *e;
} map;

static int line;
static char eb[200];
static int en;

static void ec(const char *s) {
    while (*s && en < 190)
        eb[en++] = *s++;
    eb[en] = 0;
}

static void __attribute__((noreturn)) die(const char *a, const char *b, const char *c) {
    en = 0;
    ec(a);
    if (b)
        ec(b);
    if (c)
        ec(c);
    sys(10, (int)eb, en, line, 0, 0);
    for (;;)
        sys(0, 0, 0, 0, 0, 0);
}

// ---- memory: size classes, mark and sweep
static void *fl[28];
static char *hp, *he;
static u32 live, limit = 700000;
static obj *objs;

static int cls(u32 n) {
    int c = 4;
    while ((1u << c) < n)
        c++;
    return c;
}

static void *al(u32 n) {
    int c = cls(n);
    if (fl[c]) {
        void *p = fl[c];
        fl[c] = *(void **)p;
        live += 1u << c;
        return p;
    }
    u32 z = 1u << c;
    if (hp + z > he) {
        u32 g = z > 65536 ? z : 65536;
        int r = sys(2, g, 0, 0, 0, 0);
        if (r == -1)
            die("out of memory (programs get 16 MB)", 0, 0);
        if ((char *)r != he)
            hp = (char *)r;
        he = (char *)r + g;
    }
    void *p = hp;
    hp += z;
    live += z;
    return p;
}

static void fr(void *p, u32 n) {
    if (!p)
        return;
    int c = cls(n);
    *(void **)p = fl[c];
    fl[c] = p;
    live -= 1u << c;
}

static obj *mk(int t, u32 n) {
    obj *o = al(n);
    memset(o, 0, n < 64 ? n : 64);
    o->type = t;
    o->size = n;
    o->next = objs;
    objs = o;
    return o;
}

static str *news(int n) {
    str *s = (str *)mk(STR, sizeof(str) + n + 1);
    s->len = n;
    s->s[n] = 0;
    return s;
}

static str *cs(const char *p, int n) {
    str *s = news(n);
    memcpy(s->s, p, n);
    return s;
}

#define V(tt, x) ((val){.t = tt, .o = (obj *)(x)})
#define N(x) ((val){.t = NUM, .n = (x)})
#define B(x) ((val){.t = BOOL, .b = (x)})
#define S(v) ((str *)(v).o)
#define A(v) ((arr *)(v).o)
#define M(v) ((map *)(v).o)
static const val nil = {.t = NIL};
static val stk[6000], *sp = stk;
static val K[3000];
static int nk;

static struct {
    const char *s;
    int n;
    val v;
    int def, ln;
} G[700];

static int ng;

static void push_(arr *a, val v) {
    if (a->n == a->cap) {
        int c = a->cap ? a->cap * 2 : 4;
        val *q = al(c * sizeof(val));
        memcpy(q, a->v, a->n * sizeof(val));
        fr(a->v, a->cap * sizeof(val));
        a->v = q;
        a->cap = c;
    }
    a->v[a->n++] = v;
}

static arr *newa(void) {
    return (arr *)mk(ARR, sizeof(arr));
}

static map *newm(void) {
    return (map *)mk(MAP, sizeof(map));
}

static int same(str *a, str *b) {
    if (a == b)
        return 1;
    if (a->len != b->len)
        return 0;
    for (int i = 0; i < a->len; i++)
        if (a->s[i] != b->s[i])
            return 0;
    return 1;
}

static val mget(map *m, str *k) {
    for (int i = 0; i < m->n; i++)
        if (same(m->e[i].k, k))
            return m->e[i].v;
    return nil;
}

static void mset(map *m, str *k, val v) {
    for (int i = 0; i < m->n; i++)
        if (same(m->e[i].k, k)) {
            m->e[i].v = v;
            return;
        }
    if (m->n == m->cap) {
        int c = m->cap ? m->cap * 2 : 4;
        ent *q = al(c * sizeof(ent));
        memcpy(q, m->e, m->n * sizeof(ent));
        fr(m->e, m->cap * sizeof(ent));
        m->e = q;
        m->cap = c;
    }
    m->e[m->n].k = k;
    m->e[m->n++].v = v;
}

static int mdepth;

static void mark(val v) {
    if (v.t < STR || v.t > MAP || v.o->mark)
        return;
    v.o->mark = 1;
    if (++mdepth > 2000)
        die("data is nested too deeply", 0, 0);
    if (v.t == ARR)
        for (int i = 0; i < A(v)->n; i++)
            mark(A(v)->v[i]);
    if (v.t == MAP)
        for (int i = 0; i < M(v)->n; i++) {
            M(v)->e[i].k->h.mark = 1;
            mark(M(v)->e[i].v);
        }
    mdepth--;
}

static void gc(void) {
    for (val *p = stk; p < sp; p++)
        mark(*p);
    for (int i = 0; i < nk; i++)
        mark(K[i]);
    for (int i = 0; i < ng; i++)
        mark(G[i].v);
    for (obj **p = &objs; *p;) {
        obj *o = *p;
        if (o->mark) {
            o->mark = 0;
            p = &o->next;
        } else {
            *p = o->next;
            if (o->type == ARR)
                fr(((arr *)o)->v, ((arr *)o)->cap * sizeof(val));
            if (o->type == MAP)
                fr(((map *)o)->e, ((map *)o)->cap * sizeof(ent));
            fr(o, o->size);
        }
    }
    limit = live * 2 > 700000 ? live * 2 : 700000;
}

// ---- numbers and strings
static int fmt(double v, char *o) {
    char *p = o;
    if (v != v) {
        memcpy(o, "nan", 4);
        return 3;
    }
    if (v < 0)
        *p++ = '-', v = -v;
    if (v > 1e18) {
        memcpy(p, "huge", 5);
        return p - o + 4;
    }
    v += 5e-7;
    uint64_t a = (uint64_t)v;
    u32 f = (u32)((v - (double)a) * 1e6);
    char t[24];
    int n = 0;
    if (v < 4e9) {
        u32 b = (u32)a;
        do
            t[n++] = '0' + b % 10;
        while (b /= 10);
    } else
        do
            t[n++] = '0' + a % 10;
        while (a /= 10);
    while (n)
        *p++ = t[--n];
    if (f) {
        char d[7];
        for (int i = 5; i >= 0; i--)
            d[i] = '0' + f % 10, f /= 10;
        n = 6;
        while (d[n - 1] == '0')
            n--;
        *p++ = '.';
        for (int i = 0; i < n; i++)
            *p++ = d[i];
    }
    *p = 0;
    return p - o;
}

typedef struct {
    char *s;
    int n, cap;
} buf;

static void bp(buf *b, const char *s, int n) {
    if (b->n + n > b->cap) {
        int c = (b->n + n) * 2 + 64;
        char *q = al(c);
        memcpy(q, b->s, b->n);
        fr(b->s, b->cap);
        b->s = q;
        b->cap = c;
    }
    memcpy(b->s + b->n, s, n);
    b->n += n;
}

static void show(buf *b, val v, int d) {
    char t[48];
    switch (v.t) {
    case NIL: bp(b, "nil", 3); break;
    case BOOL:
        if (v.b)
            bp(b, "true", 4);
        else
            bp(b, "false", 5);
        break;
    case NUM: bp(b, t, fmt(v.n, t)); break;
    case STR: bp(b, S(v)->s, S(v)->len); break;
    case ARR:
        bp(b, "[", 1);
        for (int i = 0; i < A(v)->n; i++) {
            if (i)
                bp(b, ", ", 2);
            if (d > 4)
                bp(b, "...", 3);
            else
                show(b, A(v)->v[i], d + 1);
        }
        bp(b, "]", 1);
        break;
    case MAP:
        bp(b, "{", 1);
        for (int i = 0; i < M(v)->n; i++) {
            if (i)
                bp(b, ", ", 2);
            bp(b, M(v)->e[i].k->s, M(v)->e[i].k->len);
            bp(b, ": ", 2);
            if (d > 4)
                bp(b, "...", 3);
            else
                show(b, M(v)->e[i].v, d + 1);
        }
        bp(b, "}", 1);
        break;
    default: bp(b, "function", 8);
    }
}

static str *tos(val v) {
    if (v.t == STR)
        return S(v);
    buf b = {0};
    show(&b, v, 0);
    str *s = cs(b.s, b.n);
    fr(b.s, b.cap);
    return s;
}

static str *cat(str *a, str *b) {
    str *s = news(a->len + b->len);
    memcpy(s->s, a->s, a->len);
    memcpy(s->s + a->len, b->s, b->len);
    return s;
}

static int truth(val v) {
    return v.t == NIL ? 0 : v.t == BOOL ? v.b : v.t == NUM ? v.n != 0 : 1;
}

static int eq(val a, val b) {
    if (a.t != b.t)
        return 0;
    if (a.t == NUM)
        return a.n == b.n;
    if (a.t == STR)
        return same(S(a), S(b));
    if (a.t == NIL)
        return 1;
    if (a.t == BOOL || a.t >= FN)
        return a.b == b.b;
    return a.o == b.o;
}

static double fl_(double x) {
    if (x > 9e15 || x < -9e15)
        return x;
    double r = (double)(long long)x;
    return r > x ? r - 1 : r;
}

// ---- lexer
enum { T_EOF, T_NUM, T_STR, T_ID, T_OP, T_KW };

static const char *src, *p_;

static struct {
    int t, n, ln, nl;
    const char *s;
    double v;
    str *str;
} tk, pk;

static int ln = 1;
static const char *KW[] = {"let",   "fn",       "if",  "else", "while", "for",  "in",    "return",
                           "break", "continue", "and", "or",   "not",   "true", "false", "nil"};

enum {
    K_LET,
    K_FN,
    K_IF,
    K_ELSE,
    K_WHILE,
    K_FOR,
    K_IN,
    K_RET,
    K_BRK,
    K_CONT,
    K_AND,
    K_OR,
    K_NOT,
    K_TRUE,
    K_FALSE,
    K_NIL
};

static int al_(int c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

static int dg(int c) {
    return c >= '0' && c <= '9';
}

static void lex(void) {
    tk = pk;
    pk.nl = 0;
    for (;;) {
        if (*p_ == '\n')
            ln++, pk.nl = 1, p_++;
        else if (*p_ == ' ' || *p_ == '\t' || *p_ == '\r' || *p_ == ';')
            p_++;
        else if (*p_ == '/' && p_[1] == '/')
            while (*p_ && *p_ != '\n')
                p_++;
        else if (*p_ == '/' && p_[1] == '*') {
            while (*p_ && !(*p_ == '*' && p_[1] == '/')) {
                if (*p_ == '\n')
                    ln++;
                p_++;
            }
            if (*p_)
                p_ += 2;
        } else
            break;
    }
    pk.ln = ln;
    pk.s = p_;
    if (!*p_) {
        pk.t = T_EOF;
        pk.n = 0;
        return;
    }
    if (dg(*p_) || (*p_ == '.' && dg(p_[1]))) {
        double v = 0;
        if (*p_ == '0' && (p_[1] == 'x' || p_[1] == 'X')) {
            p_ += 2;
            for (;; p_++) {
                int c = *p_ | 32;
                if (dg(*p_))
                    v = v * 16 + *p_ - '0';
                else if (c >= 'a' && c <= 'f')
                    v = v * 16 + c - 'a' + 10;
                else
                    break;
            }
        } else {
            while (dg(*p_))
                v = v * 10 + *p_++ - '0';
            if (*p_ == '.' && dg(p_[1])) {
                double f = .1;
                p_++;
                while (dg(*p_)) {
                    v += (*p_++ - '0') * f;
                    f /= 10;
                }
            }
        }
        pk.t = T_NUM;
        pk.v = v;
        pk.n = p_ - pk.s;
        return;
    }
    if (al_(*p_)) {
        while (al_(*p_) || dg(*p_))
            p_++;
        pk.n = p_ - pk.s;
        pk.t = T_ID;
        for (int i = 0; i < 16; i++)
            if (seq(pk.s, KW[i], pk.n)) {
                pk.t = T_KW;
                pk.v = i;
            }
        return;
    }
    if (*p_ == '"' || *p_ == '\'') {
        char q = *p_++;
        buf b = {0};
        while (*p_ != q) {
            if (!*p_ || *p_ == '\n') {
                line = ln;
                die("this string has no closing quote", 0, 0);
            }
            char c = *p_++;
            if (c == '\\') {
                c = *p_++;
                c = c == 'n' ? '\n' : c == 't' ? '\t' : c;
            }
            bp(&b, &c, 1);
        }
        p_++;
        pk.t = T_STR;
        pk.str = cs(b.s, b.n);
        if (nk < 3000)
            K[nk++] = V(STR, pk.str);
        fr(b.s, b.cap);
        pk.n = p_ - pk.s;
        return;
    }
    static const char *O2[] = {"==", "!=", "<=", ">=", "+=", "-=", "*=", "/=", "..", "&&", "||", "%="};
    pk.t = T_OP;
    pk.n = 1;
    for (int i = 0; i < 12; i++)
        if (p_[0] == O2[i][0] && p_[1] == O2[i][1])
            pk.n = 2;
    p_ += pk.n;
}

static int isop(const char *o) {
    return pk.t == T_OP && seq(pk.s, o, pk.n);
}

static int iskw(int k) {
    return pk.t == T_KW && (int)pk.v == k;
}

static int op(const char *o) {
    if (isop(o)) {
        lex();
        return 1;
    }
    return 0;
}

static int kw(int k) {
    if (iskw(k)) {
        lex();
        return 1;
    }
    return 0;
}

static void syn(const char *m) {
    line = pk.ln;
    char t[40];
    int n = pk.n < 30 ? pk.n : 30;
    memcpy(t, pk.s, n);
    t[n] = 0;
    if (pk.t == T_EOF)
        die(m, ", but the program ends here", 0);
    die(m, ", but found ", t);
}

static void need(const char *o) {
    if (!op(o)) {
        char m[24] = "expected ";
        int i = 9;
        while (*o)
            m[i++] = *o++;
        m[i] = 0;
        syn(m);
    }
}

// ---- compiler
enum {
    CONST,
    NIL_,
    TRUE_,
    FALSE_,
    POP,
    GETL,
    SETL,
    GETG,
    SETG,
    DEFG,
    ADD,
    SUB,
    MUL,
    DIV,
    MOD,
    NEG,
    NOT,
    EQ,
    NE,
    LT,
    LE,
    GT,
    GE,
    JMP,
    JF,
    JFK,
    JTK,
    CALL,
    RET,
    MKA,
    MKM,
    IDX,
    SIDX,
    FLD,
    SFLD,
    FORR,
    INCR,
    FORA,
    DUP,
    DUP2,
    POPN
};

static int code[60000], lines[60000], nc;

static struct {
    int at, ar;
    const char *n;
    int nn;
} F[400];

static int nf;

static struct {
    const char *s;
    int n, d;
} L[250];

static int nl_, dep, infn;

static struct {
    int brk[60], nb, cont, loc;
} lp[20];

static int nlp;

static int em(int o, int a) {
    if (nc >= 59999)
        syn("this program is too long");
    code[nc] = o | a << 8;
    lines[nc] = tk.ln;
    return nc++;
}

static void patch(int i) {
    code[i] = (code[i] & 255) | nc << 8;
}

static int kn(val v) {
    for (int i = 0; i < nk; i++)
        if (v.t == K[i].t && eq(v, K[i]))
            return i;
    if (nk >= 3000)
        syn("too many constants");
    K[nk] = v;
    return nk++;
}

static int glob(const char *s, int n) {
    for (int i = 0; i < ng; i++)
        if (G[i].n == n) {
            int j = 0;
            while (j < n && s[j] == G[i].s[j])
                j++;
            if (j == n)
                return i;
        }
    if (ng >= 700)
        syn("too many names");
    G[ng].s = s;
    G[ng].n = n;
    G[ng].v.t = UNDEF;
    G[ng].ln = tk.ln;
    return ng++;
}

static int loc(const char *s, int n) {
    for (int i = nl_ - 1; i >= 0; i--)
        if (L[i].n == n) {
            int j = 0;
            while (j < n && s[j] == L[i].s[j])
                j++;
            if (j == n)
                return i;
        }
    return -1;
}

static int addl(const char *s, int n) {
    if (nl_ >= 250)
        syn("too many variables");
    L[nl_].s = s;
    L[nl_].n = n;
    L[nl_].d = dep;
    return nl_++;
}

static void expr(int prec);
static void block(void);
static const char *AO[] = {"=", "+=", "-=", "*=", "/=", "%="};

static int asg(void) {
    for (int i = 0; i < 6; i++)
        if (isop(AO[i])) {
            lex();
            return i;
        }
    return -1;
}

static const int AOP[] = {0, ADD, SUB, MUL, DIV, MOD};

static void prefix(int ca) {
    lex();
    line = tk.ln;
    if (tk.t == T_NUM) {
        em(CONST, kn(N(tk.v)));
        return;
    }
    if (tk.t == T_STR) {
        em(CONST, kn(V(STR, tk.str)));
        return;
    }
    if (tk.t == T_ID) {
        const char *s = tk.s;
        int n = tk.n, l = loc(s, n), g = l < 0 ? glob(s, n) : 0, a = ca ? asg() : -1;
        if (a >= 0) {
            if (a)
                em(l < 0 ? GETG : GETL, l < 0 ? g : l);
            expr(0);
            if (a)
                em(AOP[a], 0);
            em(l < 0 ? SETG : SETL, l < 0 ? g : l);
        } else
            em(l < 0 ? GETG : GETL, l < 0 ? g : l);
        return;
    }
    if (tk.t == T_KW) {
        int k = tk.v;
        if (k == K_TRUE) {
            em(TRUE_, 0);
            return;
        }
        if (k == K_FALSE) {
            em(FALSE_, 0);
            return;
        }
        if (k == K_NIL) {
            em(NIL_, 0);
            return;
        }
        if (k == K_NOT) {
            expr(6);
            em(NOT, 0);
            return;
        }
    }
    if (tk.t == T_OP) {
        char c = tk.n == 1 ? *tk.s : 0;
        if (c == '(') {
            expr(0);
            need(")");
            return;
        }
        if (c == '-') {
            expr(7);
            em(NEG, 0);
            return;
        }
        if (c == '!') {
            expr(7);
            em(NOT, 0);
            return;
        }
        if (c == '[') {
            int n = 0;
            while (!isop("]")) {
                expr(0);
                n++;
                if (!op(","))
                    break;
            }
            need("]");
            em(MKA, n);
            return;
        }
        if (c == '{') {
            int n = 0;
            while (!isop("}")) {
                lex();
                if (tk.t == T_ID || tk.t == T_KW)
                    em(CONST, kn(V(STR, cs(tk.s, tk.n))));
                else if (tk.t == T_STR)
                    em(CONST, kn(V(STR, tk.str)));
                else {
                    pk = tk;
                    syn("expected a key name in this map");
                }
                need(":");
                expr(0);
                n++;
                if (!op(","))
                    break;
            }
            need("}");
            em(MKM, n);
            return;
        }
    }
    pk = tk;
    syn("expected a value");
}

static int bin(int *o) {
    if (pk.t == T_KW) {
        if (pk.v == K_OR) {
            *o = JTK;
            return 1;
        }
        if (pk.v == K_AND) {
            *o = JFK;
            return 2;
        }
        return 0;
    }
    if (pk.t != T_OP)
        return 0;
    if (isop("||")) {
        *o = JTK;
        return 1;
    }
    if (isop("&&")) {
        *o = JFK;
        return 2;
    }

    static const struct {
        const char *s;
        int o, p;
    } T[] = {{"==", EQ, 3}, {"!=", NE, 3}, {"<", LT, 4},  {"<=", LE, 4}, {">", GT, 4}, {">=", GE, 4},
             {"+", ADD, 5}, {"-", SUB, 5}, {"*", MUL, 7}, {"/", DIV, 7}, {"%", MOD, 7}};

    for (int i = 0; i < 11; i++)
        if (isop(T[i].s)) {
            if (T[i].o == SUB && pk.nl)
                return 0;
            *o = T[i].o;
            return T[i].p;
        }
    return 0;
}

static void expr(int prec) {
    static int d;
    if (++d > 200)
        syn("this expression is nested too deeply");
    prefix(prec == 0);
    for (;;) {
        if (isop("(") && !pk.nl) {
            lex();
            int n = 0, l = tk.ln;
            while (!isop(")")) {
                expr(0);
                n++;
                if (!op(","))
                    break;
            }
            need(")");
            em(CALL, n);
            lines[nc - 1] = l;
        } else if (isop("[") && !pk.nl) {
            lex();
            expr(0);
            need("]");
            int a = prec == 0 ? asg() : -1;
            if (a >= 0) {
                if (a)
                    em(DUP2, 0), em(IDX, 0);
                expr(0);
                if (a)
                    em(AOP[a], 0);
                em(SIDX, 0);
            } else
                em(IDX, 0);
        } else if (isop(".")) {
            lex();
            lex();
            if (tk.t != T_ID && tk.t != T_KW) {
                pk = tk;
                syn("expected a field name after the dot");
            }
            int k = kn(V(STR, cs(tk.s, tk.n)));
            int a = prec == 0 ? asg() : -1;
            if (a >= 0) {
                if (a)
                    em(DUP, 0), em(FLD, k);
                expr(0);
                if (a)
                    em(AOP[a], 0);
                em(SFLD, k);
            } else
                em(FLD, k);
        } else {
            int o, p = bin(&o);
            if (!p || p <= prec)
                break;
            lex();
            if (o == JTK || o == JFK) {
                int j = em(o, 0);
                em(POP, 0);
                expr(p);
                patch(j);
            } else {
                int l = tk.ln;
                expr(p);
                em(o, 0);
                lines[nc - 1] = l;
            }
        }
    }
    d--;
}

static void endscope(void) {
    dep--;
    int n = 0;
    while (nl_ && L[nl_ - 1].d > dep)
        nl_--, n++;
    if (n)
        em(POPN, n);
}

static void loop_end(int start, int xj) {
    em(JMP, start);
    if (xj >= 0)
        patch(xj);
    nlp--;
    for (int i = 0; i < lp[nlp].nb; i++)
        patch(lp[nlp].brk[i]);
}

static void loop_begin(int cont) {
    if (nlp >= 20)
        syn("loops are nested too deeply");
    lp[nlp].nb = 0;
    lp[nlp].cont = cont;
    lp[nlp++].loc = nl_;
}

static void stmt(void) {
    line = pk.ln;
    if (kw(K_LET)) {
        lex();
        if (tk.t != T_ID) {
            pk = tk;
            syn("expected a name after let");
        }
        const char *s = tk.s;
        int n = tk.n;
        if (op("="))
            expr(0);
        else
            em(NIL_, 0);
        if (dep == 0) {
            int g = glob(s, n);
            if (G[g].def == 2)
                G[g].v.t = UNDEF;
            G[g].def = 1;
            em(DEFG, g);
        } else
            addl(s, n);
        return;
    }
    if (kw(K_FN)) {
        if (infn || dep)
            syn("functions can only be written at the top level");
        lex();
        if (tk.t != T_ID) {
            pk = tk;
            syn("expected a function name");
        }
        int g = glob(tk.s, tk.n);
        G[g].def = 1;
        if (nf >= 400)
            syn("too many functions");
        int f = nf++;
        F[f].n = tk.s;
        F[f].nn = tk.n;
        int j = em(JMP, 0);
        F[f].at = nc;
        G[g].v = (val){.t = FN, .b = f};
        int sn = nl_;
        nl_ = 0;
        dep = 1;
        infn = 1;
        need("(");
        while (!isop(")")) {
            lex();
            if (tk.t != T_ID) {
                pk = tk;
                syn("expected a parameter name");
            }
            addl(tk.s, tk.n);
            if (!op(","))
                break;
        }
        need(")");
        F[f].ar = nl_;
        need("{");
        int sl = nlp;
        nlp = 0;
        while (!isop("}")) {
            if (pk.t == T_EOF)
                syn("this function is missing a closing }");
            stmt();
        }
        lex();
        em(NIL_, 0);
        em(RET, 0);
        nlp = sl;
        infn = 0;
        dep = 0;
        nl_ = sn;
        patch(j);
        return;
    }
    if (kw(K_IF)) {
        expr(0);
        int j = em(JF, 0);
        block();
        if (kw(K_ELSE)) {
            int e = em(JMP, 0);
            patch(j);
            if (iskw(K_IF))
                stmt();
            else
                block();
            patch(e);
        } else
            patch(j);
        return;
    }
    if (kw(K_WHILE)) {
        int st = nc;
        expr(0);
        int j = em(JF, 0);
        loop_begin(st);
        block();
        loop_end(st, j);
        return;
    }
    if (kw(K_FOR)) {
        int par = op("(");
        lex();
        if (tk.t != T_ID) {
            pk = tk;
            syn("expected a name after for");
        }
        const char *s = tk.s;
        int n = tk.n;
        if (!kw(K_IN))
            syn("expected in");
        dep++;
        expr(0);
        if (op("..")) {
            int l = addl(s, n);
            expr(0);
            addl("", 0);
            if (pk.t == T_ID && seq(pk.s, "step", pk.n)) {
                lex();
                expr(0);
            } else
                em(CONST, kn(N(1)));
            addl("", 0);
            if (par)
                need(")");
            int st = nc;
            int j = em(FORR, l);
            em(JMP, 0);
            int sk = em(JMP, 0);
            int c = nc;
            em(INCR, l);
            em(JMP, st);
            code[j + 1] = JMP | (sk + 3) << 8;
            loop_begin(c);
            block();
            loop_end(c, sk);
        } else {
            if (par)
                need(")");
            int l = addl("", 0);
            em(CONST, kn(N(0)));
            addl("", 0);
            em(NIL_, 0);
            addl(s, n);
            int st = nc;
            em(FORA, l);
            int g = em(JMP, 0);
            int sk = em(JMP, 0);
            code[g] = JMP | nc << 8;
            loop_begin(st);
            block();
            loop_end(st, sk);
        }
        endscope();
        return;
    }
    if (kw(K_RET)) {
        if (!infn)
            syn("return only works inside a function");
        if (isop("}") || pk.nl)
            em(NIL_, 0);
        else
            expr(0);
        em(RET, 0);
        return;
    }
    if (iskw(K_BRK) || iskw(K_CONT)) {
        int b = iskw(K_BRK);
        lex();
        if (!nlp)
            syn("break and continue only work inside a loop");
        int n = nl_ - lp[nlp - 1].loc;
        if (n)
            em(POPN, n);
        if (b) {
            if (lp[nlp - 1].nb >= 60)
                syn("too many breaks");
            lp[nlp - 1].brk[lp[nlp - 1].nb++] = em(JMP, 0);
        } else
            em(JMP, lp[nlp - 1].cont);
        return;
    }
    if (isop("{")) {
        block();
        return;
    }
    if (pk.t == T_KW && pk.v == K_ELSE)
        syn("there is no if for this else");
    expr(0);
    em(POP, 0);
}

static void block(void) {
    need("{");
    dep++;
    while (!isop("}")) {
        if (pk.t == T_EOF)
            syn("a { is never closed");
        stmt();
    }
    lex();
    endscope();
}

// ---- built-in functions
static int pid;
static u32 t0;
#define BF(n) static val b_##n(val *a, int c)
static const char *bn_;

static double num(val v) {
    if (v.t != NUM)
        die(bn_, " needs a number but was given ", TN[v.t]);
    return v.n;
}

static int in(val v) {
    double d = num(v);
    return d > 2e9 ? 2000000000 : d < -2e9 ? -2000000000 : (int)fl_(d);
}

static str *ss(val v) {
    if (v.t != STR)
        die(bn_, " needs a string but was given ", TN[v.t]);
    return S(v);
}

static arr *aa(val v) {
    if (v.t != ARR)
        die(bn_, " needs an array but was given ", TN[v.t]);
    return A(v);
}

static u32 col(val v) {
    return (u32)in(v) & 0xffffff;
}

BF(window) {
    (void)c;
    str *s = ss(a[0]);
    if (sys(5, (int)s->s, s->len < 46 ? s->len : 46, in(a[1]), in(a[2]), 0) != 1)
        die("there is no room for another window this size", 0, 0);
    return nil;
}

BF(clear) {
    (void)c;
    sys(20, 0, 0, 1100, 900, col(a[0]));
    return nil;
}

BF(rect) {
    (void)c;
    sys(20, in(a[0]), in(a[1]), in(a[2]), in(a[3]), col(a[4]));
    return nil;
}

BF(box) {
    (void)c;
    int w = in(a[2]), h = in(a[3]);
    if (w > 0 && h > 0)
        sys(26, in(a[0]), in(a[1]), (w & 0xffff) | h << 16, in(a[4]), col(a[5]));
    return nil;
}

BF(circle) {
    (void)c;
    sys(21, in(a[0]), in(a[1]), in(a[2]), col(a[3]), 0);
    return nil;
}

BF(line) {
    (void)c;
    sys(22, in(a[0]), in(a[1]), (in(a[2]) & 0xffff) | in(a[3]) << 16, 0, in(a[4]) << 24 | col(a[5]));
    return nil;
}

BF(text) {
    str *s = tos(a[2]);
    int z = c > 4 ? in(a[4]) : 1;
    sys(23, in(a[0]), in(a[1]), (int)s->s, (s->len < 2000 ? s->len : 2000) | z << 16, col(a[3]));
    return nil;
}

BF(textwidth) {
    str *s = tos(a[0]);
    return N(sys(25, (int)s->s, s->len < 2000 ? s->len : 2000, c > 1 ? in(a[1]) : 1, 0, 0));
}

BF(show) {
    (void)a;
    (void)c;
    sys(24, 0, 0, 0, 0, 0);
    return nil;
}

BF(wait) {
    (void)c;
    sys(3, in(a[0]) < 0 ? 0 : in(a[0]), 0, 0, 0, 0);
    return nil;
}

BF(time) {
    (void)a;
    (void)c;
    return N((u32)sys(4, 0, 0, 0, 0, 0) - t0);
}

BF(clock) {
    (void)a;
    (void)c;
    u32 e = sys(16, 0, 0, 0, 0, 0);
    arr *r = newa();
    push_(r, N(e / 3600 % 24));
    push_(r, N(e / 60 % 60));
    push_(r, N(e % 60));
    return V(ARR, r);
}

static str *keyname(int k) {
    static const char *n[] = {"up",  "down",   "left",     "right",  "home",
                              "end", "pageup", "pagedown", "delete", "f1"};
    if (k >= 256 && k < 266)
        return cs(n[k - 256], slen(n[k - 256]));
    if (k == 10)
        return cs("enter", 5);
    if (k == 8)
        return cs("backspace", 9);
    if (k == 27)
        return cs("esc", 3);
    if (k == 32)
        return cs("space", 5);
    if (k == 9)
        return cs("tab", 3);
    char c = k;
    return cs(&c, 1);
}

BF(event) {
    (void)a;
    (void)c;
    int e[3];
    if (sys(6, (int)e, 0, 0, 0, 0) != 1)
        return nil;
    static const char *k[] = {"", "key", "down", "move", "up"};
    map *m = newm();
    mset(m, cs("kind", 4), V(STR, cs(k[e[0] & 7], slen(k[e[0] & 7]))));
    mset(m, cs("key", 3), e[0] == 1 ? V(STR, keyname(e[1])) : nil);
    mset(m, cs("x", 1), N(e[0] == 1 ? 0 : e[1]));
    mset(m, cs("y", 1), N(e[2]));
    return V(MAP, m);
}

BF(held) {
    (void)c;
    str *s = ss(a[0]);
    for (int k = 1; k < 266; k++) {
        str *n = keyname(k);
        if (same(n, s))
            return B(sys(13, k, 0, 0, 0, 0));
    }
    return B(0);
}

BF(mousex) {
    (void)a;
    (void)c;
    return N(sys(14, 0, 0, 0, 0, 0) & 0xffff);
}

BF(mousey) {
    (void)a;
    (void)c;
    return N(sys(14, 0, 0, 0, 0, 0) >> 16);
}

BF(mousedown) {
    (void)a;
    (void)c;
    return B(sys(15, 0, 0, 0, 0, 0));
}

BF(rand) {
    (void)c;
    int n = in(a[0]);
    return N(n > 0 ? (double)((u32)sys(9, 0, 0, 0, 0, 0) % (u32)n) : 0);
}

BF(len) {
    (void)c;
    if (a[0].t == STR)
        return N(S(a[0])->len);
    if (a[0].t == MAP)
        return N(M(a[0])->n);
    return N(aa(a[0])->n);
}

BF(push) {
    (void)c;
    push_(aa(a[0]), a[1]);
    return a[0];
}

BF(pop) {
    (void)c;
    arr *r = aa(a[0]);
    return r->n ? r->v[--r->n] : nil;
}

BF(remove) {
    (void)c;
    if (a[0].t == MAP) {
        map *m = M(a[0]);
        str *k = ss(a[1]);
        for (int i = 0; i < m->n; i++)
            if (same(m->e[i].k, k)) {
                m->e[i] = m->e[--m->n];
                break;
            }
        return nil;
    }
    arr *r = aa(a[0]);
    int i = in(a[1]);
    if (i < 0 || i >= r->n)
        die("remove: there is no item at that position", 0, 0);
    val v = r->v[i];
    for (; i < r->n - 1; i++)
        r->v[i] = r->v[i + 1];
    r->n--;
    return v;
}

BF(insert) {
    (void)c;
    arr *r = aa(a[0]);
    int i = in(a[1]);
    if (i < 0 || i > r->n)
        die("insert: that position is outside the array", 0, 0);
    push_(r, nil);
    for (int k = r->n - 1; k > i; k--)
        r->v[k] = r->v[k - 1];
    r->v[i] = a[2];
    return nil;
}

BF(join) {
    arr *r = aa(a[0]);
    str *s = c > 1 ? ss(a[1]) : cs("", 0);
    buf b = {0};
    for (int i = 0; i < r->n; i++) {
        if (i)
            bp(&b, s->s, s->len);
        show(&b, r->v[i], 1);
    }
    str *o = cs(b.s, b.n);
    fr(b.s, b.cap);
    return V(STR, o);
}

BF(split) {
    (void)c;
    str *s = ss(a[0]), *d = ss(a[1]);
    arr *r = newa();
    if (!d->len) {
        for (int i = 0; i < s->len; i++)
            push_(r, V(STR, cs(s->s + i, 1)));
        return V(ARR, r);
    }
    int st = 0;
    for (int i = 0; i + d->len <= s->len;) {
        int j = 0;
        while (j < d->len && s->s[i + j] == d->s[j])
            j++;
        if (j == d->len) {
            push_(r, V(STR, cs(s->s + st, i - st)));
            i += d->len;
            st = i;
        } else
            i++;
    }
    push_(r, V(STR, cs(s->s + st, s->len - st)));
    return V(ARR, r);
}

BF(slice) {
    int n = a[0].t == STR ? S(a[0])->len : aa(a[0])->n, x = in(a[1]), y = c > 2 ? in(a[2]) : n;
    if (x < 0)
        x += n;
    if (y < 0)
        y += n;
    x = x < 0 ? 0 : x > n ? n : x;
    y = y < x ? x : y > n ? n : y;
    if (a[0].t == STR)
        return V(STR, cs(S(a[0])->s + x, y - x));
    arr *r = newa();
    for (; x < y; x++)
        push_(r, A(a[0])->v[x]);
    return V(ARR, r);
}

BF(find) {
    (void)c;
    if (a[0].t == ARR) {
        for (int i = 0; i < A(a[0])->n; i++)
            if (eq(A(a[0])->v[i], a[1]))
                return N(i);
        return N(-1);
    }
    str *s = ss(a[0]), *d = ss(a[1]);
    for (int i = 0; i + d->len <= s->len; i++) {
        int j = 0;
        while (j < d->len && s->s[i + j] == d->s[j])
            j++;
        if (j == d->len)
            return N(i);
    }
    return N(-1);
}

BF(str) {
    (void)c;
    return V(STR, tos(a[0]));
}

BF(num) {
    (void)c;
    if (a[0].t == NUM)
        return a[0];
    if (a[0].t != STR)
        return nil;
    const char *s = S(a[0])->s;
    while (*s == ' ')
        s++;
    int g = 1;
    if (*s == '-')
        g = -1, s++;
    if (!dg(*s) && *s != '.')
        return nil;
    double v = 0, f = .1;
    while (dg(*s))
        v = v * 10 + *s++ - '0';
    if (*s == '.') {
        s++;
        while (dg(*s)) {
            v += (*s++ - '0') * f;
            f /= 10;
        }
    }
    while (*s == ' ')
        s++;
    if (*s)
        return nil;
    return N(v * g);
}

BF(chr) {
    (void)c;
    char k = in(a[0]);
    return V(STR, cs(&k, 1));
}

BF(ord) {
    (void)c;
    str *s = ss(a[0]);
    return s->len ? N((u8)s->s[0]) : nil;
}

BF(upper) {
    (void)c;
    str *s = ss(a[0]), *r = cs(s->s, s->len);
    for (int i = 0; i < r->len; i++)
        if (r->s[i] >= 'a' && r->s[i] <= 'z')
            r->s[i] -= 32;
    return V(STR, r);
}

BF(lower) {
    (void)c;
    str *s = ss(a[0]), *r = cs(s->s, s->len);
    for (int i = 0; i < r->len; i++)
        if (r->s[i] >= 'A' && r->s[i] <= 'Z')
            r->s[i] += 32;
    return V(STR, r);
}

BF(keys) {
    (void)c;
    if (a[0].t != MAP)
        die("keys needs a map", 0, 0);
    arr *r = newa();
    for (int i = 0; i < M(a[0])->n; i++)
        push_(r, V(STR, M(a[0])->e[i].k));
    return V(ARR, r);
}

BF(floor) {
    (void)c;
    return N(fl_(num(a[0])));
}

BF(round) {
    (void)c;
    return N(fl_(num(a[0]) + .5));
}

BF(abs) {
    (void)c;
    double v = num(a[0]);
    return N(v < 0 ? -v : v);
}

BF(min) {
    if (c == 1) {
        arr *r = aa(a[0]);
        if (!r->n)
            return nil;
        c = r->n;
        a = r->v;
    }
    double v = num(a[0]);
    for (int i = 1; i < c; i++)
        if (num(a[i]) < v)
            v = a[i].n;
    return N(v);
}

BF(max) {
    if (c == 1) {
        arr *r = aa(a[0]);
        if (!r->n)
            return nil;
        c = r->n;
        a = r->v;
    }
    double v = num(a[0]);
    for (int i = 1; i < c; i++)
        if (num(a[i]) > v)
            v = a[i].n;
    return N(v);
}

#define X87(ins, o, i)                                                                                       \
    __asm__ volatile("fldl %1\n" ins "\nfstpl %0" : "=m"(o) : "m"(i) : "st", "st(1)", "memory")

BF(sin) {
    (void)c;
    double x = num(a[0]), r;
    X87("fsin", r, x);
    return N(r);
}

BF(cos) {
    (void)c;
    double x = num(a[0]), r;
    X87("fcos", r, x);
    return N(r);
}

BF(atan2) {
    (void)c;
    double y = num(a[0]), x = num(a[1]), r;
    __asm__ volatile("fldl %1\nfldl %2\nfpatan\nfstpl %0" : "=m"(r) : "m"(y), "m"(x) : "st", "st(1)");
    return N(r);
}

BF(sqrt) {
    (void)c;
    double x = num(a[0]);
    if (x < 0)
        die("sqrt of a negative number", 0, 0);
    __asm__("sqrtsd %0,%0" : "+x"(x));
    return N(x);
}

BF(pow) {
    (void)c;
    double x = num(a[0]), y = num(a[1]);
    if (y == fl_(y) && y < 1024 && y > -1024) {
        int n = y < 0 ? -y : y;
        double r = 1, b = x;
        while (n) {
            if (n & 1)
                r *= b;
            b *= b;
            n >>= 1;
        }
        return N(y < 0 ? 1 / r : r);
    }
    if (x <= 0)
        return N(0);
    double r;
    __asm__ volatile("fldl %1\nfldl %2\nfyl2x\nfld %%st(0)\nfrndint\nfsubr "
                     "%%st,%%st(1)\nfxch\nf2xm1\nfld1\nfaddp\nfscale\nfstp %%st(1)\nfstpl %0"
                     : "=m"(r)
                     : "m"(y), "m"(x)
                     : "st", "st(1)", "st(2)");
    return N(r);
}

BF(rgb) {
    (void)c;
    int v[3];
    for (int i = 0; i < 3; i++) {
        v[i] = in(a[i]);
        v[i] = v[i] < 0 ? 0 : v[i] > 255 ? 255 : v[i];
    }
    return N(v[0] << 16 | v[1] << 8 | v[2]);
}

BF(read) {
    (void)c;
    str *s = ss(a[0]);
    int n = sys(7, (int)s->s, s->len, 0, 0, 0);
    if (n < 0)
        return nil;
    str *r = news(n);
    int got = sys(7, (int)s->s, s->len, (int)r->s, n, 0);
    r->len = got < 0 ? 0 : got; // it may have become shorter in between
    return V(STR, r);
}

BF(write) {
    (void)c;
    str *s = ss(a[0]), *d = tos(a[1]);
    return B(sys(8, (int)s->s, s->len, (int)d->s, d->len, 0) == 1);
}

BF(print) {
    (void)c;
    str *s = tos(a[0]);
    sys(1, (int)s->s, s->len < 4000 ? s->len : 4000, 0, 0, 0);
    return nil;
}

BF(ask) {
    (void)c;
    str *s = tos(a[0]);
    char *b = al(4096);
    int n = sys(11, (int)s->s, s->len < 1500 ? s->len : 1500, (int)b, 4096, 0);
    str *r = cs(b, n < 0 ? 0 : n);
    fr(b, 4096);
    return V(STR, r);
}

BF(sort) {
    (void)c;
    arr *r = aa(a[0]);
    for (int i = 1; i < r->n; i++) {
        val v = r->v[i];
        int j = i - 1;
        for (; j >= 0; j--) {
            val u = r->v[j];
            int g = 0;
            if (u.t == NUM && v.t == NUM)
                g = u.n > v.n;
            else if (u.t == STR && v.t == STR) {
                int k = 0;
                while (k < S(u)->len && k < S(v)->len && S(u)->s[k] == S(v)->s[k])
                    k++;
                g = k < S(u)->len && (k == S(v)->len || S(u)->s[k] > S(v)->s[k]);
            } else
                die("sort needs all numbers or all strings", 0, 0);
            if (!g)
                break;
            r->v[j + 1] = u;
        }
        r->v[j + 1] = v;
    }
    return a[0];
}

static const struct {
    const char *n;
    val (*f)(val *, int);
    int lo, hi;
} BT[] = {

#define E(n, l, h) {#n, b_##n, l, h}
    E(window, 3, 3), E(clear, 1, 1),     E(rect, 5, 5),   E(box, 6, 6),    E(circle, 4, 4),    E(line, 6, 6),
    E(text, 4, 5),   E(textwidth, 1, 2), E(show, 0, 0),   E(wait, 1, 1),   E(time, 0, 0),      E(clock, 0, 0),
    E(event, 0, 0),  E(held, 1, 1),      E(mousex, 0, 0), E(mousey, 0, 0), E(mousedown, 0, 0), E(rand, 1, 1),
    E(len, 1, 1),    E(push, 2, 2),      E(pop, 1, 1),    E(remove, 2, 2), E(insert, 3, 3),    E(join, 1, 2),
    E(split, 2, 2),  E(slice, 2, 3),     E(find, 2, 2),   E(str, 1, 1),    E(num, 1, 1),       E(chr, 1, 1),
    E(ord, 1, 1),    E(upper, 1, 1),     E(lower, 1, 1),  E(keys, 1, 1),   E(floor, 1, 1),     E(round, 1, 1),
    E(abs, 1, 1),    E(min, 1, 16),      E(max, 1, 16),   E(sin, 1, 1),    E(cos, 1, 1),       E(atan2, 2, 2),
    E(sqrt, 1, 1),   E(pow, 2, 2),       E(rgb, 3, 3),    E(read, 1, 1),   E(write, 2, 2),     E(print, 1, 1),
    E(ask, 1, 1),    E(sort, 1, 1)};
#define NB (int)(sizeof BT / sizeof *BT)

// ---- the machine
static struct {
    int ret;
    val *base;
} fr_[200];

static char nb_[64];

static const char *zn(const char *s, int n) {
    n = n > 60 ? 60 : n;
    memcpy(nb_, s, n);
    nb_[n] = 0;
    return nb_;
}

static const char *opn(int o) {
    static const char *n[] = {"+", "-", "*", "/", "%"};
    return n[o - ADD];
}

static void run(void) {
    int pc = 0, fp = 0;
    val *bs = stk;
    sp = stk;
    for (;;) {
        if (live > limit)
            gc();
        int w = code[pc], o = w & 255, a = w >> 8;
        line = lines[pc];
        pc++;
        if (sp > stk + 5900)
            die("the stack is full: a function may be calling itself forever", 0, 0);
        switch (o) {
        case CONST: *sp++ = K[a]; break;
        case NIL_: *sp++ = nil; break;
        case TRUE_: *sp++ = B(1); break;
        case FALSE_: *sp++ = B(0); break;
        case POP: sp--; break;
        case POPN: sp -= a; break;
        case GETL: *sp++ = bs[a]; break;
        case SETL: bs[a] = sp[-1]; break;
        case GETG:
            if (G[a].v.t == UNDEF)
                die(zn(G[a].s, G[a].n), " is used before it has a value", 0);
            *sp++ = G[a].v;
            break;
        case SETG:
            if (G[a].v.t == UNDEF)
                die(zn(G[a].s, G[a].n), " does not exist yet; create it with let", 0);
            G[a].v = sp[-1];
            break;
        case DEFG: G[a].v = *--sp; break;
        case ADD: {
            val y = sp[-1], x = sp[-2];
            if (x.t == NUM && y.t == NUM)
                sp[-2].n = x.n + y.n;
            else if (x.t == STR || y.t == STR) {
                str *p = tos(x), *q = tos(y);
                sp[-2] = V(STR, cat(p, q));
            } else if (x.t == ARR && y.t == ARR) {
                arr *r = newa();
                for (int i = 0; i < A(x)->n; i++)
                    push_(r, A(x)->v[i]);
                for (int i = 0; i < A(y)->n; i++)
                    push_(r, A(y)->v[i]);
                sp[-2] = V(ARR, r);
            } else {
                en = 0;
                die("can't add ", TN[x.t == NUM ? y.t : x.t], " here");
            }
            sp--;
            break;
        }
        case SUB:
        case MUL:
        case DIV:
        case MOD: {
            val y = sp[-1], x = sp[-2];
            if (x.t != NUM || y.t != NUM)
                die(opn(o), " needs two numbers but was given ", TN[x.t == NUM ? y.t : x.t]);
            double r;
            if (o == SUB)
                r = x.n - y.n;
            else if (o == MUL)
                r = x.n * y.n;
            else {
                if (y.n == 0)
                    die("division by zero", 0, 0);
                r = o == DIV ? x.n / y.n : x.n - fl_(x.n / y.n) * y.n;
            }
            sp[-2].n = r;
            sp--;
            break;
        }
        case NEG:
            if (sp[-1].t != NUM)
                die("- needs a number but was given ", TN[sp[-1].t], 0);
            sp[-1].n = -sp[-1].n;
            break;
        case NOT: sp[-1] = B(!truth(sp[-1])); break;
        case EQ:
            sp[-2] = B(eq(sp[-2], sp[-1]));
            sp--;
            break;
        case NE:
            sp[-2] = B(!eq(sp[-2], sp[-1]));
            sp--;
            break;
        case LT:
        case LE:
        case GT:
        case GE: {
            val y = sp[-1], x = sp[-2];
            double d;
            if (x.t == NUM && y.t == NUM)
                d = x.n < y.n ? -1 : x.n > y.n;
            else if (x.t == STR && y.t == STR) {
                int k = 0;
                while (k < S(x)->len && k < S(y)->len && S(x)->s[k] == S(y)->s[k])
                    k++;
                d = k < S(x)->len ? (k < S(y)->len ? S(x)->s[k] - S(y)->s[k] : 1) : -(k < S(y)->len);
            } else
                die("can't compare with ", TN[x.t == NUM ? y.t : x.t], 0);
            sp[-2] = B(o == LT ? d < 0 : o == LE ? d <= 0 : o == GT ? d > 0 : d >= 0);
            sp--;
            break;
        }
        case JMP: pc = a; break;
        case JF:
            if (!truth(*--sp))
                pc = a;
            break;
        case JFK:
            if (!truth(sp[-1]))
                pc = a;
            break;
        case JTK:
            if (truth(sp[-1]))
                pc = a;
            break;
        case CALL: {
            val f = sp[-a - 1];
            if (f.t == BI) {
                if (a < BT[f.b].lo || a > BT[f.b].hi) {
                    char t[60];
                    int n = 0;
                    const char *m = " needs ";
                    while (*m)
                        t[n++] = *m++;
                    n += fmt(BT[f.b].lo, t + n);
                    m = " values but was given ";
                    while (*m)
                        t[n++] = *m++;
                    fmt(a, t + n);
                    die(BT[f.b].n, t, 0);
                }
                bn_ = BT[f.b].n;
                val r = BT[f.b].f(sp - a, a);
                sp -= a;
                sp[-1] = r;
            } else if (f.t == FN) {
                if (a != F[f.b].ar) {
                    char t[60];
                    int n = 0;
                    const char *m = " needs ";
                    while (*m)
                        t[n++] = *m++;
                    n += fmt(F[f.b].ar, t + n);
                    m = " values but was given ";
                    while (*m)
                        t[n++] = *m++;
                    fmt(a, t + n);
                    die(zn(F[f.b].n, F[f.b].nn), t, 0);
                }
                if (fp >= 199)
                    die("too many nested calls: a function may be calling itself forever", 0, 0);
                fr_[fp].ret = pc;
                fr_[fp++].base = bs;
                bs = sp - a;
                pc = F[f.b].at;
            } else
                die("this is ", TN[f.t], ", so it can't be called");
            break;
        }
        case RET: {
            val r = sp[-1];
            sp = bs;
            sp[-1] = r;
            fp--;
            pc = fr_[fp].ret;
            bs = fr_[fp].base;
            break;
        }
        case MKA: {
            arr *r = newa();
            for (int i = 0; i < a; i++)
                push_(r, sp[i - a]);
            sp -= a;
            *sp++ = V(ARR, r);
            break;
        }
        case MKM: {
            map *m = newm();
            for (int i = 0; i < a; i++)
                mset(m, S(sp[(i - a) * 2]), sp[(i - a) * 2 + 1]);
            sp -= 2 * a;
            *sp++ = V(MAP, m);
            break;
        }
        case IDX: {
            val i = sp[-1], x = sp[-2];
            if (x.t == ARR || x.t == STR) {
                if (i.t != NUM)
                    die("a position must be a number, not ", TN[i.t], 0);
                int n = x.t == ARR ? A(x)->n : S(x)->len, k = (int)fl_(i.n);
                if (k < 0 || k >= n) {
                    char t[80];
                    int m = 0;
                    const char *q = "position ";
                    while (*q)
                        t[m++] = *q++;
                    m += fmt(k, t + m);
                    q = " is outside this list of ";
                    while (*q)
                        t[m++] = *q++;
                    fmt(n, t + m);
                    die(t, 0, 0);
                }
                sp[-2] = x.t == ARR ? A(x)->v[k] : V(STR, cs(S(x)->s + k, 1));
            } else if (x.t == MAP) {
                sp[-2] = mget(M(x), tos(i));
            } else
                die("can't look inside ", TN[x.t], 0);
            sp--;
            break;
        }
        case SIDX: {
            val v = sp[-1], i = sp[-2], x = sp[-3];
            if (x.t == ARR) {
                if (i.t != NUM)
                    die("a position must be a number", 0, 0);
                int k = (int)fl_(i.n);
                if (k == A(x)->n)
                    push_(A(x), v);
                else {
                    if (k < 0 || k >= A(x)->n)
                        die("that position is outside the array", 0, 0);
                    A(x)->v[k] = v;
                }
            } else if (x.t == MAP)
                mset(M(x), tos(i), v);
            else
                die("can't store inside ", TN[x.t], 0);
            sp -= 2;
            sp[-1] = v;
            break;
        }
        case FLD:
            if (sp[-1].t != MAP)
                die(zn(S(K[a])->s, S(K[a])->len), " is a field of a map, but this is ", TN[sp[-1].t]);
            sp[-1] = mget(M(sp[-1]), S(K[a]));
            break;
        case SFLD: {
            val v = sp[-1];
            if (sp[-2].t != MAP)
                die("can't set a field on ", TN[sp[-2].t], 0);
            mset(M(sp[-2]), S(K[a]), v);
            sp--;
            sp[-1] = v;
            break;
        }
        case FORR: {
            val *q = bs + a;
            if (q[0].t != NUM || q[1].t != NUM || q[2].t != NUM)
                die("a range needs numbers on both sides of ..", 0, 0);
            if (!(q[2].n >= 0 ? q[0].n < q[1].n : q[0].n > q[1].n))
                pc++;
            break;
        }
        case INCR: bs[a].n += bs[a + 2].n; break;
        case FORA: {
            val *q = bs + a;
            int i = (int)q[1].n;
            if (q[0].t == ARR) {
                if (i >= A(q[0])->n) {
                    pc++;
                    break;
                }
                q[2] = A(q[0])->v[i];
            } else if (q[0].t == STR) {
                if (i >= S(q[0])->len) {
                    pc++;
                    break;
                }
                q[2] = V(STR, cs(S(q[0])->s + i, 1));
            } else if (q[0].t == MAP) {
                if (i >= M(q[0])->n) {
                    pc++;
                    break;
                }
                q[2] = V(STR, M(q[0])->e[i].k);
            } else
                die("can't loop over ", TN[q[0].t], 0);
            q[1].n++;
            break;
        }
        case DUP:
            *sp = sp[-1];
            sp++;
            break;
        case DUP2:
            sp[0] = sp[-2];
            sp[1] = sp[-1];
            sp += 2;
            break;
        case 255: return;
        }
    }
}

__attribute__((section(".start"), used, noreturn, force_align_arg_pointer)) void _start(void) {
    (void)pid;
    t0 = sys(4, 0, 0, 0, 0, 0);
    int n = sys(12, 0, 0, 0, 0, 0);
    char *b = al(n + 1);
    sys(12, (int)b, n, 0, 0, 0);
    b[n] = 0;
    src = p_ = b;
    (void)src;
    for (int i = 0; i < NB; i++) {
        int g = glob(BT[i].n, slen(BT[i].n));
        G[g].v = (val){.t = BI, .b = i};
        G[g].def = 2;
    }
    limit = 0xffffffff;
    lex();
    while (pk.t != T_EOF)
        stmt();
    tk = pk;
    em(0, 0);
    code[nc - 1] = 255;
    for (int i = 0; i < ng; i++)
        if (!G[i].def) {
            line = G[i].ln;
            die(zn(G[i].s, G[i].n), " is not defined anywhere", 0);
        }
    limit = 700000;
    run();
    sys(0, 0, 0, 0, 0, 0);
    for (;;)
        ;
}
