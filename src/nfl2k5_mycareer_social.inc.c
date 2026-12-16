/* Social: the MyPlayer's feed, on the Phone (included by nfl2k5_mycareer_home.c after the week
 * file and before the rivals file; shares their helpers and state).
 *
 * A scrollable feed of short text posts about the MyPlayer, newest first, from a handful of
 * fictional accounts -- never a real person or a real outlet:
 *   - the team's own account ("<Nick> Locker Room"),
 *   - a beat writer (Renee Castillo of Gridiron Weekly, the press room's own fictional reporter),
 *   - a league-news account ("League Desk"),
 *   - home fans and the other side's fans (generic fan handles made from the team nickname).
 *
 * Every post comes from something that really happened in the career, through code the career
 * already has: the final score and the MyPlayer's own final stat line (the per-game numbers the
 * rivals file reads), a new rival, the rivalry week, a rivalry goal met or missed, the press
 * conference answer the player picked, a gold medal in practice, a perfect Film Room, a rating
 * bought up to a round number, a new contract, a trade, a trade request. Plain text only: no
 * generated voices or images.
 *
 * Saved in <root>\saves\mycareer-home\social\<career>.feed.txt; never in the pack's save. */

#include <stdarg.h>

#define SO_POSTS  40                    /* posts kept (oldest dropped) */
#define SO_TEXT   200
#define SO_COLS   50                     /* a post's text, columns per line (the game font: ~8.6 px a character, seen in game) */
#define SO_LINES  4                      /* lines of a post's text in the feed */
#define SO_TOP    78.0f                  /* the feed's first row */
#define SO_BOTTOM 364.0f                 /* nothing drawn below this but the hints */
#define SO_STEP   18.0f

enum { SO_TEAM, SO_BEAT, SO_LEAGUE, SO_FAN, SO_RIVALFAN, SO_KINDS };
enum { SO_ROUGH, SO_QUIET, SO_SOLID, SO_BIG, SO_GRADES };   /* how the day went, from his stats */

typedef struct {
    int game;                            /* games posted about when this went up: its age in weeks */
    int kind;
    unsigned clock;                      /* the feed's minute clock when posted (for "12m", "3h") */
    unsigned likes, reposts;
    char name[40], handle[40];
    char text[SO_TEXT];
} SoPost;

static struct {
    char path[MAX_PATH];
    char forkey[96];
    int valid;
    SoPost p[SO_POSTS];
    int n;                               /* posts held, newest last */
    int games;                           /* games posted about */
    int game_sw;                         /* the last game posted about (season week) */
    unsigned clock;
    int unseen;                          /* posts since the feed was last opened */
    int test;                            /* sample posts: dropped when a real one comes */
    int filling;                         /* the samples are being made: nothing is dropped meanwhile */
    char team[32];                       /* the MyPlayer's team nickname at the last home */
    long long salary;                    /* his contract a year at the last home (0 unknown) */
    int rival_sw;                        /* the rivalry week last announced */
    /* the game just played, for the posts that follow it */
    int have_score, us, them, last_result, last_grade;
    char last_opp[32];
    /* the press conference: the most newsworthy answer, posted when it ends */
    int press_w, press_fans, press_coach;
    char press_topic[64], press_a[72];
    /* the panel */
    int pick, top;
} s_so;

#define SO_LOG(...) do { fprintf(stderr, "[SOCIAL] " __VA_ARGS__); fflush(stderr); } while (0)

/* ---- the save ------------------------------------------------------------------------------ */

/* '|' separates fields (and is the pad-glyph marker in drawn text), so it may not be in a post */
static void so_clean(char *s)
{
    for (; *s; s++) if (*s == '|' || *s == '\r' || *s == '\n' || (unsigned char)*s < 32 || (unsigned char)*s > 126) *s = ' ';
}

static void so_save(void)
{
    FILE *f;
    int i;
    if (!s_so.path[0] || s_so.test) return;          /* sample posts never reach a career's file */
    f = fopen(s_so.path, "wb");
    if (!f) { SO_LOG("could not write %s\n", s_so.path); return; }
    fprintf(f, "version=2\ngames=%d\ngamesw=%d\nclock=%u\nunseen=%d\nteam=%s\nsalary=%lld\nrivalsw=%d\n", s_so.games, s_so.game_sw,
            s_so.clock, s_so.unseen, s_so.team, s_so.salary, s_so.rival_sw);
    for (i = 0; i < s_so.n; i++) {
        const SoPost *p = &s_so.p[i];
        fprintf(f, "post=%d|%d|%u|%u|%u|%s|%s|%s\n", p->game, p->kind, p->clock, p->likes, p->reposts, p->name, p->handle, p->text);
    }
    fclose(f);
}

/* one '|'-separated field out of p, advancing it; returns the field (never NULL) */
static char *so_field(char **p)
{
    char *s = *p, *bar = strchr(s, '|');
    if (bar) { *bar = 0; *p = bar + 1; } else *p = s + strlen(s);
    return s;
}

static void so_load(void)
{
    FILE *f = fopen(s_so.path, "rb");
    char ln[512];
    s_so.n = s_so.games = s_so.unseen = 0;
    s_so.game_sw = s_so.rival_sw = 0;
    s_so.clock = 0;
    s_so.team[0] = 0;
    s_so.salary = 0;
    if (!f) return;
    while (fgets(ln, sizeof ln, f)) {
        char *nl = ln + strcspn(ln, "\r\n");
        *nl = 0;
        if (!strncmp(ln, "games=", 6)) s_so.games = atoi(ln + 6);
        else if (!strncmp(ln, "gamesw=", 7)) s_so.game_sw = atoi(ln + 7);
        else if (!strncmp(ln, "clock=", 6)) s_so.clock = (unsigned)strtoul(ln + 6, NULL, 10);
        else if (!strncmp(ln, "unseen=", 7)) s_so.unseen = atoi(ln + 7);
        else if (!strncmp(ln, "team=", 5)) { snprintf(s_so.team, sizeof s_so.team, "%s", ln + 5); so_clean(s_so.team); }
        else if (!strncmp(ln, "salary=", 7)) s_so.salary = _strtoi64(ln + 7, NULL, 10);
        else if (!strncmp(ln, "rivalsw=", 8)) s_so.rival_sw = atoi(ln + 8);
        else if (!strncmp(ln, "post=", 5) && s_so.n < SO_POSTS) {
            SoPost *p = &s_so.p[s_so.n];
            char *q = ln + 5;
            memset(p, 0, sizeof *p);
            p->game = atoi(so_field(&q));
            p->kind = atoi(so_field(&q));
            p->clock = (unsigned)strtoul(so_field(&q), NULL, 10);
            p->likes = (unsigned)strtoul(so_field(&q), NULL, 10);
            p->reposts = (unsigned)strtoul(so_field(&q), NULL, 10);
            snprintf(p->name, sizeof p->name, "%s", so_field(&q));
            snprintf(p->handle, sizeof p->handle, "%s", so_field(&q));
            snprintf(p->text, sizeof p->text, "%s", so_field(&q));
            if (p->kind < 0 || p->kind >= SO_KINDS) p->kind = SO_FAN;
            if (p->game < 0) p->game = 0;
            if (p->text[0] && p->name[0]) s_so.n++;
        }
    }
    fclose(f);
    if (s_so.games < 0) s_so.games = 0;
    if (s_so.unseen < 0) s_so.unseen = 0;
    if (s_so.unseen > s_so.n) s_so.unseen = s_so.n;
}

static void so_test_fill(void);

/* the career's file, opened once per career (the rivals file's own pattern) */
static int so_ready(void)
{
    char path[MAX_PATH], safe[96], *sl;
    int i;
    if (!s_c.valid) return 0;
    if (s_so.valid && !strcmp(s_so.forkey, s_c.key)) return 1;
    snprintf(path, sizeof path, "%s", s_ini);
    sl = strrchr(path, '\\');
    if (!sl) return 0;
    *sl = 0;
    snprintf(sl, sizeof path - (size_t)(sl - path), "\\social");
    CreateDirectoryA(path, NULL);
    for (i = 0; s_c.key[i] && i < (int)sizeof safe - 1; i++) safe[i] = isalnum((unsigned char)s_c.key[i]) || s_c.key[i] == '-' ? s_c.key[i] : '_';
    safe[i] = 0;
    snprintf(path + strlen(path), sizeof path - strlen(path), "\\%s.feed.txt", safe);
    snprintf(s_so.path, sizeof s_so.path, "%s", path);
    s_so.test = 0;
    so_load();
    s_so.valid = 1;
    s_so.pick = s_so.top = 0;
    s_so.have_score = 0;
    s_so.press_w = -1;
    snprintf(s_so.forkey, sizeof s_so.forkey, "%s", s_c.key);
    so_test_fill();
    SO_LOG("career \"%s\": %d posts, %d games, file %s\n", s_c.key, s_so.n, s_so.games, path);
    return 1;
}

/* A real event is about to post: sample posts go first, so they never sit beside real ones. */
static void so_real(void)
{
    if (!s_so.test || s_so.filling) return;
    SO_LOG("dropping the %d sample posts: a real one is coming\n", s_so.n);
    s_so.n = s_so.games = s_so.unseen = 0;
    s_so.clock = 0;
    s_so.game_sw = 0;
    s_so.test = 0;
}

/* ---- the accounts ---------------------------------------------------------------------------- */

/* "Chicago Bears" -> "Bears", "San Francisco 49ers" -> "49ers" */
static void so_nick(const char *label, char *out, size_t n)
{
    const char *sp = label ? strrchr(label, ' ') : NULL;
    snprintf(out, n, "%s", sp ? sp + 1 : label ? label : "");
    if (!out[0] || !strcmp(out, "opponent")) snprintf(out, n, "other side");
}

static void so_alnum(const char *in, char *out, size_t n)
{
    size_t o = 0;
    for (; *in && o + 1 < n; in++) if (isalnum((unsigned char)*in)) out[o++] = *in;
    out[o] = 0;
}

static void so_my_team(char *b, size_t n)
{
    int idx = -1;
    uint32_t slot = me_rec() ? my_team(me_rec(), &idx) : 0;
    b[0] = 0;
    if (slot) team_nick(slot, b, n);
    if (!b[0] || !strcmp(b, "them")) snprintf(b, n, "%s", s_so.team[0] ? s_so.team : "Team");
}

/* the MyPlayer: "First Last" and "Last" */
static void so_me(char *full, size_t nf, char *sur, size_t ns)
{
    char f[32] = "", l[32] = "";
    uint32_t rec = me_rec();
    if (rec) { rec_name(rec, 0x10, f, sizeof f); rec_name(rec, 0x14, l, sizeof l); }
    if (!l[0]) snprintf(l, sizeof l, "%s", f[0] ? f : "the rookie");
    if (full) snprintf(full, nf, "%s%s%s", f, f[0] ? " " : "", l);
    if (sur) snprintf(sur, ns, "%s", l);
}

static unsigned so_hash(const char *s)
{
    unsigned h = 2166136261u;
    for (; *s; s++) h = (h ^ (unsigned char)*s) * 16777619u;
    return h;
}

/* who posts: the display name and the handle, for a kind of account */
static void so_account(int kind, const char *team, unsigned salt, char *name, size_t nn, char *handle, size_t nh)
{
    static const char *const fan_name[3] = { "%s Til I Die", "Sec 112 Lifer", "Couch Coach Dee" };
    static const char *const fan_hand[3] = { "@%sTilIDie", "@Sec112_%s", "@CouchCoach%s" };
    static const char *const riv_name[2] = { "%s Nation", "Real %s Fan" };
    static const char *const riv_hand[2] = { "@%sNation", "@Real%sFan" };
    char t[32];
    so_alnum(team, t, sizeof t);
    switch (kind) {
    case SO_TEAM:   snprintf(name, nn, "%s Locker Room", team); snprintf(handle, nh, "@%sLockerRoom", t); break;
    case SO_BEAT:   snprintf(name, nn, "Renee Castillo"); snprintf(handle, nh, "@RCastilloBeat"); break;
    case SO_LEAGUE: snprintf(name, nn, "League Desk"); snprintf(handle, nh, "@LeagueDeskNow"); break;
    case SO_FAN:    snprintf(name, nn, fan_name[salt % 3], team); snprintf(handle, nh, fan_hand[salt % 3], t); break;
    default:        snprintf(name, nn, riv_name[salt % 2], team); snprintf(handle, nh, riv_hand[salt % 2], t); break;
    }
}

/* One post. team: the nickname the account belongs to (the MyPlayer's own team, or for the other
 * side's fans, theirs). delay: minutes after the previous post. reach: how far it travels (1 normal). */
static SoPost *so_add(int kind, const char *team, unsigned delay, float reach, const char *fmt, ...)
{
    static const unsigned base[SO_KINDS] = { 2400u, 380u, 5200u, 40u, 26u };
    SoPost p;
    va_list ap;
    unsigned h;
    float fans = 0.5f + (float)s_c.meter[M_FANS] / 100.0f;
    memset(&p, 0, sizeof p);
    va_start(ap, fmt);
    vsnprintf(p.text, sizeof p.text, fmt, ap);
    va_end(ap);
    so_clean(p.text);
    h = so_hash(p.text);
    so_account(kind, team, h >> 8, p.name, sizeof p.name, p.handle, sizeof p.handle);
    so_clean(p.name); so_clean(p.handle);
    p.kind = kind;
    p.game = s_so.games;
    s_so.clock += delay ? delay : 1u;
    p.clock = s_so.clock;
    p.likes = (unsigned)((float)base[kind] * reach * fans * (0.6f + (float)(h % 80u) / 100.0f)) + 1u + h % 7u;
    p.reposts = p.likes / (5u + (h >> 4) % 9u);
    if (s_so.n == SO_POSTS) { memmove(&s_so.p[0], &s_so.p[1], sizeof s_so.p[0] * (SO_POSTS - 1)); s_so.n--; }
    s_so.p[s_so.n] = p;
    s_so.unseen++;
    if (s_so.unseen > SO_POSTS) s_so.unseen = SO_POSTS;
    s_so.pick = s_so.top = 0;
    SO_LOG("post %s (%s): %s  [%u likes, %u reposts]\n", p.name, p.handle, p.text, p.likes, p.reposts);
    return &s_so.p[s_so.n++];
}

/* ---- the game, in numbers people would post -------------------------------------------------- */

/* "3", not "3.0" -- but "2.5" when it really is half a sack. */
static void so_num(char *b, size_t n, float v)
{
    float frac = v - (float)(int)v;
    if (frac < 0.05f || frac > 0.95f) snprintf(b, n, "%.0f", v + 0.05f);
    else snprintf(b, n, "%.1f", v);
}

static const char *so_s(float v)  { return v > 0.99f && v < 1.01f ? "" : "s"; }
static const char *so_es(float v) { return v > 0.99f && v < 1.01f ? "" : "es"; }

/* How the day went, from the MyPlayer's own per-game stats by position group, and his stat line
 * (empty for the groups the box score does not describe: the line, the specialists).
 *
 * The scale is built so that about five is a starter's ordinary afternoon: a quarterback's
 * 250 and 2 lands near eight, a 400-and-5 near fifteen, and three picks puts him under zero.
 * The result is worth a step and a half either way -- enough to tip a borderline day, not
 * enough to turn a good one bad. ROUGH needs the ball actually given away: a quiet day with
 * the ball looked after is QUIET, which is a different thing to say about a player. */
static int so_grade(int g, const float *me, int my_result, char *stat, size_t ns)
{
    float sc = 0.0f;
    int grade, gave_it_away = 0;
    char sk[16];
    stat[0] = 0;
    switch (g) {
    case W_QB:
        sc = me[RV_PYD] / 50.0f + me[RV_PTD] * 1.5f - me[RV_PINT] * 2.0f - me[RV_FUM] * 1.5f;
        gave_it_away = me[RV_PINT] >= 2.0f || me[RV_FUM] >= 2.0f;
        if (me[RV_PINT] >= 1.0f && me[RV_PTD] >= 1.0f)
            snprintf(stat, ns, "%.0f yards, %.0f touchdown%s and %.0f pick%s", me[RV_PYD], me[RV_PTD], so_s(me[RV_PTD]),
                     me[RV_PINT], so_s(me[RV_PINT]));
        else if (me[RV_PINT] >= 1.0f)
            snprintf(stat, ns, "%.0f yards, no touchdowns and %.0f pick%s", me[RV_PYD], me[RV_PINT], so_s(me[RV_PINT]));
        else if (me[RV_PTD] >= 1.0f)
            snprintf(stat, ns, "%.0f yards and %.0f touchdown%s, no picks", me[RV_PYD], me[RV_PTD], so_s(me[RV_PTD]));
        else
            snprintf(stat, ns, "%.0f yards, no touchdowns, no picks", me[RV_PYD]);
        break;
    case W_RB:
        sc = me[RV_RYD] / 18.0f + me[RV_RTD] * 1.5f + me[RV_CYD] / 35.0f - me[RV_FUM] * 1.5f;
        gave_it_away = me[RV_FUM] >= 1.0f;
        if (me[RV_RTD] >= 1.0f)
            snprintf(stat, ns, "%.0f yards on %.0f carr%s and %.0f touchdown%s", me[RV_RYD], me[RV_CAR], me[RV_CAR] > 0.99f && me[RV_CAR] < 1.01f ? "y" : "ies",
                     me[RV_RTD], so_s(me[RV_RTD]));
        else
            snprintf(stat, ns, "%.0f yards on %.0f carr%s", me[RV_RYD], me[RV_CAR], me[RV_CAR] > 0.99f && me[RV_CAR] < 1.01f ? "y" : "ies");
        break;
    case W_WR: case W_TE:
        sc = me[RV_CYD] / 16.0f + me[RV_CTD] * 1.5f + me[RV_REC] * 0.3f - me[RV_FUM] * 1.5f;
        gave_it_away = me[RV_FUM] >= 1.0f;
        if (me[RV_REC] < 0.5f)
            snprintf(stat, ns, "no catches");
        else if (me[RV_CTD] >= 1.0f)
            snprintf(stat, ns, "%.0f catch%s for %.0f yards and %.0f touchdown%s", me[RV_REC], so_es(me[RV_REC]), me[RV_CYD],
                     me[RV_CTD], so_s(me[RV_CTD]));
        else
            snprintf(stat, ns, "%.0f catch%s for %.0f yards", me[RV_REC], so_es(me[RV_REC]), me[RV_CYD]);
        break;
    case W_OL: case W_K: case W_P:
        sc = 5.0f;                          /* the box score does not grade these: never a headline, never a pile-on */
        break;
    default:   /* every defender */
        sc = me[RV_TKL] * 0.45f + me[RV_SCK] * 2.0f + me[RV_DINT] * 3.0f + me[RV_FF] * 2.0f + me[RV_TFL] * 0.7f;
        so_num(sk, sizeof sk, me[RV_SCK]);
        if (me[RV_SCK] >= 0.5f && me[RV_DINT] >= 1.0f)
            snprintf(stat, ns, "%.0f tackle%s, %s sack%s and %.0f pick%s", me[RV_TKL], so_s(me[RV_TKL]), sk, so_s(me[RV_SCK]),
                     me[RV_DINT], so_s(me[RV_DINT]));
        else if (me[RV_SCK] >= 0.5f)
            snprintf(stat, ns, "%.0f tackle%s and %s sack%s", me[RV_TKL], so_s(me[RV_TKL]), sk, so_s(me[RV_SCK]));
        else if (me[RV_DINT] >= 1.0f)
            snprintf(stat, ns, "%.0f tackle%s and %.0f pick%s", me[RV_TKL], so_s(me[RV_TKL]), me[RV_DINT], so_s(me[RV_DINT]));
        else
            snprintf(stat, ns, "%.0f tackle%s", me[RV_TKL], so_s(me[RV_TKL]));
        break;
    }
    sc += my_result > 0 ? 1.5f : my_result < 0 ? -1.5f : 0.0f;
    grade = sc >= 13.0f ? SO_BIG : sc >= 6.5f ? SO_SOLID : sc >= 1.5f ? SO_QUIET : SO_ROUGH;
    if (grade == SO_ROUGH && !gave_it_away) grade = SO_QUIET;
    if (!stat[0] && grade != SO_SOLID) grade = SO_QUIET;  /* no stat line: nothing to praise or pile on */
    SO_LOG("  score %.1f (%s, %s)%s -> grade %d, stat line \"%s\"\n", sc, k_group_name[g],
           my_result > 0 ? "won" : my_result < 0 ? "lost" : "tied", gave_it_away ? ", gave it away" : "", grade, stat);
    return grade;
}

/* Tests and the post-game path: the final score, given just before the game posts (-1: unknown). */
static void so_score(int us, int them)
{
    s_so.have_score = us >= 0 && them >= 0;
    s_so.us = us;
    s_so.them = them;
}

/* One game, from the rivals file's post-game pass (it has already checked the week is new). */
static void so_after_game(int sw, int my_result, const float *me, const char *opp_label)
{
    char full[48], sur[32], mine[32], opp[32], stat[96], score[64] = "";
    int g = my_group(), grade, alt, has;
    float reach;
    if (!so_ready()) return;
    so_real();
    if (sw && sw == s_so.game_sw) { SO_LOG("week %d already posted\n", sw); return; }
    so_me(full, sizeof full, sur, sizeof sur);
    so_my_team(mine, sizeof mine);
    so_nick(opp_label, opp, sizeof opp);
    grade = so_grade(g, me, my_result, stat, sizeof stat);
    has = stat[0] != 0;
    s_so.games++;
    s_so.game_sw = sw;
    s_so.last_result = my_result;
    s_so.last_grade = grade;
    snprintf(s_so.last_opp, sizeof s_so.last_opp, "%s", opp);
    alt = s_so.games & 1;
    reach = grade == SO_BIG ? 3.0f : grade == SO_ROUGH ? 1.6f : 1.0f;
    s_so.clock += 60u * 24u;                                /* a new week's posts read as new */
    if (s_so.have_score) {
        if (my_result > 0) snprintf(score, sizeof score, "FINAL: %s %d, %s %d.", mine, s_so.us, opp, s_so.them);
        else if (my_result < 0) snprintf(score, sizeof score, "Final: %s %d, %s %d.", opp, s_so.them, mine, s_so.us);
        else snprintf(score, sizeof score, "Final: %s %d, %s %d. A tie.", mine, s_so.us, opp, s_so.them);
    } else snprintf(score, sizeof score, "Final from the %s game: %s.", opp, my_result > 0 ? "a win" : my_result < 0 ? "a loss" : "a tie");
    SO_LOG("game week %d vs %s: %s\n", sw, opp, score);

    /* the team: the final, and his line */
    if (has) so_add(SO_TEAM, mine, 2, reach, "%s %s: %s.", score, full, stat);
    else so_add(SO_TEAM, mine, 2, reach, "%s Back to work Monday.", score);

    /* the home fans */
    if (my_result == 0) so_add(SO_FAN, mine, 4, 1.0f, "A tie. A TIE. I need a minute.");
    else if (!has) so_add(SO_FAN, mine, 4, 1.0f, my_result > 0 ? "WE WIN. %s and the boys did their jobs. On to the next one." : "Tough one. %s and the boys get them next time.", sur);
    else if (my_result > 0 && grade == SO_BIG) so_add(SO_FAN, mine, 4, 3.0f, "%s IS HIM. %s. Put it on a poster.", sur, stat);
    else if (my_result > 0 && grade == SO_SOLID) so_add(SO_FAN, mine, 4, 1.0f, "A W is a W. %s showed up today.", sur);
    else if (my_result > 0) so_add(SO_FAN, mine, 4, 1.0f, "We won, but %s has to be better than that. %s? Come on.", sur, stat);
    else if (grade == SO_BIG) so_add(SO_FAN, mine, 4, 2.0f, "%s did everything he could. %s. The rest of the team owes him one.", sur, stat);
    else if (grade == SO_ROUGH) so_add(SO_FAN, mine, 4, 1.5f, "%s. I can't watch this. (I will be watching next week.)", stat);
    else so_add(SO_FAN, mine, 4, 1.0f, "Tough loss. %s can't do it all by himself.", sur);

    /* the beat writer: the measured version */
    if (!has) {
        if (s_so.have_score) so_add(SO_BEAT, mine, 25, 1.0f, "%s and the %s %s the %s, %d-%d. Notes and quotes to come.", full, mine,
                                    my_result > 0 ? "beat" : my_result < 0 ? "fell to" : "tied", opp, s_so.us, s_so.them);
        else so_add(SO_BEAT, mine, 25, 1.0f, "%s and the %s %s the %s. Notes and quotes to come.", full, mine,
                    my_result > 0 ? "beat" : my_result < 0 ? "fell to" : "tied", opp);
    } else switch (grade) {
    case SO_BIG:
        if (!alt) so_add(SO_BEAT, mine, 25, 2.0f, "%s was the story against the %s: %s. Lines like that get noticed around the league.", full, opp, stat);
        else so_add(SO_BEAT, mine, 25, 2.0f, "Big day for %s against the %s: %s. %s", full, opp, stat,
                    my_result > 0 ? "That is how you win a week." : "That it still was not enough says plenty about the rest.");
        break;
    case SO_SOLID:
        if (my_result > 0) so_add(SO_BEAT, mine, 25, 1.0f, "%s did his job in the win over the %s: %s. Steady, not spectacular.", full, opp, stat);
        else if (my_result < 0) so_add(SO_BEAT, mine, 25, 1.0f, "%s held up his end against the %s (%s). This loss was not on him.", full, opp, stat);
        else so_add(SO_BEAT, mine, 25, 1.0f, "%s against the %s: %s, in a game nobody won.", full, opp, stat);
        break;
    case SO_QUIET:
        if (!alt) so_add(SO_BEAT, mine, 25, 1.0f, "Quiet one for %s against the %s: %s. Fair question this week whether that was the plan or the defense.", full, opp, stat);
        else so_add(SO_BEAT, mine, 25, 1.0f, "%s was hard to find against the %s: %s. Something to watch next week.", full, opp, stat);
        break;
    default:
        so_add(SO_BEAT, mine, 25, 1.5f, "Rough afternoon for %s against the %s: %s. Ball security will be the talk of the film room.", full, opp, stat);
        break;
    }

    /* the other side's fans */
    if (my_result == 0) so_add(SO_RIVALFAN, opp, 40, 1.0f, "A tie with the %s. Nobody wins, everybody is mad.", mine);
    else if (my_result > 0 && grade == SO_BIG) so_add(SO_RIVALFAN, opp, 40, 1.0f, "Fine. %s cooked us. Don't get used to it.", sur);
    else if (my_result > 0) so_add(SO_RIVALFAN, opp, 40, 1.0f, "Lucky. That's it, that's the post. See you next time, %s.", sur);
    else if (has && grade <= SO_QUIET) so_add(SO_RIVALFAN, opp, 40, 1.0f, "Thanks for the gift, %s. %s!", sur, stat);
    else so_add(SO_RIVALFAN, opp, 40, 1.0f, "Scoreboard. That's the post.");

    /* the league: only a line worth the whole league's attention */
    if (has && grade == SO_BIG) so_add(SO_LEAGUE, mine, 90, 2.0f, "Around the league: %s (%s) against the %s: %s.", full, mine, opp, stat);

    s_so.have_score = 0;
    s_so.press_w = -1;
    so_save();
}

/* ---- the rest of the career ---------------------------------------------------------------- */

/* the rivals file: a rival made in the game just played (head: the headline, third person) */
static void so_new_rival(const char *head, const char *rival, const char *rival_team)
{
    char mine[32], full[48];
    if (!so_ready()) return;
    so_real();
    so_my_team(mine, sizeof mine);
    so_me(full, sizeof full, NULL, 0);
    if (head && head[0]) so_add(SO_BEAT, mine, 6, 1.5f, "Rivalry alert: %s. That one is personal now.", head);
    else so_add(SO_BEAT, mine, 6, 1.5f, "Rivalry alert: %s (%s) and %s. Something is building there.", rival, rival_team, full);
    so_save();
}

/* the rivals file: a rivalry week goal, judged */
static void so_rival_goal(const char *goal, int met, const char *opp_label)
{
    char mine[32], opp[32];
    if (!so_ready()) return;
    so_real();
    so_my_team(mine, sizeof mine);
    so_nick(opp_label, opp, sizeof opp);
    if (met) so_add(SO_TEAM, mine, 8, 1.2f, "Rivalry goal met: %s. Checked off.", goal);
    else so_add(SO_RIVALFAN, opp, 8, 1.0f, "%s? Not today.", goal);
    so_save();
}

/* the rivals file: the next game is the rivalry game (posted once for that week) */
static void so_rivalry_week(int sw, const char *rival, const char *opp_label)
{
    char mine[32], opp[32];
    if (!so_ready() || !sw || sw == s_so.rival_sw) return;
    so_real();
    s_so.rival_sw = sw;
    so_my_team(mine, sizeof mine);
    so_nick(opp_label, opp, sizeof opp);
    so_add(SO_FAN, mine, 30, 1.0f, "Rivalry week. %s and the %s are next. Circle it.", rival, opp);
    so_save();
}

/* the press room: each answer is a candidate; the most newsworthy one is posted when it ends.
 * topic: "on his contract" etc.; NULL is the game itself. */
static void so_press_answer(const char *topic, const char *answer, int coach, int fans)
{
    int w = (coach < 0 ? -coach : coach) + (fans < 0 ? -fans : fans);
    if (!so_ready()) return;
    if (w <= s_so.press_w) return;
    s_so.press_w = w;
    s_so.press_coach = coach;
    s_so.press_fans = fans;
    if (topic) snprintf(s_so.press_topic, sizeof s_so.press_topic, "%s", topic);
    else if (!s_so.last_opp[0]) snprintf(s_so.press_topic, sizeof s_so.press_topic, "after the game");
    else snprintf(s_so.press_topic, sizeof s_so.press_topic, s_so.last_result > 0 ? "after the win over the %s" : s_so.last_result < 0
                  ? "after the loss to the %s" : "after the tie with the %s", s_so.last_opp);
    snprintf(s_so.press_a, sizeof s_so.press_a, "%s", answer);
}

static void so_press_done(void)
{
    char mine[32], full[48], sur[32];
    if (!so_ready() || s_so.press_w < 0 || !s_so.press_a[0]) return;
    so_real();
    so_my_team(mine, sizeof mine);
    so_me(full, sizeof full, sur, sizeof sur);
    so_add(SO_BEAT, mine, 50, 1.0f, "%s %s: \"%s\"", full, s_so.press_topic, s_so.press_a);
    if (s_so.press_fans >= 4) so_add(SO_FAN, mine, 7, 1.5f, "\"%s\" -- say it louder, %s.", s_so.press_a, sur);
    else if (s_so.press_coach <= -3) so_add(SO_LEAGUE, mine, 35, 1.0f, "Locker-room watch: %s's comments to the press will not go unnoticed by his coaches.", full);
    s_so.press_w = -1;
    s_so.press_a[0] = 0;
    so_save();
}

/* has the team account already said this, this week? (a prefix match) */
static SoPost *so_this_week(int kind, const char *prefix)
{
    int i;
    for (i = s_so.n - 1; i >= 0; i--) {
        SoPost *p = &s_so.p[i];
        if (p->game != s_so.games) break;
        if (p->kind == kind && !strncmp(p->text, prefix, strlen(prefix))) return p;
    }
    return NULL;
}

/* practice: a gold medal in a drill, once per drill a week */
static void so_practice_gold(const char *drill)
{
    char mine[32], full[48], pre[96];
    if (!so_ready()) return;
    so_real();
    so_my_team(mine, sizeof mine);
    so_me(full, sizeof full, NULL, 0);
    snprintf(pre, sizeof pre, "Practice report: %s took gold in the %s drill", full, drill);
    so_clean(pre);
    if (so_this_week(SO_TEAM, pre)) return;
    so_add(SO_TEAM, mine, 180, 0.6f, "%s today.", pre);
    so_save();
}

/* the Film Room: every question right */
static void so_film_perfect(int total)
{
    char mine[32], full[48];
    if (!so_ready() || total <= 0) return;
    so_real();
    so_my_team(mine, sizeof mine);
    so_me(full, sizeof full, NULL, 0);
    if (so_this_week(SO_TEAM, "Film room:")) return;
    so_add(SO_TEAM, mine, 120, 0.6f, "Film room: %s went %d for %d on the coaches' quiz this week.", full, total, total);
    so_save();
}

/* a rating bought: posted when it reaches a round number (or 90 and up); one post per rating a
 * week, brought up to date if he keeps buying */
static void so_rating(const char *attr, int to)
{
    char mine[32], full[48], pre[96];
    SoPost *p;
    if (!so_ready() || to < 40 || (to % 5 && to < 90)) return;
    so_real();
    so_my_team(mine, sizeof mine);
    so_me(full, sizeof full, NULL, 0);
    snprintf(pre, sizeof pre, "Ratings update: %s's %s is up to", full, attr);
    so_clean(pre);
    if ((p = so_this_week(SO_LEAGUE, pre)) != NULL) {
        snprintf(p->text, sizeof p->text, "%s %d.", pre, to);
        so_save();
        return;
    }
    so_add(SO_LEAGUE, mine, 60, 0.8f, "%s %d.", pre, to);
    so_save();
}

/* the agent: "Get me outta here" */
static void so_trade_request(void)
{
    char mine[32], full[48];
    if (!so_ready()) return;
    so_real();
    so_my_team(mine, sizeof mine);
    so_me(full, sizeof full, NULL, 0);
    so_add(SO_LEAGUE, mine, 45, 2.0f, "Sources: %s's agent has started taking calls about a trade away from the %s.", full, mine);
    so_save();
}

/* The home: a new career, a trade, a new contract -- what changed since the last visit. */
static void so_on_home(void)
{
    char mine[32], full[48], m[32];
    if (!so_ready() || !me_rec()) return;
    so_my_team(mine, sizeof mine);
    so_me(full, sizeof full, NULL, 0);
    if (!s_so.team[0]) {                                   /* the career's first home */
        so_real();
        so_add(SO_TEAM, mine, 5, 1.0f, "Welcome to the %s, %s. Let's work.", mine, full);
    } else if (strcmp(s_so.team, mine)) {
        so_real();
        so_add(SO_LEAGUE, mine, 20, 2.5f, "Transaction: %s is now a member of the %s.", full, mine);
        so_add(SO_TEAM, mine, 5, 1.5f, "Welcome to the %s, %s.", mine, full);
        so_add(SO_RIVALFAN, s_so.team, 15, 1.0f, "Good luck with the %s, %s. You'll need it.", mine, full);
    } else if (s_so.salary > 0 && s_c.salary > 0 && s_c.salary != s_so.salary) {
        so_real();
        money(s_c.salary, m, sizeof m);
        so_add(SO_LEAGUE, mine, 20, 1.5f, "Contract news: %s and the %s agree on a new deal, %s a year.", full, mine, m);
    }
    if (strcmp(s_so.team, mine) || (s_c.salary > 0 && s_c.salary != s_so.salary)) {
        snprintf(s_so.team, sizeof s_so.team, "%s", mine);
        so_clean(s_so.team);
        if (s_c.salary > 0) s_so.salary = s_c.salary;
        so_save();
    }
}

/* Tests and screenshots: NFL2K5_MC_SOCIAL_TEST=1 fills an EMPTY feed with sample posts made by
 * the real event code from made-up stat lines, so the panel can be looked at without playing.
 * They are never saved, and they are dropped the moment a real event posts. */
static void so_test_fill(void)
{
    const char *t = getenv("NFL2K5_MC_SOCIAL_TEST");
    float me[RV_NSTAT];
    if (!t || !*t || s_so.n) return;
    s_so.test = s_so.filling = 1;
    memset(me, 0, sizeof me);
    switch (my_group()) {
    case W_QB: me[RV_PYD] = 184; me[RV_PINT] = 3; break;
    case W_RB: me[RV_RYD] = 31; me[RV_CAR] = 14; me[RV_FUM] = 1; break;
    case W_WR: case W_TE: me[RV_REC] = 2; me[RV_CYD] = 19; break;
    default: me[RV_TKL] = 3; break;
    }
    so_score(10, 27);
    so_after_game(9901, -1, me, "Sample Bears");
    memset(me, 0, sizeof me);
    switch (my_group()) {
    case W_QB: me[RV_PYD] = 397; me[RV_PTD] = 5; break;
    case W_RB: me[RV_RYD] = 173; me[RV_CAR] = 24; me[RV_RTD] = 3; break;
    case W_WR: case W_TE: me[RV_REC] = 9; me[RV_CYD] = 188; me[RV_CTD] = 2; break;
    default: me[RV_TKL] = 12; me[RV_SCK] = 3; me[RV_DINT] = 1; me[RV_FF] = 1; break;
    }
    so_score(34, 13);
    so_after_game(9902, 1, me, "Sample Jets");
    so_press_answer(NULL, "We can beat anybody. Write that down.", -1, 4);
    so_press_done();
    s_so.filling = 0;
    SO_LOG("NFL2K5_MC_SOCIAL_TEST: %d sample posts in the feed (never saved; dropped when a real one posts)\n", s_so.n);
}

/* ---- the panel ----------------------------------------------------------------------------- */

static const SoPost *so_at(int row)              /* the feed is newest first */
{
    int i = s_so.n - 1 - row;
    return i >= 0 && i < s_so.n ? &s_so.p[i] : NULL;
}

/* "now", "12m", "3h", "1w": weeks are games posted since */
static void so_ago(const SoPost *p, char *b, size_t n)
{
    int age = s_so.games - p->game;
    unsigned m;
    if (age >= 1) { snprintf(b, n, "%dw", age); return; }
    m = s_so.clock - p->clock + 2u;
    if (m < 60u) snprintf(b, n, "%um", m);
    else if (m < 24u * 60u) snprintf(b, n, "%uh", m / 60u);
    else snprintf(b, n, "%ud", m / (24u * 60u));
}

/* 61000 -> "61,000"; 12400 likes read better as "12.4K" */
static void so_count(unsigned v, char *b, size_t n)
{
    if (v >= 100000u) snprintf(b, n, "%uK", (v + 500u) / 1000u);
    else if (v >= 10000u) snprintf(b, n, "%u.%uK", v / 1000u, (v % 1000u) / 100u);
    else if (v >= 1000u) snprintf(b, n, "%u,%03u", v / 1000u, v % 1000u);
    else snprintf(b, n, "%u", v);
}

static int so_lines(const SoPost *p)
{
    char l[8][STR_CHARS];
    int n = wrap_lines(p->text, SO_COLS, l, SO_LINES);
    return n < 1 ? 1 : n;
}

static float so_height(const SoPost *p) { return 26.0f + SO_STEP * (float)so_lines(p) + 22.0f; }

/* how many posts from `top` fit */
static int so_fits(int top)
{
    float y = SO_TOP;
    int k = 0;
    const SoPost *p;
    while ((p = so_at(top + k)) != NULL) {
        float h = so_height(p);
        if (y + h > SO_BOTTOM && k) break;
        y += h; k++;
    }
    return k;
}

/* The tab always opens on the newest post, and opening it is reading it. */
static void so_panel_opened(void)
{
    s_so.pick = s_so.top = 0;
    if (so_ready() && s_so.unseen) { s_so.unseen = 0; so_save(); }
}

static void so_panel_frame(uint32_t edge)
{
    int n = so_ready() ? s_so.n : 0;
    if (n > 1) {
        if (edge & BTN_DOWN) { if (s_so.pick + 1 < n) { s_so.pick++; sound(SND_CURSOR); } }
        if (edge & BTN_UP)   { if (s_so.pick > 0) { s_so.pick--; sound(SND_CURSOR); } }
        if (edge & BTN_RIGHT) { s_so.pick += so_fits(s_so.top); if (s_so.pick >= n) s_so.pick = n - 1; sound(SND_CURSOR); }   /* a page */
        if (edge & BTN_LEFT)  { s_so.pick -= so_fits(s_so.top); if (s_so.pick < 0) s_so.pick = 0; sound(SND_CURSOR); }
        if (s_so.pick < s_so.top) s_so.top = s_so.pick;
        while (s_so.pick >= s_so.top + so_fits(s_so.top) && s_so.top < s_so.pick) s_so.top++;
    }
    if (edge & BTN_B) { sound(SND_SELECT); s_w.panel = P_NONE; }
}

static const uint32_t k_so_avatar[SO_KINDS] = { 0xFF1E5AA8u, 0xFF6A6A78u, 0xFFC8202Cu, 0xFF2E8B57u, 0xFF8C5A1Eu };

static void so_panel_rects(void)
{
    int n = so_ready() ? s_so.n : 0, k, fit;
    float y = SO_TOP;
    rect(40.0f, 40.0f, 560.0f, 360.0f, 0xD8101014u);
    rect(40.0f, 40.0f, 560.0f, 4.0f, 0xFFC8202Cu);
    if (!n) return;
    fit = so_fits(s_so.top);
    for (k = 0; k < fit; k++) {
        const SoPost *p = so_at(s_so.top + k);
        float h = so_height(p);
        if (s_so.top + k == s_so.pick) rect(52.0f, y - 2.0f, 536.0f, h - 4.0f, 0x30FFFFFFu);
        rect(60.0f, y + 2.0f, 28.0f, 28.0f, k_so_avatar[p->kind]);             /* the avatar */
        if (k + 1 < fit) rect(60.0f, y + h - 5.0f, 520.0f, 1.0f, 0xFF3A3A44u);  /* the rule between posts */
        y += h;
    }
    if (s_so.top > 0) rect(316.0f, 70.0f, 8.0f, 3.0f, 0xFFC0C0C0u);            /* more above */
    if (s_so.top + fit < n) rect(316.0f, SO_BOTTOM + 2.0f, 8.0f, 3.0f, 0xFFC0C0C0u);   /* more below */
}

static void so_panel_text(void)
{
    char b[STR_CHARS], ago[16], lk[24], rp[24];
    int n = so_ready() ? s_so.n : 0, k, fit, i;
    float y = SO_TOP;
    tx("SOCIAL", 320.0f, 58.0f, 0xFFFFD040u);
    if (!n) {
        tx("Nothing posted about you yet.", 320.0f, 150.0f, 0xFFFFFFFFu);
        tx_wrap("Play a game: your team, the beat writer and the fans post about every one of them.", 56, 320.0f, 186.0f, 20.0f, 3, 0xFFC0C0C0u);
        tx("|CIRCLE| Back", 320.0f, 380.0f, 0xFFC0C0C0u);
        return;
    }
    snprintf(b, sizeof b, "%d / %d", s_so.pick + 1, n);
    tx_r(b, 584.0f, 58.0f, 0xFF8890A0u);
    fit = so_fits(s_so.top);
    for (k = 0; k < fit; k++) {
        const SoPost *p = so_at(s_so.top + k);
        char l[SO_LINES][STR_CHARS], ini[3];
        int nl = wrap_lines(p->text, SO_COLS, l, SO_LINES), sel = s_so.top + k == s_so.pick;
        ini[0] = p->name[0]; ini[1] = 0; ini[2] = 0;
        if (isdigit((unsigned char)ini[0]) && isdigit((unsigned char)p->name[1])) ini[1] = p->name[1];   /* the 49ers: "49" */
        tx(ini, 74.0f, y + 16.0f, 0xFFFFFFFFu);
        tx_l(p->name, 98.0f, y + 8.0f, sel ? 0xFFFFD040u : 0xFFFFFFFFu);
        so_ago(p, ago, sizeof ago);
        snprintf(b, sizeof b, "%s  %s", strlen(p->name) + strlen(p->handle) > 36 ? "" : p->handle, ago);   /* no room for both: the name says it */
        tx_r(b, 580.0f, y + 8.0f, 0xFF8890A0u);
        for (i = 0; i < nl; i++) tx_l(l[i], 98.0f, y + 26.0f + SO_STEP * (float)i, sel ? 0xFFFFFFFFu : 0xFFD8D8D8u);
        so_count(p->likes, lk, sizeof lk);
        so_count(p->reposts, rp, sizeof rp);
        snprintf(b, sizeof b, "%s likes    %s reposts", lk, rp);
        tx_l(b, 98.0f, y + 26.0f + SO_STEP * (float)(nl < 1 ? 1 : nl) + 4.0f, 0xFF8890A0u);
        y += so_height(p);
    }
    tx(n > 1 ? "D-pad Scroll   |CIRCLE| Back" : "|CIRCLE| Back", 320.0f, 380.0f, 0xFFC0C0C0u);
}

/* the Phone's row label: it says when there is something new */
static void so_phone_label(void)
{
    char b[STR_CHARS];
    if (so_ready() && s_so.unseen > 0) snprintf(b, sizeof b, "Social  (%d new)", s_so.unseen);
    else snprintf(b, sizeof b, "Social");
    h_put(s_h.rowlab[SCR_PHONE][3], b);
}
