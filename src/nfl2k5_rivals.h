/* Rivals: grudges built from football stats (shared core, no game memory access here).
 *
 * A rival is an opposing player (or, for a franchise-level mode later, a coach or a team) who
 * gathered "heat" against you from real per-game stats: sacks and picks against you, a day that
 * dominated you, or a day you torched him. Heat cools every week; meetings decide a head-to-head
 * record, a mood (cocky, bitter, respectful) and small consequences that the caller applies to
 * the roster. Up to RV_ACTIVE rivals are active at once; more candidates are tracked so heat can
 * build over repeated meetings.
 *
 * The caller (a mode's glue: nfl2k5_mycareer_rivals.inc.c for SOFTDRINK MyCareer) reads the
 * game, finds the events and feeds them here; this file keeps the state, the rules and the save
 * file (plain text, one file per career, written whole on every change).
 *
 * Time is a "season week": year * 100 + league week, so a new season keeps counting up. */
#ifndef NFL2K5_RIVALS_H
#define NFL2K5_RIVALS_H

#include <stddef.h>
#include <stdint.h>

#define RV_TRACK   12        /* rivals and candidates tracked */
#define RV_ACTIVE  5         /* shown as rivals */
#define RV_START   20        /* heat that makes a candidate a rival (two big plays in one game) */
#define RV_END     8         /* an active rivalry below this ends */
#define RV_MAXHEAT 100
#define RV_NEWS    12
#define RV_GOALS   2
#define RV_SNAP    72        /* players in a pre-game snapshot */

/* per-game stat slots the glue reads for every player (the same for every kind of player) */
enum { RV_TKL, RV_SCK, RV_DINT, RV_FF, RV_TFL, RV_PYD, RV_PTD, RV_PINT, RV_RYD, RV_RTD, RV_REC, RV_CYD, RV_CTD, RV_ATT, RV_CAR, RV_FUM, RV_NSTAT };

enum { RV_MOOD_NONE, RV_MOOD_COCKY, RV_MOOD_BITTER, RV_MOOD_RESPECT, RV_MOOD_TEAMMATE };
enum { RV_KIND_PLAYER, RV_KIND_COACH, RV_KIND_TEAM };

typedef struct {
    char key[72];            /* stable identity: "First Last y-m-d" (players), or a coach/team key */
    char name[40];
    int kind, pos;           /* pos: the record's position byte (players) */
    int team;                /* league team index now (-1 unknown) */
    char team_name[40];
    int heat, peak;
    int wins, losses, ties;  /* HIS record in meetings with you */
    int meetings;
    int mood;
    int streak;              /* + games in a row he won, - games in a row you won */
    int bumps;               /* rating points he gained (+) or lost (-) from the rivalry */
    int active;
    int first_sw, last_sw;   /* when it started, the last meeting */
    int last_dom;            /* the last meeting: 1 he dominated you, -1 you torched him, 0 neither */
    int best_val;            /* how big his best moment against you was (heat it gave) */
    char best[100];          /* his best moment against you */
    char last[100];          /* what happened in the last meeting */
    int fa;                  /* 1: in the league's free agency (cut or released), followed there until he signs */
} RvRival;

typedef struct {
    int sw;
    char text[112];
} RvNews;

enum { RV_G_NO_SACKS, RV_G_NO_PICKS, RV_G_REC_YDS, RV_G_RUSH_YDS, RV_G_HOLD_UNDER, RV_G_SACK_HIM, RV_G_PICK_HIM, RV_G_NO_TFL, RV_G_WIN };

typedef struct {
    int type;
    char rival[72];          /* the rival's key */
    int target;              /* yards (or count) */
    int reward;              /* attribute points */
    int result;              /* 0 open, 1 met, -1 missed */
    char text[88];
} RvGoal;

typedef struct {
    char key[72];
    float v[RV_NSTAT];
} RvSnapRow;

typedef struct {
    char path[512];
    int valid;
    int n;
    RvRival r[RV_TRACK];
    int last_sw;             /* the last week the decay ran for */
    int done[16], ndone;     /* season weeks whose game was processed (ring) */
    RvNews news[RV_NEWS];
    int nnews;
    RvGoal goal[RV_GOALS];
    int ngoal, goal_sw, goal_team;
    int goal_place;          /* the caller's timeline place of the rivalry week (-1 unknown): its goals are paid once there */
    /* the pre-game snapshot of the next opponent's season stats (the sim/fallback path) */
    int snap_sw, snap_team, nsnap;
    RvSnapRow snap[RV_SNAP];
    float snap_me[RV_NSTAT];
    float snap_tm[3];        /* the MyPlayer's team: pass attempts, carries, interceptions thrown */
} RvState;

/* one game's events against one opposing player, as the glue found them */
typedef struct {
    int heat;                /* to add (may be negative: a quiet day cools it) */
    int dominated;           /* he beat you up */
    int torched;             /* you torched him */
    char moment[100];        /* the line for his card (what he did / what you did) */
    char head[100];          /* the same as a headline, third person (empty: no headline) */
} RvEvent;

/* a press-room question about a rival: the glue maps it to its own question format */
typedef struct {
    int rival;               /* index in RvState.r, -1 none */
    char q[160];
    int na;
    char a[3][64];
    int heat[3];             /* the answer's change in heat */
    int8_t meter[3][4];      /* MyCareer meters: coach, team, fans, happy */
} RvQuestion;

void rv_open(RvState *s, const char *path);
void rv_save(const RvState *s);
RvRival *rv_find(RvState *s, const char *key);
RvRival *rv_get(RvState *s, const char *key, const char *name, int kind, int pos, int team, const char *team_name, int sw);
void rv_apply(RvState *s, RvRival *r, const RvEvent *e, int sw);
/* a meeting's result: his team won (1), lost (-1), tie (0). Returns his rating change (+1, -1, 0). */
int rv_meeting(RvState *s, RvRival *r, int his_result, const RvEvent *e, int sw);
void rv_decay(RvState *s, int sw);
void rv_rank(RvState *s);
int rv_done(const RvState *s, int sw);
void rv_mark_done(RvState *s, int sw);
void rv_news(RvState *s, int sw, const char *fmt, ...);
void rv_base(RvState *s, const char *key, const char *name, int kind, int team, const char *team_name, int heat, int sw);
int rv_active_on_team(const RvState *s, int team);            /* the hottest active rival on that team, -1 none */
int rv_question(const RvState *s, int idx, int sw, RvQuestion *q);
void rv_answer(RvState *s, const RvQuestion *q, int pick);
const char *rv_mood_name(int mood);
const char *rv_heat_word(int heat);

/* SOFTDRINK MyCareer (nfl2k5_mycareer_rivals.inc.c): for the press room. The question about a rival
 * from the game just played (0: none this game), and the answer picked (moves his heat; the
 * caller applies q->meter to its own meters). */
int nfl2k5_rivals_question_for_game(RvQuestion *q);
void nfl2k5_rivals_answer(const RvQuestion *q, int pick);

#endif
