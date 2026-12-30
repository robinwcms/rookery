// Questions that don't hold anybody up. The agent that asks leaves behind what it wanted to do and carries
// on; the action is finished here, when the answer comes.
#include "agents.h"
#define LATE_S 600
static ask Q[16];
static int qid = 1;

ask *ask_later(const char *who, const char *yes, const char *no, int (*fn)(int, ask *, sbuf *), const char *f,
               ...) {
    char t[900];
    va_list v;
    va_start(v, f);
    vsnprintf_(t, sizeof t, f, v);
    va_end(v);
    for (int i = 0; i < NEL(Q); i++)
        if (!Q[i].id) {
            ask *q = &Q[i];
            memset(q, 0, sizeof *q);
            q->id = qid++;
            q->at = ms_now();
            q->fn = fn;
            q->a = agent_named(who);
            strlcpy_(q->who, who, 16);
            q->card = card(who, yes, no, t);
            if (q->a)
                agent_state(q->a, A_WAIT, "waiting for you");
            return q;
        }
    return 0;
}

static void drop(ask *q) {
    if (q->text)
        kfree(q->text);
    if (q->out.s)
        kfree(q->out.s);
    memset(q, 0, sizeof *q);
}

static void finish(ask *q, int ans) {
    citem *c = chat_get(q->card);
    if (c && !c->answer)
        card_answer(q->card, ans);
    int more = 0;
    for (int i = 0; i < NEL(Q); i++)
        more |= Q[i].id && &Q[i] != q && !Q[i].done && Q[i].a == q->a;
    q->done = 1;
    if (q->a && !more && q->a->state == A_WAIT)
        agent_state(q->a, A_IDLE, "%s", "");
    q->ok = q->fn(ans, q, &q->out);
    if (q->waited) // big_loop picks it up
        return;
    if (q->out.len) {
        chat(C_SAY, q->who, "on this machine", "%s", q->out.s);
        if (q->a == rook)
            remember('A', q->out.s);
    }
    drop(q);
}

int ask_result(ask *q, sbuf *o) {
    int id = q->id;
    q->waited = 1;
    while (q->id == id && !q->done && !rook_waiting() && !cancel)
        sleep_ms(30);
    if (!q->done) {
        q->waited = 0;
        sb_puts(o, "The user has been asked and hasn't answered yet. When they do, the system finishes this "
                   "and tells them. "
                   "Don't ask again.");
        return 0;
    }
    int ok = q->ok;
    sb_puts(o, q->out.s ? q->out.s : "Done.");
    drop(q);
    return ok;
}

void asks_finish(void) {
    for (int i = 0; i < NEL(Q); i++)
        if (Q[i].id && !Q[i].done)
            finish(&Q[i], ANS_LATE);
}

void asks_thread(void *z) {
    (void)z;
    for (;;) {
        sleep_ms(30);
        for (int i = 0; i < NEL(Q); i++) {
            ask *q = &Q[i];
            if (!q->id || q->done)
                continue;
            citem *c = chat_get(q->card);
            int a = c ? c->answer : ANS_LATE;
            if (!a && ms_now() - q->at > LATE_S * 1000)
                a = ANS_LATE;
            if (a)
                finish(q, a);
        }
    }
}
