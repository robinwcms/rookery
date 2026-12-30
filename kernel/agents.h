// Shared between the files that make up the agents
#pragma once
#include "k.h"

typedef struct {
    char name[64], to[64];
    char *text;
    int secs;
    // set by rook, never by the larger model
    u32 at;    // when, as a date
    int fixed; // `at` is a time of day
    int every; // repeat a reminder
} args;

typedef struct {
    const char *name;
    int cap;
    const char *use, *what;
} tdef;

extern const tdef TD[];
extern const int NTD;
extern agent *rook, *warden, *scribe, *smith;
extern int cancel; // the user said stop

// ---- tools.c: the only way an agent can change anything
int tool(agent *a, const char *name, args *g, sbuf *o); // 1 done, 0 not done, 2 waiting for the user
void clean(char *name);
file *app_file(const char *);
agent *new_agent(const char *n, const char *role, int caps, int core);
void stop_proc(thread *);
void status_line(char *b, int cap);
void procs(sbuf *);
void wrote_reset(const char *goal);
void agents_store(void);
void agents_restore_all(void);

// ---- ask.c: questions that don't hold anybody up
typedef struct ask {
    int id, card;
    u32 at;
    int (*fn)(int ans, struct ask *, sbuf *o); // says what happened; returns 1 if it was done
    agent *a;
    char who[16], name[64];
    char *text;
    int jid, waited, done, ok;
    u32 pid;
    sbuf out;
} ask;

ask *ask_later(const char *who, const char *yes, const char *no, int (*fn)(int, ask *, sbuf *),
               const char *fmt, ...) __attribute__((format(printf, 5, 6)));
int ask_result(ask *, sbuf *o); // for the larger model: waits, unless the user has something else to do
void asks_finish(void);
void asks_thread(void *);

// ---- when.c: dates and times in the user's own words
typedef struct {
    int found, bad;  // bad: there is a time in it, but not one I know
    u32 due;         // when
    u32 every;       // 0 once, otherwise seconds
    int fixed;       // a time of day rather than a length of time
    char say[80];    // "in 2 weeks", "tomorrow at 09:00"
    char rest[1024]; // the sentence without the time
} when;

void when_parse(const char *s, u32 now, when *w);
void tstr(u32 e, char *b, int cap);
void date_str(u32 e, char *b, int cap); // 2026-12-31 17:00:00
u32 date_parse(const char *s);
void span_str(u32 s, char *b, int cap);

// ---- words.c: rules about wording that shouldn't depend on a guess
enum { SAYS_DO, SAYS_DONT, SAYS_ASK, SAYS_PAST };

int says(const char *line);
int note_parse(const char *line, char *name, int cap,
               const char **text); // "make a note called NAME saying TEXT"
int add_parse(const char *line, char *name, int cap,
              char **text); // "add TEXT to NAME", "write down that TEXT"
const char *skip_polite(const char *);
int is_command_word(const char *);
void bare(const char *line, char *out, int cap); // lower case, without politeness or punctuation
char *trim(char *);

// ---- link.c: the host and the larger model
char *think_big(const char *who, sbuf *b, char *err, int cap, int user);
int turn(sbuf *b, char role, const char *s, int n);

// ---- claude.c
int big_loop(agent *a, const char *goal, int use_mem, int quiet, sbuf *final);
void remember(char role, const char *s);

// ---- rook.c
int local(agent *a, thought *t, const char *line, sbuf *o, int *card);
void rook_thread(void *);
int rook_waiting(void); // commands in line
