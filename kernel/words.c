// Rules about wording that shouldn't depend on a guess: sentences that ask for nothing, and the exact words
// of a note. These run before or on top of the on-device model.
#include "agents.h"

char *trim(char *s) {
    while (*s == ' ' || *s == '\n' || *s == '\r')
        s++;
    int n = strlen(s);
    while (n && (s[n - 1] == ' ' || s[n - 1] == '\n' || s[n - 1] == '\r'))
        s[--n] = 0;
    return s;
}

static int letter(int c) {
    c = lower(c);
    return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c >= 0xc0;
}

// Does s start with these words? Returns their length.
static int lead(const char *s, const char *w) {
    int i = 0;
    for (; w[i]; i++)
        if (lower(s[i]) != w[i])
            return 0;
    return letter(s[i]) || s[i] == '\'' ? 0 : i;
}

static const char *sp(const char *s) {
    while (*s == ' ' || *s == ',')
        s++;
    return s;
}

static const char *skip(const char *s, const char *const *w) {
    for (int i = 0; w[i]; i++) {
        s = sp(s);
        int l = lead(s, w[i]);
        if (l) {
            s += l;
            i = -1;
        }
    }
    return sp(s);
}

static const char *const HI[] = {"hey", "hi",  "hello", "rook",   "ok", "okay", "so", "well",
                                 "now", "and", "also",  "please", "oh", "then", 0};

// Ways of asking for something to be done: "can you", "I'd like you to". "Can I" is a question.
const char *skip_polite(const char *s) {
    static const char *const P[] = {"hey",
                                    "hi",
                                    "hello",
                                    "rook",
                                    "ok",
                                    "okay",
                                    "so",
                                    "well",
                                    "now",
                                    "and",
                                    "also",
                                    "please",
                                    "oh",
                                    "then",
                                    "can you",
                                    "could you",
                                    "would you",
                                    "will you",
                                    "kindly",
                                    "just",
                                    "quickly",
                                    "go ahead and",
                                    "i want you to",
                                    "i need you to",
                                    "i'd like you to",
                                    "i would like you to",
                                    "i want to",
                                    "i'd like to",
                                    "i would like to",
                                    "let's",
                                    "lets",
                                    "you can",
                                    0};
    return skip(s, P);
}

static const char *const VERB[] = {
    "open",      "launch",  "start",  "run",       "play",   "close",   "quit",     "stop",   "exit",
    "kill",      "end",     "delete", "remove",    "erase",  "bin",     "trash",    "throw",  "rename",
    "undo",      "redo",    "revert", "reverse",   "switch", "change",  "turn",     "make",   "create",
    "write",     "add",     "append", "put",       "save",   "jot",     "note",     "take",   "remind",
    "nudge",     "set",     "every",  "dismiss",   "fire",   "boost",   "slow",     "fix",    "repair",
    "build",     "show",    "read",   "list",      "find",   "search",  "look",     "give",   "tell",
    "get",       "bring",   "edit",   "restart",   "reset",  "restore", "shut",     "cancel", "copy",
    "print",     "what",    "how",    "help",      "go",     "move",    "throttle", "wake",   "summarise",
    "summarize", "explain", "check",  "calculate", 0};

int is_command_word(const char *s) {
    s = skip_polite(s);
    for (int i = 0; VERB[i]; i++)
        if (lead(s, VERB[i]))
            return 1;
    return 0;
}

void bare(const char *l, char *o, int cap) {
    strlcpy_(o, skip_polite(l), cap);
    int n = strlen(o);
    for (;;) {
        while (n && strchr_(" .,!?", o[n - 1]))
            o[--n] = 0;
        if (n > 7 && !strcasecmp_(o + n - 7, " please"))
            n -= 7;
        else if (n > 5 && !strcasecmp_(o + n - 5, " rook"))
            n -= 5;
        else if (n > 4 && !strcasecmp_(o + n - 4, " now"))
            n -= 4;
        else
            break;
        o[n] = 0;
    }
    for (int i = 0; i < n; i++)
        o[i] = lower(o[i]);
}

// Is this sentence asking for something to be done? Only actions that change something need this to be
// SAYS_DO.
int says(const char *line) {
    static const char *const NEG[] = {"don't",       "dont",    "do not",    "never",      "didn't",
                                      "didnt",       "did not", "shouldn't", "should not", "mustn't",
                                      "must not",    "won't",   "no need",   "rather not", "stop asking",
                                      "stop trying", "can't",   "cannot",    "wasn't",     "haven't",
                                      "hasn't",      0},
                             *const Q[] = {"should",   "can i",     "can we",     "could i",   "could we",
                                           "may i",    "might i",   "did",        "does",      "do i",
                                           "do we",    "do you",    "do they",    "have",      "has",
                                           "had",      "was",       "were",       "why",       "how",
                                           "what",     "what's",    "whats",      "what'd",    "when",
                                           "who",      "who's",     "whose",      "which",     "where",
                                           "is",       "isn't",     "are",        "aren't",    "am",
                                           "will i",   "will it",   "will the",   "will this", "would i",
                                           "would it", "would the", "would that", "if",        "is it",
                                           0},
                             *const PAST[] = {"deleted",   "closed",    "renamed",  "opened",   "removed",
                                              "added",     "created",   "wrote",    "saved",    "undid",
                                              "undone",    "changed",   "switched", "stopped",  "crashed",
                                              "erased",    "lost",      "launched", "started",  "moved",
                                              "made",      "ran",       "quit",     "went",     "left",
                                              "broke",     "killed",    "ended",    "exited",   "replaced",
                                              "dismissed", "restarted", "finished", "reminded", "fixed",
                                              "slowed",    "boosted",   "set",      "put",      0},
                             // what follows these is the user's own text
                                 *const HOLDS[] = {"add",    "append",    "write", "put",    "jot",   "note",
                                                   "remind", "save",      "find",  "search", "tell",  "every",
                                                   "take",   "calculate", "make",  "create", "build", 0},
                             *const TEXT[] = {" saying ",
                                              " that says ",
                                              " which says ",
                                              " containing ",
                                              " with the text ",
                                              " with the words ",
                                              " that reads ",
                                              ": ",
                                              " \"",
                                              " '",
                                              0};
    const char *s = skip_polite(line), *h = skip(line, HI);
    int end = strlen(s);
    for (int i = 0; TEXT[i]; i++) {
        const char *p = strcasestr_(s, TEXT[i]);
        if (p)
            end = min(end, p - s);
    }
    for (int i = 0; HOLDS[i]; i++)
        if (lead(s, HOLDS[i]) && !lead(s, "make sure"))
            return SAYS_DO;
    for (int i = 0; i < end; i++)
        if (!i || !letter(s[i - 1]))
            for (int k = 0; NEG[k]; k++)
                if (lead(s + i, NEG[k]))
                    return SAYS_DONT;
    for (int k = 0; Q[k]; k++)
        if (lead(h, Q[k]))
            return SAYS_ASK;
    // "i already deleted it", "snake closed by itself": the first word isn't an order and a past tense
    // follows
    for (int k = 0; VERB[k]; k++)
        if (lead(s, VERB[k]))
            return SAYS_DO;
    const char *p = s;
    for (int w = 0; w < 5 && *p; w++) {
        if (w)
            for (int k = 0; PAST[k]; k++)
                if (lead(p, PAST[k]))
                    return SAYS_PAST;
        while (*p && *p != ' ')
            p++;
        while (*p == ' ')
            p++;
    }
    return SAYS_DO;
}

static int take_name(const char *a, const char *z, char *name, int cap) {
    while (a < z && (*a == ' ' || *a == '"' || *a == '\''))
        a++;
    while (z > a && strchr_(" \"',.:;!?", z[-1]))
        z--;
    if (z <= a)
        return 0;
    strlcpy_(name, a, min(cap, z - a + 1));
    return 1;
}

int note_parse(const char *line, char *name, int cap, const char **text) {
    static const char *const V[] = {"make", "create",   "write", "start", "save", "add",
                                    "take", "jot down", "new",   "open",  0},
                             *const A[] = {"a", "an", "the", "me", "my", "new", "text", "quick", "short", 0},
                             *const K[] = {"note", "file", "list", "memo", "document", "text file", 0},
                             *const C[] = {"called", "named", "titled", 0},
                             *const MARK[] = {" saying ",
                                              " that says ",
                                              " which says ",
                                              " says ",
                                              " containing ",
                                              " with the text ",
                                              " with the words ",
                                              " with the contents ",
                                              " that reads ",
                                              " that contains ",
                                              ": ",
                                              " with ",
                                              0};
    const char *s = skip_polite(line), *p = s;
    int l = 0, i;
    for (i = 0; V[i] && !(l = lead(p, V[i])); i++)
        ;
    if (V[i] && !strcmp(V[i], "open"))
        return 0;
    p = skip(p + l, A);
    for (i = 0, l = 0; K[i] && !(l = lead(p, K[i])); i++)
        ;
    if (!l)
        return 0;
    p = sp(p + l);
    for (i = 0, l = 0; C[i] && !(l = lead(p, C[i])); i++)
        ;
    if (!l)
        return 0;
    p = sp(p + l);
    const char *m = 0;
    int ml = 0;
    for (i = 0; MARK[i]; i++) {
        const char *q = strcasestr_(p, MARK[i]);
        // " with " is only a marker when nothing clearer follows
        if (q && !(i == NEL(MARK) - 2 && m) && (!m || q < m))
            m = q, ml = strlen(MARK[i]);
    }
    *text = m ? m + ml : 0;
    if (m)
        while (**text == ' ')
            (*text)++;
    return take_name(p, m ? m : p + strlen(p), name, cap);
}

int add_parse(const char *line, char *name, int cap, char **text) {
    static const char *const D[] = {"write down that",
                                    "write down",
                                    "jot down that",
                                    "jot down",
                                    "note down that",
                                    "note down",
                                    "note that",
                                    "make a note that",
                                    "take a note that",
                                    "make a note to",
                                    "take a note",
                                    "make a note",
                                    "add",
                                    "append",
                                    "put",
                                    0},
                             *const TO[] = {" to ", " in ", " into ", " onto ", " on ", 0},
                             *const A[] = {"the", "my", "a", "note", "file", "list", "called", 0};
    const char *s = skip_polite(line);
    int l = 0, i;
    for (i = 0; D[i] && !(l = lead(s, D[i])); i++)
        ;
    if (!l)
        return 0;
    int strict = i >= 12; // "add", "append" and "put" need a file to go to
    s += l;
    while (*s == ' ' || *s == ':')
        s++;
    if (!*s)
        return 0;
    const char *best = 0;
    for (int k = 0; TO[k]; k++) {
        const char *p = s, *q;
        while ((q = strcasestr_(p, TO[k]))) {
            const char *n = skip(q + strlen(TO[k]), A);
            char t[64];
            if (*n && (!best || q > best) && take_name(n, n + strlen(n), t, 64)) {
                clean(t);
                int tl = strlen(t);
                for (int e = 0; e < 3 && !f_resolve(t); e++) { // "the shopping list" may be shopping.txt
                    static const char *E[] = {"-list", "-note", "-file"};
                    if (tl > 5 && !strcasecmp_(t + tl - 5, E[e])) {
                        t[tl - 5] = 0;
                        if (!f_resolve(t))
                            t[tl - 5] = '-';
                    }
                }
                char *dot = strchr_(t, '.');
                if (f_resolve(t) || (dot && dot[1] && !strchr_(t, ' ')))
                    best = q, strlcpy_(name, t, cap);
            }
            p = q + 1;
        }
    }
    if (!best && strict)
        return 0;
    if (!best)
        strlcpy_(name, "notes.txt", cap);
    const char *z = best ? best : s + strlen(s);
    *text = kstrndup(s, z - s);
    return 1;
}
