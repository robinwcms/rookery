// Dates and times in the user's own words. Nothing is guessed: a unit that isn't in the table is reported
// back.
#include "agents.h"
static const char *DAY[] = {"Thursday", "Friday", "Saturday", "Sunday", "Monday", "Tuesday", "Wednesday"},
                  *MON[] = {"January", "February", "March",     "April",   "May",      "June",
                            "July",    "August",   "September", "October", "November", "December"};
#define DAYS 86400u

static void civil(u32 e, int *y, int *m, int *d) {
    u32 z = e / DAYS + 719468, era = z / 146097, doe = z - era * 146097,
        yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365,
        doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153;
    *d = doy - (153 * mp + 2) / 5 + 1;
    *m = mp < 10 ? mp + 3 : mp - 9;
    *y = yoe + era * 400 + (*m <= 2);
}

static u32 day_of(int y, int m, int d) {
    y -= m <= 2;
    int e = y / 400, yo = y - e * 400, dy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    return e * 146097 + yo * 365 + yo / 4 - yo / 100 + dy - 719468;
}

static int month_len(int y, int m) {
    return day_of(m == 12 ? y + 1 : y, m == 12 ? 1 : m + 1, 1) - day_of(y, m, 1);
}

static u32 add_months(u32 e, int n) {
    int y, m, d;
    civil(e, &y, &m, &d);
    m += n - 1;
    y += m / 12;
    m = m % 12 + 1;
    return day_of(y, m, min(d, month_len(y, m))) * DAYS + e % DAYS;
}

void tstr(u32 e, char *b, int cap) {
    int y, m, d;
    civil(e, &y, &m, &d);
    snprintf_(b, cap, "%02u:%02u on %s %d %s %d", e / 3600 % 24, e / 60 % 60, DAY[e / DAYS % 7], d,
              MON[m - 1], y);
}

void date_str(u32 e, char *b, int cap) {
    int y, m, d;
    civil(e, &y, &m, &d);
    snprintf_(b, cap, "%04d-%02d-%02d %02u:%02u:%02u", y, m, d, e / 3600 % 24, e / 60 % 60, e % 60);
}

u32 date_parse(const char *s) {
    int v[6];
    for (int i = 0; i < 6; i++) {
        while (*s && !(*s >= '0' && *s <= '9'))
            s++;
        if (!*s)
            return 0;
        v[i] = atoi_(s);
        while (*s >= '0' && *s <= '9')
            s++;
    }
    if (v[0] < 1970 || v[0] > 2099 || v[1] < 1 || v[1] > 12 || v[2] < 1 || v[2] > month_len(v[0], v[1]) ||
        v[3] > 23 || v[4] > 59 || v[5] > 59)
        return 0;
    return day_of(v[0], v[1], v[2]) * DAYS + v[3] * 3600 + v[4] * 60 + v[5];
}

void span_str(u32 s, char *b, int cap) {
    static const struct {
        u32 n;
        const char *w;
    } U[] = {{DAYS, "day"}, {3600, "hour"}, {60, "minute"}, {1, "second"}};

    int n = 0;
    b[0] = 0;
    for (int i = 0; i < 4; i++) {
        u32 k = s / U[i].n;
        s %= U[i].n;
        if (k)
            n += snprintf_(b + n, cap - n, "%s%u %s%s", n ? " " : "", k, U[i].w, k == 1 ? "" : "s");
    }
    if (!n)
        strlcpy_(b, "0 seconds", cap);
}

// ---- words of the sentence
#define NW 120
static const char *src;
static int wa[NW], wb[NW], nw;
static char used[NW];

static int is(int i, const char *w) {
    if (i < 0 || i >= nw)
        return 0;
    int l = strlen(w);
    if (wb[i] - wa[i] != l)
        return 0;
    for (int k = 0; k < l; k++)
        if (lower(src[wa[i] + k]) != w[k])
            return 0;
    return 1;
}

static int any(int i, const char *const *w) {
    for (int k = 0; w[k]; k++)
        if (is(i, w[k]))
            return k + 1;
    return 0;
}

static int digit(int i) {
    return i >= 0 && i < nw && src[wa[i]] >= '0' && src[wa[i]] <= '9';
}

static void split(const char *s) {
    src = s;
    nw = 0;
    memset(used, 0, sizeof used);
    for (int i = 0; s[i] && nw < NW;) {
        int c = (u8)s[i], num = c >= '0' && c <= '9', j = i + 1;
        if (c <= 32) {
            i++;
            continue;
        }
        if (num)
            while ((s[j] >= '0' && s[j] <= '9') ||
                   ((s[j] == '.' || s[j] == ':') && s[j + 1] >= '0' && s[j + 1] <= '9'))
                j++;
        else if (lower(c) >= 'a')
            while (lower(s[j]) >= 'a' || s[j] == '\'')
                j++;
        wa[nw] = i;
        wb[nw++] = j;
        i = j;
    }
}

// thousandths, so that 1.5 hours is exact. Returns how many words it took.
static int amount(int i, int *v) {
    static const char *const N[] = {"one",     "two",       "three",    "four",     "five",
                                    "six",     "seven",     "eight",    "nine",     "ten",
                                    "eleven",  "twelve",    "thirteen", "fourteen", "fifteen",
                                    "sixteen", "seventeen", "eighteen", "nineteen", 0},
                             *const T[] = {"twenty", "thirty", "forty", "fifty", "sixty", "ninety", 0};
    static const int TV[] = {20, 30, 40, 50, 60, 90};
    int k, n = 0;
    *v = 0;
    if (digit(i)) {
        const char *p = src + wa[i];
        int w = 0, f = 100, dot = 0;
        for (; p < src + wb[i]; p++) {
            if (*p == ':')
                return 0;
            if (*p == '.') {
                if (dot++)
                    return 0;
            } else if (dot) {
                *v += (*p - '0') * f;
                f /= 10;
            } else if ((w = w * 10 + *p - '0') > 100000)
                return 0;
        }
        *v += w * 1000;
        n = 1;
    } else if ((k = any(i, T))) {
        *v = TV[k - 1] * 1000;
        n = 1;
        if ((k = any(i + 1, N)) && k < 10)
            *v += k * 1000, n = 2;
    } else if ((k = any(i, N))) {
        *v = k * 1000;
        n = 1;
    } else if (is(i, "half")) {
        *v = 500;
        return is(i + 1, "a") || is(i + 1, "an") ? 2 : 1;
    } else if (is(i, "a") || is(i, "an")) {
        if (is(i + 1, "couple") || is(i + 1, "pair")) {
            *v = 2000;
            return is(i + 2, "of") ? 3 : 2;
        }
        if (is(i + 1, "half"))
            return *v = 500, 2;
        if (is(i + 1, "quarter") && is(i + 2, "of") && (is(i + 3, "an") || is(i + 3, "a")))
            return *v = 250, 4;
        *v = 1000;
        return 1;
    }
    if (n && is(i + n, "and") && (is(i + n + 1, "a") && is(i + n + 2, "half")))
        *v += 500, n += 3;
    return n;
}

// seconds in a unit, -1 a month, -12 a year, 0 not one I know
static int unit(int i) {
    static const struct {
        const char *w;
        int s;
    } U[] = {{"s", 1},
             {"sec", 1},
             {"secs", 1},
             {"second", 1},
             {"seconds", 1},
             {"m", 60},
             {"min", 60},
             {"mins", 60},
             {"minute", 60},
             {"minutes", 60},
             {"h", 3600},
             {"hr", 3600},
             {"hrs", 3600},
             {"hour", 3600},
             {"hours", 3600},
             {"d", 86400},
             {"day", 86400},
             {"days", 86400},
             {"w", 604800},
             {"wk", 604800},
             {"wks", 604800},
             {"week", 604800},
             {"weeks", 604800},
             {"month", -1},
             {"months", -1},
             {"year", -12},
             {"years", -12},
             {"fortnight", 1209600},
             {"fortnights", 1209600}};

    for (int k = 0; k < NEL(U); k++)
        if (is(i, U[k].w))
            return U[k].s;
    return 0;
}

// "1 hour and 30 minutes", "an hour and a half". Adds to *e. Returns words taken, 0 none, -1 not a unit I
// know.
static int length(int i, u32 *e) {
    int n = 0;
    u32 t = *e;
    for (;;) {
        int v, j = i + n, k;
        if (n && is(j, "and"))
            j++;
        k = amount(j, &v);
        if (!k)
            break;
        int u = unit(j + k);
        if (!u) {
            if (n)
                break;
            return -1;
        }
        if (u < 0) {
            if (v % 1000)
                return -1;
            if (v / 1000 * -u > 120)
                return -1;
            t = add_months(t, v / 1000 * -u);
        } else {
            if ((u64)v * u / 1000 > 3660ull * DAYS)
                return -1;
            t += (u32)((u64)v * u / 1000);
        }
        n = j + k + 1 - i;
        if (u > 0 && is(i + n, "and") && is(i + n + 1, "a") && is(i + n + 2, "half") && !unit(i + n + 3)) {
            t += u / 2;
            n += 3;
        }
    }
    *e = t;
    return n;
}

// "5pm", "17:30", "5", "noon". Minutes after midnight; *sure is 0 when am or pm wasn't said.
static int clock_time(int i, int *m, int *sure) {
    *sure = 1;
    if (is(i, "noon") || is(i, "midday"))
        return *m = 720, 1;
    if (is(i, "midnight"))
        return *m = 0, 1;
    if (!digit(i))
        return 0;
    const char *p = src + wa[i];
    int h = atoi_(p), mi = 0, n = 1;
    while (p < src + wb[i] && *p >= '0' && *p <= '9')
        p++;
    int colon = p < src + wb[i];
    if (colon) {
        mi = atoi_(p + 1);
        if (wb[i] - (p + 1 - src) != 2)
            return 0;
    }
    if (is(i + n, "o'clock"))
        n++;
    int pm = is(i + n, "pm") || (is(i + n, "p") && is(i + n + 1, ".") && is(i + n + 2, "m")),
        am = is(i + n, "am") || (is(i + n, "a") && is(i + n + 1, ".") && is(i + n + 2, "m"));
    if (pm || am)
        n += is(i + n + 1, ".") && is(i + n + 2, "m") ? 3 : 1;
    if (h > 23 || mi > 59 || ((am || pm) && (h > 12 || !h)))
        return 0;
    if (am || pm)
        h = h % 12 + (pm ? 12 : 0);
    else if (h && h <= 12)
        *sure = colon && src[wa[i]] == '0';
    *m = h * 60 + mi;
    return n;
}

static int weekday(int i) { // 1 for the day the calendar starts on
    static const char *const A[] = {"thursday", "friday",  "saturday",  "sunday",
                                    "monday",   "tuesday", "wednesday", 0},
                             *const S[] = {"thursdays", "fridays",  "saturdays",  "sundays",
                                           "mondays",   "tuesdays", "wednesdays", 0};
    int k = any(i, A);
    return k ? k : any(i, S);
}

static int part(int i) { // hour that a part of the day stands for
    return is(i, "morning")     ? 8
           : is(i, "lunchtime") ? 12
           : is(i, "afternoon") ? 14
           : is(i, "evening")   ? 18
           : is(i, "night")     ? 21
                                : 0;
}

static void take(int i, int n) {
    for (; n > 0; n--, i++)
        if (i >= 0 && i < nw)
            used[i] = 1;
}

static void left_over(when *w) {
    int o = 0, from = 0, cap = sizeof w->rest;
    for (int i = 0; i <= nw; i++)
        if (i == nw || used[i]) {
            int to = i == nw ? (int)strlen(src) : wa[i];
            for (int k = from; k < to && o < cap - 1; k++)
                if (!(src[k] == ' ' && (!o || w->rest[o - 1] == ' ') && k == from))
                    w->rest[o++] = src[k];
            if (i < nw)
                from = wb[i];
        }
    while (o && strchr_(" ,.", w->rest[o - 1]))
        o--;
    w->rest[o] = 0;
}

void when_parse(const char *s, u32 now, when *w) {
    static const char *const M[] = {"january", "february",  "march",   "april",    "may",      "june", "july",
                                    "august",  "september", "october", "november", "december", 0};
    memset(w, 0, sizeof *w);
    split(s);
    u32 today = now / DAYS * DAYS;
    int day = -1, mins = -1, sure = 1, wd = 0, n, m, k; // day: how many from today
    u32 date = 0;
    // every ...
    for (int i = 0; i < nw && !w->every; i++) {
        int each = is(i, "every") || is(i, "each"), j = i + 1, step = 1;
        if (is(i, "hourly") || is(i, "daily") || is(i, "weekly")) {
            w->every = is(i, "hourly") ? 3600 : is(i, "daily") ? DAYS : 7 * DAYS;
            take(i, 1);
            break;
        }
        if (!each)
            continue;
        if (is(j, "other") || is(j, "second"))
            if (unit(j + 1) || weekday(j + 1))
                step = 2, j++;
        int u = unit(j);
        if (part(j)) {
            w->every = DAYS;
            mins = part(j) * 60;
            take(i, j + 1 - i);
        } else if ((k = weekday(j))) {
            w->every = 7 * DAYS * step;
            wd = k;
            take(i, j + 1 - i);
            if (part(j + 1))
                mins = part(j + 1) * 60, take(j + 1, 1);
        } else if (u > 0) {
            w->every = u * step;
            take(i, j + 1 - i);
        } else {
            u32 e = 0;
            n = u ? -1 : length(j, &e);
            if (n <= 0 || !e) {
                w->bad = 1;
                return;
            }
            w->every = e;
            take(i, j + n - i);
        }
    }
    // in ...
    if (!w->every)
        for (int i = 0; i < nw; i++) {
            if (!is(i, "in") && !is(i, "after") && !is(i, "within"))
                continue;
            if (is(i + 1, "the") && part(i + 2)) {
                mins = part(i + 2) * 60;
                take(i, 3);
                continue;
            }
            u32 e = now;
            n = length(i + 1, &e);
            if (n < 0 && (digit(i + 1) || !is(i + 1, "a"))) {
                w->bad = 1;
                return;
            }
            if (n > 0) {
                w->due = e;
                take(i, n + 1);
                break;
            }
        }
    if (!w->due) {
        for (int i = 0; i < nw; i++) {
            if (used[i])
                continue;
            if ((k = any(i, M)) && (digit(i - 1) || digit(i + 1) || (digit(i - 2) && i > 1))) { // a date
                static const char *const th[] = {"st", "nd", "rd", "th", 0};
                int at =
                    digit(i + 1) && !digit(i - 1) && !(any(i - 1, th) || is(i - 1, "of")) ? i + 1 : i - 1;
                int a = min(i, at), b = max(i, at);
                while (at > 0 && !digit(at))
                    a = --at;
                int d = digit(at) ? atoi_(src + wa[at]) : 0, y, mm, dd;
                if (any(b + 1, th))
                    b++;
                civil(now, &y, &mm, &dd);
                if (d < 1 || d > month_len(y, k)) {
                    w->bad = 1;
                    return;
                }
                date = day_of(y, k, d) * DAYS;
                if (date < today)
                    date = day_of(y + 1, k, d) * DAYS;
                if (is(a - 1, "the"))
                    a--;
                if (is(a - 1, "on"))
                    a--;
                take(a, b - a + 1);
            } else if (is(i, "today"))
                day = 0, take(i, 1);
            else if (is(i, "tonight"))
                day = 0, mins = mins < 0 ? 20 * 60 : mins, take(i, 1);
            else if (is(i, "tomorrow")) {
                day = 1;
                take(i, 1);
                if (part(i + 1))
                    mins = part(i + 1) * 60, take(i + 1, 1);
            } else if (is(i, "this") && part(i + 1))
                day = 0, mins = part(i + 1) * 60, take(i, 2);
            else if (is(i, "next") && (is(i + 1, "week") || is(i + 1, "month"))) {
                date = is(i + 1, "week") ? today + 7 * DAYS : add_months(today, 1);
                take(i, 2);
            } else if (!w->every && !wd && (k = weekday(i)) &&
                       (is(i - 1, "on") || is(i - 1, "next") || is(i - 1, "this") || is(i - 1, "me"))) {
                wd = k;
                int a = is(i - 1, "me") ? i : i - 1;
                if (is(a - 1, "on"))
                    a--;
                take(a, i - a + 1);
                if (part(i + 1))
                    mins = part(i + 1) * 60, take(i + 1, 1);
            }
        }
        for (int i = 0; i < nw; i++) {
            if (used[i])
                continue;
            int at = is(i, "at") || is(i, "by");
            if (at && (n = clock_time(i + 1, &m, &k))) {
                mins = m;
                sure = k;
                take(i, n + 1);
                break;
            }
            if (!at && digit(i) && (n = clock_time(i, &m, &k)) && n > 1) {
                mins = m;
                take(i, n);
                break;
            }
        }
        int dated = date || day >= 0 || wd;
        if (dated || mins >= 0) {
            w->fixed = 1;
            int late = mins < 0 ? 9 * 60 : mins;
            if (!sure && mins >= 0) { // "at 5": the next one today, or the sensible one on another day
                int soon = now % DAYS / 60;
                if ((!dated || day == 0) && !w->every)
                    late = late % 720 > soon || late % 720 + 720 <= soon ? late % 720 : late % 720 + 720;
                else if (late < 7 * 60)
                    late += 720;
            }
            u32 base = date ? date : today + (day > 0 ? day : 0) * DAYS;
            if (wd) {
                while (base / DAYS % 7 != (u32)wd - 1)
                    base += DAYS;
                if (base + late * 60 <= now)
                    base += 7 * DAYS;
            }
            w->due = base + late * 60;
            if (w->due <= now) {
                if (!dated || w->every)
                    w->due += DAYS;
                else {
                    w->bad = 1;
                    return;
                }
            }
        }
    }
    // "a 10 minute timer": a length on its own
    if (!w->every && !w->due)
        for (int i = 0; i < nw; i++) {
            u32 e = now;
            int v;
            if ((is(i, "a") || is(i, "an")) && !unit(i + 1) && !is(i + 1, "half") && !is(i + 1, "quarter") &&
                !is(i + 1, "couple"))
                continue;
            if (amount(i, &v) && (n = length(i, &e)) > 0) {
                if (is(i - 1, "for"))
                    i--, n++;
                w->due = e;
                take(i, n);
                break;
            }
            if (digit(i) && nw - i > 1) {
                w->bad = 1;
                return;
            }
        }
    if (w->every && !w->due)
        w->due = now + w->every;
    w->found = w->due != 0;
    if (!w->found)
        return;
    left_over(w);
    char hm[24], sp[64];
    snprintf_(hm, 24, "%02u:%02u", w->due / 3600 % 24, w->due / 60 % 60);
    u32 dd = w->due / DAYS - now / DAYS;
    if (w->every) {
        span_str(w->every, sp, 64);
        const char *one = w->every == 60         ? "minute"
                          : w->every == 3600     ? "hour"
                          : w->every == DAYS     ? "day"
                          : w->every == 7 * DAYS ? "week"
                                                 : 0;
        if (wd)
            snprintf_(w->say, 80, "every %s%s at %s", w->every > 7 * DAYS ? "other " : "", DAY[wd - 1], hm);
        else
            snprintf_(w->say, 80, "every %s%s%s", one ? one : sp, w->fixed ? " at " : "", w->fixed ? hm : "");
    } else if (!w->fixed) {
        if (w->due - now < 60 * DAYS) {
            span_str(w->due - now, sp, 64);
            snprintf_(w->say, 80, "in %s", sp);
        } else {
            int y, mo, d;
            civil(w->due, &y, &mo, &d);
            snprintf_(w->say, 80, "on %d %s %d at %s", d, MON[mo - 1], y, hm);
        }
    } else if (dd < 2)
        snprintf_(w->say, 80, "%s at %s", dd ? "tomorrow" : "today", hm);
    else {
        int y, mo, d;
        civil(w->due, &y, &mo, &d);
        snprintf_(w->say, 80, "on %s %d %s%s at %s", DAY[w->due / DAYS % 7], d, MON[mo - 1],
                  dd > 300 ? " next year" : "", hm);
    }
}
