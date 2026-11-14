/* Rivals core: state, rules and the save file. See nfl2k5_rivals.h. */
#include "nfl2k5_rivals.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

static void cpy(char *d, size_t n, const char *s)
{
    size_t i;
    if (!n) return;
    for (i = 0; s && s[i] && i + 1 < n; i++) d[i] = s[i] == '|' || s[i] == '\n' || s[i] == '\r' ? ' ' : s[i];
    d[i] = 0;
}

/* season weeks between a and b (b later); a new season counts its weeks plus a short off-season */
static int weeks_between(int a, int b)
{
    if (a < 0 || b <= a) return 0;
    if (a % 100 < 50 && b % 100 >= 50) return 8;            /* regular season -> next preseason */
    if (a / 100 == b / 100) return b - a;
    return (b % 100) + 4;
}

const char *rv_mood_name(int mood)
{
    switch (mood) {
    case RV_MOOD_COCKY: return "Cocky";
    case RV_MOOD_BITTER: return "Bitter";
    case RV_MOOD_RESPECT: return "Respectful";
    case RV_MOOD_TEAMMATE: return "Teammate";
    default: return "Watching";
    }
}

const char *rv_heat_word(int heat)
{
    return heat >= 80 ? "Boiling" : heat >= 60 ? "Hot" : heat >= 40 ? "Heated" : heat >= RV_START ? "Simmering" : "Cooling";
}

/* ---- the save file ---------------------------------------------------------------------- */

static char *field(char **p)
{
    char *s = *p, *e;
    if (!s) return (char *)"";
    e = strchr(s, '|');
    if (e) { *e = 0; *p = e + 1; } else *p = NULL;
    return s;
}

void rv_open(RvState *s, const char *path)
{
    FILE *f;
    char line[1024];
    memset(s, 0, sizeof *s);
    cpy(s->path, sizeof s->path, path);
    s->valid = 1;
    s->goal_team = s->snap_team = -1;
    s->goal_place = -1;
    f = fopen(path, "r");
    if (!f) return;
    while (fgets(line, sizeof line, f)) {
        char *v = strchr(line, '='), *p;
        size_t L = strlen(line);
        while (L && (line[L - 1] == '\n' || line[L - 1] == '\r')) line[--L] = 0;
        if (!v) continue;
        *v++ = 0;
        p = v;
        if (!strcmp(line, "last_sw")) s->last_sw = atoi(v);
        else if (!strcmp(line, "done")) {
            while (p && *p && s->ndone < 16) { s->done[s->ndone++] = atoi(p); p = strchr(p, ','); if (p) p++; }
        } else if (!strcmp(line, "rival") && s->n < RV_TRACK) {
            RvRival *r = &s->r[s->n++];
            cpy(r->key, sizeof r->key, field(&p)); cpy(r->name, sizeof r->name, field(&p));
            r->kind = atoi(field(&p)); r->pos = atoi(field(&p)); r->team = atoi(field(&p));
            cpy(r->team_name, sizeof r->team_name, field(&p));
            r->heat = atoi(field(&p)); r->peak = atoi(field(&p));
            r->wins = atoi(field(&p)); r->losses = atoi(field(&p)); r->ties = atoi(field(&p)); r->meetings = atoi(field(&p));
            r->mood = atoi(field(&p)); r->streak = atoi(field(&p)); r->bumps = atoi(field(&p)); r->active = atoi(field(&p));
            r->first_sw = atoi(field(&p)); r->last_sw = atoi(field(&p)); r->last_dom = atoi(field(&p)); r->best_val = atoi(field(&p));
            cpy(r->best, sizeof r->best, field(&p)); cpy(r->last, sizeof r->last, field(&p));
            r->fa = atoi(field(&p));                     /* older files: no field, 0 */
            if (!r->key[0]) s->n--;
        } else if (!strcmp(line, "news") && s->nnews < RV_NEWS) {
            RvNews *n = &s->news[s->nnews++];
            n->sw = atoi(field(&p)); cpy(n->text, sizeof n->text, field(&p));
        } else if (!strcmp(line, "goals")) {
            const char *gp;
            s->goal_sw = atoi(field(&p)); s->goal_team = atoi(field(&p));
            gp = field(&p); s->goal_place = *gp ? atoi(gp) : -1;           /* older files: no place */
        } else if (!strcmp(line, "goal") && s->ngoal < RV_GOALS) {
            RvGoal *g = &s->goal[s->ngoal++];
            g->type = atoi(field(&p)); cpy(g->rival, sizeof g->rival, field(&p)); g->target = atoi(field(&p));
            g->reward = atoi(field(&p)); g->result = atoi(field(&p)); cpy(g->text, sizeof g->text, field(&p));
        } else if (!strcmp(line, "snap_at")) {
            s->snap_sw = atoi(field(&p)); s->snap_team = atoi(field(&p));
        } else if (!strcmp(line, "snap_tm")) {
            int k;
            for (k = 0; k < 3 && p && *p; k++) { s->snap_tm[k] = (float)atof(p); p = strchr(p, ','); if (p) p++; }
        } else if ((!strcmp(line, "snap") && s->nsnap < RV_SNAP) || !strcmp(line, "snap_me")) {
            int me = line[4] == '_', k;
            float *dst;
            if (me) dst = s->snap_me;
            else { RvSnapRow *row = &s->snap[s->nsnap++]; cpy(row->key, sizeof row->key, field(&p)); dst = row->v; }
            for (k = 0; k < RV_NSTAT && p && *p; k++) { dst[k] = (float)atof(p); p = strchr(p, ','); if (p) p++; }
        }
    }
    fclose(f);
}

void rv_save(const RvState *s)
{
    FILE *f;
    char tmp[540];
    int i, k;
    if (!s->valid || !s->path[0]) return;
    snprintf(tmp, sizeof tmp, "%s.tmp", s->path);
    f = fopen(tmp, "w");
    if (!f) return;
    fprintf(f, "version=1\nlast_sw=%d\ndone=", s->last_sw);
    for (i = 0; i < s->ndone; i++) fprintf(f, "%s%d", i ? "," : "", s->done[i]);
    fprintf(f, "\n");
    for (i = 0; i < s->n; i++) {
        const RvRival *r = &s->r[i];
        fprintf(f, "rival=%s|%s|%d|%d|%d|%s|%d|%d|%d|%d|%d|%d|%d|%d|%d|%d|%d|%d|%d|%d|%s|%s|%d\n", r->key, r->name, r->kind, r->pos, r->team,
                r->team_name, r->heat, r->peak, r->wins, r->losses, r->ties, r->meetings, r->mood, r->streak, r->bumps, r->active,
                r->first_sw, r->last_sw, r->last_dom, r->best_val, r->best, r->last, r->fa);
    }
    for (i = 0; i < s->nnews; i++) fprintf(f, "news=%d|%s\n", s->news[i].sw, s->news[i].text);
    fprintf(f, "goals=%d|%d|%d\n", s->goal_sw, s->goal_team, s->goal_place);
    for (i = 0; i < s->ngoal; i++) {
        const RvGoal *g = &s->goal[i];
        fprintf(f, "goal=%d|%s|%d|%d|%d|%s\n", g->type, g->rival, g->target, g->reward, g->result, g->text);
    }
    fprintf(f, "snap_at=%d|%d\n", s->snap_sw, s->snap_team);
    if (s->nsnap) {
        fprintf(f, "snap_tm=%g,%g,%g\n", s->snap_tm[0], s->snap_tm[1], s->snap_tm[2]);
        fprintf(f, "snap_me=");
        for (k = 0; k < RV_NSTAT; k++) fprintf(f, "%s%g", k ? "," : "", s->snap_me[k]);
        fprintf(f, "\n");
    }
    for (i = 0; i < s->nsnap; i++) {
        fprintf(f, "snap=%s|", s->snap[i].key);
        for (k = 0; k < RV_NSTAT; k++) fprintf(f, "%s%g", k ? "," : "", s->snap[i].v[k]);
        fprintf(f, "\n");
    }
    fclose(f);
    remove(s->path);
    rename(tmp, s->path);
}

/* ---- rivals --------------------------------------------------------------------------------- */

RvRival *rv_find(RvState *s, const char *key)
{
    int i;
    for (i = 0; i < s->n; i++) if (!strcmp(s->r[i].key, key)) return &s->r[i];
    return NULL;
}

RvRival *rv_get(RvState *s, const char *key, const char *name, int kind, int pos, int team, const char *team_name, int sw)
{
    RvRival *r = rv_find(s, key);
    if (!r) {
        int i, low = -1;
        if (s->n < RV_TRACK) r = &s->r[s->n++];
        else {
            for (i = 0; i < s->n; i++)            /* room: drop the coolest candidate (never an active rival) */
                if (!s->r[i].active && (low < 0 || s->r[i].heat < s->r[low].heat)) low = i;
            if (low < 0) return NULL;
            r = &s->r[low];
        }
        memset(r, 0, sizeof *r);
        cpy(r->key, sizeof r->key, key);
        r->first_sw = sw;
        r->team = -1;
    }
    if (name && name[0]) cpy(r->name, sizeof r->name, name);
    r->kind = kind;
    if (pos >= 0) r->pos = pos;
    if (team >= 0) r->team = team;
    if (team_name && team_name[0]) cpy(r->team_name, sizeof r->team_name, team_name);
    return r;
}

void rv_apply(RvState *s, RvRival *r, const RvEvent *e, int sw)
{
    (void)s;
    if (!r || !e) return;
    r->heat = clampi(r->heat + e->heat, 0, RV_MAXHEAT);
    if (r->heat > r->peak) r->peak = r->heat;
    if (e->moment[0]) {
        cpy(r->last, sizeof r->last, e->moment);
        if (e->dominated && e->heat > r->best_val) { r->best_val = e->heat; cpy(r->best, sizeof r->best, e->moment); }
    }
    r->last_dom = e->dominated ? 1 : e->torched ? -1 : 0;
    r->last_sw = sw;
}

int rv_meeting(RvState *s, RvRival *r, int his_result, const RvEvent *e, int sw)
{
    int bump = 0, was;
    if (!r) return 0;
    was = r->active;
    r->meetings++;
    if (his_result > 0) { r->wins++; r->streak = r->streak > 0 ? r->streak + 1 : 1; }
    else if (his_result < 0) { r->losses++; r->streak = r->streak < 0 ? r->streak - 1 : -1; }
    else { r->ties++; r->streak = 0; }
    if (his_result > 0) {
        r->mood = RV_MOOD_COCKY;
        if (e && e->dominated && r->bumps < 3 && r->heat >= RV_START) { bump = 1; r->bumps++; }   /* rivals only */
    } else if (his_result < 0) {
        if (r->heat >= 45 || (e && e->torched && r->heat >= 30)) {
            r->mood = RV_MOOD_BITTER;
            if (e && e->torched && r->bumps > -3 && was) { bump = -1; r->bumps--; }
        } else if (was) {                                   /* beaten by you: a rival cools (a newcomer just takes the loss) */
            r->mood = RV_MOOD_RESPECT;
            r->heat = clampi(r->heat - 10, 0, RV_MAXHEAT);
            if (e && e->torched && r->bumps > -3 && was) { bump = -1; r->bumps--; }
        }
        if (was && r->streak <= -2 && r->heat < 30) {       /* you have his number: he tips his cap */
            r->mood = RV_MOOD_RESPECT;
            r->heat = RV_END - 1;
            r->active = 0;
            rv_news(s, sw, "Rivalry settled: %s. Two straight wins over him.", r->name);
        }
    }
    r->last_sw = sw;
    return bump;
}

void rv_decay(RvState *s, int sw)
{
    int w = weeks_between(s->last_sw, sw), i;
    if (sw < s->last_sw && s->last_sw % 100 >= 50 && sw % 100 < 50) {
        /* the preseason ended: SOFTDRINK MyCareer numbers the regular season's weeks from 0 again
         * (preseason weeks are +50 here). One week of cooling; the weeks counted before are free. */
        w = 1;
        s->ndone = 0;
        s->nsnap = 0; s->snap_sw = 0; s->snap_team = -1;
        s->ngoal = 0; s->goal_sw = 0; s->goal_team = -1;
    } else if (sw < s->last_sw) {
        /* an earlier save of the career was loaded (a new season goes up: regular season -> the next
         * preseason, +50). The rivals keep what they remember, like the career's meters do; the games
         * from this week on can be counted again when they are replayed. No cooling. */
        int k, j;
        for (k = j = 0; k < s->ndone; k++) if (s->done[k] < sw) s->done[j++] = s->done[k];
        s->ndone = j;
        if (s->snap_sw >= sw) { s->nsnap = 0; s->snap_sw = 0; s->snap_team = -1; }
        if (s->goal_sw >= sw) { s->ngoal = 0; s->goal_sw = 0; s->goal_team = -1; }
        s->last_sw = sw;
        return;
    } else if (s->last_sw <= 0 && !s->n) { s->last_sw = sw; return; }      /* nothing tracked yet (a regular-season week 1 is season week 0) */
    if (w <= 0) return;
    for (i = 0; i < s->n; i++) {
        RvRival *r = &s->r[i];
        /* an active rival cools slowly enough to last until a rematch (a division rival is met again 6-10
         * weeks later; at 2 a week a 24-heat rival had cooled off before it); a candidate cools fast */
        int cool = (r->mood == RV_MOOD_TEAMMATE ? 6 : r->active ? 1 : 2) * w;
        r->heat = clampi(r->heat - cool, 0, RV_MAXHEAT);
    }
    for (i = 0; i < s->n; i++)                              /* candidates gone cold are forgotten */
        if (!s->r[i].active && s->r[i].heat <= 0 && s->r[i].meetings < 2) { s->r[i] = s->r[--s->n]; i--; }
    s->last_sw = sw;
}

void rv_rank(RvState *s)
{
    int i, j, order[RV_TRACK], m = 0;
    for (i = 0; i < s->n; i++) {
        RvRival *r = &s->r[i];
        int keep = r->active ? r->heat >= RV_END : r->heat >= RV_START;
        if (r->mood == RV_MOOD_TEAMMATE) keep = keep && r->active;
        if (keep) order[m++] = i;
        else if (r->active) { r->active = 0; rv_news(s, s->last_sw > r->last_sw ? s->last_sw : r->last_sw, "The %s rivalry has cooled off.", r->name);   /* dated now, not at the last meeting */ }
    }
    for (i = 0; i < m; i++)
        for (j = i + 1; j < m; j++)
            if (s->r[order[j]].heat > s->r[order[i]].heat) { int t = order[i]; order[i] = order[j]; order[j] = t; }
    for (i = 0; i < m; i++) {
        RvRival *r = &s->r[order[i]];
        if (i < RV_ACTIVE) {
            if (!r->active) {
                r->active = 1;
                if (!r->mood) r->mood = r->last_dom > 0 ? RV_MOOD_COCKY : RV_MOOD_BITTER;
                const char *m = r->last, *c = strstr(m, ": ");
                if (c && c - m <= 7 && (!strncmp(m, "Wk ", 3) || !strncmp(m, "Pre ", 4))) m = c + 2;
                if (!strncmp(m, "you ", 4))
                    rv_news(s, r->last_sw, "New rival: %s (%s). You %s.", r->name, r->team_name[0] ? r->team_name : "free agent", m + 4);
                else
                    rv_news(s, r->last_sw, "New rival: %s (%s), who %s.", r->name, r->team_name[0] ? r->team_name : "free agent", m[0] ? m : "crossed you");
            }
        } else r->active = 0;
    }
}

void rv_base(RvState *s, const char *key, const char *name, int kind, int team, const char *team_name, int heat, int sw)
{
    RvRival *r = rv_get(s, key, name, kind, -1, team, team_name, sw);
    if (r && r->heat < heat && !r->meetings) { r->heat = heat; if (r->peak < heat) r->peak = heat; }
}

int rv_done(const RvState *s, int sw)
{
    int i;
    for (i = 0; i < s->ndone; i++) if (s->done[i] == sw) return 1;
    return 0;
}

void rv_mark_done(RvState *s, int sw)
{
    if (rv_done(s, sw)) return;
    if (s->ndone >= 16) { memmove(s->done, s->done + 1, sizeof(int) * 15); s->ndone = 15; }
    s->done[s->ndone++] = sw;
}

void rv_news(RvState *s, int sw, const char *fmt, ...)
{
    char b[112];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    if (s->nnews >= RV_NEWS) { memmove(s->news, s->news + 1, sizeof(RvNews) * (RV_NEWS - 1)); s->nnews = RV_NEWS - 1; }
    s->news[s->nnews].sw = sw;
    cpy(s->news[s->nnews].text, sizeof s->news[0].text, b);
    s->nnews++;
}

int rv_active_on_team(const RvState *s, int team)
{
    int i, best = -1;
    if (team < 0) return -1;
    for (i = 0; i < s->n; i++)
        if (s->r[i].active && s->r[i].team == team && s->r[i].mood != RV_MOOD_TEAMMATE && (best < 0 || s->r[i].heat > s->r[best].heat)) best = i;
    return best;
}

/* ---- the press room ------------------------------------------------------------------------- */

static void ans(RvQuestion *q, const char *a, int heat, int coach, int team, int fans, int happy)
{
    if (q->na >= 3) return;
    cpy(q->a[q->na], sizeof q->a[0], a);
    q->heat[q->na] = heat;
    q->meter[q->na][0] = (int8_t)coach; q->meter[q->na][1] = (int8_t)team; q->meter[q->na][2] = (int8_t)fans; q->meter[q->na][3] = (int8_t)happy;
    q->na++;
}

int rv_question(const RvState *s, int idx, int sw, RvQuestion *q)
{
    const RvRival *r;
    memset(q, 0, sizeof *q);
    q->rival = -1;
    if (idx < 0 || idx >= s->n) return 0;
    r = &s->r[idx];
    q->rival = idx;
    {
        const char *m = r->last, *c = strstr(m, ": ");
        if (c && c - m <= 7 && (!strncmp(m, "Wk ", 3) || !strncmp(m, "Pre ", 4))) m = c + 2;          /* "Wk 3: sacked you twice" -> "sacked you twice" */
        if (r->last_sw == sw && r->last_dom > 0)
            snprintf(q->q, sizeof q->q, "%s %s today%s. Is this getting personal?", r->name, m, r->meetings > 1 ? ", again" : "");
        else if (r->last_sw == sw && r->last_dom < 0)
            snprintf(q->q, sizeof q->q, "You had your way with %s today (%s). Did that one feel personal?", r->name, m);
        else if (r->last_sw == sw)
            snprintf(q->q, sizeof q->q, "That was another round with %s. Where does that rivalry stand now?", r->name);
        else
            snprintf(q->q, sizeof q->q, "People keep bringing up %s of the %s. What is it between you two?", r->name, r->team_name[0] ? r->team_name : "league");
    }
    if (r->last_dom < 0 && r->last_sw == sw) {
        ans(q, "Just football. He'll be back, he's a pro.", -8, 2, 1, 0, 0);
        ans(q, "He talked all week. I answered on the field.", 8, -1, 2, 3, 2);
        ans(q, "Tell him I said hi.", 12, -3, -1, 4, 3);
    } else {
        ans(q, "I respect him. He's one of the best at what he does.", -8, 2, 1, -1, 0);
        ans(q, "He got his. Next time it's my turn.", 6, 0, 2, 3, 2);
        ans(q, "Who? I don't lose sleep over him.", 12, -2, -1, 4, 2);
    }
    return 1;
}

void rv_answer(RvState *s, const RvQuestion *q, int pick)
{
    RvRival *r;
    if (q->rival < 0 || q->rival >= s->n || pick < 0 || pick >= q->na) return;
    r = &s->r[q->rival];
    r->heat = clampi(r->heat + q->heat[pick], 0, RV_MAXHEAT);
    if (r->heat > r->peak) r->peak = r->heat;
    if (q->heat[pick] < 0 && r->mood == RV_MOOD_BITTER) r->mood = RV_MOOD_RESPECT;
    if (q->heat[pick] >= 10) rv_news(s, r->last_sw, "Press room: asked about %s, you poured fuel on it.", r->name);
}
