// Measures the on-device model as the kernel runs it: brain.c and words.c, unchanged, as a normal program.
//     make eval
#include "agents.h"
#undef min
#undef max
int printf(const char *, ...);
void *malloc(__SIZE_TYPE__);
void *fopen(const char *, const char *);
char *fgets(char *, int, void *);
void exit(int);

// what the kernel provides
static const char *FILES[] = {"snake",       "clock",    "sketch",   "breakout", "hog",       "leak",
                              "welcome.txt", "shopping", "todo.txt", "ideas.md", "draft.txt", 0};
static file one;

file *f_resolve(const char *n) {
    for (int i = 0; FILES[i]; i++)
        if (!strcasecmp_(n, FILES[i]))
            return &one;
    return 0;
}

thread *find_proc(const char *n) {
    return f_resolve(n) ? (thread *)&one : 0;
}

void com1_putc(char c) {}

u32 us_since(u64 t) {
    return 0;
}

void clean(char *n) {}

void __attribute__((noreturn)) panic(const char *f, ...) {
    printf("%s\n", f);
    exit(1);
    for (;;)
        ;
}

static char line_[2000];

int main(void) {
    static thought t;

    static struct {
        const char *set;
        int n, good, slots, sg, sure, wrong;
    } S[4];

    static int per[I_N][2];
    static const char *SLOT[S_N] = {"", "NAME", "NAME2", "TEXT", "QUERY", "NUM", "UNIT"};
    int ns = 0;
    heap_init((u32)malloc(16 << 20), 16 << 20);
    brain_init();
    void *f = fopen("tests/requests.tsv", "r");
    while (fgets(line_, sizeof line_, f)) {
        if (line_[0] == '#')
            continue;
        char *c[12];
        int n = 0;
        for (char *p = line_; p && n < 12;) {
            c[n++] = p;
            while (*p && *p != '\t' && *p != '\n')
                p++;
            char e = *p;
            *p++ = 0;
            if (e != '\t')
                break;
        }
        int k = 0;
        while (k < ns && strcmp(S[k].set, c[0]))
            k++;
        if (k == ns)
            S[ns++].set = kstrdup(c[0]);
        brain_think(c[1], &t);
        int ok = !strcmp(intent_name[t.intent], c[2]), pct = brain_pct(&t);
        S[k].n++;
        S[k].good += ok;
        S[k].sure += pct >= 60;
        S[k].wrong += !ok && pct >= 60 && t.intent != I_OTHER;
        if (!strcmp(c[0], "unseen") && !ok)
            printf("  missed: %-55s %s at %d%%, should be %s\n", c[1], intent_name[t.intent], pct, c[2]);
        for (int i = 0; i < I_N; i++)
            if (!strcmp(intent_name[i], c[2]))
                per[i][0]++, per[i][1] += ok;
        for (int i = 3; i < n; i++)
            for (int s = 1; s < S_N; s++) {
                int l = strlen(SLOT[s]);
                if (!strncmp(c[i], SLOT[s], l) && c[i][l] == '=') {
                    S[k].slots++;
                    S[k].sg += !strcmp(t.slot[s], c[i] + l + 1);
                }
            }
    }
    printf("\n%-14s %9s %9s %22s\n", "set", "commands", "details", "wrong and sure of it");
    for (int k = 0; k < ns; k++)
        printf("%-14s %4d/%-4d %4d/%-4d %14d\n", S[k].set, S[k].good, S[k].n, S[k].sg, S[k].slots,
               S[k].wrong);
    printf("\nper command, both sets:\n");
    for (int i = 0; i < I_N; i++)
        printf("  %-15s %2d/%-2d%s", intent_name[i], per[i][1], per[i][0], i % 4 == 3 ? "\n" : "");
    // sentences that ask for nothing: what the model alone would do, and with the rules in words.c
    f = fopen("tests/sentences-that-do-nothing.txt", "r");
    int n = 0, model = 0, both = 0;
    while (fgets(line_, sizeof line_, f)) {
        line_[strlen(line_) - 1] = 0;
        brain_think(line_, &t);
        int acts = t.intent != I_OTHER && brain_pct(&t) >= 60 && t.intent != I_JOURNAL &&
                   t.intent != I_HELP && t.intent != I_LIST && t.intent != I_READ && t.intent != I_PROCS &&
                   t.intent != I_STATUS && t.intent != I_SEARCH;
        n++;
        model += acts;
        both += acts && says(line_) == SAYS_DO;
    }
    printf("\nsentences that ask for nothing: the model alone would act on %d of %d, with the rules %d\n",
           model, n, both);
    return 0;
}
