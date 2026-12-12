/* Rivals in SOFTDRINK MyCareer (included by nfl2k5_mycareer_home.c after the week file; shares its
 * guest helpers and state). The rules and the save live in nfl2k5_rivals.c.
 *
 *  - The game: at the final whistle every opposing player's match stats (the title's accessor,
 *    scope 0, on the match's copies of the records) and the MyPlayer's. For a game that was not
 *    played through (no final whistle seen), the fallback: a snapshot of the next opponent's
 *    season stats (scope 11) taken on the home before the game, diffed when the league schedule
 *    shows that game played.
 *  - Events, by the MyPlayer's position: a defender who sacked or picked off a QB MyPlayer, who
 *    stuffed or stripped a back, who picked passes or blanketed a receiver; an offensive star
 *    who carved up a defensive MyPlayer; and the other way round, a player the MyPlayer
 *    torched (yards on his coverage, sacks and picks of his QB). Repeat meetings add up.
 *  - Consequences on the roster records (the game's own 28 ratings at +0x36): a rival who beats
 *    you gains a point in a key rating (at most 3 in all), one you beat loses one. A traded or
 *    signed rival is found on his new team by name and birth date: the grudge goes with him.
 *  - Shown: the Computer's Rivals cards, the Phone's Messages (headlines from fictional outlets,
 *    facts from the games only; no words are put in a real player's mouth), a "Rivalry Game" tag
 *    on the home and on the Front Door, one Film Room question about the rival, one press
 *    conference question (nfl2k5_rivals_question_for_game / nfl2k5_rivals_answer), and the
 *    rivalry week's goals, paid in attribute points.
 *  - Saved in <root>\saves\mycareer-home\rivals\<career>.txt; never in the pack's save. */

static const uint8_t k_rv_sel[RV_NSTAT] = { S_TKL, S_SCK, S_DINT, S_FF, S_TFL, S_PYD, S_PTD, S_INT, S_RYD, S_RTD, S_REC, S_CYD, S_CTD, S_ATT, S_CAR, S_FUM };

/* How much of his team's game was the MyPlayer's: share of the pass attempts, of the carries, and
 * whether every interception the team threw was his. A sack or a stop counts against him only when
 * he was the one out there for most of it (a backup's few snaps do not make the starter's sacks his). */
typedef struct { float att, car; int all_ints; } RvShare;

typedef struct {
    char key[72], name[40];
    int pos, rank;
    uint32_t rec;              /* the roster record (ratings), 0 not found */
    float d[RV_NSTAT];         /* this game */
    int have;
} RvPl;

static RvState s_rv;
static char s_rv_for[96];                  /* the career loaded */
static struct { int team, rival, sw, week; char opp[48]; } s_rvt = { -1, -1, 0, 0, "" };   /* the next game */
static struct { int valid, sw, team; } s_rvlast;                                     /* the game just played */
static int s_rv_page = -1;                /* the card shown; -1: not chosen since the panel opened */
static RvQuestion s_rvq;
static int s_rvq_at = -1;
static uint32_t s_rv_w;
static RvPl s_rvp[RV_SNAP];
static RvShare s_rvsh;
static int s_rvn;

#define RV_LOG(...) do { fprintf(stderr, "[RIVALS] " __VA_ARGS__); fflush(stderr); } while (0)

static void rv_key_of(uint32_t rec, char *key, size_t n, char *name, size_t nn)
{
    /* name and position: the record's other bytes near the birth date change during a season (seen:
     * a rival "left" his team's roster in week 6 because his key had moved), so they are not used */
    char first[32], last[32];
    rec_name(rec, 0x10, first, sizeof first);
    rec_name(rec, 0x14, last, sizeof last);
    snprintf(key, n, "%s %s p%u", first, last, (unsigned)(MEM8(rec + 0x35u) & 31));
    if (name) snprintf(name, nn, "%s %s", first, last);
}

static int rv_ready(void)
{
    char path[MAX_PATH], safe[96], *sl;
    int i;
    if (!s_c.valid) return 0;
    if (s_rv.valid && !strcmp(s_rv_for, s_c.key)) return 1;
    snprintf(path, sizeof path, "%s", s_ini);
    sl = strrchr(path, '\\');
    if (!sl) return 0;
    *sl = 0;
    snprintf(sl, sizeof path - (size_t)(sl - path), "\\rivals");
    CreateDirectoryA(path, NULL);
    for (i = 0; s_c.key[i] && i < (int)sizeof safe - 1; i++) safe[i] = isalnum((unsigned char)s_c.key[i]) || s_c.key[i] == '-' ? s_c.key[i] : '_';
    safe[i] = 0;
    snprintf(path + strlen(path), sizeof path - strlen(path), "\\%s.txt", safe);
    rv_open(&s_rv, path);
    for (i = 0; i < s_rv.n; i++) {                       /* keys of older files: "First Last y-m-d" -> "First Last pN" */
        RvRival *r = &s_rv.r[i];
        char *sp = strrchr(r->key, ' ');
        if (r->kind == RV_KIND_PLAYER && sp && strchr(sp, '-') && r->name[0]) snprintf(r->key, sizeof r->key, "%s p%d", r->name, r->pos);
    }
    for (i = 0; i < s_rv.nsnap; i++) {
        char *sp = strrchr(s_rv.snap[i].key, ' ');
        if (sp && strchr(sp, '-')) s_rv.nsnap = 0;           /* an old snapshot: drop it, the next home takes a new one */
    }
    snprintf(s_rv_for, sizeof s_rv_for, "%s", s_c.key);
    s_rvt.team = s_rvt.rival = -1;
    RV_LOG("career \"%s\": %d tracked, file %s\n", s_c.key, s_rv.n, path);
    return 1;
}

static void rv_read(uint32_t pl, uint32_t scope, float v[RV_NSTAT])
{
    int k;
    for (k = 0; k < RV_NSTAT; k++) { double d = 0; nfl2k5_guest_player_stat_scope(pl, k_rv_sel[k], scope, &d); v[k] = (float)d; }
}

static void rv_team_name(int idx, char *b, size_t n) { team_label(grid_team(idx), b, n); }

/* a player's surname for short lines ("vs Beckham", not "vs Jr."): the last word that is not a suffix */
static void rv_surname(const char *name, char *out, size_t n)
{
    char t[48], *w[8];
    int k = 0, i;
    snprintf(t, sizeof t, "%s", name);
    for (char *q = strtok(t, " "); q && k < 8; q = strtok(NULL, " ")) w[k++] = q;
    for (i = k - 1; i > 0; i--) {
        const char *x = w[i];
        if (_stricmp(x, "Jr.") && _stricmp(x, "Jr") && _stricmp(x, "Sr.") && _stricmp(x, "Sr") && _stricmp(x, "II") && _stricmp(x, "III") && _stricmp(x, "IV") && _stricmp(x, "V")) break;
    }
    snprintf(out, n, "%s", k ? w[i < 0 ? 0 : i] : name);
}

/* SOFTDRINK MyCareer plays its preseason first, in the same schedule grid, then loads the regular
 * season into it and starts the league week at 0 again. A season week here is rv_sw(year, week),
 * plus 50 in the preseason, so the two never mix: "Pre 2" and "Wk 2" are different games. The
 * preseason is told by the schedule: a team has at most five games in it. */
static int rv_pre;
static void rv_phase(int mi)
{
    int w, n = 0, h, o;
    for (w = 0; w < 21; w++) if (mi >= 0 && grid_find(w, mi, &h, &o) >= 0) n++;
    rv_pre = n > 0 && n <= 5;
}
static int rv_sw(int year, int w) { return year * 100 + (rv_pre ? 50 : 0) + w; }
static int rv_gw(int sw) { return (sw % 100) % 50; }                     /* the grid week of a season week */
static int rv_sw_pre(int sw) { return sw % 100 >= 50; }
static void rv_label(int sw, char *b, size_t n) { snprintf(b, n, rv_sw_pre(sw) ? "Pre %d" : "Wk %d", rv_gw(sw) + 1); }

#define WF_RIVAL_GOALS 4                   /* careers.ini week-record flag (beside WF_FILM 1, WF_POSTGAME 2): the rivalry goals were paid */
#define RV_TEAM_FA (-2)                    /* rv_locate's team for a player in free agency */
static const char *rv_pos_name(int p);

/* a player anywhere in the league by key: the record, and his team index (RV_TEAM_FA: a free agent) */
static uint32_t rv_locate(const char *key, int *team)
{
    /* the exact key (name and position); else the name alone, once, for a player the team moved to
     * another position (his key is updated by the caller from the record) */
    int i, pass;
    char k[72], nm[64];
    const char *p = strrchr(key, ' ');
    size_t nl = p && p[1] == 'p' ? (size_t)(p - key) : strlen(key);
    for (pass = 0; pass < 2; pass++)
        for (i = 0; i < 34; i++) {
            uint32_t t = grid_team(i), cnt, j;
            if (!t) continue;
            cnt = MEM8(t + 0x11Cu);
            for (j = 0; j < cnt && j < 65; j++) {
                uint32_t pl = res_ptr(t + 4u * j);
                if (!pl) continue;
                rv_key_of(pl, k, sizeof k, nm, sizeof nm);
                if (pass == 0 ? !strcmp(k, key) : (strlen(nm) == nl && !strncmp(nm, key, nl))) { if (team) *team = i; return pl; }
            }
        }
    {   /* not on a team: the league's free agents (a cut or released player). The roster object keeps
         * them as a list: count at +0x38, the list's pointer at +0x3C (relative pointers to records) */
        uint32_t ro = MEM32(0x00B72918u), n, lst, j;
        if (ro >= 0x10000u && ro < 0x04000000u && (n = MEM32(ro + 0x38u)) > 0 && n <= 0x9C4u && (lst = res_ptr(ro + 0x3Cu)) != 0)
            for (pass = 0; pass < 2; pass++)
                for (j = 0; j < n; j++) {
                    uint32_t pl = res_ptr(lst + 4u * j);
                    if (!pl) continue;
                    rv_key_of(pl, k, sizeof k, nm, sizeof nm);
                    if (pass == 0 ? !strcmp(k, key) : (strlen(nm) == nl && !strncmp(nm, key, nl))) { if (team) *team = RV_TEAM_FA; return pl; }
                }
    }
    return 0;
}

/* the free-agent list as the game has it now (logged once a career: count and a sample) */
static void rv_fa_log(void)
{
    uint32_t ro = MEM32(0x00B72918u), n = 0, lst = 0, j;
    char nm[64], k[72], sample[160] = "";
    if (ro >= 0x10000u && ro < 0x04000000u) { n = MEM32(ro + 0x38u); lst = n <= 0x9C4u ? res_ptr(ro + 0x3Cu) : 0; }
    for (j = 0; lst && j < n && j < 3; j++) {
        uint32_t pl = res_ptr(lst + 4u * j);
        if (!pl) continue;
        rv_key_of(pl, k, sizeof k, nm, sizeof nm);
        snprintf(sample + strlen(sample), sizeof sample - strlen(sample), "%s%s (%s)", j ? ", " : "", nm, rv_pos_name(MEM8(pl + 0x35u) & 31));
    }
    RV_LOG("free agents: %u in the league's list (%08X), first: %s\n", n, lst, sample[0] ? sample : "-");
}

/* a roster team's season totals: pass attempts, carries, interceptions thrown (the title's team accessor) */
static void rv_team_totals(uint32_t team, float out[3])
{
    static const uint8_t sel[3] = { S_ATT, S_CAR, S_INT };
    int k;
    for (k = 0; k < 3; k++) { double d = 0; if (team) nfl2k5_guest_team_stat(team, sel[k], 11, &d); out[k] = (float)d; }
}

/* the opponent's roster in depth order: key, name, position and its rank there */
static int rv_roster(int team)
{
    uint32_t t = grid_team(team), cnt, j;
    int per[32] = { 0 };
    s_rvn = 0;
    if (!t) return 0;
    cnt = MEM8(t + 0x11Cu);
    for (j = 0; j < cnt && j < 65 && s_rvn < RV_SNAP; j++) {
        uint32_t pl = res_ptr(t + 4u * j);
        RvPl *p;
        if (!pl) continue;
        p = &s_rvp[s_rvn++];
        memset(p, 0, sizeof *p);
        rv_key_of(pl, p->key, sizeof p->key, p->name, sizeof p->name);
        p->pos = MEM8(pl + 0x35u) & 31;
        p->rank = ++per[p->pos];
        p->rec = pl;
    }
    return s_rvn;
}

static const char *rv_pos_name(int p)
{
    static const char *const k[17] = { "QB", "K", "P", "WR", "CB", "FS", "SS", "RB", "FB", "TE", "OLB", "MLB", "C", "G", "T", "DT", "DE" };
    return p >= 0 && p < 17 ? k[p] : "";
}

/* replace every whole word `w` in s with `with` */
static void rv_word(char *s, size_t n, const char *w, const char *with)
{
    size_t wl = strlen(w), i = 0, o = 0;
    char out[160];
    while (s[i] && o + 1 < sizeof out) {
        if (!strncmp(s + i, w, wl) && (i == 0 || s[i - 1] == ' ') && !isalpha((unsigned char)s[i + wl])) {
            size_t k;
            for (k = 0; with[k] && o + 1 < sizeof out; k++) out[o++] = with[k];
            i += wl;
        } else out[o++] = s[i++];
    }
    out[o] = 0;
    snprintf(s, n, "%s", out);
}

/* What one opposing player's game meant against the MyPlayer (group g, his stats me). */
static void rv_events(int g, const RvPl *p, const float *me, const RvShare *sh, const char *wk, const char *me_name, const char *opp, RvEvent *e)
{
    const float *d = p->d;
    int pg = w_group((unsigned)(p->pos > 16 ? 16 : p->pos)), def = pg == W_DL || pg == W_LB || pg == W_DB, n;
    char b[100] = "";
    memset(e, 0, sizeof *e);
    if (g == W_QB && def) {
        int sk = sh->att >= 0.6f ? (int)(d[RV_SCK] + 0.01f) : 0, in = (int)(d[RV_DINT] + 0.01f);
        if (!sh->all_ints || in > (int)(me[RV_PINT] + 0.01f)) in = sh->all_ints ? (int)(me[RV_PINT] + 0.01f) : 0;   /* picks of HIS throws only */
        if (sk > 0 || in > 0) {
            e->heat = 12 * sk + 15 * in; e->dominated = 1;
            if (sk && in) snprintf(b, sizeof b, "%s: had %d sack%s and %d pick%s on you", wk, sk, sk == 1 ? "" : "s", in, in == 1 ? "" : "s");
            else if (sk) snprintf(b, sizeof b, "%s: sacked you %s", wk, sk == 1 ? "once" : sk == 2 ? "twice" : "three-plus times");
            else snprintf(b, sizeof b, "%s: picked you off%s", wk, in == 1 ? "" : in == 2 ? " twice" : " three-plus times");
        } else if (p->pos == 4 && p->rank <= 2 && (me[RV_PYD] >= 275.0f || me[RV_PTD] >= 3.0f)) {
            e->heat = 8; e->torched = 1;
            snprintf(b, sizeof b, "%s: you threw for %.0f yards on his secondary", wk, me[RV_PYD]);
        }
    } else if (g == W_RB && def) {
        int tk = (int)d[RV_TKL], ff = me[RV_FUM] >= 0.5f ? (int)(d[RV_FF] + 0.01f) : 0, tfl = (int)(d[RV_TFL] + 0.01f);
        if (sh->car < 0.5f) tk = tfl = 0;                 /* not his run game: only a strip of his fumble counts */
        e->heat = 14 * ff + 5 * (tfl >= 2 ? tfl : 0) + (tk >= 7 ? 4 + 2 * (tk - 7) : 0);
        if (e->heat > 0) {
            e->dominated = 1;
            if (ff) snprintf(b, sizeof b, "%s: forced a fumble, %d tackle%s", wk, tk, tk == 1 ? "" : "s");
            else if (tfl) snprintf(b, sizeof b, "%s: made %d tackles, %d for a loss, against your run game", wk, tk, tfl);
            else snprintf(b, sizeof b, "%s: made %d tackles against your run game", wk, tk);
        } else if (p->pos == 11 && p->rank == 1 && me[RV_RYD] >= 100.0f) {
            e->heat = 8; e->torched = 1;
            snprintf(b, sizeof b, "%s: you ran for %.0f yards through his defense", wk, me[RV_RYD]);
        }
    } else if ((g == W_WR || g == W_TE) && def) {
        int in = (int)(d[RV_DINT] + 0.01f), tk = (int)d[RV_TKL];
        if (pg == W_DB && (in > 0 || tk >= 6)) {
            e->heat = 12 * in + (tk >= 6 ? 6 : 0); e->dominated = 1;
            if (in) snprintf(b, sizeof b, "%s: had %d interception%s against your passing game", wk, in, in == 1 ? "" : "s");
            else snprintf(b, sizeof b, "%s: made %d tackles in coverage", wk, tk);
        } else if (p->pos == 4 && p->rank <= 2 && (me[RV_CYD] >= 100.0f || me[RV_CTD] >= 2.0f)) {
            e->heat = 9; e->torched = 1;
            snprintf(b, sizeof b, "%s: %.0f catch%s, %.0f yards against his coverage", wk, me[RV_REC], me[RV_REC] == 1.0f ? "" : "es", me[RV_CYD]);
        }
    } else if ((g == W_DL || g == W_LB || g == W_DB) && !def) {
        float big = 0;
        if (pg == W_QB && (d[RV_PYD] >= 275.0f || d[RV_PTD] >= 3.0f)) { big = d[RV_PYD]; snprintf(b, sizeof b, "%s: carved you up, %.0f yards and %.0f TD passing", wk, d[RV_PYD], d[RV_PTD]); }
        else if (pg == W_RB && (d[RV_RYD] >= 100.0f || d[RV_RTD] >= 2.0f)) { big = d[RV_RYD]; snprintf(b, sizeof b, "%s: ran for %.0f yards on your defense", wk, d[RV_RYD]); }
        else if ((pg == W_WR || pg == W_TE) && (d[RV_CYD] >= 100.0f || d[RV_CTD] >= 2.0f)) { big = d[RV_CYD]; snprintf(b, sizeof b, "%s: had %.0f receiving yards on your defense", wk, d[RV_CYD]); }
        if (big > 0) { e->heat = 10 + (g == W_DB && pg == W_WR ? 4 : 0); e->dominated = 1; }
        else if (pg == W_QB && p->rank == 1 && (me[RV_SCK] >= 1.0f || me[RV_DINT] >= 1.0f)) {
            int sk = (int)(me[RV_SCK] + 0.01f), in = (int)(me[RV_DINT] + 0.01f);
            e->heat = 10 * sk + 14 * in; e->torched = 1;
            if (sk && in) snprintf(b, sizeof b, "%s: you sacked him and picked him off", wk);
            else if (sk) snprintf(b, sizeof b, "%s: you sacked him %s", wk, sk == 1 ? "once" : "more than once");
            else snprintf(b, sizeof b, "%s: you picked him off", wk);
        }
    } else if (g == W_OL && (pg == W_DL || pg == W_LB)) {
        int sk = (int)(d[RV_SCK] + 0.01f), tfl = (int)(d[RV_TFL] + 0.01f);
        e->heat = 12 * sk + (tfl >= 2 ? 5 * tfl : 0);
        if (e->heat > 0) { e->dominated = 1; snprintf(b, sizeof b, "%s: had %d sack%s through your line", wk, sk, sk == 1 ? "" : "s"); }
    }
    n = (int)strlen(b);
    (void)n;
    snprintf(e->moment, sizeof e->moment, "%s", b);
    {   /* the headline: the same fact in the third person */
        const char *m = strstr(b, ": ");
        m = m ? m + 2 : b;
        e->head[0] = 0;
        if (!*m) return;
        if (!strncmp(m, "you ", 4)) {                                       /* you torched him */
            char his[48];
            snprintf(his, sizeof his, "%s's", p->name);
            snprintf(e->head, sizeof e->head, "%s %s", me_name, m + 4);
            rv_word(e->head, sizeof e->head, "his", his);
            rv_word(e->head, sizeof e->head, "him", p->name);
            snprintf(e->head + strlen(e->head), sizeof e->head - strlen(e->head), " (%s)", opp);
        } else {
            char mine[48];
            snprintf(mine, sizeof mine, "%s's", me_name);
            snprintf(e->head, sizeof e->head, "%s (%s) %s", p->name, opp, m);
            rv_word(e->head, sizeof e->head, "your", mine);
            rv_word(e->head, sizeof e->head, "you", me_name);
        }
    }
}
/* the goal's stat line: true when met. A "he does nothing to you" goal needs the MyPlayer to have been
 * out there (a QB's real share of the throws, a back's carries, a defender's tackles): a backup who never
 * got in, or a Supersim that never reached his snaps, did not hold anybody to anything. */
static int rv_goal_met(const RvGoal *gl, const RvPl *p, const float *me, const RvShare *sh, int my_result)
{
    static const float zero[RV_NSTAT] = { 0 };
    const float *d = p ? p->d : zero;
    int g = my_group();
    int played = g == W_QB ? me[RV_ATT] >= 5.0f && sh->att >= 0.5f : g == W_RB ? me[RV_CAR] >= 5.0f
               : (g == W_DL || g == W_LB || g == W_DB) ? me[RV_TKL] + me[RV_SCK] + me[RV_DINT] >= 1.0f : 1;
    switch (gl->type) {
    case RV_G_NO_SACKS: return played && d[RV_SCK] < 0.5f;
    case RV_G_NO_PICKS: return played && d[RV_DINT] < 0.5f;
    case RV_G_NO_TFL: return played && d[RV_TFL] < 0.5f && d[RV_FF] < 0.5f;
    case RV_G_REC_YDS: return me[RV_CYD] >= (float)gl->target;
    case RV_G_RUSH_YDS: return me[RV_RYD] >= (float)gl->target;
    case RV_G_HOLD_UNDER: return played && (d[RV_PYD] + d[RV_RYD] + d[RV_CYD]) < (float)gl->target;
    case RV_G_SACK_HIM: return me[RV_SCK] >= 0.5f;
    case RV_G_PICK_HIM: return me[RV_DINT] >= 0.5f;
    default: return my_result > 0;
    }
}

static void rv_goal(const char *key, int type, int target, int reward, const char *fmt, const char *who)
{
    RvGoal *gl;
    if (s_rv.ngoal >= RV_GOALS) return;
    gl = &s_rv.goal[s_rv.ngoal++];
    memset(gl, 0, sizeof *gl);
    gl->type = type; gl->target = target; gl->reward = reward;
    snprintf(gl->rival, sizeof gl->rival, "%s", key);
    snprintf(gl->text, sizeof gl->text, fmt, who, target);
}

/* the rivalry week's goals: from the MyPlayer's position and the rival's */
static void rv_make_goals(int idx, int sw, int team)
{
    const RvRival *r = &s_rv.r[idx];
    int g = my_group(), pg = w_group((unsigned)(r->pos > 16 ? 16 : r->pos)), def = pg == W_DL || pg == W_LB || pg == W_DB;
    char who[40];
    rv_surname(r->name, who, sizeof who);
    s_rv.ngoal = 0; s_rv.goal_sw = sw; s_rv.goal_team = team; s_rv.goal_place = s_c.valid ? s_c.dplace : -1;
    if (g == W_QB && def) { rv_goal(r->key, RV_G_NO_SACKS, 0, 3, "No sacks by %s", who); rv_goal(r->key, RV_G_NO_PICKS, 0, 2, "No picks by %s", who); }
    else if (g == W_RB && def) { rv_goal(r->key, RV_G_RUSH_YDS, 100, 3, "%.0s100 rushing yards vs his defense", who); rv_goal(r->key, RV_G_NO_TFL, 0, 2, "%s gets no stop behind the line", who); }
    else if ((g == W_WR || g == W_TE) && def) { rv_goal(r->key, RV_G_REC_YDS, g == W_TE ? 70 : 100, 3, "%.0s%d receiving yards vs his coverage", who); rv_goal(r->key, RV_G_WIN, 0, 2, "Beat %s's team", who); }
    else if ((g == W_DL || g == W_LB || g == W_DB) && !def) {
        int lim = pg == W_QB ? 225 : pg == W_RB ? 75 : 70;
        rv_goal(r->key, RV_G_HOLD_UNDER, lim, 3, "Hold %s under %d yards", who);
        if (pg == W_QB) rv_goal(r->key, g == W_DB ? RV_G_PICK_HIM : RV_G_SACK_HIM, 0, 3, g == W_DB ? "Pick off %s" : "Sack %s", who);
        else rv_goal(r->key, RV_G_WIN, 0, 2, "Beat %s's team", who);
    } else if (g == W_OL) { rv_goal(r->key, RV_G_NO_SACKS, 0, 3, "No sacks by %s", who); rv_goal(r->key, RV_G_WIN, 0, 2, "Beat %s's team", who); }
    else rv_goal(r->key, RV_G_WIN, 0, 2, "Beat %s's team", who);
    RV_LOG("rivalry week %d vs team %d: rival %s, %d goals: \"%s\"%s%s\n", sw, team, r->name, s_rv.ngoal, s_rv.goal[0].text,
           s_rv.ngoal > 1 ? " / " : "", s_rv.ngoal > 1 ? s_rv.goal[1].text : "");
}

/* One game against `team`: the opposing players' stats in s_rvp (have = 1), the MyPlayer's in me. */
static void rv_game(int sw, int team, int my_result, const float *me, const RvShare *sh, const char *src)
{
    static const char *const outlet[4] = { "Metro Sports Daily", "Gridiron Weekly", "City Sports Radio", "Pro Football Insider" };
    int g = my_group(), wk = rv_gw(sw) + 1, i, k, hits = 0, my_idx = -1;
    char wl[12];
    char opp[48], me_name[48] = "";
    uint32_t rec = me_rec();
    rv_label(sw, wl, sizeof wl);
    char was[RV_TRACK][72];                    /* the rivals before this game: the feed reports the new ones */
    int nwas = 0;
    if (rv_done(&s_rv, sw)) { RV_LOG("week %d already counted (%s)\n", sw, src); return; }
    for (i = 0; i < s_rv.n && nwas < RV_TRACK; i++) if (s_rv.r[i].active) snprintf(was[nwas++], sizeof was[0], "%s", s_rv.r[i].key);
    rv_team_name(team, opp, sizeof opp);
    if (rec) { char f[32], l[32]; rec_name(rec, 0x10, f, sizeof f); rec_name(rec, 0x14, l, sizeof l); snprintf(me_name, sizeof me_name, "%c. %s", f[0], l); }
    (void)my_idx;
    rv_decay(&s_rv, sw);
    RV_LOG("game week %d vs %s (team %d), %s, from %s; MyPlayer %s: tkl %.0f sck %.1f int %.0f pyd %.0f ptd %.0f thrown int %.0f ryd %.0f rec %.0f cyd %.0f\n",
           sw, opp, team, my_result > 0 ? "won" : my_result < 0 ? "lost" : "tie", src, k_group_name[g], me[RV_TKL], me[RV_SCK], me[RV_DINT], me[RV_PYD],
           me[RV_PTD], me[RV_PINT], me[RV_RYD], me[RV_REC], me[RV_CYD]);
    RV_LOG("  his share of the team's game: %.0f%% of the pass attempts, %.0f%% of the carries, %s\n", 100.0f * sh->att, 100.0f * sh->car,
           sh->all_ints ? "every pick thrown was his" : "some picks were another QB's");
    for (i = 0; i < s_rvn; i++) {
        RvPl *p = &s_rvp[i];
        RvEvent e;
        RvRival *r;
        if (!p->have) continue;
        rv_events(g, p, me, sh, wl, me_name, opp, &e);
        r = rv_find(&s_rv, p->key);
        if (e.heat <= 0 && !r) continue;
        if (e.heat <= 0) { e.heat = -3; snprintf(e.moment, sizeof e.moment, "%s: a quiet day against you", wl); }
        r = rv_get(&s_rv, p->key, p->name, RV_KIND_PLAYER, p->pos, team, opp, sw);
        if (!r) continue;
        rv_apply(&s_rv, r, &e, sw);
        {
            int bump = rv_meeting(&s_rv, r, -my_result, &e, sw);
            RV_LOG("  %s (%s, #%d at his position): \"%s\" heat %+d -> %d, his record vs you %d-%d, mood %s%s\n", p->name, rv_pos_name(p->pos), p->rank,
                   e.moment, e.heat, r->heat, r->wins, r->losses, rv_mood_name(r->mood), bump ? (bump > 0 ? ", rating +1" : ", rating -1") : "");
            if (bump && p->rec) {
                int pg = w_group((unsigned)(p->pos > 16 ? 16 : p->pos)), a = k_upg[pg][0], v;
                if (a >= 0) {
                    v = MEM8(p->rec + 0x36u + (uint32_t)a) + bump;
                    if (v > 99) v = 99;
                    if (v < 40) v = 40;
                    RV_LOG("  ratings: %s %s %u -> %d (record %08X +%02X)\n", p->name, k_rating[a], MEM8(p->rec + 0x36u + (uint32_t)a), v, p->rec, 0x36 + a);
                    MEM8(p->rec + 0x36u + (uint32_t)a) = (uint8_t)v;
                    rv_news(&s_rv, sw, bump > 0 ? "Ratings: %s's %s up a point after beating you." : "Ratings: %s's %s down a point after you beat him.",
                            p->name, k_rating[a]);
                }
            }
        }
        if (e.head[0] && ((e.dominated && e.heat >= 12) || e.torched)) rv_news(&s_rv, sw, "%s: %s.", outlet[(wk + hits) % 4], e.head);
        hits++;
    }
    so_after_game(sw, my_result, me, opp);          /* the Social feed: the final, his line, the reactions (before the goals: same week) */
    /* the rivalry week's goals */
    if (s_rv.ngoal && s_rv.goal_team == team) {
        /* paid once per place on the career's timeline (careers.ini wk_<place> flags, like the drills and
         * the Film Room): a rivalry week replayed from an earlier save is judged again but not paid again */
        int paid_before = s_rv.goal_place >= 0 && (week_flags_at(s_rv.goal_place) & WF_RIVAL_GOALS) != 0;
        for (k = 0; k < s_rv.ngoal; k++) {
            RvGoal *gl = &s_rv.goal[k];
            const RvPl *p = NULL;
            if (gl->result) continue;
            for (i = 0; i < s_rvn; i++) if (s_rvp[i].have && !strcmp(s_rvp[i].key, gl->rival)) p = &s_rvp[i];
            if (!p && gl->type != RV_G_WIN && gl->type != RV_G_REC_YDS && gl->type != RV_G_RUSH_YDS) {
                /* a goal about what HE does, and he was not in the match (cut, hurt, moved before kickoff): void */
                gl->result = 2;
                rv_news(&s_rv, sw, "Rivalry goal off: %s. He did not play.", gl->text);
                RV_LOG("  goal \"%s\": void, the rival was not in the match\n", gl->text);
                continue;
            }
            gl->result = rv_goal_met(gl, p, me, sh, my_result) ? 1 : -1;
            if (gl->result > 0 && !paid_before) { s_c.sp += gl->reward; s_c.sp_total += gl->reward; }
            if (gl->result > 0 && paid_before) rv_news(&s_rv, sw, "Rivalry goal met again: %s (paid the first time).", gl->text);
            else rv_news(&s_rv, sw, gl->result > 0 ? "Rivalry goal met: %s. +%d attribute points." : "Rivalry goal missed: %s.", gl->text, gl->reward);
            so_rival_goal(gl->text, gl->result > 0, opp);
            RV_LOG("  goal \"%s\": %s%s (place %d)\n", gl->text, gl->result > 0 ? "MET" : "missed",
                   gl->result > 0 ? (paid_before ? " (paid before on this timeline: not again)" : " (points paid)") : "", s_rv.goal_place);
        }
        if (s_rv.goal_place >= 0) week_flag_set(s_rv.goal_place, WF_RIVAL_GOALS);
        career_save();
    }
    rv_rank(&s_rv);
    for (i = 0; i < s_rv.n; i++) {                  /* the feed: a rival this game made */
        const RvRival *r = &s_rv.r[i];
        int j;
        if (!r->active || r->kind != RV_KIND_PLAYER) continue;
        for (j = 0; j < nwas; j++) if (!strcmp(was[j], r->key)) break;
        if (j < nwas) continue;
        for (j = 0; j < s_rvn; j++) if (s_rvp[j].have && !strcmp(s_rvp[j].key, r->key)) break;
        {
            RvEvent e;
            memset(&e, 0, sizeof e);
            if (j < s_rvn) rv_events(g, &s_rvp[j], me, sh, wl, me_name, opp, &e);
            so_new_rival(e.head, r->name, r->team_name);
        }
    }
    rv_mark_done(&s_rv, sw);
    if (s_rv.snap_sw == sw) { s_rv.nsnap = 0; s_rv.snap_sw = 0; s_rv.snap_team = -1; }
    s_rvlast.valid = 1; s_rvlast.sw = sw; s_rvlast.team = team;
    rv_save(&s_rv);
    for (i = 0; i < s_rv.n; i++)
        RV_LOG("  %s %s (%s %s): heat %d (%s), %s, his record vs you %d-%d\n", s_rv.r[i].active ? "RIVAL" : "watch", s_rv.r[i].name,
               rv_pos_name(s_rv.r[i].pos), s_rv.r[i].team_name, s_rv.r[i].heat, rv_heat_word(s_rv.r[i].heat), rv_mood_name(s_rv.r[i].mood), s_rv.r[i].wins,
               s_rv.r[i].losses);
}

/* The final whistle (nfl2k5_mc_home_game_final, the MyPlayer in the match on `side`). */
static void rivals_final(int side, int my_result)
{
    uint32_t base = side ? 0x00E5FC60u : 0x00E5FC20u, t = MEM32(base + 0x1Cu), opp_slot, cnt, k, mc;
    int team, i, got = 0;
    float me[RV_NSTAT];
    if (!rv_ready()) return;
    {   /* tests only: NFL2K5_MC_RIVALS_TEST_NO_FINAL=1 ignores the final whistle, so the game is counted
         * the way a game that was not seen is: from the season stats on the home */
        const char *nf = getenv("NFL2K5_MC_RIVALS_TEST_NO_FINAL");
        if (nf && (!strcmp(nf, "1") || (nf[0] && nf[1] && GetFileAttributesA(nf) != INVALID_FILE_ATTRIBUTES))) {   /* "1", or a file that exists */
            RV_LOG("final whistle ignored (NFL2K5_MC_RIVALS_TEST_NO_FINAL): the season stats will count it\n");
            return;
        }
    }
    opp_slot = MEM32(side ? 0x00E5FE6Cu : 0x00E5FE68u);
    team = grid_index_of(opp_slot);
    if (team < 0 || t < 0x10000u || t >= 0x04000000u) { RV_LOG("final whistle: no opponent team (slot %08X, list %08X)\n", opp_slot, t); return; }
    mc = match_copy(me_rec(), NULL);
    if (!mc) return;
    rv_read(mc, 0, me);
    {   /* his share: the team's own match totals (our side's team record) */
        uint32_t mt = MEM32((side ? 0x00E5FC20u : 0x00E5FC60u) + 0x1Cu);
        double ta = 0, tc = 0, ti = 0;
        if (mt >= 0x10000u && mt < 0x04000000u) {
            nfl2k5_guest_team_stat(mt, S_ATT, 0, &ta); nfl2k5_guest_team_stat(mt, S_CAR, 0, &tc); nfl2k5_guest_team_stat(mt, S_INT, 0, &ti);
        }
        s_rvsh.att = ta > 0 ? me[RV_ATT] / (float)ta : 0.0f;
        s_rvsh.car = tc > 0 ? me[RV_CAR] / (float)tc : 0.0f;
        s_rvsh.all_ints = me[RV_PINT] + 0.01f >= (float)ti;
        RV_LOG("team totals: %.0f pass attempts, %.0f carries, %.0f interceptions thrown\n", ta, tc, ti);
    }
    rv_roster(team);
    cnt = MEM8(t + 0x11Cu);
    for (k = 0; k < cnt && k < 71; k++) {
        uint32_t pl = MEM32(t + 4u * k);
        char key[72];
        if (pl < 0x10000u || pl >= 0x04000000u) continue;
        rv_key_of(pl, key, sizeof key, NULL, 0);
        for (i = 0; i < s_rvn; i++)
            if (!s_rvp[i].have && !strcmp(s_rvp[i].key, key)) { rv_read(pl, 0, s_rvp[i].d); s_rvp[i].have = 1; got++; break; }
    }
    {   /* the game's league week: the league week counter may have moved on before the whistle, so the
         * week is the snapshot's (taken on the home before this game) or the schedule's */
        int year = (int)(MEM32(0x00E576B8u) & 0xFFFFu), cur = (int)MEM32(0x00E576B4u), w, sw = season_week(), mi = -1, h = 0, o = -1, idx = -1;
        uint32_t my = my_team(me_rec(), &idx);
        mi = grid_index_of(my);
        rv_phase(mi);
        sw = rv_sw(year, cur);
        if (s_rv.snap_team >= 0 && s_rv.snap_team == team && s_rv.snap_sw / 100 == year && rv_sw_pre(s_rv.snap_sw) == rv_pre) sw = s_rv.snap_sw;
        else if (mi >= 0)
            for (w = cur; w >= 0 && w >= cur - 1; w--) if (grid_find(w, mi, &h, &o) >= 0 && o == team) { sw = rv_sw(year, w); break; }
        RV_LOG("final whistle: %d of %d opposing match players matched to the %d on the roster; league week now %d, the game's %d\n", got, (int)cnt, s_rvn,
               cur, sw);
        rv_game(sw, team, my_result, me, &s_rvsh, "the match");
    }
}

/* The home: the season-stat fallback for a game not seen, trades, the next game's snapshot, tag and goals. */
static void rivals_on_home(void)
{
    uint32_t rec = me_rec(), my;
    int idx = -1, mi, week = (int)MEM32(0x00E576B4u), year = (int)(MEM32(0x00E576B8u) & 0xFFFFu), w, home = 0, oi = -1, i;
    if (!rec || !rv_ready()) return;
    { static int logged_week = -99; if (logged_week != week) { logged_week = week; rv_fa_log(); } }
    my = my_team(rec, &idx);
    mi = grid_index_of(my);
    if (mi < 0 || week < 0 || week > 21) { RV_LOG("home: no schedule (team %d, week %d)\n", mi, week); return; }
    rv_phase(mi);
    rv_decay(&s_rv, rv_sw(year, week));
    /* the snapshot's game, if the league has played it and the final whistle was not seen */
    if (s_rv.nsnap && s_rv.snap_team >= 0 && !rv_done(&s_rv, s_rv.snap_sw)) {
        int sw0 = s_rv.snap_sw, w0 = rv_gw(sw0), h0 = 0, o0 = -1, slot = sw0 / 100 == year && rv_sw_pre(sw0) == rv_pre ? grid_find(w0, mi, &h0, &o0) : -1;
        if (slot >= 0 && MEM8(GRID + ((uint32_t)w0 * 17u + (uint32_t)slot) * 8u) == 3 && o0 == s_rv.snap_team) {
            if (week - w0 <= 1) {
                float me[RV_NSTAT];
                int us = grid_score(w0, slot, h0), them = grid_score(w0, slot, !h0);
                rv_read(rec, 11, me);
                for (i = 0; i < RV_NSTAT; i++) me[i] -= s_rv.snap_me[i];
                rv_roster(o0);
                for (i = 0; i < s_rvn; i++) {
                    int j, k;
                    for (j = 0; j < s_rv.nsnap; j++) if (!strcmp(s_rv.snap[j].key, s_rvp[i].key)) break;
                    if (j >= s_rv.nsnap) continue;
                    rv_read(s_rvp[i].rec, 11, s_rvp[i].d);
                    for (k = 0; k < RV_NSTAT; k++) s_rvp[i].d[k] -= s_rv.snap[j].v[k];
                    s_rvp[i].have = 1;
                }
                {   /* no team totals here: the season-stats path trusts only a clear starter's load */
                    RvShare sh;
                    float tm[3];
                    rv_team_totals(my, tm);
                    for (i = 0; i < 3; i++) tm[i] -= s_rv.snap_tm[i];
                    if (tm[0] > 0.5f || tm[1] > 0.5f) {             /* the team's own season totals moved: a real share */
                        sh.att = tm[0] > 0.5f ? me[RV_ATT] / tm[0] : 0.0f;
                        sh.car = tm[1] > 0.5f ? me[RV_CAR] / tm[1] : 0.0f;
                        sh.all_ints = me[RV_PINT] + 0.01f >= tm[2];
                    } else {                                          /* no team totals: only a clear starter's load counts */
                        sh.att = me[RV_ATT] >= 15.0f ? 1.0f : 0.0f; sh.car = me[RV_CAR] >= 10.0f ? 1.0f : 0.0f; sh.all_ints = me[RV_ATT] >= 15.0f;
                    }
                    RV_LOG("season stats: team this game %.0f pass attempts, %.0f carries, %.0f interceptions thrown\n", tm[0], tm[1], tm[2]);
                    so_score(us, them);
                    rv_game(sw0, o0, us > them ? 1 : us < them ? -1 : 0, me, &sh, "season stats");
                }
            } else RV_LOG("snapshot of week %d is %d weeks old: dropped\n", sw0, week - w0);
        }
    }
    if (s_rv.snap_team >= 0 && (rv_done(&s_rv, s_rv.snap_sw) || s_rv.snap_sw / 100 != year || rv_sw_pre(s_rv.snap_sw) != rv_pre || rv_gw(s_rv.snap_sw) < week)) {
        s_rv.nsnap = 0; s_rv.snap_sw = 0; s_rv.snap_team = -1;
    }
    /* trades and signings: where every tracked player is now */
    for (i = 0; i < s_rv.n; i++) {
        RvRival *r = &s_rv.r[i];
        int t = -1;
        uint32_t pl = r->kind == RV_KIND_PLAYER ? rv_locate(r->key, &t) : 0;
        if (r->kind != RV_KIND_PLAYER) continue;
        if (!pl) {
            if (r->team >= 0 || r->fa) { rv_news(&s_rv, rv_sw(year, week), "%s is off the %s. The grudge waits.", r->name, r->fa ? "free-agent list" : r->team_name); r->team = -1; r->team_name[0] = 0; r->fa = 0; }
            continue;
        }
        if (t == RV_TEAM_FA) {                             /* cut or released: followed in free agency */
            if (!r->fa) {
                RV_LOG("%s: team %d (%s) -> free agency, record %08X\n", r->name, r->team, r->team_name, pl);
                rv_news(&s_rv, rv_sw(year, week), r->team >= 0 ? "%s is cut by the %s. A free agent now; the grudge waits." : "%s is a free agent. The grudge waits.",
                        r->name, r->team_name);
                r->fa = 1;
            }
            r->team = -1;
            snprintf(r->team_name, sizeof r->team_name, "Free agent");
            { char nk[72]; rv_key_of(pl, nk, sizeof nk, NULL, 0); if (strcmp(nk, r->key)) { snprintf(r->key, sizeof r->key, "%s", nk); r->pos = MEM8(pl + 0x35u) & 31; } }
            continue;
        }
        if (r->bumps) {                                    /* the rivalry's rating change, as the roster has it now */
            int pg = w_group((unsigned)(r->pos > 16 ? 16 : r->pos)), a = k_upg[pg][0];
            if (a >= 0) RV_LOG("roster: %s %s %u (rivalry change %+d), record %08X\n", r->name, k_rating[a], MEM8(pl + 0x36u + (uint32_t)a), r->bumps, pl);
        }
        { char nk[72]; rv_key_of(pl, nk, sizeof nk, NULL, 0); if (strcmp(nk, r->key)) { RV_LOG("%s: key %s -> %s (position %d -> %u)\n", r->name, r->key, nk, r->pos, (unsigned)(MEM8(pl + 0x35u) & 31)); snprintf(r->key, sizeof r->key, "%s", nk); r->pos = MEM8(pl + 0x35u) & 31; } }
        if (r->team < 0) {                                /* back on a roster (or a key that once failed): drop the old "off the roster" line */
            int k, j;
            char pre[64];
            snprintf(pre, sizeof pre, "%s is off the", r->name);
            for (k = j = 0; k < s_rv.nnews; k++) if (strncmp(s_rv.news[k].text, pre, strlen(pre))) s_rv.news[j++] = s_rv.news[k];
            s_rv.nnews = j;
        }
        if (t != r->team) {
            char tn[48];
            rv_team_name(t, tn, sizeof tn);
            if (t == mi) { r->mood = RV_MOOD_TEAMMATE; rv_news(&s_rv, rv_sw(year, week), "%s %s your team. Old rivals, new teammates.", r->name, r->fa ? "signs with" : "joins"); }
            else if (r->fa) rv_news(&s_rv, rv_sw(year, week), "%s signs with the %s. The grudge goes with him.", r->name, tn);
            else if (r->team >= 0) rv_news(&s_rv, rv_sw(year, week), "%s moves to the %s. The grudge goes with him.", r->name, tn);
            if (r->fa) RV_LOG("%s: free agency -> team %d (%s)\n", r->name, t, tn);
            r->fa = 0;
            RV_LOG("%s: team %d -> %d (%s)\n", r->name, r->team, t, tn);
            r->team = t;
            snprintf(r->team_name, sizeof r->team_name, "%s", tn);
        }
    }
    rv_rank(&s_rv);                                       /* who is a rival now, before the tag is decided */
    /* the next game */
    s_rvt.team = s_rvt.rival = -1;
    for (w = week; w < 21 && oi < 0; w++) {
        int s = grid_find(w, mi, &home, &oi);
        if (s < 0) { oi = -1; continue; }
        if (MEM8(GRID + ((uint32_t)w * 17u + (uint32_t)s) * 8u) == 3) { oi = -1; continue; }   /* played */
        break;
    }
    if (oi >= 0) {
        int sw = rv_sw(year, w);
        s_rvt.team = oi; s_rvt.sw = sw; s_rvt.week = w + 1;
        rv_team_name(oi, s_rvt.opp, sizeof s_rvt.opp);
        {   /* tests only: NFL2K5_MC_RIVALS_TEST_SEED=1 makes a starter of the next opponent a rival (heat 30,
             * a moment that says it is a test seed), so the rivalry week's screens and goals can be checked
             * without playing half a season for a rematch. Never set in normal play. */
            const char *ts = getenv("NFL2K5_MC_RIVALS_TEST_SEED");
            int g = my_group(), off = g <= W_TE || g == W_OL;
            if (ts && *ts == '1' && rv_active_on_team(&s_rv, oi) < 0 && rv_roster(oi)) {
                for (i = 0; i < s_rvn; i++) {
                    int pg = w_group((unsigned)(s_rvp[i].pos > 16 ? 16 : s_rvp[i].pos));
                    if (s_rvp[i].rank == 1 && (off ? (pg == W_DL || pg == W_LB) : pg == W_QB)) break;
                }
                if (i < s_rvn) {
                    RvRival *r = rv_get(&s_rv, s_rvp[i].key, s_rvp[i].name, RV_KIND_PLAYER, s_rvp[i].pos, oi, s_rvt.opp, rv_sw(year, week));
                    if (r) {
                        r->heat = r->peak = 30; r->last_dom = 1; r->mood = RV_MOOD_COCKY; r->last_sw = rv_sw(year, week);
                        snprintf(r->last, sizeof r->last, "TEST SEED (not from a game)");
                        snprintf(r->best, sizeof r->best, "TEST SEED (not from a game)");
                        rv_rank(&s_rv);
                        RV_LOG("TEST SEED: %s (%s, %s) made a rival for the screens test\n", r->name, rv_pos_name(r->pos), s_rvt.opp);
                    }
                }
            }
        }
        s_rvt.rival = rv_active_on_team(&s_rv, oi);
        if (s_rvt.rival >= 0) so_rivalry_week(sw, s_rv.r[s_rvt.rival].name, s_rvt.opp);   /* the feed, once for the week */
        if (s_rv.snap_sw != sw || s_rv.snap_team != oi) {    /* the fallback's snapshot */
            rv_roster(oi);
            s_rv.nsnap = 0;
            for (i = 0; i < s_rvn && s_rv.nsnap < RV_SNAP; i++) {
                RvSnapRow *row = &s_rv.snap[s_rv.nsnap++];
                snprintf(row->key, sizeof row->key, "%s", s_rvp[i].key);
                rv_read(s_rvp[i].rec, 11, row->v);
            }
            rv_read(rec, 11, s_rv.snap_me);
            rv_team_totals(my, s_rv.snap_tm);
            s_rv.snap_sw = sw; s_rv.snap_team = oi;
            RV_LOG("snapshot: week %d vs %s (team %d), %d players' season stats\n", sw, s_rvt.opp, oi, s_rv.nsnap);
        }
        if (s_rvt.rival >= 0 && (s_rv.goal_sw != sw || s_rv.goal_team != oi)) rv_make_goals(s_rvt.rival, sw, oi);
        else if (s_rvt.rival < 0 && s_rv.goal_sw != sw) { s_rv.ngoal = 0; s_rv.goal_sw = sw; s_rv.goal_team = -1; s_rv.goal_place = -1; }
        RV_LOG("home: week %d, next game week %d vs %s (team %d)%s%s\n", week, w + 1, s_rvt.opp, oi, s_rvt.rival >= 0 ? ": RIVALRY GAME, rival " : "",
               s_rvt.rival >= 0 ? s_rv.r[s_rvt.rival].name : "");
    } else RV_LOG("home: week %d, no game ahead\n", week);
    rv_rank(&s_rv);
    rv_save(&s_rv);
    {   /* tests and planning: NFL2K5_MC_RIVALS_SCHEDULE=1 logs the MyPlayer's team's season */
        const char *e = getenv("NFL2K5_MC_RIVALS_SCHEDULE");
        if (e && *e == '1') {
            for (w = 0; w < 21; w++) {
                int h = 0, o = -1, s = grid_find(w, mi, &h, &o);
                char tn[48] = "bye";
                if (s >= 0) rv_team_name(o, tn, sizeof tn);
                RV_LOG("schedule week %d: %s%s (team %d)%s\n", w + 1, s >= 0 ? (h ? "vs " : "at ") : "", tn, o,
                       s >= 0 && MEM8(GRID + ((uint32_t)w * 17u + (uint32_t)s) * 8u) == 3 ? " played" : "");
            }
        }
    }
}

/* ---- the press room and the Film Room -------------------------------------------------------- */

int nfl2k5_rivals_question_for_game(RvQuestion *q)
{
    int i, best = -1;
    memset(q, 0, sizeof *q);
    q->rival = -1;
    if (!rv_ready() || !s_rvlast.valid) return 0;
    for (i = 0; i < s_rv.n; i++) {               /* a rival from this game: active, or one who just got hot */
        const RvRival *r = &s_rv.r[i];
        if (r->team != s_rvlast.team || r->last_sw != s_rvlast.sw || r->mood == RV_MOOD_TEAMMATE) continue;
        if (!r->active && r->heat < 12) continue;               /* one sack or pick on you today is enough to be asked about */
        if (best < 0 || r->heat > s_rv.r[best].heat) best = i;
    }
    if (best < 0) return 0;
    return rv_question(&s_rv, best, s_rvlast.sw, q);
}

void nfl2k5_rivals_answer(const RvQuestion *q, int pick)
{
    if (!rv_ready() || !q || q->rival < 0) return;
    rv_answer(&s_rv, q, pick);
    rv_rank(&s_rv);
    rv_save(&s_rv);
    RV_LOG("press answer about %s: \"%s\" heat %+d -> %d\n", s_rv.r[q->rival].name, q->a[pick], q->heat[pick], s_rv.r[q->rival].heat);
}

/* presser_build's last question (the press room's own layout shows it like the others) */
static void rivals_presser_add(void)
{
    QA *a;
    int k;
    s_rvq_at = -1;
    if (s_w.nqa >= 4 || !nfl2k5_rivals_question_for_game(&s_rvq)) return;
    a = &s_w.qa[s_w.nqa];
    qa_set(a, s_rvq.q);
    for (k = 0; k < s_rvq.na; k++) qa_add(a, s_rvq.a[k], s_rvq.meter[k][0], s_rvq.meter[k][1], s_rvq.meter[k][2], s_rvq.meter[k][3], 0);
    s_rvq_at = s_w.nqa++;
    RV_LOG("press question %d: \"%s\"\n", s_rvq_at + 1, s_rvq.q);
}

static void rivals_presser_answered(int qi, int pick)
{
    if (qi == s_rvq_at && s_rvq_at >= 0) nfl2k5_rivals_answer(&s_rvq, pick);
}

/* film_build: the next opponent's rival, from his season stats */
static void rivals_film_question(int team)
{
    int idx, t = -1, pg;
    uint32_t pl;
    double v = 0;
    const RvRival *r;
    char q[160], a0[24], a1[24], a2[24], a3[24];
    const char *what;
    uint32_t sel;
    if (!rv_ready() || (idx = rv_active_on_team(&s_rv, team)) < 0) return;
    r = &s_rv.r[idx];
    pl = rv_locate(r->key, &t);
    if (!pl) return;
    pg = w_group((unsigned)(r->pos > 16 ? 16 : r->pos));
    switch (pg) {
    case W_QB: sel = S_PYD; what = "passing yards"; break;
    case W_RB: sel = S_RYD; what = "rushing yards"; break;
    case W_WR: case W_TE: sel = S_CYD; what = "receiving yards"; break;
    case W_DL: sel = S_SCK; what = "sacks"; break;
    default: sel = S_TKL; what = "tackles"; break;
    }
    nfl2k5_guest_player_stat_scope(pl, sel, 11, &v);
    {
        int n = (int)(v + 0.5), step = n >= 100 ? 40 : n >= 20 ? 6 : 2;
        snprintf(q, sizeof q, "Rivalry week: your rival %s (%s). How many %s does he have this season?", r->name, rv_pos_name(r->pos), what);
        snprintf(a0, sizeof a0, "%d", n);
        snprintf(a1, sizeof a1, "%d", n + step);
        snprintf(a2, sizeof a2, "%d", n + 2 * step + 1);
        snprintf(a3, sizeof a3, "%d", n >= step ? n - step : n + 3 * step);
        film_add(q, a0, a1, a2, a3);
        RV_LOG("film question: %s -> %d\n", q, n);
    }
}

/* ---- the screens ------------------------------------------------------------------------------- */

static int rv_list(int out[RV_TRACK])
{
    int i, j, n = 0;
    for (i = 0; i < s_rv.n; i++) if (s_rv.r[i].active) out[n++] = i;
    for (i = 0; i < n; i++)
        for (j = i + 1; j < n; j++) if (s_rv.r[out[j]].heat > s_rv.r[out[i]].heat) { int t = out[i]; out[i] = out[j]; out[j] = t; }
    return n;
}

/* the card to show: on opening, the rivalry week's rival (else the hottest), then wherever the D-pad went */
static int rv_page(const int *list, int n)
{
    int i;
    if (n <= 0) return 0;
    if (s_rv_page < 0) {
        s_rv_page = 0;
        for (i = 0; i < n; i++) if (list[i] == s_rvt.rival) s_rv_page = i;
    }
    return s_rv_page % n;
}

static void rivals_panel_frame(uint32_t edge)
{
    int list[RV_TRACK], n = rv_ready() ? rv_list(list) : 0;
    if (n) rv_page(list, n);
    if (s_w.panel == P_RIVALS && n > 1) {
        if (edge & (BTN_RIGHT | BTN_DOWN)) { s_rv_page = (s_rv_page + 1) % n; sound(SND_CURSOR); }
        if (edge & (BTN_LEFT | BTN_UP)) { s_rv_page = (s_rv_page + n - 1) % n; sound(SND_CURSOR); }
    }
    if (edge & (BTN_A | BTN_B)) { sound(SND_SELECT); s_w.panel = P_NONE; s_rv_page = -1; }
}

static void rivals_panel_rects(void)
{
    int list[RV_TRACK], n = rv_ready() ? rv_list(list) : 0;
    rect(40.0f, 40.0f, 560.0f, 360.0f, 0xD8101014u);
    rect(40.0f, 40.0f, 560.0f, 4.0f, 0xFFC8202Cu);
    if (s_w.panel == P_RIVALS && n) {
        const RvRival *r = &s_rv.r[list[rv_page(list, n)]];
        uint32_t col = r->heat >= 60 ? 0xFFFF4040u : r->heat >= 40 ? 0xFFFF9030u : 0xFFFFD040u;
        rect(60.0f, 82.0f, 520.0f, 54.0f, 0x60000000u);          /* the name plate */
        rect(200.0f, 148.0f, 240.0f, 14.0f, 0xFF4A4A5Cu);        /* heat */
        rect(200.0f, 148.0f, 2.4f * (float)r->heat, 14.0f, col);
        if (s_rvt.rival == list[rv_page(list, n)]) rect(60.0f, 320.0f, 520.0f, 52.0f, 0x80600010u);
    }
}

static void rivals_panel_text(void)
{
    char b[STR_CHARS];
    int list[RV_TRACK], n = rv_ready() ? rv_list(list) : 0, i;
    if (s_w.panel == P_TEXTS) {
        int y = 0, shown = 0;
        tx("MESSAGES", 320.0f, 58.0f, 0xFFFFD040u);
        if (s_rvt.rival >= 0) {
            snprintf(b, sizeof b, "Locker room: rivalry week. %s and the %s are next.", s_rv.r[s_rvt.rival].name, s_rvt.opp);
            tx_wrap(b, 62, 320.0f, 90.0f, 18.0f, 2, 0xFFFF9090u);
            y = 40;
        }
        for (i = s_rv.nnews - 1; i >= 0 && shown < (s_rvt.rival >= 0 ? 5 : 6); i--, shown++) {
            { char wl[12]; rv_label(s_rv.news[i].sw, wl, sizeof wl); snprintf(b, sizeof b, "%s  %s", wl, s_rv.news[i].text); }
            tx_wrap(b, 62, 320.0f, 92.0f + (float)y, 18.0f, 2, shown ? 0xFFC0C0C0u : 0xFFFFFFFFu);
            y += 40;
        }
        if (!s_rv.nnews && s_rvt.rival < 0) tx("No messages yet.", 320.0f, 200.0f, 0xFF909090u);
        tx("|CROSS| Back", 320.0f, 380.0f, 0xFFC0C0C0u);
        return;
    }
    if (!n) {
        tx("RIVALS", 320.0f, 58.0f, 0xFFFFD040u);
        tx("No rivals yet.", 320.0f, 110.0f, 0xFFFFFFFFu);
        tx_wrap("Rivals come from real games: the man who sacks you, picks you, stops you, or the one you torch. Meet him again and it builds.",
                56, 320.0f, 140.0f, 20.0f, 3, 0xFFC0C0C0u);
        for (i = 0, n = 0; i < s_rv.n && n < 4; i++) {
            if (s_rv.r[i].heat <= 0) continue;
            { const char *nk = strrchr(s_rv.r[i].team_name, ' '); snprintf(b, sizeof b, "Watching: %s (%s, %s)  heat %d", s_rv.r[i].name, rv_pos_name(s_rv.r[i].pos), nk ? nk + 1 : s_rv.r[i].team_name, s_rv.r[i].heat); }
            tx(b, 320.0f, 220.0f + 24.0f * (float)n++, 0xFF909090u);
        }
        tx("|CROSS| Back", 320.0f, 380.0f, 0xFFC0C0C0u);
        return;
    }
    {
        int at = list[rv_page(list, n)];
        const RvRival *r = &s_rv.r[at];
        snprintf(b, sizeof b, "RIVALS   %d of %d", rv_page(list, n) + 1, n);
        tx(b, 320.0f, 58.0f, 0xFFFFD040u);
        tx(r->name, 320.0f, 92.0f, 0xFFFFFFFFu);
        snprintf(b, sizeof b, "%s   %s", rv_pos_name(r->pos), r->team_name[0] ? r->team_name : "No team");
        tx(b, 320.0f, 116.0f, 0xFFB0B0B0u);
        tx("HEAT", 160.0f, 152.0f, 0xFFC0C0C0u);
        snprintf(b, sizeof b, "%d  %s", r->heat, rv_heat_word(r->heat));
        tx(b, 500.0f, 152.0f, 0xFFFFFFFFu);
        snprintf(b, sizeof b, "Mood: %s", rv_mood_name(r->mood));
        tx(b, 320.0f, 180.0f, r->mood == RV_MOOD_COCKY ? 0xFFFF9030u : r->mood == RV_MOOD_BITTER ? 0xFFFF6060u : 0xFF80C0FFu);
        if (r->ties) snprintf(b, sizeof b, "His record against you: %d-%d-%d   Meetings %d", r->wins, r->losses, r->ties, r->meetings);
        else snprintf(b, sizeof b, "His record against you: %d-%d   Meetings %d", r->wins, r->losses, r->meetings);
        tx(b, 320.0f, 204.0f, 0xFFFFFFFFu);
        snprintf(b, sizeof b, "Best moment: %s", r->best[0] ? r->best : "none yet");
        tx_wrap(b, 60, 320.0f, 232.0f, 18.0f, 2, 0xFFC0C0C0u);
        snprintf(b, sizeof b, "Last time: %s", r->last[0] ? r->last : "-");
        tx_wrap(b, 60, 320.0f, 272.0f, 18.0f, 2, 0xFFC0C0C0u);
        if (s_rvt.rival == at) {
            { char wl[12]; rv_label(s_rvt.sw, wl, sizeof wl); snprintf(b, sizeof b, "RIVALRY GAME THIS WEEK  (%s)", wl); }
            tx(b, 320.0f, 324.0f, 0xFFFF7070u);
            if (s_rv.ngoal) {
                snprintf(b, sizeof b, "Goals: %s (+%d)%s%s", s_rv.goal[0].text, s_rv.goal[0].reward, s_rv.ngoal > 1 ? ",  " : "", s_rv.ngoal > 1 ? s_rv.goal[1].text : "");
                if (s_rv.ngoal > 1) snprintf(b + strlen(b), sizeof b - strlen(b), " (+%d)", s_rv.goal[1].reward);
                tx_wrap(b, 64, 320.0f, 344.0f, 16.0f, 2, 0xFFFFFFFFu);
            }
        } else {
            if (r->bumps) snprintf(b, sizeof b, "Rivalry rating change: %+d", r->bumps);
            else snprintf(b, sizeof b, "Rivalry rating change: none yet");
            tx(b, 320.0f, 330.0f, 0xFF909090u);
        }
        tx(n > 1 ? "D-pad Next rival   |CROSS| Back" : "|CROSS| Back", 320.0f, 384.0f, 0xFFC0C0C0u);
    }
}

/* the home's tag and the Front Door's row */
static void rivals_hub_rects(void)
{
    if (s_rvt.rival >= 0 && s_rvt.rival < s_rv.n) rect(372.0f, 22.0f, 262.0f, 28.0f, 0xC0600010u);
}

static void rivals_hub_text(void)
{
    char b[STR_CHARS];
    const char *sp;
    if (s_rvt.rival < 0 || s_rvt.rival >= s_rv.n || !s_rv_w) return;
    {
        char sn[40];
        rv_surname(s_rv.r[s_rvt.rival].name, sn, sizeof sn);
        snprintf(b, sizeof b, "RIVALRY GAME  vs %s", sn);
    }
    (void)sp;
    h_put(s_rv_w, b);
    text(s_rv_w, 0, 503.0f, 36.0f, 0xFFFFD040u);
}

static void rivals_door_label(void)
{
    char b[STR_CHARS];
    if (s_rvt.rival >= 0 && s_rvt.rival < s_rv.n) snprintf(b, sizeof b, "Play the Rivalry Game");
    else snprintf(b, sizeof b, "Play Next Game");
    h_put(s_h.rowlab[SCR_DOOR][0], b);
}

static void rivals_install(void)
{
    s_rv_w = h_buf("");
}
