/* MyCareer week: the career's standing, the Practice Facility, post-game interview and press
 * conference (included by nfl2k5_mycareer_home.c; shares its guest helpers and state).
 *
 *  - Four meters in our own save (careers.ini): Coach Trust, Teammate Chemistry, Fan Support,
 *    Player Happiness, 0..100, 50 to start. Their effects: Coach Trust scales the points a drill
 *    pays (x0.8 .. x1.2); Teammate Chemistry 70+ pays a weekly captain's bonus point; Fan Support
 *    above 60 pays a weekly endorsement into the bank; Player Happiness and Coach Trust change
 *    what the agent and the coach say on the phone. Shown on the computer (Career Status).
 *  - The Practice Facility (Front Door > Leave for the Practice Facility): Open Practice is the
 *    pack's own Practice row. Position Training arms one of our drills and starts the same
 *    practice; every snap the MyPlayer's live stats (the title's accessor, scope 0) are read,
 *    five snaps are one attempt, scored from what changed. The week's payout per drill falls
 *    with repetitions (3 full, 3 at 60 %, 3 at 30 %, then nothing) and the week has a cap;
 *    everything resets when the league week moves on. A practice "day" is one session.
 *  - Points buy ratings (record +0x36..: the game's own 28 ratings) on the Upgrade screen.
 *  - Film Room: the next opponent from the league schedule (0xE57C40 grid), its last result
 *    (quarter scores 0xE587F0), its roster and season stats (scope 11). A quiz built from that.
 *    The game keeps no play-by-play or replay of games it simulated, so there is nothing to
 *    replay: the quiz says what it is built from.
 *  - After a MyCareer game (the final whistle, nfl2k5_mc_home_game_final from the Eras capture
 *    hook): a sideline interview with Suzy Kolber (the game's own ESPN sideline reporter; her
 *    recorded lines from the disc where one fits), then a press conference with a
 *    fictional reporter of a fictional outlet. Questions come from the game's real stats; the
 *    answers move the meters, shown with arrows. Text only (no generated voices); every line
 *    goes through call_line() for a later voice player. */

extern int nfl2k5_guest_player_stat_scope(uint32_t player, uint32_t selector, uint32_t scope, double *out);
extern int nfl2k5_guest_team_stat(uint32_t team, uint32_t selector, uint32_t scope, double *out);
/* The player's own model at the podium (the game's Edit Player renderer, on a screen of ours
 * whose create / destroy / model draw are that page's): on unless NFL2K5_MC_HOME_PODIUM_MODEL=0,
 * which keeps the stand-in figure. */
static int podium_model_on(void)
{
    static int v = -1;
    if (v < 0) { const char *e = getenv("NFL2K5_MC_HOME_PODIUM_MODEL"); v = !(e && e[0] == '0'); }
    return v;
}
static void press_screen_open(void);
static void rep_unload_service(void);
static void press_screen_close(void);
static void press_preload(void);
static int press_waiting(uint32_t fsm);
static float press_cover(void);
static void press_cover_rect(void);
static const char *const k_meter_name[METERS] = { "Coach Trust", "Teammate Chemistry", "Fan Support", "Player Happiness" };

enum { P_NONE, P_STATUS, P_DRILLS, P_RESULT, P_UPGRADE, P_FILM, P_INTERVIEW, P_PRESSER, P_FACILITY };

/* selectors (data/eras/stat_selectors_2k5.json, docs/eras/research/RESULT-CAPTURE.md) */
#define S_CMP 0x04
#define S_ATT 0x23
#define S_PYD 0x4C
#define S_PTD 0x40
#define S_INT 0x16
#define S_PLNG 0x1F
#define S_CAR 0x03
#define S_RYD 0x50
#define S_RTD 0x3F
#define S_RLNG 0x1A
#define S_FUM 0x0F
#define S_YAH 0x60     /* yards after first hit */
#define S_REC 0x2E
#define S_CYD 0x4F
#define S_CTD 0x3E
#define S_CLNG 0x1B
#define S_YAC 0x44
#define S_TKL 0x32
#define S_SCK 0xB8
#define S_DINT 0x17
#define S_FF 0x11
#define S_TFL 0x34
#define S_TIP 0x22
#define S_FGM 0xC8
#define S_FGA 0xC7
#define S_FLNG 0x1C
#define S_XPM 0x58
#define S_PUNT 0x2B
#define S_PNYD 0x4E
#define S_IN20 0x2D

enum { W_QB, W_RB, W_WR, W_TE, W_DL, W_LB, W_DB, W_OL, W_K, W_P, W_GROUPS };
static const char *const k_group_name[W_GROUPS] = { "Quarterback", "Running Back", "Receiver", "Tight End", "Defensive Line",
                                                    "Linebacker", "Defensive Back", "Offensive Line", "Kicker", "Punter" };
static int w_group(unsigned p)
{
    switch (p) {
    case 0: return W_QB;
    case 1: return W_K;
    case 2: return W_P;
    case 3: return W_WR;
    case 7: case 8: return W_RB;
    case 9: return W_TE;
    case 4: case 5: case 6: return W_DB;
    case 10: case 11: return W_LB;
    case 12: case 13: case 14: return W_OL;
    default: return W_DL;
    }
}

/* The stats one group's drills, interview and grade read (index = slot in the Stats vector). */
#define NSEL 10
static const uint8_t k_wsel[W_GROUPS][NSEL] = {
    /* QB */ { S_CMP, S_ATT, S_PYD, S_PTD, S_INT, S_PLNG, S_CAR, S_RYD, S_RTD, 0 },
    /* RB */ { S_CAR, S_RYD, S_RTD, S_RLNG, S_FUM, S_YAH, S_REC, S_CYD, S_CTD, 0 },
    /* WR */ { S_REC, S_CYD, S_CTD, S_CLNG, S_FUM, S_YAC, 0 },
    /* TE */ { S_REC, S_CYD, S_CTD, S_CLNG, S_FUM, S_YAC, 0 },
    /* DL */ { S_TKL, S_SCK, S_DINT, S_FF, S_TFL, S_TIP, 0 },
    /* LB */ { S_TKL, S_SCK, S_DINT, S_FF, S_TFL, S_TIP, 0 },
    /* DB */ { S_TKL, S_SCK, S_DINT, S_FF, S_TFL, S_TIP, 0 },
    /* OL */ { S_CAR, S_ATT, S_RYD, S_PYD, 0 },           /* the team's (offence); slot 4 = sacks allowed */
    /* K  */ { S_FGM, S_FGA, S_FLNG, S_XPM, 0 },
    /* P  */ { S_PUNT, S_PNYD, S_IN20, 0 },
};

/* ---- drills ----------------------------------------------------------------------------
 * Our own drills (names and rules are ours). An attempt is five snaps of practice; its score is
 * a weighted sum of what the MyPlayer's stats gained over those snaps. */
typedef struct { const char *name, *what; int group; int8_t slot[3]; float wt[3]; float gold, silver, bronze; } Drill;
static const Drill k_drills[] = {
    { "Pocket Rhythm",   "Complete passes. Picks cost you.",            W_QB, { 0, 4, -1 }, { 10, -15 }, 40, 30, 20 },
    { "Vertical Ladder", "Air yards: push the ball downfield.",          W_QB, { 2, 4, -1 }, { 1, -20 }, 80, 55, 30 },
    { "Red Zone Reads",  "Touchdown throws, no turnovers.",              W_QB, { 3, 0, 4 }, { 25, 4, -25 }, 50, 30, 15 },
    { "Downhill Reps",   "Rushing yards. Protect the ball.",             W_RB, { 1, 4, -1 }, { 1, -20 }, 35, 22, 12 },
    { "Second Effort",   "Yards after the first hit.",                   W_RB, { 5, 1, -1 }, { 1.5f, 0.3f }, 25, 15, 8 },
    { "Backfield Hands", "Catches out of the backfield.",                W_RB, { 6, 7, -1 }, { 8, 0.5f }, 30, 20, 10 },
    { "Route Tree",      "Catch the ball. Every rep counts.",            W_WR, { 0, 4, -1 }, { 10, -20 }, 40, 30, 20 },
    { "Over The Top",    "Receiving yards.",                             W_WR, { 1, 4, -1 }, { 1, -20 }, 80, 50, 25 },
    { "Yards After",     "Make the first man miss after the catch.",    W_WR, { 5, 0, -1 }, { 1.5f, 3 }, 30, 18, 9 },
    { "Seam Work",       "Catches between the hashes.",                  W_TE, { 0, 1, -1 }, { 8, 0.5f }, 40, 26, 14 },
    { "Paydirt",         "Score: touchdown catches.",                    W_TE, { 2, 0, -1 }, { 25, 5 }, 40, 25, 10 },
    { "Pursuit Angles",  "Make tackles.",                                W_DL, { 0, 4, -1 }, { 10, 10 }, 30, 20, 10 },
    { "Get Home",        "Sacks, and tackles for a loss.",               W_DL, { 1, 4, 0 }, { 30, 12, 3 }, 40, 25, 12 },
    { "Pursuit Angles",  "Make tackles.",                                W_LB, { 0, 4, -1 }, { 10, 10 }, 30, 20, 10 },
    { "Blitz Timing",    "Sacks and stops behind the line.",             W_LB, { 1, 4, 0 }, { 30, 12, 3 }, 35, 22, 10 },
    { "Ball Hawk",       "Picks and tipped passes.",                     W_DB, { 2, 5, 0 }, { 30, 12, 2 }, 30, 18, 8 },
    { "Open Field",      "Tackles in space.",                            W_DB, { 0, 3, -1 }, { 10, 15 }, 30, 20, 10 },
    { "Lane Builder",    "Team rushing yards behind you.",               W_OL, { 2, 0, -1 }, { 1, 0 }, 30, 18, 8 },
    { "Clean Pocket",    "Pass plays with no sack.",                     W_OL, { 1, 4, -1 }, { 8, -25 }, 30, 20, 10 },
    { "Pressure Kicks",  "Field goals made.",                            W_K,  { 0, 1, 3 }, { 30, -10, 5 }, 70, 45, 20 },
    { "Coffin Corner",   "Punts inside the 20.",                         W_P,  { 2, 1, -1 }, { 25, 0.15f }, 50, 30, 15 },
};
#define NDRILLS ((int)(sizeof k_drills / sizeof k_drills[0]))
#define DRILL_SNAPS 5
#define WEEK_CAP 30                                  /* points a week from drills */
static const int k_pay_pct[4] = { 100, 60, 30, 0 };  /* by repetition: 1-3, 4-6, 7-9, 10+ */
#define DAYS 5
static const char *const k_day[DAYS + 1] = { "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Game day" };

/* ---- upgrades: the record's 28 ratings (+0x36), the ones each group buys -------------------- */
static const char *const k_rating[28] = { "Speed", "Agility", "Arm Strength", "Stamina", "Kick Power", "Durability", "Strength",
    "Jumping", "Coverage", "Route Running", "Tackle", "Break Tackle", "Accuracy", "Read Coverage", "Catch", "Run Block",
    "Pass Block", "Ball Security", "Pass Rush", "Run Coverage", "Kick Accuracy", "Kicking Style", "Leadership", "Power Run",
    "Composure", "Scramble", "Consistency", "Aggressiveness" };
static const int8_t k_upg[W_GROUPS][8] = {
    /* QB */ { 2, 12, 13, 24, 25, 0, 22, -1 },
    /* RB */ { 0, 1, 11, 17, 6, 14, 3, -1 },
    /* WR */ { 0, 1, 14, 9, 7, 11, 17, -1 },
    /* TE */ { 14, 9, 15, 16, 6, 0, 11, -1 },
    /* DL */ { 6, 18, 10, 0, 1, 19, 27, -1 },
    /* LB */ { 10, 19, 8, 0, 18, 6, 22, -1 },
    /* DB */ { 8, 0, 1, 7, 10, 14, 19, -1 },
    /* OL */ { 15, 16, 6, 1, 3, 26, -1, -1 },
    /* K  */ { 4, 20, 24, 26, -1, -1, -1, -1 },
    /* P  */ { 4, 20, 24, 26, -1, -1, -1, -1 },
};
static int upg_cost(int r) { return r < 60 ? 1 : r < 70 ? 2 : r < 80 ? 3 : r < 90 ? 4 : 5; }

/* ---- state ------------------------------------------------------------------------------- */
typedef struct {
    int valid, week, group, us, them, won, home;
    int place;                     /* the game's place on the career's timeline (its week record); -1 none */
    uint32_t rec;
    double v[NSEL];
    char opp[40], me[40];
    char stad[16], fans[8], tod, wx;   /* where it was played: the stadium's file code, the home team's, time of day, weather */
} PostGame;

typedef struct { char q[160]; char a[4][64]; int8_t d[4][4]; int bonus[4]; int na; } QA;

static struct {
    int panel, pick, top, phase, done;
    float t;
    uint32_t w[56];
    int wn;
    char msg[120];
    /* the drill session (practice) */
    int armed;                     /* drill index + 1 */
    int snaps, attempts, in_play, best_medal;
    uint32_t flow_prev, rec;
    double base[NSEL], snap0[NSEL];
    float score;                   /* this attempt so far */
    int earned;                    /* points this session */
    char log[6][80];               /* the session's attempts */
    int nlog;
    int pending_result;            /* back from practice: show the session */
    int configured;                /* the practice's Scrimmage Settings were set up for the drill */
    char flash[96];                /* the last attempt's result, on the drill banner a few seconds */
    int test_open;                 /* tests: open the sample press conference on the hub's next frame */
    int press_wait;                /* the press conference is waiting for the player's uniform packages (a fade to black) */
    float press_wait_t, press_fade_t;   /* seconds since the fade out began / since the press screen went up */
    DWORD flash_until;
    /* post-game */
    PostGame pg;
    QA qa[4];
    int nqa, qi, chosen, reporter;
    int delta[4];                  /* the last answer's change, shown with arrows */
    int sum[4];                    /* the whole session's change */
    /* film room */
    QA film[5];
    int nfilm, film_right;
    char film_src[120];
} s_w;

static int week_panel(void) { return s_w.panel; }

/* The season and week as one number (the year field [0xE576B8] x 100 + the week [0xE576B4]): a new
 * season starts its weeks again at 0, so "done this week" marks (the Film Room, the post-game)
 * carry the season too. */
static int season_week(void) { return (int)(MEM32(0x00E576B8u) & 0xFFFFu) * 100 + (int)MEM32(0x00E576B4u); }

static void meter_add(int m, int d)
{
    s_c.meter[m] += d;
    if (s_c.meter[m] < 0) s_c.meter[m] = 0;
    if (s_c.meter[m] > 100) s_c.meter[m] = 100;
}

/* text: the next of our own UTF-16 buffers (they must last the frame) */
static void tx(const char *s, float x, float y, uint32_t argb)
{
    uint32_t w;
    if (s_w.wn >= (int)(sizeof s_w.w / sizeof s_w.w[0]) || !s_w.w[0]) return;
    w = s_w.w[s_w.wn++];
    h_put(w, s);
    text(w, 0, x, y, argb);
}

/* text whose right edge is at x (the game's width measure sub_00049410, font 0) */
static void tx_r(const char *s, float x, float y, uint32_t argb)
{
    uint32_t w, f = MEM32(0x00A90ECCu);
    float tw;
    if (s_w.wn >= (int)(sizeof s_w.w / sizeof s_w.w[0]) || !s_w.w[0] || !f) return;
    w = s_w.w[s_w.wn++];
    h_put(w, s);
    tw = (float)(int32_t)gcall(sub_00049410, f, w);
    if (tw < 0.0f || tw > 640.0f) tw = 0.0f;
    text(w, 0, x - tw * 0.5f, y, argb);
}

/* text whose left edge is at x (a feed reads left to right; the same width measure) */
static void tx_l(const char *s, float x, float y, uint32_t argb)
{
    uint32_t w, f = MEM32(0x00A90ECCu);
    float tw;
    if (s_w.wn >= (int)(sizeof s_w.w / sizeof s_w.w[0]) || !s_w.w[0] || !f) return;
    w = s_w.w[s_w.wn++];
    h_put(w, s);
    tw = (float)(int32_t)gcall(sub_00049410, f, w);
    if (tw < 0.0f || tw > 640.0f) tw = 0.0f;
    text(w, 0, x + tw * 0.5f, y, argb);
}

/* text centred on x, moved in so it stays between lo and hi (the panel's text area) */
static void tx_fit(const char *s, float x, float y, float lo, float hi, uint32_t argb)
{
    uint32_t w, f = MEM32(0x00A90ECCu);
    float tw;
    if (s_w.wn >= (int)(sizeof s_w.w / sizeof s_w.w[0]) || !s_w.w[0] || !f) return;
    w = s_w.w[s_w.wn++];
    h_put(w, s);
    tw = (float)(int32_t)gcall(sub_00049410, f, w);
    if (tw > 0.0f && tw < 640.0f) {
        if (x - tw * 0.5f < lo) x = lo + tw * 0.5f;
        if (x + tw * 0.5f > hi) x = hi - tw * 0.5f;
        if (tw > hi - lo) x = (lo + hi) * 0.5f;
    }
    text(w, 0, x, y, argb);
}

static int wrap_lines(const char *s, int cols, char out[][STR_CHARS], int max)
{
    int line = 0;
    while (*s && line < max) {
        int n = (int)strlen(s), cut = n;
        if (n > cols) { for (cut = cols; cut > 0 && s[cut] != ' '; cut--) ; if (cut == 0) cut = cols; }
        snprintf(out[line], STR_CHARS, "%.*s", cut, s);
        s += cut;
        while (*s == ' ') s++;
        line++;
    }
    return line;
}

static void tx_wrap(const char *s, int cols, float x, float y, float step, int max, uint32_t argb)
{
    char l[8][STR_CHARS];
    int n = wrap_lines(s, cols, l, max > 8 ? 8 : max), i;
    for (i = 0; i < n; i++) tx(l[i], x, y + step * (float)i, argb);
}

/* an up or down arrow from stacked bars (the UI has rects only), centred on (x, y) */
static void arrow(float x, float y, int up, uint32_t argb)
{
    int i;
    for (i = 0; i < 5; i++) {
        float w = 2.0f + 2.4f * (float)i, yy = up ? y - 6.0f + 2.4f * (float)i : y + 6.0f - 2.4f * (float)i;
        rect(x - w * 0.5f, yy, w, 2.6f, argb);
    }
    rect(x - 1.6f, up ? y + 5.0f : y - 9.0f, 3.2f, 4.0f, argb);
}

/* ---- the MyPlayer and his team ------------------------------------------------------------ */
static uint32_t me_rec(void)
{
    uint32_t r = MEM32(SD_PLAYER);
    return r >= 0x10000u && r < 0x04000000u ? r : 0;
}

static void team_label(uint32_t slot, char *b, size_t n)
{
    char city[32] = "", nick[32] = "";
    if (!slot) { snprintf(b, n, "your opponent"); return; }
    wtoa(res_ptr(slot + 0x138u), city, sizeof city);
    wtoa(res_ptr(slot + 0x104u), nick, sizeof nick);
    snprintf(b, n, "%s%s%s", city, city[0] && nick[0] ? " " : "", nick);
    if (!b[0]) snprintf(b, n, "your opponent");
}

static void team_nick(uint32_t slot, char *b, size_t n)
{
    b[0] = 0;
    if (slot) wtoa(res_ptr(slot + 0x104u), b, n);
    if (!b[0]) snprintf(b, n, "them");
}

/* live stats of a player: the title's accessor (scope 0 this match, 11 the season) */
static int same_player(uint32_t a, uint32_t b);
static int read_group(uint32_t rec, int group, uint32_t scope, double v[NSEL])
{
    int i, ok = 1;
    memset(v, 0, sizeof(double) * NSEL);
    if (group == W_OL) {
        /* the team's: our side's match team record (find_side as the HUD) */
        int side;
        for (side = 0; side < 2; side++) {
            uint32_t t = MEM32((side ? 0x00E5FC20u : 0x00E5FC60u) + 0x1Cu), k, cnt;
            if (t < 0x10000u || t >= 0x04000000u) continue;
            cnt = MEM8(t + 0x11Cu);
            for (k = 0; k < cnt && k < 71; k++) if (MEM32(t + 4u * k) == rec || same_player(MEM32(t + 4u * k), rec)) break;
            if (k >= cnt || k >= 71) continue;
            for (i = 0; i < 4; i++) if (!nfl2k5_guest_team_stat(t, k_wsel[W_OL][i], scope, &v[i])) ok = 0;
            {
                uint32_t o = MEM32((side ? 0x00E5FC60u : 0x00E5FC20u) + 0x1Cu);
                if (o >= 0x10000u && o < 0x04000000u) nfl2k5_guest_team_stat(o, S_SCK, scope, &v[4]);
            }
            return ok;
        }
        return 0;
    }
    for (i = 0; i < NSEL && k_wsel[group][i]; i++)
        if (!nfl2k5_guest_player_stat_scope(rec, k_wsel[group][i], scope, &v[i])) ok = 0;
    return ok;
}

/* The MyPlayer in the match on now. A match holds copies of the players' records (its team-data
 * records 0xB30864 home / 0xB30A58 away, 0x54-byte players), so the roster record is found by
 * what the copy keeps: names, position, birth date and jersey. Returns the copy (0: not in it)
 * and the side: 1 home (0xE5FC20), 0 away. */
static int same_player(uint32_t a, uint32_t b)
{
    char fa[32], fb[32], la[32], lb[32];
    if (a == b) return 1;
    if (a < 0x10000u || a >= 0x04000000u || MEM8(a + 0x35u) != MEM8(b + 0x35u)) return 0;
    rec_name(a, 0x10, fa, sizeof fa); rec_name(b, 0x10, fb, sizeof fb);
    rec_name(a, 0x14, la, sizeof la); rec_name(b, 0x14, lb, sizeof lb);
    return fa[0] && !strcmp(fa, fb) && !strcmp(la, lb) && MEM8(a + 0x1Au) == MEM8(b + 0x1Au);
}

static uint32_t match_copy(uint32_t rec, int *side_out)
{
    int side;
    if (!rec) return 0;
    for (side = 0; side < 2; side++) {
        uint32_t t = MEM32((side ? 0x00E5FC20u : 0x00E5FC60u) + 0x1Cu), k, cnt;
        if (t < 0x10000u || t >= 0x04000000u) continue;
        cnt = MEM8(t + 0x11Cu);
        for (k = 0; k < cnt && k < 71; k++) {
            uint32_t p = MEM32(t + 4u * k);
            if (p >= 0x10000u && p < 0x04000000u && same_player(p, rec)) { if (side_out) *side_out = side; return p; }
        }
    }
    return 0;
}

static int match_side(uint32_t rec)
{
    int side = -1;
    return match_copy(rec, &side) ? side : -1;
}

/* ---- the league schedule (Franchise grid, docs/eras/research/FRANCHISE-SCREEN-COPY.md) ------ */
#define GRID      0x00E57C40u
#define GRID_PTS  0x00E587F0u
#define TEAMPTRS  0x00E5786Cu
static uint32_t grid_team(int idx) { uint32_t p = idx >= 0 && idx < 34 ? MEM32(TEAMPTRS + 4u * (uint32_t)idx) : 0; return p >= 0x10000u && p < 0x04000000u ? p : 0; }

static int grid_index_of(uint32_t slot)
{
    int i;
    for (i = 0; i < 34; i++) if (slot && grid_team(i) == slot) return i;
    return -1;
}

/* a team's game in a week: slot in the row and whether it was home; -1 none */
static int grid_find(int week, int team, int *home, int *opp)
{
    int s;
    for (s = 0; s < 17; s++) {
        uint32_t c = GRID + ((uint32_t)week * 17u + (uint32_t)s) * 8u;
        int type = MEM8(c), h = MEM8(c + 1u), a = MEM8(c + 2u);
        if (type == 7) break;
        if (h == team || a == team) { if (home) *home = h == team; if (opp) *opp = h == team ? a : h; return s; }
    }
    return -1;
}

/* The schedule shows the preseason: the MyPlayer's team has at most five games in the grid (as the
 * Rivals' rv_phase tells it). 1 preseason, 0 regular season, -1 no schedule to tell. */
static int week_preseason(uint32_t rec)
{
    int idx = -1, mi = grid_index_of(my_team(rec, &idx)), w, n = 0, h, o;
    if (mi < 0) return -1;
    for (w = 0; w < 21; w++) if (grid_find(w, mi, &h, &o) >= 0) n++;
    return n == 0 ? -1 : n <= 5;
}

static int grid_score(int week, int slot, int home_side)
{
    uint32_t c = GRID_PTS + ((uint32_t)week * 17u + (uint32_t)slot) * 10u + (home_side ? 0u : 5u);
    int k, t = 0;
    for (k = 0; k < 5; k++) t += MEM8(c + (uint32_t)k);
    return t;
}

/* ---- the meters on the computer and on the phone ------------------------------------------- */
static void meter_bar(float x, float y, int m)
{
    char b[48];
    int v = s_c.meter[m];
    uint32_t col = v >= 70 ? 0xFF2FD27Eu : v >= 45 ? 0xFF39A8FFu : v >= 30 ? 0xFFFFC233u : 0xFFFF4848u;
    rect(x, y, 200.0f, 12.0f, 0xFF4A4A5Cu);
    rect(x, y, 2.0f * (float)v, 12.0f, col);
    (void)b;
}

static const char *meter_word(int v) { return v >= 80 ? "Excellent" : v >= 65 ? "Good" : v >= 45 ? "Steady" : v >= 30 ? "Shaky" : "Poor"; }

/* the agent's and the coach's mood lines (call_answer and the greetings use these) */
static const char *coach_mood(void)
{
    int v = s_c.meter[M_COACH];
    return v >= 75 ? "I trust you. You've earned it." : v >= 55 ? "You're heading the right way." : v >= 35
           ? "I need to see more from you." : "Right now you're not giving me reasons to play you.";
}
static const char *agent_mood(void)
{
    int h = s_c.meter[M_HAPPY], f = s_c.meter[M_FANS];
    if (f >= 75) return "Sponsors are calling. The fans love you.";
    if (h < 30) return "You sound fed up. Say the word and I'll start making calls.";
    if (h >= 70) return "You sound happy. That plays well in negotiations.";
    return "Keep stacking good weeks and the money follows.";
}

/* ---- the week --------------------------------------------------------------------------- */
static void week_rollover(int from, int to)
{
    long long endorse = 0;
    int i;
    if (s_c.meter[M_FANS] > 60) endorse = (long long)(s_c.meter[M_FANS] - 60) * 1500 * (to - from);
    if (endorse > 0) s_c.bank += endorse;
    if (s_c.meter[M_TEAM] >= 70) { s_c.sp += to - from; s_c.sp_total += to - from; }
    (void)i;          /* the drills start the new week from its own record (career_pay, the week records) */
    fprintf(stderr, "[MCHOME] week %d -> %d: endorsements +$%lld (fans %d), captain bonus %s (chemistry %d), points %d\n",
            from, to, endorse, s_c.meter[M_FANS], s_c.meter[M_TEAM] >= 70 ? "yes" : "no", s_c.meter[M_TEAM], s_c.sp);
}

static int drill_pct(int d) { int r = s_c.reps[d], k = r / 3; return k_pay_pct[k > 3 ? 3 : k]; }

static const char *drill_status(int d, char *b, size_t n)
{
    int r = s_c.reps[d], pct = drill_pct(d), left = 3 - r % 3;
    if (s_c.wk_earned >= WEEK_CAP) snprintf(b, n, "Week's points maxed");
    else if (pct == 100) snprintf(b, n, "Full pay (%d left)", left);
    else if (pct == 60) snprintf(b, n, "Reduced (%d left)", left);
    else if (pct == 30) snprintf(b, n, "Low (%d left)", left);
    else snprintf(b, n, "Maxed for this week");
    return b;
}

static int my_group(void)
{
    uint32_t r = me_rec();
    return r ? w_group(MEM8(r + 0x35u) > 16 ? 16 : MEM8(r + 0x35u)) : W_QB;
}

static int drills_for(int group, int out[], int max)
{
    int i, n = 0;
    for (i = 0; i < NDRILLS && n < max; i++) if (k_drills[i].group == group) out[n++] = i;
    if (!n && group == W_TE) return drills_for(W_WR, out, max);
    return n;
}

/* ---- the drill session: per snap, from the pad poll ---------------------------------------- */
static float drill_value(const Drill *d, const double now[NSEL], const double from[NSEL])
{
    float s = 0.0f;
    int k;
    for (k = 0; k < 3; k++) if (d->slot[k] >= 0) s += d->wt[k] * (float)(now[d->slot[k]] - from[d->slot[k]]);
    return s;
}

static void drill_attempt_done(void)
{
    const Drill *d = &k_drills[s_w.armed - 1];
    int di = s_w.armed - 1, medal = s_w.score >= d->gold ? 3 : s_w.score >= d->silver ? 2 : s_w.score >= d->bronze ? 1 : 0;
    int base = medal == 3 ? 6 : medal == 2 ? 4 : medal == 1 ? 2 : 0, pct = drill_pct(di), pts;
    float trust = 1.0f + (float)(s_c.meter[M_COACH] - 50) / 250.0f;
    static const char *const mname[4] = { "No medal", "Bronze", "Silver", "Gold" };
    pts = (int)floorf((float)base * (float)pct / 100.0f * trust + 0.5f);
    if (base && pct && pts < 1) pts = 1;
    if (s_c.wk_earned + pts > WEEK_CAP) pts = WEEK_CAP - s_c.wk_earned;
    if (pts < 0) pts = 0;
    if (medal) s_c.reps[di]++;
    s_c.sp += pts; s_c.sp_total += pts; s_c.wk_earned += pts;
    s_w.earned += pts;
    s_w.attempts++;
    if (medal > s_w.best_medal) s_w.best_medal = medal;
    if (s_w.nlog < 6) snprintf(s_w.log[s_w.nlog++], sizeof s_w.log[0], "Attempt %d: score %.0f  %s  +%d pt%s (%d%% pay)", s_w.attempts,
                               s_w.score, mname[medal], pts, pts == 1 ? "" : "s", pct);
    snprintf(s_w.flash, sizeof s_w.flash, "ATTEMPT %d: %s  +%d PT%s", s_w.attempts, mname[medal], pts, pts == 1 ? "" : "S");
    s_w.flash_until = GetTickCount() + 4000u;
    if (medal >= 2) meter_add(M_COACH, 1);
    career_save();
    if (medal == 3) so_practice_gold(d->name);
    fprintf(stderr, "[MCHOME] drill %s attempt %d: score %.1f -> %s, pay %d%%, trust x%.2f, +%d points (week %d/%d, bank %d)\n",
            d->name, s_w.attempts, s_w.score, mname[medal], pct, trust, pts, s_c.wk_earned, WEEK_CAP, s_c.sp);
    s_w.score = 0.0f;
}

#define FLOWS 0x00E602B8u
/* Practice books no player stats (the accessor reads nothing there), so a snap that booked nothing
 * is scored from the game's own play result: the last-play line it formats (0x00BA303C, the
 * "17 yard Pass Completion" the pack shows; docs/PRESENTATION-POSTPLAY-SACK-20261018.md) and the
 * ball carrier when the whistle blew ([[0xE602EC]+0x1A4], an actor; +0x3C its record). The line
 * gives the yards and the kind of play; the carrier says whether it was the MyPlayer's. */
#define PLAY_TEXT 0x00BA303Cu
enum { PK_NONE, PK_RUN, PK_COMP, PK_INC, PK_INT, PK_SACK, PK_FG_GOOD, PK_FG_MISS, PK_PUNT };
static int play_parse(char *txt, size_t n, int *yards, int *td)
{
    char low[128];
    size_t i;
    int kind = PK_NONE;
    wtoa(PLAY_TEXT, txt, n);
    for (i = 0; txt[i] && i + 1 < sizeof low; i++) low[i] = (char)tolower((unsigned char)txt[i]);
    low[i] = 0;
    *yards = 0; *td = strstr(low, "touchdown") != NULL;
    {   /* the yards: the first number in front of "yard" */
        const char *y = strstr(low, "yard");
        if (y) {
            const char *p = y;
            while (p > low && (p[-1] == ' ' || p[-1] == '-')) p--;
            while (p > low && isdigit((unsigned char)p[-1])) p--;
            if (p > low && p[-1] == '-' && p - 1 > low && p[-2] == ' ') p--;    /* "-3 yard" */
            *yards = atoi(p);
        }
    }
    if (strstr(low, "intercept")) kind = PK_INT;
    else if (strstr(low, "incomplet")) kind = PK_INC;
    else if (strstr(low, "sack")) kind = PK_SACK;
    else if (strstr(low, "complet") || strstr(low, "pass")) kind = PK_COMP;
    else if (strstr(low, "field goal")) kind = strstr(low, "no good") || strstr(low, "miss") ? PK_FG_MISS : PK_FG_GOOD;
    else if (strstr(low, "punt")) kind = PK_PUNT;
    else if (strstr(low, "run") || strstr(low, "rush") || strstr(low, "scramble") || strstr(low, "yard")) kind = PK_RUN;
    return kind;
}

/* The play as the drill's stat slots (k_wsel's order for the group). Defence in practice: the
 * MyPlayer's unit's stops (a run or catch held to 3 yards or less, sacks, picks, breakups). */
static void play_to_slots(int group, int kind, int yards, int td, int mine, double v[NSEL])
{
    memset(v, 0, sizeof(double) * NSEL);
    switch (group) {
    case W_QB:
        if (kind == PK_COMP || kind == PK_INC || kind == PK_INT) v[1] = 1;
        if (kind == PK_COMP) { v[0] = 1; v[2] = yards; v[3] = td; v[5] = yards; }
        if (kind == PK_INT) v[4] = 1;
        if (kind == PK_RUN && mine) { v[6] = 1; v[7] = yards; v[8] = td; }
        break;
    case W_RB:
        if (kind == PK_RUN && mine) { v[0] = 1; v[1] = yards; v[2] = td; v[3] = yards; v[5] = yards > 3 ? yards - 3 : 0; }
        if (kind == PK_COMP && mine) { v[6] = 1; v[7] = yards; v[8] = td; }
        break;
    case W_WR: case W_TE:
        if (kind == PK_COMP && mine) { v[0] = 1; v[1] = yards; v[2] = td; v[3] = yards; v[5] = yards > 5 ? yards - 5 : 0; }
        break;
    case W_DL: case W_LB: case W_DB:
        if ((kind == PK_RUN || kind == PK_COMP) && yards <= 3) v[0] = 1;
        if (kind == PK_SACK) { v[1] = 1; v[0] = 1; }
        if (kind == PK_INT) v[2] = 1;
        if (kind == PK_RUN && yards < 0) v[4] = 1;
        if (kind == PK_INC) v[5] = 1;
        break;
    case W_OL:
        if (kind == PK_RUN) { v[0] = 1; v[2] = yards; }
        if (kind == PK_COMP || kind == PK_INC || kind == PK_INT) v[1] = 1;
        if (kind == PK_COMP) v[3] = yards;
        if (kind == PK_SACK) v[4] = 1;
        break;
    case W_K:
        if (kind == PK_FG_GOOD || kind == PK_FG_MISS) v[1] = 1;
        if (kind == PK_FG_GOOD) { v[0] = 1; v[2] = yards; }
        break;
    case W_P:
        if (kind == PK_PUNT) { v[0] = 1; v[1] = yards; }
        break;
    }
}

/* The play result object ([0xE602D4], 0x00B28260 after match setup), read in practice (measured
 * 2026-11-11, t103/t106): +0x28 the ball's spot along the field (field units, 91.44 a yard: 1828.8
 * at the snap, 1428.4 after a 4.4-yard gain toward the line to gain), +0x58 the yards to go (it
 * only moves on a first down), +0xAC the catch target's record while the ball is in the air and
 * caught (cleared at the whistle). In the play state [0xE602EC], +0x1A4 is the actor that took
 * the snap (the QB) for the whole play, and +0x1AC the actor holding the ball now: the center,
 * then the QB, then the runner after a handoff (measured 2026-12-12, practice RB Dive: +0x1AC went
 * McCarthy -> Skattebo while +0x1A4 stayed McCarthy; +0x80 the tackled runner). Both are cleared at
 * the whistle. The carrier is the ball holder, else the snap taker. */
#define PLAY_RESULT 0x00E602D4u
static uint32_t s_whistle_carrier;              /* the last record the ball was with during the play */
static uint32_t s_play_target;                  /* the last catch target during the play */
static float s_togo0, s_togo1;                  /* the ball's spot (field units) at the snap and at the whistle */
static float s_dir;                             /* +1 / -1: the way the offence goes (toward the line to gain) */
static int s_togo_set;
static uint32_t carrier_record(void)
{
    uint32_t ds = MEM32(0x00E602ECu), actor, rec;
    if (ds < 0x10000u || ds >= 0x04000000u) return 0;
    actor = MEM32(ds + 0x1ACu);                    /* the ball holder (the runner after a handoff) */
    if (actor < 0x10000u || actor >= 0x04000000u) actor = MEM32(ds + 0x1A4u);   /* the snap taker */
    if (actor < 0x10000u || actor >= 0x04000000u) return 0;
    rec = MEM32(actor + 0x3Cu);
    return rec >= 0x10000u && rec < 0x04000000u ? rec : 0;
}

/* ---- receiver drills: the CPU quarterback looks for the MyPlayer ---------------------------
 * In practice the user runs only his receiver; the CPU quarterback read the play as usual and
 * threw to the others (a TE's Z Hitch Seam: 18 calls, never to him). The title's pass release
 * sub_000B7450 (ecx the passer, edx the receiver's actor; it stores the receiver at [play
 * state]+0x1B4, the catch then lands in [result]+0xAC) gets nfl2k5_mc_pass_target first (gen
 * patch MC_PASS_TARGET): while a receiver drill is armed and the MyPlayer is out on his route
 * (not blocking next to the passer), the throw goes to him. Actors: the list at [0xE60268] (next
 * +0x30), +0x3C the player's match record, +0x18 the transform (position +0x30 x, +0x38 z, cm). */
static uint32_t s_drill_copy;                   /* the MyPlayer's match copy (drill_service) */
static uint32_t s_play_intended;                /* the record the last throw of the play went to */
static int s_rx_targets, s_rx_catches, s_rx_drops, s_rx_forced;
static int drill_wants_targets(void)
{
    const Drill *d;
    if (!s_w.armed) return 0;
    d = &k_drills[s_w.armed - 1];
    return d->group == W_WR || d->group == W_TE || (d->group == W_RB && d->slot[0] == 6);
}
static uint32_t actor_of(uint32_t rec)
{
    uint32_t p = MEM32(0x00E60268u);
    int n;
    for (n = 0; n < 64 && p >= 0x10000u && p < 0x04000000u; n++, p = MEM32(p + 0x30u))
        if (MEM32(p + 0x3Cu) == rec) return p;
    return 0;
}
static int actor_xz(uint32_t a, float *x, float *z)
{
    uint32_t m = a ? MEM32(a + 0x18u) : 0;
    if (m < 0x10000u || m >= 0x04000000u) return 0;
    *x = MEMF(m + 0x30u); *z = MEMF(m + 0x38u);
    return 1;
}
static void guest_callers(uint32_t esp, char *b, size_t n)
{
    uint32_t i;
    size_t at = 0;
    b[0] = 0;
    for (i = 0; i < 96 && at + 10 < n; i++) {
        uint32_t v = MEM32(esp + 4u * i);
        if (v < 0x11000u || v >= 0x04000000u) continue;
        if (MEM8(v - 5u) != 0xE8u && !(MEM8(v - 2u) == 0xFFu && (MEM8(v - 1u) & 0x38u) == 0x10u) &&
            !(MEM8(v - 3u) == 0xFFu && (MEM8(v - 2u) & 0x38u) == 0x10u) && !(MEM8(v - 6u) == 0xFFu && (MEM8(v - 5u) & 0x38u) == 0x10u)) continue;
        at += (size_t)snprintf(b + at, n - at, " %08X", v);
    }
}
uint32_t nfl2k5_mc_pass_target(uint32_t passer, uint32_t target, uint32_t esp)
{
    static int force = -1;
    uint32_t me, tr;
    float mx, mz, px, pz, d2 = -1.0f;
    char who[160];
    if (force < 0) { const char *e = getenv("NFL2K5_MC_DRILL_FORCE"); force = !(e && *e == '0'); }
    if (!s_h.on || !drill_wants_targets() || MEM32(FLOWS) != 14u || !s_drill_copy) return target;
    me = actor_of(s_drill_copy);
    tr = target >= 0x10000u && target < 0x04000000u ? MEM32(target + 0x3Cu) : 0;
    if (me && actor_xz(me, &mx, &mz) && actor_xz(passer, &px, &pz)) d2 = (mx - px) * (mx - px) + (mz - pz) * (mz - pz);
    if (s_h.log) {
        if (esp) guest_callers(esp, who, sizeof who); else snprintf(who, sizeof who, " (the release)");
        MH_LOG("drill throw: passer %08X -> %08X (rec %08X)%s, MyPlayer %08X %.0f cm away; callers%s\n", passer, target, tr,
               tr && tr == s_drill_copy ? " = MyPlayer" : "", me, d2 >= 0.0f ? sqrtf(d2) : -1.0f, who);
    }
    /* out on a route: more than 5 yards from the passer when the ball comes out (a blocking
     * tight end or a back in protection stays at his side) */
    if (!force || !me || me == target || passer == me || d2 < 457.2f * 457.2f) return target;
    if (MEM32(me + 0x38u) != MEM32(passer + 0x38u)) return target;      /* his team (the side object) */
    s_rx_forced++;
    fprintf(stderr, "[MCHOME] drill throw: to the MyPlayer (%08X) instead of %08X, %.0f yards from the passer\n", me, target,
            sqrtf(d2) / 91.44f);
    return me;
}

/* The throw's release (sub_00313520, an animation event; [esp+8] the passer's actor): the passer's
 * command block [actor+0x10] holds the receiver it chose at +0xD0 and the kind at +0x100 (0x20 a
 * pass, 1 not thrown). The release works out the lead spot from +0xD0 (sub_003100D0) and hands
 * both to the pass (sub_000A0C20 -> sub_000B7450), so the receiver is changed here, before any of
 * that: the ball is led to the MyPlayer, not only credited to him (gen patch MC_PASS_RELEASE). */
void nfl2k5_mc_pass_release(uint32_t passer)
{
    uint32_t cmd, flags, tgt, to;
    if (!s_h.on || !drill_wants_targets() || passer < 0x10000u || passer >= 0x04000000u) return;
    cmd = MEM32(passer + 0x10u);
    if (cmd < 0x10000u || cmd >= 0x04000000u) return;
    flags = MEM32(cmd + 0x100u);
    if (!(flags & 0x20u) || (flags & 1u)) return;           /* not a pass */
    tgt = MEM32(cmd + 0xD0u);
    if (tgt < 0x10000u || tgt >= 0x04000000u) return;
    to = nfl2k5_mc_pass_target(passer, tgt, 0);
    if (to != tgt) MEM32(cmd + 0xD0u) = to;
}

/* The pad poll (guest thread, every frame): a snap = the flow entering live play (14) and leaving
 * it; the stats the snap changed are read when it ends. */
#define SD_SCRIMMAGE 0x014F2828u                   /* the pack's Scrimmage Settings (practice) */
static void drill_service(void)
{
    uint32_t flow = MEM32(FLOWS), rec;
    double now[NSEL];
    const Drill *d;
    static uint32_t copy_of, copy;
    static DWORD next_look;
    if (!s_w.armed || !s_w.rec) { s_w.flow_prev = flow; return; }
    if (copy_of != s_w.rec || GetTickCount() >= next_look) {     /* the match copy, looked up twice a second */
        uint32_t was = copy;
        copy = match_copy(s_w.rec, NULL); copy_of = s_w.rec; next_look = GetTickCount() + 500u;
        if (!copy) { s_w.in_play = 0; }
        if (copy != was) fprintf(stderr, "[MCHOME] drill: the MyPlayer's match copy %08X (record %08X, flow %u)\n", copy, s_w.rec, flow);
    }
    rec = copy;
    s_drill_copy = copy;
    if (!rec) { s_w.flow_prev = flow; return; }
    d = &k_drills[s_w.armed - 1];
    if (flow != s_w.flow_prev && s_h.log) MH_LOG("drill flow %u -> %u\n", s_w.flow_prev, flow);
    if (s_w.in_play) {                          /* during the play: who has it, who it went to, the yards to go */
        uint32_t res = MEM32(PLAY_RESULT), c = carrier_record();
        if (c) s_whistle_carrier = c;
        {   /* the throw's receiver ([play state]+0x1B4, an actor) while the ball is out */
            uint32_t ds = MEM32(0x00E602ECu), ra = ds >= 0x10000u && ds < 0x04000000u ? MEM32(ds + 0x1B4u) : 0;
            if (ra >= 0x10000u && ra < 0x04000000u && MEM32(ra + 0x3Cu) >= 0x10000u) s_play_intended = MEM32(ra + 0x3Cu);
        }
        if (res >= 0x10000u && res < 0x04000000u) {
            uint32_t tg = MEM32(res + 0xACu);
            float togo = MEMF(res + 0x28u);
            if (tg >= 0x10000u && tg < 0x04000000u) s_play_target = tg;
            if (flow == 14 && !s_togo_set && togo != 0.0f && togo > -20000.0f && togo < 20000.0f) {
                uint32_t ds = MEM32(0x00E602ECu);
                s_togo0 = togo; s_togo_set = 1;
                s_dir = ds >= 0x10000u && ds < 0x04000000u && MEMF(ds + 0x28u) < MEMF(ds + 0x18u) ? -1.0f : 1.0f;
            }
            if (flow != 14 && s_togo_set >= 1 && togo > -20000.0f && togo < 20000.0f) { s_togo1 = togo; s_togo_set = 2; }
        }
    }
    if (flow == 14 && s_w.flow_prev != 14) {
        if (!s_w.in_play) read_group(rec, d->group, 0, s_w.snap0);
        s_w.in_play = 1;
    } else if (s_w.in_play && (flow < 11 || flow == 11 || flow == 12 || flow > 18)) {     /* the next play is set (stats booked) */
        float v;
        int k;
        s_w.in_play = 0;
        read_group(rec, d->group, 0, now);
        {   /* nothing booked (practice): the game's play result instead */
            double moved = 0;
            for (k = 0; k < NSEL; k++) moved += fabs(now[k] - s_w.snap0[k]);
            if (moved == 0.0) {
                char txt[96];
                int yards, td, kind = play_parse(txt, sizeof txt, &yards, &td);
                /* a catch: the catcher; an incompletion or a pick: the throw's receiver; else the ball carrier */
                uint32_t who = kind == PK_COMP ? (s_play_target ? s_play_target : s_play_intended)
                             : kind == PK_INC || kind == PK_INT ? s_play_intended : s_whistle_carrier;
                int mine = who && same_player(who, s_w.rec);
                double pv[NSEL];
                if (!yards && s_togo_set == 2) yards = (int)floorf((s_togo1 - s_togo0) * s_dir / 91.44f + 0.5f);   /* the line names no yards */
                if (kind == PK_INC || kind == PK_INT) yards = 0;
                play_to_slots(d->group, kind, yards, td, mine, pv);
                for (k = 0; k < NSEL; k++) now[k] = s_w.snap0[k] + pv[k];
                if (mine && (kind == PK_COMP || kind == PK_INC || kind == PK_INT)) {     /* the MyPlayer's targets */
                    s_rx_targets++;
                    if (kind == PK_COMP) s_rx_catches++; else if (kind == PK_INC) s_rx_drops++;
                }
                fprintf(stderr, "[MCHOME] drill practice play: \"%s\" -> kind %d, %d yards%s, %s %08X%s\n", txt, kind, yards,
                        td ? ", touchdown" : "", kind == PK_COMP || kind == PK_INC || kind == PK_INT ? "target" : "carrier", who,
                        mine ? " (MyPlayer)" : "");
                if (drill_wants_targets())
                    fprintf(stderr, "[MCHOME] drill receiving: %d targets, %d catches, %d incomplete (drops), %d throws sent to him\n",
                            s_rx_targets, s_rx_catches, s_rx_drops, s_rx_forced);
            }
            s_whistle_carrier = 0; s_play_target = 0; s_play_intended = 0; s_togo_set = 0;
        }
        v = drill_value(d, now, s_w.snap0);
        s_w.score += v;
        s_w.snaps++;
        fprintf(stderr, "[MCHOME] drill %s snap %d (flow %u): +%.1f, attempt %.1f; stats", d->name, s_w.snaps, flow, v, s_w.score);
        for (k = 0; k < NSEL && (k_wsel[d->group][k] || (d->group == W_OL && k == 4)); k++) fprintf(stderr, " %.0f", now[k] - s_w.snap0[k]);
        fprintf(stderr, "\n");
        if (s_w.snaps % DRILL_SNAPS == 0) drill_attempt_done();
    }
    s_w.flow_prev = flow;
}

/* Any snap of practice with no drill armed: the stats, for the tests (NFL2K5_MC_HOME_LOG). */
static void play_log_service(void)
{
    static uint32_t prev;
    static double at_snap[NSEL];
    uint32_t flow = MEM32(FLOWS), rec;
    if (!s_h.log || s_w.armed) { prev = flow; return; }
    rec = flow != prev ? match_copy(me_rec(), NULL) : 0;
    if (rec) {
        int g = my_group();
        if (flow == 14 && prev != 14) read_group(rec, g, 0, at_snap);
        else if (prev >= 14 && prev <= 18 && (flow == 11 || flow == 12 || flow < 11)) {
            double v[NSEL];
            int k;
            read_group(rec, g, 0, v);
            fprintf(stderr, "[MCHOME] play (mode %u, flow %u -> %u):", MEM32(0x00E5FF80u), prev, flow);
            for (k = 0; k < 8; k++) fprintf(stderr, " %.0f", v[k] - at_snap[k]);
            fprintf(stderr, " | totals");
            for (k = 0; k < 8; k++) fprintf(stderr, " %.0f", v[k]);
            fprintf(stderr, "\n");
        }
    }
    prev = flow;
}

/* The drill banner for the in-game stat bar (nfl2k5_mycareer_hud.c draws it in practice). */
int nfl2k5_mc_home_drill_line(char *out, size_t n, char *sub, size_t ns)
{
    const Drill *d;
    static int on = -1;
    /* On unless NFL2K5_MC_HOME_DRILL_BANNER=0. (It was off while the HUD's text looked blank in
     * practice: the practice strip at the top was drawn over it; the HUD now sits below that strip.) */
    if (on < 0) { const char *e = getenv("NFL2K5_MC_HOME_DRILL_BANNER"); on = !(e && *e == '0'); }
    if (!on || !s_h.on || !s_w.armed || !s_w.rec || MEM32(FLOWS) < 5 || MEM32(FLOWS) > 18) return 0;
    d = &k_drills[s_w.armed - 1];
    snprintf(out, n, "DRILL  %s", d->name);
    if (s_w.flash_until && GetTickCount() < s_w.flash_until) snprintf(sub, ns, "%s", s_w.flash);
    else snprintf(sub, ns, "SNAP %d/%d   SCORE %.0f   GOLD %.0f   PTS %d", s_w.snaps % DRILL_SNAPS + 1, DRILL_SNAPS, s_w.score, d->gold, s_w.earned);
    return 1;
}

static void drill_settings(uint32_t fsm, uint32_t desc);
static void drill_pad_service(void);
static int s_padset;                               /* this drill's Team Select had the pad put on the MyPlayer's side */
void nfl2k5_mc_home_game_final(uint32_t home_points, uint32_t away_points);
static void panel_open(int p);
#define MAIN_FSM 0x00A84B18u                       /* the front end's FSM (every [FSM] log line) */
static void podium_model_stop(void);

/* Diagnostics only (NFL2K5_MC_ACTOR_CHECK=1): the match's player list [0xE60268] (next at +0x30,
 * the list sub_00089930 walks) is checked on every service, and every game heap set up by
 * sub_00048640 (which fills the new heap with 0x86) is logged with its callers and the listed
 * nodes inside it. */
#define AC_MAX 96
static int s_ac_on = -1, s_ac_lines;
static uint32_t s_ac_nodes[AC_MAX], s_ac_bad;
static int s_ac_n;
static int ac_ok(uint32_t p) { return p >= 0x10000u && p < 0x07FFFF00u; }
static int ac_walk(uint32_t *out, int max, uint32_t *bad, uint32_t *bad_prev)
{
    uint32_t n = MEM32(0x00E60268u), prev = 0;
    int k = 0;
    *bad = 0; *bad_prev = 0;
    while (n && k < max) {
        if (!ac_ok(n) || MEM32(n + 0x30u) == 0x86868686u || MEM32(n + 0x48u) == 0x86868686u) { *bad = n; *bad_prev = prev; break; }
        out[k++] = n;
        prev = n;
        n = MEM32(n + 0x30u);
    }
    return k;
}
static void ac_stack(void)
{
    uint32_t o;
    int k = 0;
    fprintf(stderr, "[ACTCHK]   guest stack:");
    for (o = 0; o < 0x600u && k < 40; o += 4) {
        uint32_t v = MEM32(g_esp + o);
        if ((v >= 0x00011000u && v < 0x004E0000u) || (v >= 0x014B0000u && v < 0x01510000u)) { fprintf(stderr, " +%X:%08X", o, v); k++; }
    }
    fprintf(stderr, "\n");
}
static void ac_state(void)
{
    fprintf(stderr, "flow %u play state %u mode %u quarter %u qlen %u thread %lu", MEM32(FLOWS), MEM32(0x00B616C0u),
            MEM32(0x00E5FF80u), MEM32(0x00E602C4u), MEM32(0x00E6000Cu), GetCurrentThreadId());
}
static uint32_t ac_heap_init(void)
{
    uint32_t start = g_edx, size = MEM32(g_esp + 4u), lo = (start + 0x7Fu) & ~0x7Fu, hi = lo + ((start - lo + size) & ~0x7Fu);
    uint32_t nodes[AC_MAX], bad, bp;
    int n = ac_walk(nodes, AC_MAX, &bad, &bp), k, in = 0;
    for (k = 0; k < n; k++) if (nodes[k] >= lo && nodes[k] < hi) in++;
    if (s_ac_lines < 400 || in) {
        s_ac_lines++;
        fprintf(stderr, "[ACTCHK] heap set up: object %08X area %08X..%08X (%u KB) from %08X; %d of %d listed players inside%s; ",
                g_ecx, lo, hi, (hi - lo) >> 10, MEM32(g_esp), in, n, in ? " <-- LIVE PLAYERS WIPED" : "");
        ac_state(); fprintf(stderr, "\n");
        ac_stack();
    }
    return 0;
}
extern ptrdiff_t xbox_GetMemoryOffset(void);
static uintptr_t s_ac_p0;
static volatile LONG s_ac_p0_ro, s_ac_p0_hits;
#ifdef _WIN32   /* NFL2K5_MC_PAGE0_RO (diagnostic) uses Windows exception handling only */
static LONG WINAPI ac_page0_veh(EXCEPTION_POINTERS *ep)
{
    EXCEPTION_RECORD *er = ep->ExceptionRecord;
    uintptr_t a;
    DWORD old;
    if (er->ExceptionCode != EXCEPTION_ACCESS_VIOLATION || er->NumberParameters < 2) return EXCEPTION_CONTINUE_SEARCH;
    a = (uintptr_t)er->ExceptionInformation[1];
    if (a < s_ac_p0 || a >= s_ac_p0 + 0x1000u || er->ExceptionInformation[0] != 1) return EXCEPTION_CONTINUE_SEARCH;
    if (InterlockedIncrement(&s_ac_p0_hits) <= 40) {
        HMODULE m = NULL;
        char path[MAX_PATH] = "?";
        GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)er->ExceptionAddress, &m);
        if (m) GetModuleFileNameA(m, path, sizeof path);
        fprintf(stderr, "[ACTCHK] PAGE0 STORE to guest %03X at %s+0x%llX thread %lu; ", (unsigned)(a - s_ac_p0),
                strrchr(path, '\\') ? strrchr(path, '\\') + 1 : path, (unsigned long long)((uintptr_t)er->ExceptionAddress - (uintptr_t)m),
                GetCurrentThreadId());
        ac_state(); fprintf(stderr, "\n");
        if (g_esp > 0x10000u && g_esp < 0x07FFF000u) ac_stack();
        fflush(stderr);
    }
    VirtualProtect((void *)s_ac_p0, 0x1000, PAGE_READWRITE, &old);
    s_ac_p0_ro = 0;
    return EXCEPTION_CONTINUE_EXECUTION;
}
#endif
/* The game's sound channels (sub_0003DBC0): 64 DirectSound buffers at 0xA70880 (2D) and 64 created
 * with DSBCAPS_CTRL3D at 0xA70980 (sub_0003C9D9); channel i's state at 0xA6D864 + i*0xC0. A 3D
 * buffer's 3D block is [[buffer-0x1C]+0x10]+0xB4 (sub_00448467). Logged when one is missing. */
static uint32_t ac_snd_blk(uint32_t ib, uint32_t *obj, uint32_t *voice)
{
    *obj = ib ? ib - 0x1Cu : 0; *voice = 0;
    if (!ac_ok(*obj)) return 0;
    *voice = MEM32(*obj + 0x10u);
    return ac_ok(*voice) ? MEM32(*voice + 0xB4u) : 0;
}
static void ac_snd_scan(const char *why)
{
    static uint32_t prev[64], prevb[64];
    static int lines;
    int i;
    for (i = 0; i < 64; i++) {
        uint32_t ib = MEM32(0x00A70980u + 4u * i), obj, voice, blk = ac_snd_blk(ib, &obj, &voice);
        if (ib == prev[i] && blk == prevb[i]) continue;
        if ((!blk || lines < 8) && lines < 200) {
            lines++;
            fprintf(stderr, "[ACTCHK] sound 3D channel %d (%s): buffer %08X -> %08X, voice %08X, 3D block %08X; channel state %u; ",
                    i, why, prev[i], ib, voice, blk, MEM32(0x00A6D864u + 0xC0u * i));
            ac_state(); fprintf(stderr, "\n");
        }
        prev[i] = ib; prevb[i] = blk;
    }
}
static uint32_t ac_snd_set3d(void)
{
    static int lines;
    uint32_t obj = MEM32(g_esp + 4u), voice = ac_ok(obj) ? MEM32(obj + 0x10u) : 0, blk = ac_ok(voice) ? MEM32(voice + 0xB4u) : 0;
    if (!ac_ok(blk) && lines++ < 30) {
        int i, ch = -1, ch2 = -1;
        for (i = 0; i < 64; i++) {
            if (MEM32(0x00A70980u + 4u * i) == obj + 0x1Cu) ch = i;
            if (MEM32(0x00A70880u + 4u * i) == obj + 0x1Cu) ch2 = i;
        }
        i = ch >= 0 ? ch : ch2;
        fprintf(stderr, "[ACTCHK] 3D SET on buffer object %08X (3D channel %d, 2D channel %d, state now %u): voice %08X, 3D block %08X, params %08X, thread %lu; ",
                obj, ch, ch2, i >= 0 ? MEM32(0x00A6D864u + 0xC0u * i) : 0xFFFFFFFFu, voice, blk, MEM32(g_esp + 8u), GetCurrentThreadId());
        ac_state(); fprintf(stderr, "\n");
        ac_stack();
        ac_snd_scan("at the 3D set");
        fflush(stderr);
    }
    return 0;
}
/* Which threads run the sound channel update (sub_0003DBC0) and the channel state setter
 * (sub_0003D290): logged once per new thread, with call counts every 20000 calls.
 * NFL2K5_MC_SND_CHECK=1 (with NFL2K5_MC_ACTOR_CHECK=1) interprets those functions for the hooks,
 * so the update then runs WITHOUT the gen patch SND_STATE_ONCE: a diagnostic of the old race only.
 * First result (2026-11-12): the update runs on the main thread (~64%), the 0x4D810 worker (~21%)
 * and the 0x359B0 idle-priority worker (~15%); the state is set only by the main thread. */
typedef struct { const char *name; DWORD tid[8]; long n[8]; long total; } AcThr;
static AcThr s_thr_upd = { "sound update 0003DBC0" }, s_thr_set = { "channel state set 0003D290" };
static void ac_thr(AcThr *t)
{
    DWORD me = GetCurrentThreadId();
    int i;
    for (i = 0; i < 8 && t->tid[i] && t->tid[i] != me; i++) {}
    if (i < 8 && !t->tid[i]) {
        t->tid[i] = me;
        fprintf(stderr, "[ACTCHK] THREAD %lu runs %s (thread %d for it); ", me, t->name, i); ac_state(); fprintf(stderr, "\n");
    }
    if (i < 8) t->n[i]++;
    if (++t->total % 20000 == 0) {
        fprintf(stderr, "[ACTCHK] %s calls by thread:", t->name);
        for (i = 0; i < 8 && t->tid[i]; i++) fprintf(stderr, " %lu=%ld", t->tid[i], t->n[i]);
        fprintf(stderr, "\n");
    }
}
static uint32_t ac_thr_upd(void) { ac_thr(&s_thr_upd); return 0; }
static uint32_t ac_thr_set(void)
{
    ac_thr(&s_thr_set);
    return 0;
}
static void ac_install(void)
{
    const char *e = getenv("NFL2K5_MC_ACTOR_CHECK");
    s_ac_on = e && *e == '1';
    if (!s_ac_on) return;
    {   /* NFL2K5_MC_PAGE0_RO=1: guest page 0 read-only; each store into it is logged (host place, thread,
         * guest stack) by ac_page0_veh, which lets the store through; ac_service protects it again */
#ifdef _WIN32
        const char *r = getenv("NFL2K5_MC_PAGE0_RO");
        DWORD old;
        if (r && *r == '1') {
            s_ac_p0 = (uintptr_t)xbox_GetMemoryOffset();
            AddVectoredExceptionHandler(1, ac_page0_veh);
            if (VirtualProtect((void *)s_ac_p0, 0x1000, PAGE_READONLY, &old)) { s_ac_p0_ro = 1; fprintf(stderr, "[ACTCHK] guest page 0 is read-only\n"); }
        }
#endif
    }
    if (g_interp_dirty_bits && 0x00048640u < g_interp_dirty_limit) {
        g_interp_dirty_bits[0x00048640u >> 3] |= (uint8_t)(1u << (0x00048640u & 7u));   /* interpreted, so the hook sees it */
        recomp_interp_add_hook(0x00048640u, 0, ac_heap_init);
        fprintf(stderr, "[ACTCHK] on: heap set-up hook at 00048640, player list check every service\n");
        if (getenv("NFL2K5_MC_SND_CHECK") && *getenv("NFL2K5_MC_SND_CHECK") == '1') {
            g_interp_dirty_bits[0x00446B2Eu >> 3] |= (uint8_t)(1u << (0x00446B2Eu & 7u));
            recomp_interp_add_hook(0x00446B2Eu, 0, ac_snd_set3d);
            g_interp_dirty_bits[0x0003D290u >> 3] |= (uint8_t)(1u << (0x0003D290u & 7u));
            recomp_interp_add_hook(0x0003D290u, 0, ac_thr_set);
            g_interp_dirty_bits[0x0003DBC0u >> 3] |= (uint8_t)(1u << (0x0003DBC0u & 7u));
            recomp_interp_add_hook(0x0003DBC0u, 0, ac_thr_upd);
            fprintf(stderr, "[ACTCHK] sound check: 3D set hook at 00446B2E, thread hooks at 0003D290 / 0003DBC0\n");
            ac_snd_scan("install");
        }
    } else fprintf(stderr, "[ACTCHK] on: list check only (no interpreter)\n");
}
static void ac_service(void)
{
    uint32_t nodes[AC_MAX], bad, bp;
    int n, k, same;
    if (s_ac_on <= 0) return;
    if (s_ac_p0 && !s_ac_p0_ro) { DWORD old; if (VirtualProtect((void *)s_ac_p0, 0x1000, PAGE_READONLY, &old)) s_ac_p0_ro = 1; }
    n = ac_walk(nodes, AC_MAX, &bad, &bp);
    same = n == s_ac_n;
    for (k = 0; same && k < n; k++) same = nodes[k] == s_ac_nodes[k];
    if (!same && s_ac_lines < 400) {
        s_ac_lines++;
        fprintf(stderr, "[ACTCHK] list now %d players (was %d), first %08X last %08X; ", n, s_ac_n, n ? nodes[0] : 0, n ? nodes[n - 1] : 0);
        ac_state(); fprintf(stderr, "\n");
    }
    memcpy(s_ac_nodes, nodes, sizeof nodes); s_ac_n = n;
    ac_snd_scan("service");
    {   /* guest page 0 (null-pointer stores land here; sub_00089930 reads [0x38] with no user player) */
        static uint32_t page0[1024];
        static int page0_lines;
        uint32_t o;
        for (o = 0; o < 1024u; o++) {
            uint32_t v = MEM32(o * 4u);
            if (v == page0[o]) continue;
            if (page0_lines++ < 60) {
                fprintf(stderr, "[ACTCHK] page 0: [%03X] %08X -> %08X; ", o * 4u, page0[o], v);
                ac_state(); fprintf(stderr, "\n");
            }
            page0[o] = v;
        }
    }
    if (bad && bad != s_ac_bad) {
        s_ac_bad = bad;
        fprintf(stderr, "[ACTCHK] BAD player node %08X after %08X (index %d): +30 %08X +3C %08X +48 %08X; ", bad, bp, n,
                ac_ok(bad) ? MEM32(bad + 0x30u) : 0, ac_ok(bad) ? MEM32(bad + 0x3Cu) : 0, ac_ok(bad) ? MEM32(bad + 0x48u) : 0);
        ac_state(); fprintf(stderr, "\n");
        fflush(stderr);
    }
}

void nfl2k5_mc_home_service(void)
{
    if (!s_h.on) return;
    ac_service();

    {   /* tests only: NFL2K5_MC_HOME_TEST_QUARTER=<minutes> keeps the game's quarter length (0xE6000C,
         * read at match start) short, so a scripted MyCareer game reaches its final whistle */
        static int q = -1;
        if (q < 0) { const char *e = getenv("NFL2K5_MC_HOME_TEST_QUARTER"); q = e ? atoi(e) : 0; }
        if (q > 0 && q <= 15 && MEM32(0x00E6000Cu) != (uint32_t)q) MEM32(0x00E6000Cu) = (uint32_t)q;
    }
    if (s_w.armed && !s_w.configured) {            /* the practice's Scrimmage Settings on top: set up the drill */
        uint32_t idx = MEM32(MAIN_FSM + 0x100u);
        if (idx < 0x20u && MEM32(MAIN_FSM + idx * 8u) == SD_SCRIMMAGE) { s_w.configured = 1; drill_settings(MAIN_FSM, SD_SCRIMMAGE); }
    }
    drill_pad_service();
    drill_service();
    play_log_service();
    rep_unload_service();
    {   /* tests only: NFL2K5_MC_HOME_TEST_PRESSER=<file>: when the file appears (the home on top, no panel),
         * it is removed and the press conference opens with a sample game */
        static DWORD next;
        const char *f = getenv("NFL2K5_MC_HOME_TEST_PRESSER");
        if (f && GetTickCount() >= next && s_h.top == SCR_HUB && s_h.shown && !s_w.panel && me_rec()) {
            next = GetTickCount() + 500u;
            if (GetFileAttributesA(f) != INVALID_FILE_ATTRIBUTES) {
                DeleteFileA(f);
                s_w.test_open = 1;
            }
        }
    }
    {   /* the final whistle: the match flow entering game over (0x0A), scores still on the board
         * (the score objects at [0xE5FC20 + 8] home / [0xE5FC60 + 8] away, as the sandbox reads them) */
        static uint32_t prev;
        uint32_t flow = MEM32(FLOWS);
        if (flow == 0x0Au && prev != 0x0Au && prev != 0 && MEM32(0x00E5FF80u) >= 4u) {
            uint32_t hs = MEM32(0x00E5FC20u + 8u), as = MEM32(0x00E5FC60u + 8u);
            /* a tie after four quarters goes to overtime (the flow passes game over on the way) */
            if (hs >= 0x10000u && hs < 0x04000000u && as >= 0x10000u && as < 0x04000000u && (MEM32(hs) != MEM32(as) || MEM32(0x00E602C4u) >= 5u))
                nfl2k5_mc_home_game_final(MEM32(hs), MEM32(as));
        }
        prev = flow;
    }
}

/* the hub's frame: a test press conference asked for by the pad poll opens here (a screen is pushed) */
static void week_hub_poll(void)
{
    if (!s_w.test_open) return;
    s_w.test_open = 0;
    {
                memset(&s_w.pg, 0, sizeof s_w.pg);
                s_w.pg.valid = 1; s_w.pg.rec = me_rec(); s_w.pg.week = -5; s_w.pg.place = -1; s_w.pg.group = my_group();
                s_w.pg.us = 24; s_w.pg.them = 17; s_w.pg.won = 1;
                s_w.pg.v[0] = 18; s_w.pg.v[1] = 27; s_w.pg.v[2] = 241; s_w.pg.v[3] = 2; s_w.pg.v[4] = 1; s_w.pg.v[5] = 41;
                snprintf(s_w.pg.opp, sizeof s_w.pg.opp, "Sample Opponents"); snprintf(s_w.pg.me, sizeof s_w.pg.me, "Home");
                /* NFL2K5_MC_HOME_TEST_INTERVIEW=1: the sideline interview first, the press conference after it (the real order) */
                panel_open(getenv("NFL2K5_MC_HOME_TEST_INTERVIEW") ? P_INTERVIEW : P_PRESSER);
    }
}

static void drill_start(uint32_t fsm, int d)
{
    s_w.armed = d + 1;
    s_w.rec = me_rec();
    s_w.snaps = s_w.attempts = s_w.in_play = s_w.earned = s_w.nlog = s_w.best_medal = 0;
    s_rx_targets = s_rx_catches = s_rx_drops = s_rx_forced = 0;
    s_drill_copy = 0;
    s_padset = 0;
    s_w.score = 0.0f;
    s_w.flow_prev = MEM32(FLOWS);
    s_w.pending_result = 1;
    s_w.configured = 0;
    if (s_c.dday < DAYS) s_c.dday++;
    career_save();
    fprintf(stderr, "[MCHOME] drill %s armed (%s practice, reps this week %d, pay %d%%), into the pack's Practice\n", k_drills[d].name,
            k_day[s_c.dday - 1], s_c.reps[d], drill_pct(d));
    s_w.panel = P_NONE;
    (void)fsm;
    leave(SD_ACT_PRACTICE);
}

/* ---- post-game: the final whistle ----------------------------------------------------------- */
/* The stadium the match is in, as the match's own loader picks its bundle (sub_00062BE0): the
 * stadium record [0xE5FE64] and its file code (+0x0C), the time of day [0xE60184] (1 afternoon,
 * 2 night), rain or snow by the precipitation [0xE5FFAC] and the temperature [0xE5FFA4]. */
static void stadium_of_match(PostGame *p, uint32_t home_team)
{
    uint32_t st = MEM32(0x00E5FE64u), t = MEM32(0x00E60184u);
    p->stad[0] = p->fans[0] = 0; p->tod = 'd'; p->wx = 'd';
    if (st < 0x10000u || st >= 0x04000000u) return;
    wtoa(res_ptr(st + 0x0Cu), p->stad, sizeof p->stad);
    if (home_team >= 0x10000u && home_team < 0x04000000u) wtoa(res_ptr(home_team + 0x10Cu), p->fans, sizeof p->fans);
    p->tod = t == 1 ? 'a' : t == 2 ? 'n' : 'd';
    if (MEMF(0x00E5FFACu) > 0.0f) p->wx = MEMF(0x00E5FFA4u) > 32.0f ? 'r' : 's';
    fprintf(stderr, "[MCHOME] final whistle: stadium %s (%c%c), home team %s\n", p->stad, p->tod, p->wx, p->fans);
}

void nfl2k5_mc_home_game_final(uint32_t home_points, uint32_t away_points)
{
    uint32_t rec, opp_t, my_t;
    int side;
    PostGame *p = &s_w.pg;
    static DWORD last;
    if (!s_h.on) return;
    if (last && GetTickCount() - last < 5000u) return;     /* the Eras path and our own hook may both report it */
    last = GetTickCount();
    rec = me_rec();
    if (!rec || MEM32(0x00E5FF80u) < 4u) return;           /* practice modes 0..3 */
    side = -1;
    {
        uint32_t c = match_copy(rec, &side);
        if (!c) { fprintf(stderr, "[MCHOME] final whistle: the MyPlayer is not in this match\n"); return; }
        memset(p, 0, sizeof *p);
        read_group(c, w_group(MEM8(rec + 0x35u) > 16 ? 16 : MEM8(rec + 0x35u)), 0, p->v);
    }
    p->rec = rec;
    p->week = season_week();
    p->place = s_c.valid ? s_c.dplace : -1;                 /* the week of the home the game was started from */
    p->group = w_group(MEM8(rec + 0x35u) > 16 ? 16 : MEM8(rec + 0x35u));
    p->home = side == 1;
    p->us = (int)(p->home ? home_points : away_points);
    p->them = (int)(p->home ? away_points : home_points);
    p->won = p->us > p->them ? 1 : p->us < p->them ? -1 : 0;
    my_t = MEM32((side ? 0x00E5FE68u : 0x00E5FE6Cu));
    opp_t = MEM32((side ? 0x00E5FE6Cu : 0x00E5FE68u));
    team_label(opp_t >= 0x10000u && opp_t < 0x04000000u ? opp_t : 0, p->opp, sizeof p->opp);
    team_nick(my_t >= 0x10000u && my_t < 0x04000000u ? my_t : 0, p->me, sizeof p->me);
    stadium_of_match(p, MEM32(0x00E5FE68u));      /* the home side, whose fans fill the stands */
    p->valid = 1;
    fprintf(stderr, "[MCHOME] final whistle: week %d, %s %d - %d %s, MyPlayer group %s, stats %.0f %.0f %.0f %.0f %.0f %.0f\n",
            p->week, p->me, p->us, p->them, p->opp, k_group_name[p->group], p->v[0], p->v[1], p->v[2], p->v[3], p->v[4], p->v[5]);
    so_score(p->us, p->them);                               /* the feed's final score (rivals_final -> rv_game posts the game) */
    rivals_final(side, p->won);
}

/* The final whistle in the pack's interpreted code (sub_000A2910 entry, ecx/edx the points):
 * our own hook, so builds without the Eras module report it too. */
static uint32_t ih_game_final(void) { nfl2k5_mc_home_game_final(g_ecx, g_edx); return 0; }

/* ---- the sideline interview and the press conference --------------------------------------- */
static void qa_set(QA *q, const char *question)
{
    memset(q, 0, sizeof *q);
    snprintf(q->q, sizeof q->q, "%s", question);
}
static void qa_add(QA *q, const char *a, int coach, int team, int fans, int happy, int bonus)
{
    if (q->na >= 4) return;
    snprintf(q->a[q->na], sizeof q->a[0], "%s", a);
    q->d[q->na][0] = (int8_t)coach; q->d[q->na][1] = (int8_t)team; q->d[q->na][2] = (int8_t)fans; q->d[q->na][3] = (int8_t)happy;
    q->bonus[q->na] = bonus;
    q->na++;
}

static const char *const k_reporters[][2] = {
    { "Suzy Kolber", "ESPN Sideline" },     /* the game's own sideline reporter (2026-12-13, the user's call) */
    { "Marcus Bell", "Metro Sports Daily" },
    { "Renee Castillo", "Gridiron Weekly" },
    { "Theo Grant", "City Sports Radio" },
    { "Alicia Moore", "Pro Football Insider" },
};

/* ---- Suzy's own voice: her recorded lines, read from the player's disc (2026-12-13) -----------
 * The sideline interview is Suzy Kolber's, the game's ESPN sideline reporter. Her lines are cues
 * of the disc's commentary bank "lines" (an AUSB stream: outer 3130 of the vc_53450030 banks,
 * mono Xbox IMA ADPCM, 36-byte blocks of 64 samples, 22050 Hz), split over the banks 5..8. A cue
 * is read from the player's own disc folder, checked against the hash of the retail bytes (a
 * modded or other disc: no voice, the text stays), decoded to a WAV in saves\mycareer-home\voice
 * (made on the player's machine, from the player's disc: nothing of the disc ships) and played on
 * the presentation voice. Only lines that fit are used; the questions stay text.
 * NFL2K5_MC_SUZY_VOICE=0: text only. */
extern int nfl2k5_presentation_voice_play(int ch, const char *path, float volume);
extern void nfl2k5_presentation_voice_stop(int ch);
#define SUZY_CH 0
static int s_suzy_praise;                      /* this interview opens with her praise (a big game) */
static const char *s_suzy_praise_said;          /* the praise she said (shown over the first question) */
static int s_suzy_due;                         /* her praise waits for the picture */
static const char *s_suzy_bye;                 /* the sign-off she said (its words on screen), or none */
typedef struct { uint32_t off, size, fnv; const char *text; } SuzyCue;
enum { SZ_PRAISE, SZ_BYE, SZ_KINDS };
#define SZ_PER 6
/* the cues (lines bank ids in the comments): her post-game praise for the player (9794..9804) and
 * her throw back to the booth (9785..9791), transcribed and checked against her other lines */
static const SuzyCue k_suzy[SZ_KINDS][SZ_PER] = {
    { { 606070440u, 21780u, 0xA1011770u, "You played great today!" },            /* 9799 */
      { 605985696u, 20736u, 0xD6690328u, "You really came up big." },             /* 9795 */
      { 606006432u, 22500u, 0xA872FAD9u, "You excelled under pressure today." },  /* 9796 */
      { 606092220u, 23148u, 0x8202BBBDu, "You helped carry your team today." },   /* 9800 */
      { 606115368u, 20016u, 0xEA6403DDu, "You really showed up today." },         /* 9801 */
      { 606165480u, 18072u, 0x538149C7u, "You played brilliantly." } },           /* 9803 */
    { { 605853108u, 13248u, 0x1E81C65Cu, "Back to you, Dan." },                   /* 9785 */
      { 605871864u, 10260u, 0x0233D5CCu, "Back to you." },                        /* 9787 */
      { 605882124u, 13752u, 0x4CF4B1E9u, "Back to you guys!" },                   /* 9788 */
      { 605909952u, 14940u, 0xD5A3C79Cu, "Dan, back to you." },                   /* 9790 */
      { 605924892u, 22824u, 0x4CE9AFA4u, "Guys, back to you." } },                /* 9791 */
};
static const struct { int bank; uint32_t at, len; } k_lines_seg[4] = {
    { 5, 154800128u, 153171968u }, { 6, 0u, 458231808u }, { 7, 0u, 319197184u }, { 8, 0u, 614074656u },
};

static int suzy_on(void)
{
    const char *e = getenv("NFL2K5_MC_SUZY_VOICE");
    return !(e && e[0] == '0');
}

/* the cue's bytes from the bank files, across a bank boundary if it falls on one */
static int suzy_read(uint32_t off, uint32_t size, uint8_t *dst)
{
    char root[MAX_PATH], path[MAX_PATH + 32];
    DWORD n = GetEnvironmentVariableA("NFL2K5_ROOT", root, sizeof root);
    uint32_t done = 0, base = 0;
    int i;
    if (!n || n >= sizeof root) {
        GetModuleFileNameA(NULL, root, sizeof root);
        { char *b = strrchr(root, '\\'); if (b) *b = 0; }
    }
    /* the mounted disc root, as main.c picks it: <root>\original\disc when it holds default.xbe, else <root>\original */
    snprintf(path, sizeof path, "%s\\original\\disc\\default.xbe", root);
    snprintf(root + strlen(root), sizeof root - strlen(root), GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES ? "\\original\\disc" : "\\original");
    for (i = 0; i < 4 && done < size; i++) {
        uint32_t lo = base, hi = base + k_lines_seg[i].len;
        base = hi;
        if (off + done >= hi || off + done < lo) continue;
        {
            uint32_t at = off + done - lo, take = hi - (off + done);
            HANDLE f;
            LARGE_INTEGER li;
            DWORD got = 0;
            if (take > size - done) take = size - done;
            snprintf(path, sizeof path, "%s\\vc_53450030\\%d", root, k_lines_seg[i].bank);
            f = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
            if (f == INVALID_HANDLE_VALUE) return 0;
            li.QuadPart = (LONGLONG)k_lines_seg[i].at + at;
            if (!SetFilePointerEx(f, li, NULL, FILE_BEGIN) || !ReadFile(f, dst + done, take, &got, NULL) || got != take) { CloseHandle(f); return 0; }
            CloseHandle(f);
            done += take;
        }
    }
    return done == size;
}

static void suzy_put16(FILE *f, uint32_t v) { fputc((int)(v & 255), f); fputc((int)(v >> 8 & 255), f); }
static void suzy_put32(FILE *f, uint32_t v) { suzy_put16(f, v & 0xFFFF); suzy_put16(f, v >> 16); }

/* Xbox IMA ADPCM (mono, 36-byte blocks: predictor, step index, 32 bytes of nibbles) to a WAV */
static int suzy_wav(const SuzyCue *c, const char *out)
{
    static const int k_step[89] = {
        7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118,
        130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060,
        1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484,
        7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767 };
    static const int k_idx[8] = { -1, -1, -1, -1, 2, 4, 6, 8 };
    uint8_t *src;
    uint32_t h = 2166136261u, i, nb;
    FILE *f;
    if (!c->size || c->size % 36u || c->size > 4u * 1024u * 1024u) return 0;
    src = (uint8_t *)malloc(c->size);
    if (!src) return 0;
    if (!suzy_read(c->off, c->size, src)) { free(src); MH_LOG("suzy: cue at %u not readable from the disc\n", c->off); return 0; }
    for (i = 0; i < c->size; i++) { h ^= src[i]; h *= 16777619u; }
    if (h != c->fnv) { free(src); MH_LOG("suzy: cue at %u is not the retail line (hash %08X): no voice\n", c->off, h); return 0; }
    nb = c->size / 36u;
    if (fopen_s(&f, out, "wb") || !f) { free(src); return 0; }
    fwrite("RIFF", 1, 4, f); suzy_put32(f, 36u + nb * 128u); fwrite("WAVEfmt ", 1, 8, f);
    suzy_put32(f, 16); suzy_put16(f, 1); suzy_put16(f, 1); suzy_put32(f, 22050); suzy_put32(f, 44100); suzy_put16(f, 2); suzy_put16(f, 16);
    fwrite("data", 1, 4, f); suzy_put32(f, nb * 128u);
    for (i = 0; i < nb; i++) {
        const uint8_t *b = src + i * 36u;
        int pred = (int16_t)(b[0] | b[1] << 8), idx = b[2], n;
        if (idx > 88) idx = 88;
        suzy_put16(f, (uint32_t)(uint16_t)pred);
        for (n = 0; n < 63; n++) {
            int nib = (b[4 + n / 2] >> (4 * (n & 1))) & 15, st = k_step[idx], d = st >> 3;
            if (nib & 1) d += st >> 2;
            if (nib & 2) d += st >> 1;
            if (nib & 4) d += st;
            pred += (nib & 8) ? -d : d;
            if (pred > 32767) pred = 32767; if (pred < -32768) pred = -32768;
            idx += k_idx[nib & 7]; if (idx < 0) idx = 0; if (idx > 88) idx = 88;
            suzy_put16(f, (uint32_t)(uint16_t)pred);
        }
    }
    fclose(f);
    free(src);
    return 1;
}

/* one of her lines of this kind (any that fit), played now; 0 = none (text only) */
static const char *suzy_say(int kind)
{
    char dir[MAX_PATH], out[MAX_PATH];
    const SuzyCue *pick[SZ_PER];
    const SuzyCue *c;
    int n = 0, i;
    if (!suzy_on() || kind < 0 || kind >= SZ_KINDS) return NULL;
    for (i = 0; i < SZ_PER; i++) if (k_suzy[kind][i].size) pick[n++] = &k_suzy[kind][i];
    if (!n) return NULL;
    c = pick[(GetTickCount() / 17u) % (unsigned)n];
    ini_path();
    snprintf(dir, sizeof dir, "%s", s_ini);
    { char *b = strrchr(dir, '\\'); if (b) *b = 0; }
    snprintf(dir + strlen(dir), sizeof dir - strlen(dir), "\\voice");
    CreateDirectoryA(dir, NULL);
    snprintf(out, sizeof out, "%s\\suzy-%u.wav", dir, c->off);
    if (GetFileAttributesA(out) == INVALID_FILE_ATTRIBUTES && !suzy_wav(c, out)) return NULL;
    if (nfl2k5_presentation_voice_play(SUZY_CH, out, 1.0f)) return NULL;
    MH_LOG("suzy: \"%s\" (%s)\n", c->text, out);
    return c->text;
}

/* the biggest play of the game in the group's terms: its length (yards), what it was */
static int big_play(const PostGame *p, const char **what)
{
    switch (p->group) {
    case W_QB: *what = p->v[3] > 0 ? "touchdown throw" : "completion"; return (int)p->v[5];
    case W_RB: *what = p->v[2] > 0 ? "touchdown run" : "run"; return (int)p->v[3];
    case W_WR: case W_TE: *what = p->v[2] > 0 ? "touchdown catch" : "catch"; return (int)p->v[3];
    default: *what = ""; return 0;
    }
}

/* the interview: one question for the game the MyPlayer just had */
static void interview_build(void)
{
    const PostGame *p = &s_w.pg;
    const double *v = p->v;
    const char *what = "";
    char q[200];
    int lng = big_play(p, &what), r = (int)(GetTickCount() / 7u) % 3;
    QA *a = &s_w.qa[0];
    s_w.nqa = 1;
    s_w.reporter = 0;
    s_suzy_praise = 0;
    if (lng >= 30 && what[0]) {
        static const char *const f[3] = { "That %d-yard %s changed the game. What got you going on that one?",
                                           "Walk me through the %d-yard %s. What did you see?",
                                           "The %d-yard %s had this crowd on its feet. What happened there?" };
        snprintf(q, sizeof q, f[r], lng, what);
        qa_set(a, q);
        s_suzy_praise = p->won >= 0;
        qa_add(a, "The line gave me all day. That one's on them.", 3, 5, 1, 0, 0);
        qa_add(a, "I saw it before the snap. I knew it was over.", -1, -2, 4, 3, 0);
        qa_add(a, "Great call by Coach. We set it up all game.", 5, 2, 0, 0, 0);
        qa_add(a, "That's what I do. Get used to it.", -3, -3, 6, 4, 0);
    } else if (p->won > 0 && ((p->group == W_QB && v[3] >= 2) || ((p->group == W_RB || p->group == W_WR || p->group == W_TE) && v[1] >= 90) ||
                              (p->group >= W_DL && p->group <= W_DB && (v[1] >= 1 || v[2] >= 1)))) {
        snprintf(q, sizeof q, "Big day for you in a %d-%d win. Was this your best game?", p->us, p->them);
        qa_set(a, q);
        s_suzy_praise = 1;
        qa_add(a, "It's a team win. Everybody did their job.", 3, 5, 1, 0, 0);
        qa_add(a, "Best so far. There's more coming.", 0, 0, 4, 3, 0);
        qa_add(a, "I've been waiting for a day like this all year.", -1, 1, 3, 4, 0);
    } else if (p->won < 0 && ((p->group == W_QB && v[4] >= 2) || v[4] >= 2 || (p->group != W_QB && p->group <= W_TE && v[4] >= 1))) {
        snprintf(q, sizeof q, "Tough %d-%d loss, and the turnovers hurt. What went wrong?", p->us, p->them);
        qa_set(a, q);
        qa_add(a, "That's on me. I have to protect the ball.", 4, 4, 1, -2, 0);
        qa_add(a, "We all had a bad day. Not just me.", -3, -4, -1, 1, 0);
        qa_add(a, "No comment.", -2, -1, -4, 0, 0);
    } else if (p->won < 0) {
        snprintf(q, sizeof q, "%d-%d against %s. What do you take from this one?", p->us, p->them, p->opp);
        qa_set(a, q);
        qa_add(a, "We'll watch the film and get better. Simple.", 3, 3, 1, 0, 0);
        qa_add(a, "I need the ball more. I can change games.", -4, -3, 2, 2, 0);
        qa_add(a, "They were the better team today. Credit to them.", 1, 1, -1, -1, 0);
    } else {
        snprintf(q, sizeof q, "A %d-%d win over %s. How does it feel?", p->us, p->them, p->opp);
        qa_set(a, q);
        qa_add(a, "Great. A win is a win. On to next week.", 2, 2, 1, 1, 0);
        qa_add(a, "We made it closer than it should have been.", 3, 0, 0, -1, 0);
        qa_add(a, "Feels good. These fans were loud today.", 0, 1, 5, 2, 0);
    }
}

/* the press conference: three questions from a fictional outlet */
static void presser_build(void)
{
    const PostGame *p = &s_w.pg;
    char q[200], m[32];
    int r = 1 + (int)((GetTickCount() / 13u) % 4u);
    QA *a;
    s_w.reporter = r;
    s_w.nqa = 0;
    a = &s_w.qa[s_w.nqa++];
    if (p->won > 0) snprintf(q, sizeof q, "You beat %s %d-%d. How big was this win for the locker room?", p->opp, p->us, p->them);
    else if (p->won < 0) snprintf(q, sizeof q, "After a %d-%d loss to %s, is this team in trouble?", p->us, p->them, p->opp);
    else snprintf(q, sizeof q, "A %d-%d tie with %s. How do you feel walking out of here?", p->us, p->them, p->opp);
    qa_set(a, q);
    qa_add(a, "This group sticks together. That's what matters.", 2, 5, 1, 0, 0);
    qa_add(a, "Ask the coaches. I just play.", -4, -1, -2, 1, 0);
    qa_add(a, p->won > 0 ? "We can beat anybody. Write that down." : "We're fine. One game doesn't define us.", -1, 2, 4, 2, 0);
    /* the second: the MyPlayer's own game */
    a = &s_w.qa[s_w.nqa++];
    {
        const double *v = p->v;
        switch (p->group) {
        case W_QB: snprintf(q, sizeof q, "%.0f of %.0f for %.0f yards, %.0f touchdown%s and %.0f pick%s. Grade your day.", v[0], v[1], v[2], v[3],
                            v[3] == 1 ? "" : "s", v[4], v[4] == 1 ? "" : "s"); break;
        case W_RB: snprintf(q, sizeof q, "%.0f carries for %.0f yards. Were the holes there today?", v[0], v[1]); break;
        case W_WR: case W_TE: snprintf(q, sizeof q, "%.0f catches for %.0f yards. Are you getting enough targets?", v[0], v[1]); break;
        case W_OL: snprintf(q, sizeof q, "The line gave up %.0f sacks today. What happened up front?", v[4]); break;
        case W_K: snprintf(q, sizeof q, "%.0f of %.0f on field goals. How was the footing out there?", v[0], v[1]); break;
        case W_P: snprintf(q, sizeof q, "%.0f punts, %.0f inside the twenty. Talk about the field position battle.", v[0], v[2]); break;
        default: snprintf(q, sizeof q, "%.0f tackles and %.1f sacks today. What was working for you?", v[0], v[1]); break;
        }
    }
    qa_set(a, q);
    qa_add(a, "I left plays out there. I'll be better next week.", 4, 2, 0, -1, 0);
    qa_add(a, "I want more. Feed me and we win.", -4, -3, 3, 3, 0);
    qa_add(a, "The film will tell me. I'm always learning.", 3, 1, 0, 0, 1);
    /* the third: the career (trade talk, contract, the next week) */
    a = &s_w.qa[s_w.nqa++];
    money(s_c.salary, m, sizeof m);
    if (s_c.agent_req == 2)
        qa_set(a, "There are reports your agent is shopping you. Do you want out?"),
        qa_add(a, "I'm focused on this team. That's it.", 3, 3, 1, -2, 0),
        qa_add(a, "My agent speaks for me. Ask him.", -3, -4, -2, 2, 0),
        qa_add(a, "I want to win. If that's here, great.", 0, -1, 1, 1, 0);
    else if (s_c.meter[M_HAPPY] < 35)
        qa_set(a, "You haven't looked happy lately. What's going on?"),
        qa_add(a, "Everything's fine. Just locked in.", 1, 1, 0, 2, 0),
        qa_add(a, "I want a bigger role. Everybody knows that.", -4, -2, 1, 3, 0),
        qa_add(a, "Some things need to change. Leave it there.", -3, -3, -1, 1, 0);
    else
        snprintf(q, sizeof q, "You're on %s a year. Are you worth it?", m),
        qa_set(a, q),
        qa_add(a, "Every penny. And I'll prove it every Sunday.", -1, 0, 4, 3, 0),
        qa_add(a, "Money isn't why I play. Winning is.", 3, 4, 2, 0, 0),
        qa_add(a, "That's a question for the front office.", -1, -1, -2, 0, 0);
    rivals_presser_add();                                /* a question about a rival from this game, if there is one */
    fprintf(stderr, "[MCHOME] press conference: %s (%s), %d questions\n", k_reporters[r][0], k_reporters[r][1], s_w.nqa);
}

static void postgame_answer(int pick)
{
    const QA *a = &s_w.qa[s_w.qi];
    int m;
    for (m = 0; m < METERS; m++) { s_w.delta[m] = a->d[pick][m]; s_w.sum[m] += a->d[pick][m]; meter_add(m, a->d[pick][m]); }
    if (a->bonus[pick]) { s_c.sp += a->bonus[pick]; s_c.sp_total += a->bonus[pick]; }
    week_flag_set(s_w.pg.place, WF_POSTGAME);              /* this game's interview and presser have given their changes */
    if (s_w.panel == P_PRESSER) rivals_presser_answered(s_w.qi, pick);
    {   /* the feed: the most newsworthy answer of the day is quoted when the presser ends */
        const char *topic = NULL;
        if (s_w.panel == P_PRESSER && s_w.qi == 1) topic = "on his own game";
        else if (s_w.panel == P_PRESSER && s_w.qi == 2)
            topic = s_c.agent_req == 2 ? "on the trade talk" : s_c.meter[M_HAPPY] < 35 ? "on his role" : "on his contract";
        else if (s_w.panel == P_PRESSER && s_w.qi >= 3) topic = "on his rival";
        so_press_answer(topic, a->a[pick], a->d[pick][0], a->d[pick][2]);
    }
    career_save();
    call_line(2 + (s_w.panel == P_PRESSER), "answer", a->a[pick]);
    fprintf(stderr, "[MCHOME] %s answer \"%s\": coach %+d team %+d fans %+d happy %+d, bonus %d -> %d/%d/%d/%d\n",
            s_w.panel == P_PRESSER ? "press" : "interview", a->a[pick], a->d[pick][0], a->d[pick][1], a->d[pick][2], a->d[pick][3],
            a->bonus[pick], s_c.meter[0], s_c.meter[1], s_c.meter[2], s_c.meter[3]);
}

/* ---- the Film Room ---------------------------------------------------------------------------- */
static void film_add(const char *q, const char *right, const char *w1, const char *w2, const char *w3)
{
    QA *a;
    const char *opts[4];
    int k, at;
    if (s_w.nfilm >= 5 || !right || !right[0]) return;
    a = &s_w.film[s_w.nfilm++];
    qa_set(a, q);
    at = (int)((GetTickCount() >> 4) + (unsigned)s_w.nfilm * 7u) % 4;
    opts[0] = w1; opts[1] = w2; opts[2] = w3;
    for (k = 0; k < 4; k++) {
        const char *o = k == at ? right : opts[k < at ? k : k - 1];
        snprintf(a->a[k], sizeof a->a[0], "%s", o && o[0] ? o : "None of them");
    }
    a->na = 4;
    a->bonus[at] = 1;                       /* the right answer */
}

static void player_name(uint32_t p, char *b, size_t n)
{
    char f[32], l[32];
    rec_name(p, 0x10, f, sizeof f);
    rec_name(p, 0x14, l, sizeof l);
    snprintf(b, n, "%s %s", f, l);
}

/* A team's head coach as the phone names him: the coach record, unless SOFTDRINK's 2026 table
 * (SD_COACHES, see coach_resolve) names someone else for that club. */
static void coach_of(uint32_t slot, char *out, size_t n)
{
    uint32_t co = res_ptr(slot + 0x14Cu), r = MEM32(0x00B72918u), k;
    char cf[32] = "", cl[32] = "", pack[32] = "";
    int index = -1;
    out[0] = 0;
    if (co) { rec_name(co, 0x00, cf, sizeof cf); rec_name(co, 0x04, cl, sizeof cl); }
    if (r >= 0x10000u && r < 0x04000000u && slot >= MEM32(r + 0x1Cu) && (slot - MEM32(r + 0x1Cu)) % 0x1F4u == 0)
        index = (int)((slot - MEM32(r + 0x1Cu)) / 0x1F4u);
    for (k = 0; index >= 0 && k < SD_COACHES_N; k++) {
        uint32_t e = SD_COACHES + k * 0x2Cu;
        uint16_t c0 = MEM16(e + 0x10u);
        if (c0 < 'A' || c0 > 'Z') break;
        if (MEM16(e + 0x08u) != (uint32_t)index || MEM16(e + 0x0Au) != MEM16(slot + 0x118u) || MEM32(slot + 0x128u)) continue;
        wtoa(e + 0x10u, pack, sizeof pack);
        break;
    }
    if (pack[0]) { const char *sp = strchr(pack, ' '); if (sp && _stricmp(sp + 1, cl)) { snprintf(cl, sizeof cl, "%s", sp + 1); cf[0] = 0; } }
    if (cl[0]) snprintf(out, n, "%s%s%s", cf, cf[0] ? " " : "", cl);
}

static int film_build(void)
{
    uint32_t rec = me_rec(), my, opp = 0;
    int idx = -1, mi, oi = -1, week = (int)MEM32(0x00E576B4u), w, home = 0, lw = -1, lslot = -1, lhome = 0, lopp = -1, k;
    char on[48], b[160];
    s_w.nfilm = 0; s_w.film_right = 0; s_w.film_src[0] = 0;
    if (!rec) return 0;
    my = my_team(rec, &idx);
    mi = grid_index_of(my);
    if (mi < 0 || week < 0 || week > 21) { fprintf(stderr, "[MCHOME] film: no schedule (team %d, week %d)\n", mi, week); return 0; }
    for (w = week; w < 21 && oi < 0; w++) {             /* the next game not played yet (the league week can lag behind the schedule) */
        int s = grid_find(w, mi, &home, &oi);
        if (s < 0 || MEM8(GRID + ((uint32_t)w * 17u + (uint32_t)s) * 8u) == 3) oi = -1;
    }
    opp = grid_team(oi);
    if (!opp) { fprintf(stderr, "[MCHOME] film: no next opponent from week %d\n", week); return 0; }
    team_label(opp, on, sizeof on);
    rivals_film_question(oi);                            /* rivalry week: a question about the rival first */
    for (w = week - 1; w >= 0 && lw < 0; w--) {
        int s = grid_find(w, oi, &lhome, &lopp);
        if (s >= 0 && MEM8(GRID + ((uint32_t)w * 17u + (uint32_t)s) * 8u) == 3) { lw = w; lslot = s; }
    }
    {   /* Q1: their last game */
        if (lw >= 0) {
            int us = grid_score(lw, lslot, lhome), them = grid_score(lw, lslot, !lhome), best = 0, bq = 0;
            char other[48], r1[32], r2[32], r3[32], r4[32];
            team_label(grid_team(lopp), other, sizeof other);
            snprintf(b, sizeof b, "Week %d: %s played %s. What was the final?", lw + 1, on, other);
            snprintf(r1, sizeof r1, "%d-%d %s", us > them ? us : them, us > them ? them : us, us > them ? "win" : us < them ? "loss" : "tie");
            snprintf(r2, sizeof r2, "%d-%d %s", (us > them ? us : them) + 7, us > them ? them : us, us > them ? "win" : "loss");
            snprintf(r3, sizeof r3, "%d-%d %s", us > them ? us : them, (us > them ? them : us) + 3, us < them ? "win" : "loss");
            snprintf(r4, sizeof r4, "%d-%d %s", (us > them ? us : them) + 3, (us > them ? them : us) + 10, us > them ? "loss" : "win");
            film_add(b, r1, r2, r3, r4);
            for (k = 0; k < 4; k++) {
                uint32_t c = GRID_PTS + ((uint32_t)lw * 17u + (uint32_t)lslot) * 10u + (lhome ? 0u : 5u);
                if (MEM8(c + (uint32_t)k) > best) { best = MEM8(c + (uint32_t)k); bq = k; }
            }
            if (best > 0) {
                static const char *const qn[4] = { "1st quarter", "2nd quarter", "3rd quarter", "4th quarter" };
                snprintf(b, sizeof b, "In that game, when did %s score the most (%d point%s)?", on, best, best == 1 ? "" : "s");
                film_add(b, qn[bq], qn[(bq + 1) % 4], qn[(bq + 2) % 4], qn[(bq + 3) % 4]);
            }
            snprintf(s_w.film_src, sizeof s_w.film_src, "%s: their week %d game, roster and season stats.", on, lw + 1);
        } else snprintf(s_w.film_src, sizeof s_w.film_src, "No game film of %s yet: built from their roster.", on);
    }
    {   /* Q3..: their roster. The Mike (starting middle linebacker), the starting QB, the leading rusher */
        uint32_t cnt = MEM8(opp + 0x11Cu), i, mike = 0, qb = 0, rb = 0, lb[3] = { 0, 0, 0 };
        double best_ry = -1;
        int nlb = 0;
        char right[48], w1[48], w2[48], w3[48];
        for (i = 0; i < cnt && i < 65; i++) {
            uint32_t pl = res_ptr(opp + 4u * i);
            int rank, st;
            unsigned pos;
            double ry = 0;
            if (!pl) continue;
            pos = MEM8(pl + 0x35u);
            st = rec_starter_in(opp, pl, &rank);
            if (pos == 11 && st && !mike) mike = pl;
            if ((pos == 10 || pos == 11) && nlb < 3 && pl != mike) lb[nlb++] = pl;
            if (pos == 0 && st && !qb) qb = pl;
            if ((pos == 7 || pos == 8) && nfl2k5_guest_player_stat_scope(pl, S_RYD, 11, &ry) && ry > best_ry) { best_ry = ry; rb = pl; }
        }
        if (!mike && nlb) { mike = lb[0]; lb[0] = lb[nlb > 1 ? 1 : 0]; }
        if (mike && nlb >= 2) {
            player_name(mike, right, sizeof right); player_name(lb[0], w1, sizeof w1); player_name(lb[1], w2, sizeof w2);
            if (qb) player_name(qb, w3, sizeof w3); else snprintf(w3, sizeof w3, "Nobody: they play a 4-4");
            snprintf(b, sizeof b, "Who lines up at Mike linebacker for %s?", on);
            film_add(b, right, w1, w2, w3);
        }
        {   /* the depth chart: their starting QB and their first receiver, against others of theirs */
            uint32_t qbs[4] = { 0, 0, 0, 0 }, wrs[4] = { 0, 0, 0, 0 }, i2;
            int nq = 0, nw = 0;
            for (i2 = 0; i2 < cnt && i2 < 65; i2++) {
                uint32_t pl = res_ptr(opp + 4u * i2);
                if (!pl) continue;
                if (MEM8(pl + 0x35u) == 0 && nq < 4) qbs[nq++] = pl;            /* in depth order */
                if (MEM8(pl + 0x35u) == 3 && nw < 4) wrs[nw++] = pl;
            }
            if (nq >= 2 && nw >= 2) {
                char r[48], a1[48], a2[48], a3[48];
                player_name(qbs[0], r, sizeof r); player_name(qbs[1], a1, sizeof a1);
                player_name(wrs[0], a2, sizeof a2); player_name(nq > 2 ? qbs[2] : wrs[1], a3, sizeof a3);
                snprintf(b, sizeof b, "Who starts at quarterback for %s?", on);
                film_add(b, r, a1, a2, a3);
            }
            if (nw >= 3) {
                char r[48], a1[48], a2[48], a3[48];
                player_name(wrs[0], r, sizeof r); player_name(wrs[1], a1, sizeof a1); player_name(wrs[2], a2, sizeof a2);
                player_name(nw > 3 ? wrs[3] : (rb ? rb : qbs[0]), a3, sizeof a3);
                snprintf(b, sizeof b, "Their number one receiver on the depth chart?");
                film_add(b, r, a1, a2, a3);
            }
        }
        {   /* their head coach (the team's coach record) */
            char r[64];
            coach_of(opp, r, sizeof r);
            if (r[0]) {
                static const char *const decoy[] = { "Dale Prescott", "Ron Whitaker", "Gil Navarro", "Hank Odom", "Lou Brannigan" };
                int k0 = (int)(GetTickCount() / 97u) % 5;
                snprintf(b, sizeof b, "Who coaches %s?", on);
                film_add(b, r, decoy[k0], decoy[(k0 + 1) % 5], decoy[(k0 + 2) % 5]);
            }
        }
        if (qb) {
            double att = 0, cmp = 0, yd = 0;
            nfl2k5_guest_player_stat_scope(qb, S_ATT, 11, &att);
            nfl2k5_guest_player_stat_scope(qb, S_CMP, 11, &cmp);
            nfl2k5_guest_player_stat_scope(qb, S_PYD, 11, &yd);
            player_name(qb, right, sizeof right);
            if (att >= 1) {
                int pct = (int)(100.0 * cmp / att + 0.5);
                snprintf(b, sizeof b, "%s's starter %s: what is his completion rate this season?", on, right);
                snprintf(right, sizeof right, "%d%%", pct);
                snprintf(w1, sizeof w1, "%d%%", pct + 9); snprintf(w2, sizeof w2, "%d%%", pct - 8 > 30 ? pct - 8 : pct + 15);
                snprintf(w3, sizeof w3, "%d%%", pct + 4);
                film_add(b, right, w1, w2, w3);
            }
        }
        if (rb && best_ry > 0) {
            char nm[48];
            player_name(rb, nm, sizeof nm);
            snprintf(b, sizeof b, "Who leads %s in rushing this season (%.0f yards)?", on, best_ry);
            snprintf(w1, sizeof w1, "%s", "");
            {
                uint32_t i2;
                int n = 0;
                char alt[3][48] = { "", "", "" };
                for (i2 = 0; i2 < cnt && i2 < 65 && n < 3; i2++) {
                    uint32_t pl = res_ptr(opp + 4u * i2);
                    unsigned pos;
                    if (!pl || pl == rb) continue;
                    pos = MEM8(pl + 0x35u);
                    if (pos == 7 || pos == 8 || pos == 3 || pos == 0) player_name(pl, alt[n++], sizeof alt[0]);
                }
                film_add(b, nm, alt[0], alt[1], alt[2]);
            }
        }
    }
    fprintf(stderr, "[MCHOME] film room: next opponent %s (team %d), last game week %d, %d questions\n", on, oi, lw + 1, s_w.nfilm);
    return s_w.nfilm;
}

/* ---- panels: input ---------------------------------------------------------------------------- */
static int upg_list(int out[8])
{
    int g = my_group(), n = 0, k;
    for (k = 0; k < 8 && k_upg[g][k] >= 0; k++) out[n++] = k_upg[g][k];
    return n;
}

static void panel_open(int p)
{
    s_w.panel = p; s_w.pick = 0; s_w.top = 0; s_w.phase = 0; s_w.t = 0.0f; s_w.msg[0] = 0; s_w.done = 0;
    if (p == P_INTERVIEW || p == P_PRESSER) { s_w.qi = 0; s_w.chosen = -1; memset(s_w.delta, 0, sizeof s_w.delta); }
    if (p == P_INTERVIEW) { memset(s_w.sum, 0, sizeof s_w.sum); interview_build(); s_suzy_bye = NULL; s_suzy_praise_said = NULL; s_suzy_due = s_suzy_praise; }
    if (p == P_INTERVIEW) press_preload();
    if (p == P_PRESSER) { presser_build(); press_preload(); }
    if (p == P_SOCIAL) so_panel_opened();            /* the newest post on top; opening it is reading it */
    if (p == P_FILM) { s_w.qi = 0; s_w.chosen = -1; if (!film_build()) snprintf(s_w.msg, sizeof s_w.msg, "No film yet: the schedule is not set."); }
    if (p != P_NONE) MH_LOG("panel %d\n", p);
}

/* true: the panel took the frame */
static int panel_frame(uint32_t fsm)
{
    uint32_t edge;
    int n, i;
    if (!s_w.panel) return 0;
    s_w.t += frame_dt(fsm);
    s_h.anim += frame_dt(fsm);
    edge = pad_edges();
    if (week_talk() && press_waiting(fsm)) return 1;     /* fading out while the uniform loads: no input yet */
    if (s_w.panel == P_INTERVIEW && s_suzy_due && press_cover() < 0.6f) {    /* the picture is up: a big game, her own praise first */
        s_suzy_due = 0; s_w.t = 0.0f;
        s_suzy_praise_said = suzy_say(SZ_PRAISE);
    }
    switch (s_w.panel) {
    case P_STATUS:
        if (edge & (BTN_A | BTN_B)) { sound(SND_SELECT); s_w.panel = P_NONE; }
        break;
    case P_DRILLS: {
        int list[8];
        n = drills_for(my_group(), list, 8);
        if (n && (edge & BTN_DOWN)) { s_w.pick = (s_w.pick + 1) % n; sound(SND_CURSOR); }
        if (n && (edge & BTN_UP)) { s_w.pick = (s_w.pick + n - 1) % n; sound(SND_CURSOR); }
        if (edge & BTN_B) { sound(SND_SELECT); s_w.panel = P_NONE; }
        if (n && (edge & BTN_A)) {
            sound(SND_SELECT);
            if (s_c.dday >= DAYS) { snprintf(s_w.msg, sizeof s_w.msg, "Practice week is over. Play the game first."); break; }
            drill_start(fsm, list[s_w.pick]);
        }
        break; }
    case P_RESULT:
        if (edge & (BTN_A | BTN_B)) { sound(SND_SELECT); s_w.panel = P_NONE; s_w.armed = 0; }
        break;
    case P_UPGRADE: {
        int list[8];
        uint32_t rec = me_rec();
        n = upg_list(list);
        if (n && (edge & BTN_DOWN)) { s_w.pick = (s_w.pick + 1) % n; sound(SND_CURSOR); s_w.msg[0] = 0; }
        if (n && (edge & BTN_UP)) { s_w.pick = (s_w.pick + n - 1) % n; sound(SND_CURSOR); s_w.msg[0] = 0; }
        if (edge & BTN_B) { sound(SND_SELECT); s_w.panel = P_NONE; }
        if (n && rec && (edge & BTN_A)) {
            int a = list[s_w.pick], r = MEM8(rec + 0x36u + (uint32_t)a), c = upg_cost(r);
            if (r >= 99) { snprintf(s_w.msg, sizeof s_w.msg, "%s is maxed out.", k_rating[a]); sound(SND_CURSOR); }
            else if (s_c.sp < c) { snprintf(s_w.msg, sizeof s_w.msg, "Need %d point%s for +1 %s (you have %d).", c, c == 1 ? "" : "s", k_rating[a], s_c.sp); sound(SND_CURSOR); }
            else {
                MEM8(rec + 0x36u + (uint32_t)a) = (uint8_t)(r + 1);
                s_c.sp -= c; s_c.upg[a]++;
                career_save();
                snprintf(s_w.msg, sizeof s_w.msg, "%s %d -> %d  (-%d point%s)", k_rating[a], r, r + 1, c, c == 1 ? "" : "s");
                fprintf(stderr, "[MCHOME] upgrade %s %d -> %d for %d points (left %d), record %08X +%02X\n", k_rating[a], r, r + 1, c, s_c.sp, rec,
                        0x36 + a);
                so_rating(k_rating[a], r + 1);
                sound(SND_SELECT);
            }
        }
        break; }
    case P_SOCIAL:
        so_panel_frame(edge);
        break;
    case P_RIVALS:
    case P_TEXTS:
        rivals_panel_frame(edge);
        break;
    case P_FILM:
    case P_INTERVIEW:
    case P_PRESSER: {
        const QA *a = s_w.panel == P_FILM ? &s_w.film[s_w.qi] : &s_w.qa[s_w.qi];
        int total = s_w.panel == P_FILM ? s_w.nfilm : s_w.nqa;
        if (s_w.done || !total) {
            if (edge & (BTN_A | BTN_B)) {
                int was = s_w.panel;
                sound(SND_SELECT);
                s_w.panel = P_NONE;
                if (was == P_INTERVIEW) nfl2k5_presentation_voice_stop(SUZY_CH);
                if (was == P_INTERVIEW && s_w.pg.valid) panel_open(P_PRESSER);     /* the presser follows */
                else if (was == P_INTERVIEW) press_screen_close();
                else if (was == P_PRESSER) { s_c.pg_week = s_w.pg.week + 1; s_w.pg.valid = 0; career_save(); press_screen_close(); so_press_done(); }
            }
            break;
        }
        if (s_w.panel == P_FILM && (edge & BTN_B)) {   /* leave the quiz: nothing paid, it can be taken again */
            sound(SND_SELECT);
            fprintf(stderr, "[MCHOME] film room: left at question %d of %d (%d right so far), nothing paid\n", s_w.qi + 1, total, s_w.film_right);
            s_w.panel = P_NONE;
            break;
        }
        if (s_w.phase == 0) {                                /* the question types in */
            if (s_w.t > (s_w.panel == P_PRESSER ? (float)strlen(a->q) / 45.0f + 1.4f + (s_w.qi == 0 ? 3.5f : 0.0f) : s_w.panel == P_INTERVIEW && s_w.qi == 0 && s_suzy_praise_said ? 2.4f : 0.8f) || (edge & BTN_A)) {
                s_w.phase = 1; s_w.t = 0.0f; s_w.pick = 0;
                call_line(s_w.panel == P_FILM ? 4 : 2 + (s_w.panel == P_PRESSER), "question", a->q);
                edge &= ~BTN_A;
            }
            break;
        }
        if (s_w.phase == 1) {
            if (edge & BTN_DOWN) { s_w.pick = (s_w.pick + 1) % a->na; sound(SND_CURSOR); }
            if (edge & BTN_UP) { s_w.pick = (s_w.pick + a->na - 1) % a->na; sound(SND_CURSOR); }
            if (edge & BTN_A) {
                sound(SND_SELECT);
                s_w.chosen = s_w.pick;
                if (s_w.panel == P_FILM) {
                    if (a->bonus[s_w.pick]) s_w.film_right++;
                    fprintf(stderr, "[MCHOME] film question %d: \"%s\" -> %s\n", s_w.qi + 1, a->a[s_w.pick], a->bonus[s_w.pick] ? "right" : "wrong");
                } else postgame_answer(s_w.pick);
                s_w.phase = 2; s_w.t = 0.0f;
            }
            break;
        }
        if (edge & BTN_A) {                                  /* next question, or the end */
            sound(SND_SELECT);
            if (s_w.qi + 1 < total) { s_w.qi++; s_w.phase = 0; s_w.t = 0.0f; s_w.chosen = -1; memset(s_w.delta, 0, sizeof s_w.delta); }
            else {
                s_w.done = 1;
                if (s_w.panel == P_INTERVIEW) {              /* her sign-off, in her own voice when the disc has one that fits */
                    s_suzy_bye = suzy_say(SZ_BYE);
                }
                if (s_w.panel == P_FILM) {
                    int pts = s_w.film_right >= total ? 2 : s_w.film_right * 2 >= total ? 1 : 0;
                    s_c.film_week = season_week() + 1;
                    s_c.dflags |= WF_FILM;                   /* this week's record: taken (career_save writes it) */
                    s_c.sp += pts; s_c.sp_total += pts;
                    if (pts) meter_add(M_COACH, s_w.film_right >= total ? 3 : 1);
                    career_save();
                    if (s_w.film_right >= total) so_film_perfect(total);
                    snprintf(s_w.msg, sizeof s_w.msg, "%d of %d right: +%d point%s%s", s_w.film_right, total, pts, pts == 1 ? "" : "s",
                             pts ? ", and the coaches noticed" : "");
                    fprintf(stderr, "[MCHOME] film room: %d/%d right, +%d points, coach trust %d\n", s_w.film_right, total, pts, s_c.meter[M_COACH]);
                }
            }
        }
        break; }
    }
    (void)i;
    return 1;
}

/* ---- the stages: a press room and a sideline, drawn by the host renderer -------------------
 * Built from boxes and one generated texture (a step-and-repeat of a generic shield and a
 * football, no real league or sponsor marks), in the host scene's metres. The 2D panels go on
 * top. Without the host renderer (Linux/Android today) the panels draw their own flat stage. */
enum { STG_NONE, STG_SIDELINE, STG_PRESS };
static int s_press_pushed;                          /* the press screen (his model) is up */
/* the two talks after a game, on the press screen: the sideline interview and the press conference */
static int week_talk(void) { return s_w.panel == P_PRESSER || s_w.panel == P_INTERVIEW; }
static XboxHostScene s_stage;
static int s_stage_kind, s_backdrop_mesh = -2;

static void stage_box(float x0, float y0, float z0, float x1, float y1, float z1, uint32_t rgb, uint32_t mat)
{
    XboxHostBox *b;
    if (s_stage.nbox >= XBOX_HOSTSCENE_BOXES) return;
    b = &s_stage.box[s_stage.nbox++];
    b->lo[0] = x0; b->lo[1] = y0; b->lo[2] = z0; b->hi[0] = x1; b->hi[1] = y1; b->hi[2] = z1; b->rgb = rgb; b->mat = mat;
}

/* The MyPlayer's team colours: the front end's table at 0x4E7FE0 (80 entries of 0x1C: +0 the team
 * code string, +8 primary, +0x0C secondary, ARGB), matched on the team's asset code (team +0x10C);
 * docs in nfl2k5_team_files.c. Navy and red when the team is not found. */
static void team_colours(uint32_t *pri, uint32_t *sec)
{
    uint32_t rec = me_rec(), slot, code, k;
    int idx = -1;
    *pri = 0xFF14285Au; *sec = 0xFFC8202Cu;
    if (!rec || !(slot = my_team(rec, &idx)) || !(code = res_ptr(slot + 0x10Cu))) return;
    for (k = 0; k < 80; k++) {
        uint32_t e = 0x004E7FE0u + k * 0x1Cu, w = MEM32(e), i;
        if (w < 0x10000u || w >= 0x04000000u) continue;
        for (i = 0; i < 8; i++) { uint16_t c1 = MEM16(w + 2u * i), c2 = MEM16(code + 2u * i); if (c1 != c2) break; if (!c1) { i = 99; break; } }
        if (i != 99) continue;
        *pri = MEM32(e + 8u) | 0xFF000000u; *sec = MEM32(e + 0x0Cu) | 0xFF000000u;
        return;
    }
}
static uint32_t abgr(uint32_t argb) { return 0xFF000000u | ((argb & 0xFFu) << 16) | (argb & 0xFF00u) | ((argb >> 16) & 0xFFu); }
static uint32_t shade(uint32_t argb, float k)
{
    uint32_t r = (uint32_t)fminf(255.0f, ((argb >> 16) & 0xFF) * k), g = (uint32_t)fminf(255.0f, ((argb >> 8) & 0xFF) * k), b = (uint32_t)fminf(255.0f, (argb & 0xFF) * k);
    return 0xFF000000u | (r << 16) | (g << 8) | b;
}

/* the backdrop's texture: 1024 x 512, 8 x 8 tiles; a generic shield and a football in the team's
 * colours (no real league or sponsor marks); one per team colour pair, made once */
/* ---- the team's own logo for the step-and-repeat ---------------------------------------- *
 * The logo the game's menus show (logos.iff, ctx L"LOGOS", TXTR "logo_<code>_0", the one the
 * coach call shows), read from guest memory when the press conference opens: an Xbox texture
 * (+4 pixels, +8 palette, +0xC format, +0x10 size), decoded here to RGBA (R in the low byte).
 * Nothing is written to disk. */
#define LOGO_MAX 256
static uint32_t s_logo[LOGO_MAX * LOGO_MAX];
static int s_logo_w, s_logo_h, s_logo_ok, s_logo_bx, s_logo_by, s_logo_bw, s_logo_bh;   /* bx..: the drawn part (alpha) */
static uint32_t s_logo_tries;
static uint32_t gphys(uint32_t a) { a &= 0x7FFFFFFFu; return a >= 0x10000u && a < 0x04000000u ? a : 0; }
static void g565(uint32_t v, uint8_t *o) { o[0] = (uint8_t)((v >> 11 & 31) * 255 / 31); o[1] = (uint8_t)((v >> 5 & 63) * 255 / 63); o[2] = (uint8_t)((v & 31) * 255 / 31); }
static uint32_t swz(int x, int y, int w, int h)
{   /* the Morton index of (x, y) in a w x h swizzled texture (bits interleaved while both run) */
    uint32_t r = 0, bit = 1;
    int d;
    for (d = 1; d < w || d < h; d <<= 1) {
        if (d < w) { if (x & d) r |= bit; bit <<= 1; }
        if (d < h) { if (y & d) r |= bit; bit <<= 1; }
    }
    return r;
}
static int guest_tex_rgba(uint32_t tx, uint32_t *out, int maxw, int maxh, int *pw, int *ph)
{
    uint32_t pix, pal, fmt, sz, code;
    int w, h, x, y, step;
    if (!((tx >= 0x10000u && tx < 0x04000000u) || (tx >= 0x80010000u && tx < 0x84000000u))) return 0;
    pix = (MEM32(tx + 4u) & 0x7FFFFFFFu) | (tx & 0x80000000u); pal = (MEM32(tx + 8u) & 0x7FFFFFFFu) | (tx & 0x80000000u);   /* in the texture's own window */ fmt = MEM32(tx + 0xCu); sz = MEM32(tx + 0x10u);
    code = fmt >> 8 & 0xFFu;
    if (!sz) { w = 1 << (fmt >> 20 & 15); h = 1 << (fmt >> 24 & 15); }
    else { w = (int)(sz & 0xFFFu) + 1; h = (int)(sz >> 12 & 0xFFFu) + 1; }
    fprintf(stderr, "[MCHOME] logo texture %08X: format %02X, %d x %d, pixels %08X\n", tx, code, w, h, pix);
    if (!pix || w <= 0 || h <= 0 || w > 2048 || h > 2048) return 0;
    step = 1;
    while (w / step > maxw || h / step > maxh) step <<= 1;
    *pw = w / step; *ph = h / step;
    for (y = 0; y < *ph; y++)
        for (x = 0; x < *pw; x++) {
            int sx = x * step, sy = y * step;
            uint8_t o[4] = { 0, 0, 0, 255 };
            if (code == 0x06 || code == 0x07 || code == 0x12 || code == 0x1E) {        /* A8R8G8B8 / X8R8G8B8, swizzled or linear */
                uint32_t i = (code == 0x12 || code == 0x1E) ? (uint32_t)(sy * w + sx) : swz(sx, sy, w, h);
                uint32_t c = MEM32(pix + i * 4u);
                o[0] = (uint8_t)(c >> 16); o[1] = (uint8_t)(c >> 8); o[2] = (uint8_t)c; o[3] = code == 0x07 || code == 0x1E ? 255 : (uint8_t)(c >> 24);
            } else if (code == 0x04 || code == 0x05 || code == 0x02 || code == 0x11 || code == 0x1D) {   /* 16-bit */
                uint32_t i = (code == 0x11 || code == 0x1D) ? (uint32_t)(sy * w + sx) : swz(sx, sy, w, h);
                uint32_t c = MEM16(pix + i * 2u);
                if (code == 0x05 || code == 0x11) g565(c, o);
                else if (code == 0x02) { o[0] = (uint8_t)((c >> 10 & 31) * 255 / 31); o[1] = (uint8_t)((c >> 5 & 31) * 255 / 31); o[2] = (uint8_t)((c & 31) * 255 / 31); o[3] = c & 0x8000u ? 255 : 0; }
                else { o[0] = (uint8_t)((c >> 8 & 15) * 17); o[1] = (uint8_t)((c >> 4 & 15) * 17); o[2] = (uint8_t)((c & 15) * 17); o[3] = (uint8_t)((c >> 12) * 17); }
            } else if (code == 0x0B) {                                                   /* P8: the palette object's data at +4 */
                uint32_t pd = (pal >= 0x10000u && pal < 0x04000000u) || (pal >= 0x80010000u && pal < 0x84000000u) ? pal : 0, c;   /* the IFF texture's +8: its palette's data (here right after the pixels) */
                if (!pd) { static int told; if (!told++) fprintf(stderr, "[MCHOME] logo palette %08X: no data\n", pal); }
                if (!pd) return 0;
                c = MEM32(pd + 4u * MEM8(pix + swz(sx, sy, w, h)));
                o[0] = (uint8_t)(c >> 16); o[1] = (uint8_t)(c >> 8); o[2] = (uint8_t)c; o[3] = (uint8_t)(c >> 24);
            } else if (code == 0x0C || code == 0x0E || code == 0x0F) {                   /* DXT1 / 3 / 5 */
                int bs = code == 0x0C ? 8 : 16, bw = (w + 3) / 4, k = (sy & 3) * 4 + (sx & 3);
                uint32_t blk = pix + (uint32_t)(((sy / 4) * bw + sx / 4) * bs), cb = blk + (uint32_t)(bs - 8);
                uint32_t c0 = MEM16(cb), c1 = MEM16(cb + 2u), sel = MEM32(cb + 4u) >> (2 * k) & 3u;
                uint8_t a[4], b[4];
                int j;
                g565(c0, a); g565(c1, b);
                if (sel == 0) memcpy(o, a, 3);
                else if (sel == 1) memcpy(o, b, 3);
                else if (c0 > c1 || bs == 16) for (j = 0; j < 3; j++) o[j] = (uint8_t)(sel == 2 ? (2 * a[j] + b[j]) / 3 : (a[j] + 2 * b[j]) / 3);
                else if (sel == 2) for (j = 0; j < 3; j++) o[j] = (uint8_t)((a[j] + b[j]) / 2);
                else o[3] = 0;
                if (code == 0x0E) o[3] = (uint8_t)(((MEM8(blk + (uint32_t)(k / 2)) >> (4 * (k & 1))) & 15) * 17);
                if (code == 0x0F) {
                    uint32_t a0 = MEM8(blk), a1 = MEM8(blk + 1u), idx, bits = 0, hi;
                    uint64_t all;
                    for (j = 0; j < 4; j++) bits |= (uint32_t)MEM8(blk + 2u + (uint32_t)j) << (8 * j);
                    hi = (uint32_t)MEM8(blk + 6u) | (uint32_t)MEM8(blk + 7u) << 8;
                    all = (uint64_t)bits | (uint64_t)hi << 32;
                    idx = (uint32_t)(all >> (3 * k) & 7u);
                    if (idx == 0) o[3] = (uint8_t)a0; else if (idx == 1) o[3] = (uint8_t)a1;
                    else if (a0 > a1) o[3] = (uint8_t)(((8 - idx) * a0 + (idx - 1) * a1) / 7);
                    else o[3] = idx == 6 ? 0 : idx == 7 ? 255 : (uint8_t)(((6 - idx) * a0 + (idx - 1) * a1) / 5);
                }
            } else {
                fprintf(stderr, "[MCHOME] logo texture format %02X not read\n", code);
                return 0;
            }
            out[y * *pw + x] = (uint32_t)o[0] | (uint32_t)o[1] << 8 | (uint32_t)o[2] << 16 | (uint32_t)o[3] << 24;
        }
    return 1;
}
/* Asked on each press-room frame until it is in (logos.iff streams: the first ask starts it);
 * 1 when it just arrived (the stage is built again with it). */
static int press_logo_poll(void)
{
    char code[16], b[32];
    int idx = -1;
    uint32_t rec = me_rec(), slot, tx;
    if (s_logo_ok || s_logo_tries > 600u || !rec) return 0;
    s_logo_tries++;
    slot = my_team(rec, &idx);
    if (!slot) return 0;
    wtoa(res_ptr(slot + 0x10Cu), code, sizeof code);
    if (!code[0]) return 0;
    snprintf(b, sizeof b, "logo_%s_0", code);
    tx = find_tex(0x00E6BFB8u, b);
    if (s_logo_tries == 1u || s_logo_tries == 300u) fprintf(stderr, "[MCHOME] press room: asking for the team's logo %s (ask %u): %08X\n", b, s_logo_tries, tx);
    if (!tx) return 0;
    if (!guest_tex_rgba(tx, s_logo, LOGO_MAX, LOGO_MAX, &s_logo_w, &s_logo_h)) { s_logo_tries = 601u; return 0; }
    s_logo_ok = 1;
    {   /* the drawn part: where alpha is over 1/8 */
        int x, y, x0 = s_logo_w, y0 = s_logo_h, x1 = -1, y1 = -1;
        for (y = 0; y < s_logo_h; y++)
            for (x = 0; x < s_logo_w; x++)
                if ((s_logo[y * s_logo_w + x] >> 24) > 32u) { if (x < x0) x0 = x; if (x > x1) x1 = x; if (y < y0) y0 = y; if (y > y1) y1 = y; }
        if (x1 < x0) { x0 = 0; y0 = 0; x1 = s_logo_w - 1; y1 = s_logo_h - 1; }
        s_logo_bx = x0; s_logo_by = y0; s_logo_bw = x1 - x0 + 1; s_logo_bh = y1 - y0 + 1;
    }
    fprintf(stderr, "[MCHOME] press room: the team's logo %s in after %u asks (%d x %d)\n", b, s_logo_tries, s_logo_w, s_logo_h);
    return 1;
}

static int backdrop_mesh(uint32_t pri, uint32_t sec)
{
    static uint32_t px[1024 * 512];
    static struct { uint32_t pri, sec; int mesh, logo; } made[4];
    static int nmade;
    uint32_t bg = abgr(shade(pri, 0.55f)), band = abgr(sec), body = abgr(pri), white = 0xFFF0F0F0u;
    int x, y, k;
    float v[6 * 8];
    for (k = 0; k < nmade; k++) if (made[k].pri == pri && made[k].sec == sec && made[k].logo == s_logo_ok) return made[k].mesh;
    for (y = 0; y < 512; y++)
        for (x = 0; x < 1024; x++) {
            int tx = x % 128, ty = y % 64, row = y / 64, alt = ((x / 128) + row) & 1;
            float u = (tx - 64.0f) / 64.0f, w = (ty - 32.0f) / 32.0f;       /* -1..1 in the tile */
            uint32_t c = bg;
            if (!alt && s_logo_ok) {
                /* the team's logo, fitted into the tile (112 x 56) keeping its shape, over the cloth */
                float sc = fminf(116.0f / (float)s_logo_bw, 58.0f / (float)s_logo_bh);
                int lw = (int)((float)s_logo_bw * sc), lh = (int)((float)s_logo_bh * sc);
                int lx = tx - (128 - lw) / 2, ly = ty - (64 - lh) / 2;
                if (lx >= 0 && lx < lw && ly >= 0 && ly < lh) {
                    uint32_t s = s_logo[(s_logo_by + (int)((float)ly / sc)) * s_logo_w + s_logo_bx + (int)((float)(lw - 1 - lx) / sc)];   /* the cloth's texture runs right to left */
                    uint32_t a = s >> 24, ch, o = 0;
                    for (ch = 0; ch < 24; ch += 8) o |= ((((s >> ch) & 255u) * a + ((c >> ch) & 255u) * (255u - a)) / 255u) << ch;
                    c = 0xFF000000u | o;
                }
            } else if (!alt) {
                /* a shield: flat top, curved point at the bottom; a band in the second colour, white edge */
                float sw = 0.42f * (w < 0.2f ? 1.0f : sqrtf(fmaxf(0.0f, 1.0f - (w - 0.2f) / 0.75f)));
                float au = fabsf(u);
                if (w > -0.75f && w < 0.95f && au < sw) {
                    c = w < -0.15f ? band : body;
                    if (au > sw - 0.07f || w < -0.68f) c = white;
                    if (w > 0.05f && w < 0.6f && au < 0.05f + 0.25f * (w - 0.05f) && au > 0.25f * (w - 0.05f) - 0.05f) c = white;
                }
            } else {
                /* a football: a pointed ellipse with white laces */
                float e = (u * u) / (0.5f * 0.5f) + (w * w) / (0.36f * 0.36f) * (1.0f + 0.6f * fabsf(u));
                if (e < 1.0f) {
                    c = 0xFF1A3A7Au;                                         /* brown 7A3A1A */
                    if (fabsf(w) < 0.06f && fabsf(u) < 0.22f) c = white;
                    if (fabsf(u) < 0.2f && fmodf(fabsf(u) + 0.03f, 0.1f) < 0.04f && fabsf(w) < 0.16f) c = white;
                    if (fabsf(u) > 0.36f && fabsf(u) < 0.4f) c = white;
                }
            }
            px[y * 1024 + x] = c;
        }
    {   /* one quad, 7 x 3 m centred on x = 5, at z = 0.06, facing +z: two triangles (position, normal, uv) */
        static const float qd[6][4] = { { 0, 0, 0, 1 }, { 1, 0, 1, 1 }, { 1, 1, 1, 0 }, { 0, 0, 0, 1 }, { 1, 1, 1, 0 }, { 0, 1, 0, 0 } };
        int i;
        for (i = 0; i < 6; i++) {
            float *o = v + i * 8;
            o[0] = 1.5f + 7.0f * qd[i][0]; o[1] = 0.25f + 3.0f * qd[i][1]; o[2] = 0.06f;
            o[3] = 0; o[4] = 0; o[5] = 1; o[6] = qd[i][2] * 1.25f; o[7] = qd[i][3];
        }
    }
    k = xbox_HostMeshAdd(v, 6, px, 1024, 512, HS_MAT_FABRIC);
    if (nmade < 4) { made[nmade].pri = pri; made[nmade].sec = sec; made[nmade].mesh = k; made[nmade].logo = s_logo_ok; nmade++; }
    fprintf(stderr, "[MCHOME] press room backdrop %08X/%08X: mesh %d\n", pri, sec, k);
    return k;
}

/* People made of smooth parts: a unit sphere and a unit capsule (both 1 m across, centred on the
 * origin, the capsule along y), generated once per colour and placed scaled -- shaded by the host
 * renderer like any model, so they read as rounded figures rather than boxes. */
static int shape_mesh(int capsule, uint32_t rgb)
{
    static struct { uint32_t rgb; int capsule, id; } cache[64];
    static int n;
    enum { SEG = 14, RING = 10 };
    static float v[SEG * (RING + 2) * 6 * 8];
    uint32_t px[16];
    int i, j, k, nv = 0;
    for (i = 0; i < n; i++) if (cache[i].rgb == rgb && cache[i].capsule == capsule) return cache[i].id;
    if (n >= 64) return -1;
    for (i = 0; i < 16; i++) px[i] = abgr(0xFF000000u | rgb);
    /* a lat-long sphere of radius 0.5; the capsule pulls its two halves apart to 0.25 and squeezes the radius */
    for (j = 0; j < RING + 1; j++)
        for (i = 0; i < SEG; i++) {
            float th[2], ph[2], P[4][3], N[4][3];
            int c;
            th[0] = 3.14159265f * (float)j / (float)(RING + 1); th[1] = 3.14159265f * (float)(j + 1) / (float)(RING + 1);
            ph[0] = 6.2831853f * (float)i / (float)SEG; ph[1] = 6.2831853f * (float)(i + 1) / (float)SEG;
            for (c = 0; c < 4; c++) {
                float tt = th[c >> 1], pp = ph[(c == 1 || c == 2) ? 1 : 0];
                float nx = sinf(tt) * cosf(pp), ny = cosf(tt), nz = sinf(tt) * sinf(pp);
                N[c][0] = nx; N[c][1] = ny; N[c][2] = nz;
                if (capsule) { P[c][0] = 0.5f * nx; P[c][1] = 0.25f * ny + (ny >= 0.0f ? 0.25f : -0.25f); P[c][2] = 0.5f * nz; }
                else { P[c][0] = 0.5f * nx; P[c][1] = 0.5f * ny; P[c][2] = 0.5f * nz; }
            }
            {   /* two triangles: 0 1 2, 0 2 3 (outward winding, as the box faces) */
                static const int tri[6] = { 0, 2, 1, 0, 3, 2 };
                for (k = 0; k < 6; k++) {
                    float *o = v + (size_t)nv * 8;
                    int c2 = tri[k];
                    o[0] = P[c2][0]; o[1] = P[c2][1]; o[2] = P[c2][2];
                    o[3] = N[c2][0]; o[4] = N[c2][1]; o[5] = N[c2][2];
                    o[6] = 0.5f; o[7] = 0.5f;
                    nv++;
                }
            }
        }
    cache[n].rgb = rgb; cache[n].capsule = capsule;
    cache[n].id = xbox_HostMeshAdd(v, nv, px, 4, 4, HS_MAT_FABRIC);
    return cache[n++].id;
}

/* one part: a shape of size (sx, sy, sz) centred at (x, y, z); along_z lays a capsule along z */
static void part(int capsule, uint32_t rgb, float x, float y, float z, float sx, float sy, float sz, int along_z)
{
    XboxHostMeshInst *in;
    int id = shape_mesh(capsule, rgb & 0xFFFFFF);
    if (id < 0 || s_stage.nmesh >= XBOX_HOSTSCENE_MESHES) return;
    in = &s_stage.mesh[s_stage.nmesh++];
    memset(in, 0, sizeof *in);
    in->mesh = id;
    in->m[0] = sx;
    if (along_z) { in->m[6] = sy; in->m[9] = sz; }     /* local y -> z, local z -> y */
    else { in->m[5] = sy; in->m[10] = sz; }
    in->m[12] = x; in->m[13] = y; in->m[14] = z; in->m[15] = 1.0f;
}

/* A person: seated in a chair facing the stage (-z), or standing at the podium facing the
 * audience (+z). The chair is boxes; the body is smooth parts. Returns the first mesh instance of
 * the upper body (the breathing moves s_body0 .. s_body1). */
static int s_body0, s_body1;
static int person(float x, float z, int seated, int hand_up, uint32_t shirt, uint32_t pants, uint32_t skin, uint32_t hair)
{
    int first;
    if (seated) {
        stage_box(x - 0.24f, 0.42f, z - 0.20f, x + 0.24f, 0.47f, z + 0.24f, 0x1C1C22, HS_MAT_FABRIC);        /* the chair */
        stage_box(x - 0.24f, 0.47f, z + 0.20f, x + 0.24f, 0.98f, z + 0.25f, 0x1C1C22, HS_MAT_FABRIC);
        if (!shirt && !pants) return -1;                                                                        /* an empty chair */
        part(0, pants, x, 0.56f, z - 0.02f, 0.36f, 0.18f, 0.30f, 0);                                            /* hips */
        part(1, pants, x - 0.09f, 0.55f, z - 0.20f, 0.15f, 0.44f, 0.15f, 1);                                    /* thighs */
        part(1, pants, x + 0.09f, 0.55f, z - 0.20f, 0.15f, 0.44f, 0.15f, 1);
        part(1, pants, x - 0.09f, 0.27f, z - 0.39f, 0.12f, 0.52f, 0.12f, 0);                                    /* shins */
        part(1, pants, x + 0.09f, 0.27f, z - 0.39f, 0.12f, 0.52f, 0.12f, 0);
        first = s_stage.nmesh;
        part(1, shirt, x, 0.88f, z + 0.03f, 0.36f, 0.58f, 0.24f, 0);                                            /* torso */
        part(0, shirt, x, 1.07f, z + 0.03f, 0.46f, 0.16f, 0.26f, 0);                                            /* shoulders */
        part(1, shirt, x - 0.24f, 0.92f, z + 0.03f, 0.10f, 0.34f, 0.10f, 0);                                    /* arms */
        if (hand_up) {
            part(1, shirt, x + 0.24f, 1.30f, z + 0.01f, 0.10f, 0.50f, 0.10f, 0);
            part(0, skin, x + 0.24f, 1.59f, z + 0.0f, 0.09f, 0.11f, 0.08f, 0);
        } else {
            part(1, shirt, x + 0.24f, 0.92f, z + 0.03f, 0.10f, 0.34f, 0.10f, 0);
            part(0, skin, x, 0.66f, z - 0.24f, 0.24f, 0.07f, 0.10f, 0);                                         /* hands on the lap */
        }
        part(0, skin, x, 1.31f, z + 0.02f, 0.20f, 0.25f, 0.22f, 0);                                             /* head */
        part(0, hair, x, 1.38f, z + 0.05f, 0.21f, 0.17f, 0.22f, 0);
        return first;
    }
    /* standing behind the podium (legs hidden by it) */
    part(1, pants, x, 0.70f, z, 0.40f, 0.80f, 0.26f, 0);
    first = s_stage.nmesh;
    part(1, shirt, x, 1.24f, z, 0.46f, 0.66f, 0.30f, 0);                                                        /* jersey */
    part(0, shirt, x, 1.50f, z, 0.70f, 0.24f, 0.36f, 0);                                                        /* shoulder pads */
    part(1, shirt, x - 0.35f, 1.28f, z, 0.14f, 0.40f, 0.14f, 0);                                                /* sleeves */
    part(1, shirt, x + 0.35f, 1.28f, z, 0.14f, 0.40f, 0.14f, 0);
    part(1, pants, x - 0.35f, 1.13f, z, 0.145f, 0.05f, 0.145f, 0);                                              /* sleeve stripes */
    part(1, pants, x + 0.35f, 1.13f, z, 0.145f, 0.05f, 0.145f, 0);
    part(1, skin, x - 0.30f, 1.16f, z + 0.18f, 0.10f, 0.40f, 0.10f, 1);                                         /* forearms to the podium */
    part(1, skin, x + 0.30f, 1.16f, z + 0.18f, 0.10f, 0.40f, 0.10f, 1);
    part(1, skin, x, 1.66f, z, 0.13f, 0.16f, 0.13f, 0);                                                         /* neck */
    part(0, skin, x, 1.83f, z + 0.01f, 0.21f, 0.27f, 0.23f, 0);                                                 /* head */
    part(0, hair, x, 1.90f, z - 0.02f, 0.22f, 0.16f, 0.23f, 0);
    part(0, 0x101010, x - 0.045f, 1.85f, z + 0.115f, 0.035f, 0.022f, 0.012f, 0);                                /* eyes */
    part(0, 0x101010, x + 0.045f, 1.85f, z + 0.115f, 0.035f, 0.022f, 0.012f, 0);
    part(0, 0x5A2A2A, x, 1.745f, z + 0.11f, 0.06f, 0.014f, 0.012f, 0);                                          /* mouth */
    return first;
}

static float s_spot[3] = { 5.0f, 0.25f, 1.15f };          /* where he stands: the podium, or the sideline (the stage's origin) */
#define PODIUM_X s_spot[0]
#define PODIUM_Y s_spot[1]
#define PODIUM_Z s_spot[2]

/* The interview's stadium, read and made into meshes on a thread of its own while the home fades
 * to black (a quarter of a second or so). None (a disc or pack without that bundle, a game whose
 * stadium was not seen): the interview is held in the press room instead. */
#ifdef _WIN32
extern int mc_stadium_load(const char *code, char tod, char wx, const char *fans, int *ids, int max);   /* nfl2k5_mycareer_crib.cpp */
#else
static int mc_stadium_load(const char *code, char tod, char wx, const char *fans, int *ids, int max)
{ (void)code; (void)tod; (void)wx; (void)fans; (void)ids; (void)max; return 0; }
#endif
static struct { char code[16], fans[8], tod, wx; int ids[200]; volatile LONG n; HANDLE th; } s_stad;
static DWORD WINAPI stad_thread(LPVOID arg)
{
    int n = s_stad.code[0] ? mc_stadium_load(s_stad.code, s_stad.tod, s_stad.wx, s_stad.fans, s_stad.ids, (int)(sizeof s_stad.ids / sizeof s_stad.ids[0])) : 0;
    (void)arg;
    if (!n && s_stad.wx != 'd' && s_stad.code[0]) n = mc_stadium_load(s_stad.code, s_stad.tod, 'd', s_stad.fans, s_stad.ids, (int)(sizeof s_stad.ids / sizeof s_stad.ids[0]));
    InterlockedExchange(&s_stad.n, n);
    return 0;
}
static int stad_ready(void)
{
    if (!s_stad.th) return 1;
    if (WaitForSingleObject(s_stad.th, 0) != WAIT_OBJECT_0) return 0;
    CloseHandle(s_stad.th); s_stad.th = NULL;
    return 1;
}
static void stad_start(void)
{
    const char *e = getenv("NFL2K5_MC_HOME_STADIUM");      /* tests: "s26nd,26" = code, time, weather, fans */
    uint32_t rec = me_rec(), slot, st;
    int idx = -1;
    if (s_stad.th) { WaitForSingleObject(s_stad.th, INFINITE); CloseHandle(s_stad.th); s_stad.th = NULL; }
    s_stad.n = 0;
    snprintf(s_stad.code, sizeof s_stad.code, "%s", s_w.pg.stad); snprintf(s_stad.fans, sizeof s_stad.fans, "%s", s_w.pg.fans);
    s_stad.tod = s_w.pg.tod ? s_w.pg.tod : 'd'; s_stad.wx = s_w.pg.wx ? s_w.pg.wx : 'd';
    if (!s_stad.code[0] && rec && (slot = my_team(rec, &idx)) != 0) {      /* not seen: his own team's */
        st = res_ptr(slot + 0x114u);
        if (st) wtoa(res_ptr(st + 0x0Cu), s_stad.code, sizeof s_stad.code);
        wtoa(res_ptr(slot + 0x10Cu), s_stad.fans, sizeof s_stad.fans);
    }
    if (e && strlen(e) >= 5) {
        size_t k = strcspn(e, ",");
        if (k >= 3 && k < 16) {
            snprintf(s_stad.code, sizeof s_stad.code, "%.*s", (int)k - 2, e);
            s_stad.tod = e[k - 2]; s_stad.wx = e[k - 1];
            if (e[k]) snprintf(s_stad.fans, sizeof s_stad.fans, "%s", e + k + 1);
        }
    }
    s_stad.th = CreateThread(NULL, 0, stad_thread, NULL, 0, NULL);
    if (!s_stad.th) stad_thread(NULL);
    s_stage_kind = STG_NONE;
}

static int press_people(void);
static int press_seated(void);
static int rep_on(void);
static int rep_at(int r, int c);
static void stage_build(int kind)
{
    int i;
    if (s_stage_kind == kind) return;
    memset(&s_stage, 0, sizeof s_stage);
    s_stage.highlight = -1;
    s_stage_kind = kind;
    if (kind == STG_PRESS) {
        s_spot[0] = 5.0f; s_spot[1] = 0.25f; s_spot[2] = 1.15f;
        /* An NBA 2K-style press room, 10 x 8 m: the step-and-repeat on the back wall (z = 0), the stage
         * with the podium, a side table, three rows of reporters facing it, TV cameras on tripods at the
         * back, light stands. The player stands at the podium (x 5, z 1.25): a figure in the team's
         * colours for now (the game draws its player models only inside a match or on its own edit
         * pages); the camera cuts and the Q&A do not depend on it. */
        static const uint32_t k_shirt[6] = { 0x2A3A5A, 0x5A2A2A, 0x3A3A3A, 0x6A6A70, 0x24484A, 0x4A3A60 };
        static const uint32_t k_skin[4] = { 0xE0B898, 0xB07A54, 0x7A4E32, 0xF0CBAE };
        static const uint32_t k_hair[4] = { 0x2A1E16, 0x101010, 0x6A4A2A, 0x8A8070 };
        uint32_t pri, sec;
        int r, c, n = 0;
        team_colours(&pri, &sec);
        s_stage.sky[0] = 0.5f; s_stage.sky[1] = 0.52f; s_stage.sky[2] = 0.6f;
        s_stage.ground[0] = 0.2f; s_stage.ground[1] = 0.18f; s_stage.ground[2] = 0.17f;
        stage_box(0, -0.1f, 0, 10, 0, 8, 0x26282E, HS_MAT_FABRIC);                 /* carpet */
        stage_box(0, 0, -0.1f, 10, 3.6f, 0, shade(pri, 0.35f) & 0xFFFFFF, HS_MAT_MATTE);   /* back wall */
        stage_box(-0.1f, 0, 0, 0, 3.6f, 8, 0x2A2C34, HS_MAT_MATTE);
        stage_box(10, 0, 0, 10.1f, 3.6f, 8, 0x2A2C34, HS_MAT_MATTE);
        stage_box(0, 0, 8, 10, 3.6f, 8.1f, 0x22242A, HS_MAT_MATTE);
        stage_box(0, 3.6f, 0, 10, 3.7f, 8, 0x1A1A1E, HS_MAT_MATTE);                /* ceiling */
        stage_box(1.0f, 0, 0.2f, 9.0f, 0.25f, 2.6f, 0x1E1E24, HS_MAT_FABRIC);      /* the stage */
        stage_box(1.0f, 0.22f, 2.58f, 9.0f, 0.25f, 2.62f, sec & 0xFFFFFF, HS_MAT_MATTE);
        /* the podium: body, top, the front panel in the team's colour with a band, two microphones */
        stage_box(4.55f, 0.25f, 1.45f, 5.45f, 1.30f, 1.95f, 0x18181C, HS_MAT_WOOD);
        stage_box(4.50f, 1.30f, 1.40f, 5.50f, 1.36f, 2.00f, 0x2A2A30, HS_MAT_WOOD);
        stage_box(4.60f, 0.35f, 1.95f, 5.40f, 1.24f, 1.97f, pri & 0xFFFFFF, HS_MAT_MATTE);
        stage_box(4.60f, 0.95f, 1.97f, 5.40f, 1.05f, 1.98f, sec & 0xFFFFFF, HS_MAT_MATTE);
        stage_box(4.80f, 0.50f, 1.97f, 5.20f, 0.85f, 1.985f, 0xF0F0F0, HS_MAT_MATTE);   /* a shield panel */
        for (c = 0; c < 2; c++) {
            float x = 4.90f + 0.20f * (float)c;
            stage_box(x - 0.008f, 1.36f, 1.55f, x + 0.008f, 1.62f, 1.57f, 0x101010, HS_MAT_MATTE);
            stage_box(x - 0.025f, 1.60f, 1.50f, x + 0.025f, 1.65f, 1.60f, 0x202020, HS_MAT_FABRIC);
        }
        {   /* the backdrop first: the people are mesh instances too */
            int m = backdrop_mesh(pri, sec);
            if (m >= 0) {
                XboxHostMeshInst *in = &s_stage.mesh[s_stage.nmesh++];
                memset(in, 0, sizeof *in);
                in->mesh = m; in->m[0] = in->m[5] = in->m[10] = in->m[15] = 1.0f;
            }
        }
        if (!podium_model_on()) {          /* the stand-in until the real model draws safely */
            s_body0 = person(5.0f, 1.20f, 0, 0, pri & 0xFFFFFF, sec & 0xFFFFFF, 0xB07A54, 0x101010);
            s_body1 = s_stage.nmesh;
        } else s_body0 = s_body1 = -1;                            /* tests: the player's own model (press_player_draw) */
        /* the side table on the stage: cloth in the team's colour, two bottles */
        stage_box(6.6f, 0.25f, 1.0f, 8.6f, 0.98f, 1.7f, pri & 0xFFFFFF, HS_MAT_FABRIC);
        stage_box(6.6f, 0.98f, 1.0f, 8.6f, 1.02f, 1.7f, 0xE8E8E8, HS_MAT_FABRIC);
        stage_box(7.2f, 1.02f, 1.3f, 7.27f, 1.24f, 1.37f, 0x80C0F0, HS_MAT_GLASS);
        stage_box(7.9f, 1.02f, 1.3f, 7.97f, 1.24f, 1.37f, 0x80C0F0, HS_MAT_GLASS);
        /* the reporters: three rows of six, most seats taken; the one asking raises a hand */
        for (r = 0; r < 3; r++)
            for (c = 0; c < 6; c++) {
                float x = 2.25f + 1.1f * (float)c, z = 4.0f + 1.25f * (float)r;
                int taken = ((r * 7 + c * 5) % 4) != 0, asking = r == 1 && c == 1 + (s_w.reporter % 4);
                if ((!taken && !asking) || (r == 0 && c < press_people() && press_seated()) || (rep_on() && rep_at(r, c) >= 0)) {
                    person(x, z, 1, 0, 0, 0, 0, 0);     /* an empty chair (or a reporter's, rep_draw, or a teammate's, research) */
                    if (rep_on() && rep_at(r, c) >= 0) n++;
                    continue;
                }
                person(x, z, 1, asking, k_shirt[(n + r) % 6], 0x2A2A30, k_skin[(n * 3 + c) % 4], k_hair[(n + 2 * r) % 4]);
                n++;
            }
        /* TV cameras on tripods at the back, light stands at the sides */
        for (c = 0; c < 3; c++) {
            float x = 2.5f + 2.5f * (float)c, z = 7.6f;
            stage_box(x - 0.02f, 0.0f, z - 0.02f, x + 0.02f, 1.45f, z + 0.02f, 0x202020, HS_MAT_MATTE);
            stage_box(x - 0.30f, 0.0f, z - 0.02f, x + 0.30f, 0.04f, z + 0.02f, 0x202020, HS_MAT_MATTE);
            stage_box(x - 0.02f, 0.0f, z - 0.30f, x + 0.02f, 0.04f, z + 0.30f, 0x202020, HS_MAT_MATTE);
            stage_box(x - 0.14f, 1.45f, z - 0.30f, x + 0.14f, 1.72f, z + 0.20f, 0x2A2A2E, HS_MAT_MATTE);
            stage_box(x - 0.08f, 1.50f, z - 0.55f, x + 0.08f, 1.66f, z - 0.30f, 0x101012, HS_MAT_GLASS);
            stage_box(x + 0.08f, 1.60f, z - 0.05f, x + 0.12f, 1.66f, z + 0.02f, 0xD02020, HS_MAT_EMISSIVE);   /* tally light */
        }
        for (c = 0; c < 2; c++) {
            float x = c ? 9.3f : 0.7f, z = 3.2f;
            stage_box(x - 0.02f, 0.0f, z - 0.02f, x + 0.02f, 2.6f, z + 0.02f, 0x202020, HS_MAT_MATTE);
            stage_box(x - 0.30f, 2.45f, z - 0.05f, x + 0.30f, 2.95f, z + 0.03f, 0x18181A, HS_MAT_MATTE);
            stage_box(x - 0.26f, 2.49f, z - 0.07f, x + 0.26f, 2.91f, z - 0.05f, 0xFFF4E0, HS_MAT_EMISSIVE);
        }
        for (c = 0; c < 4; c++) stage_box(1.5f + 2.2f * (float)c, 3.55f, 2.8f, 2.3f + 2.2f * (float)c, 3.6f, 3.6f, 0xFFFFFF, HS_MAT_EMISSIVE);
        { XboxHostLight l = { { 5.0f, 3.2f, 4.2f }, { 1.7f, 1.65f, 1.6f }, 9.0f }; s_stage.light[0] = l; }
        { XboxHostLight l = { { 1.0f, 2.7f, 3.0f }, { 0.9f, 0.9f, 1.0f }, 7.0f }; s_stage.light[1] = l; }
        { XboxHostLight l = { { 9.0f, 2.7f, 3.0f }, { 0.9f, 0.9f, 1.0f }, 7.0f }; s_stage.light[2] = l; }
        { XboxHostLight l = { { 5.0f, 2.6f, 6.0f }, { 0.6f, 0.6f, 0.65f }, 6.0f }; s_stage.light[3] = l; }
        s_stage.nlight = 4;
        s_stage.room[0] = 0; s_stage.room[1] = 0; s_stage.room[2] = 10; s_stage.room[3] = 8; s_stage.ceiling = 3.6f;
        s_stage.fov_y = 50.0f;
        fprintf(stderr, "[MCHOME] press room: %d boxes (of %d), %d meshes (of %d), %d reporters\n", s_stage.nbox, XBOX_HOSTSCENE_BOXES,
                s_stage.nmesh, XBOX_HOSTSCENE_MESHES, n);
    } else if (kind == STG_SIDELINE) {
        /* the stadium the game was in, its own model from the disc (mc_stadium_load), around the
         * player: he stands on the home sideline's white border (24.9 m from the middle), the
         * field and the far stands behind him. Our own depth, so the game's model is in front. */
        s_spot[0] = s_spot[1] = s_spot[2] = 0.0f;
        for (i = 0; i < s_stad.n && s_stage.nmesh < XBOX_HOSTSCENE_MESHES; i++) {
            XboxHostMeshInst *in = &s_stage.mesh[s_stage.nmesh++];
            memset(in, 0, sizeof *in);
            in->mesh = s_stad.ids[i];
            in->m[0] = in->m[5] = in->m[10] = in->m[15] = 1.0f;
            in->m[12] = -3.0f; in->m[14] = -24.9f;
        }
        s_stage.znear = 0.4f; s_stage.zfar = 9000.0f;
        s_stage.eye[0] = 0.9f; s_stage.eye[1] = 1.7f; s_stage.eye[2] = 3.0f;
        s_stage.at[1] = 1.5f;
        s_stage.fov_y = 34.0f;
    }
    fprintf(stderr, "[MCHOME] stage %s: %d boxes, %d meshes\n", kind == STG_PRESS ? "press room" : "sideline", s_stage.nbox, s_stage.nmesh);
}

/* the scene to draw instead of the home, or NULL */
/* The MyPlayer at the podium is the game's own player model, drawn by the game's own code the way
 * its Edit Player page draws its preview (sub_00343EE0): a model for the record from sub_00091800,
 * then sub_00343220 (pose from the idle animation object 0xA52888, a world matrix at the origin,
 * sub_00093800 / sub_00093850 draw it) and the batch flushes 000913B0 / 000916F0 / 001C3600.
 * Instead of the page's own camera (0xCB8860) ours is set: the stage camera moved into the
 * model's space -- inches (the page's camera table 0x555D30 adds the record's height in inches),
 * y up, the model standing at the origin facing +z, here the spot behind the podium. The room
 * shares its depth with the game (zmap), so the podium hides the legs. */
#define MODEL_UNITS 100.0f                                /* the player models are in centimetres */
/* the model's origin is its hips: their height above the stage, from the record's height (+0x2B,
 * inches) at the usual leg proportion, 1 m when the record has none */
static float model_hip(void)
{
    uint32_t rec = me_rec();
    unsigned in = rec ? MEM8(rec + 0x2Bu) : 0;
    return in >= 60 && in <= 90 ? 0.53f * (float)in * 0.0254f : 1.0f;
}
static uint32_t s_req;                                    /* the model request (0x20 bytes, guest) */
/* The front end's player renderer is only up on the Edit Player pages: their create action
 * (0x56F5D0 -> sub_00346B90: the record's team and uniform, then sub_00091900 starts the renderer)
 * and destroy action (0x56F618 -> sub_00346140) are run here for the press conference. */
static int s_model_on;
#define MAIN_FSM_EARLY 0x00A84B18u
static void podium_model_start(uint32_t rec)
{
    uint32_t ebx = g_ebx, esi = g_esi, edi = g_edi, ebp = g_ebp;
    if (s_model_on) return;
    MEM32(0x00CB8B14u) = rec;
    MEM32(0x00CB8820u) = 1;
    gcall(sub_00346B90, MAIN_FSM_EARLY, 0);
    s_model_on = 1;
    g_ebx = ebx; g_esi = esi; g_edi = edi; g_ebp = ebp;
    fprintf(stderr, "[MCHOME] podium: the front end's player renderer started for record %08X ([B65270] %08X, [B65274] %08X)\n", rec,
            MEM32(0x00B65270u), MEM32(0x00B65274u));
}
static void podium_model_stop(void)
{
    uint32_t ebx = g_ebx, esi = g_esi, edi = g_edi, ebp = g_ebp;
    if (!s_model_on) return;
    gcall(sub_00346140, MAIN_FSM_EARLY, 0);
    s_model_on = 0;
    g_ebx = ebx; g_esi = esi; g_edi = edi; g_ebp = ebp;
    fprintf(stderr, "[MCHOME] podium: the player renderer stopped\n");
}
/* The game's camera space is the room's mirrored in x (a look-at from the room's right side showed
 * the models on its left; the game's space is left-handed, the room's right-handed), so the room's
 * x always goes over negated into the game's: the player at the podium is then seen from the same
 * side as the room (before 2026-11-13 only with teammates drawn: the podium shots showed him from
 * the mirrored side), and the reporters and teammates sit where their chairs are.
 * NFL2K5_MC_HOME_PRESS_FLIPX=0 brings the old mirrored camera back (research, before/after). */
static int press_people(void);
static int press_flip_x(void)
{
    static int v = -1;
    if (v < 0) { const char *e = getenv("NFL2K5_MC_HOME_PRESS_FLIPX"); v = !(e && e[0] == '0'); }
    return v;
}
static void press_model_camera(int activate)
{
    int i;
    float e[3], a[3];
    for (i = 0; i < 3; i++) {
        const float P[3] = { PODIUM_X, PODIUM_Y + model_hip(), PODIUM_Z };
        e[i] = (s_stage.eye[i] - P[i]) * MODEL_UNITS;
        a[i] = (s_stage.at[i] - P[i]) * MODEL_UNITS;
    }
    if (press_flip_x()) { e[0] = -e[0]; a[0] = -a[0]; }
    for (i = 0; i < 3; i++) { MEMF(s_h.eye + (uint32_t)i * 4u) = e[i]; MEMF(s_h.at + (uint32_t)i * 4u) = a[i]; }
    MEMF(s_h.eye + 12u) = 1.0f; MEMF(s_h.at + 12u) = 1.0f;
    PUSH32(g_esp, s_h.at);
    gcall(sub_0002BDF0, s_h.camobj, s_h.eye);
    gcall(sub_0002B860, s_h.camobj, (uint32_t)(int)(s_stage.fov_y * 182.04445f));
    if (activate) gcall(sub_0002AC80, s_h.camobj, 0);
    if (MEMF(s_h.camobj + 44u) == -1.0f) {                /* the room writes the game's depth: same camera */
        s_stage.zmap[0] = -MEMF(s_h.camobj + 40u);
        s_stage.zmap[1] = MEMF(s_h.camobj + 56u);
        s_stage.zmap[2] = MODEL_UNITS;
        s_stage.zmap[3] = s_stage_kind == STG_SIDELINE ? 0.0f : 1.0f;   /* the stadium keeps its own */
    }
    /* the room's own coordinates are metres around the stage: the depth mapping measures distance
     * from the eye, which is the same in both spaces once scaled, so the stage keeps its own camera */
}

static void press_player_draw(void)
{
    uint32_t rec = me_rec(), model, keep[3], ebx = g_ebx, esi = g_esi, edi = g_edi, ebp = g_ebp;
    static int told;
    if (!rec || s_w.panel != P_PRESSER || !podium_model_on() || 1) return;   /* superseded by the press screen */
    if (!s_req) { s_req = h_alloc(0x20u, 16); if (!s_req) return; }
    podium_model_start(rec);
    if (MEM32(0x00CB8820u)) { MEM32(0x00CB8820u) = 0; gcall(sub_00091320, 0, 0); }     /* as the page: a fresh list */
    press_model_camera(1);
    { uint32_t k; for (k = 0; k < 0x20u; k += 4) MEM32(s_req + k) = 0; }
    MEM32(s_req + 0x00u) = rec;
    MEM32(s_req + 0x10u) = 0x05000000u | (MEM32(0x00CB8BB0u) << 27);
    MEM32(s_req + 0x14u) = 0;
    model = gcall(sub_00091800, s_req, 0);
    if (told < 3 || (!model && told < 6)) { told++; fprintf(stderr, "[MCHOME] podium: the player's model for record %08X: %08X\n", rec, model); }
    if (model) {
        keep[0] = MEM32(0x00CB8828u); keep[1] = MEM32(0x00CB882Cu); keep[2] = MEM32(0x00CB8B14u);
        MEM32(0x00CB8828u) = 0x00A52888u; MEM32(0x00CB882Cu) = 0; MEM32(0x00CB8B14u) = rec;
        g_esi = model;
        gcall(sub_00343220, 0, 0);
        gcall(sub_000913B0, 0, 0);
        gcall(sub_000916F0, 0, 0);
        gcall(sub_001C3600, 0, 0);
        MEM32(0x00CB8828u) = keep[0]; MEM32(0x00CB882Cu) = keep[1]; MEM32(0x00CB8B14u) = keep[2];
    }
    g_ebx = ebx; g_esi = esi; g_edi = edi; g_ebp = ebp;
}

/* The press conference's cuts, as a broadcast: wide to open and to close, the reporter while the
 * question is asked, the player at the podium while he answers; a slow sway so nothing is still,
 * and the player breathes. */
enum { SHOT_WIDE, SHOT_REPORTER, SHOT_PODIUM };
static int press_shot(void)
{
    if (s_w.done) return SHOT_WIDE;
    if (s_w.phase == 0) return s_w.qi == 0 && s_w.t < 3.5f ? SHOT_WIDE : SHOT_REPORTER;
    return SHOT_PODIUM;
}

static void press_camera(void)
{
    float t = s_h.anim, e[3], at[3], fov;
    int shot = press_shot(), k;
    float rx = 2.25f + 1.1f * (float)(1 + s_w.reporter % 4), rz = 4.0f + 1.25f;
    static int last = -1;
    switch (shot) {
    case SHOT_REPORTER:
        e[0] = rx + 1.1f; e[1] = 1.95f; e[2] = 2.6f; at[0] = rx; at[1] = 1.2f; at[2] = rz; fov = 34.0f;
        break;
    case SHOT_PODIUM:
        e[0] = 5.8f; e[1] = 1.75f; e[2] = 5.2f; at[0] = 5.0f; at[1] = 1.4f; at[2] = 1.3f; fov = 30.0f;
        if (podium_model_on()) { e[1] = 1.95f; at[1] = 1.62f; fov = 33.0f; }   /* the real model is life size, helmet on */
        break;
    default:
        e[0] = 5.0f; e[1] = 2.6f; e[2] = 7.9f; at[0] = 5.0f; at[1] = 1.3f; at[2] = 1.2f; fov = 52.0f;
        break;
    }
    e[0] += 0.05f * sinf(t * 0.45f); e[1] += 0.025f * sinf(t * 0.7f); at[0] += 0.03f * sinf(t * 0.37f);
    {   /* research: NFL2K5_MC_HOME_PRESS_CAM="ex,ey,ez,ax,ay,az,fov" holds one camera (metres, room space) */
        const char *pc = getenv("NFL2K5_MC_HOME_PRESS_CAM");
        float v[7];
        if (pc && sscanf(pc, "%f,%f,%f,%f,%f,%f,%f", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &v[6]) == 7) {
            for (k = 0; k < 3; k++) { e[k] = v[k]; at[k] = v[3 + k]; }
            fov = v[6];
        }
    }
    for (k = 0; k < 3; k++) { s_stage.eye[k] = e[k]; s_stage.at[k] = at[k]; }
    s_stage.fov_y = fov;
    if (shot != last) { MH_LOG("press camera: %s\n", shot == SHOT_WIDE ? "wide" : shot == SHOT_REPORTER ? "reporter" : "podium"); last = shot; }
    {   /* breathing: the player's upper body rises and falls a centimetre */
        static float base[16][2];
        static int based = -1;
        float dy = 0.008f * sinf(t * 1.7f);
        int i;
        if (based != s_body0) { for (i = 0; i < 16 && s_body0 + i < s_body1; i++) base[i][0] = s_stage.mesh[s_body0 + i].m[13]; based = s_body0; }
        for (i = 0; i < 16 && s_body0 >= 0 && s_body0 + i < s_body1; i++) s_stage.mesh[s_body0 + i].m[13] = base[i][0] + dy;
    }
}

/* The interview's shots: the two-shot's empty half is where she stands, off camera (the disc has
 * her voice and no model of her). Waist up while she asks, closer while he answers, wide at the end. */
static void sideline_camera(void)
{
    float t = s_h.anim, e[3], at[3], fov;
    int k;
    if (s_w.done) { e[0] = 1.9f; e[1] = 1.55f; e[2] = 4.4f; at[0] = 0.25f; at[1] = 1.35f; at[2] = 0.0f; fov = 40.0f; }
    else if (s_w.phase == 0) { e[0] = 1.25f; e[1] = 1.62f; e[2] = 3.0f; at[0] = 0.28f; at[1] = 1.42f; at[2] = 0.0f; fov = 38.0f; }
    else { e[0] = 0.75f; e[1] = 1.7f; e[2] = 2.7f; at[0] = 0.12f; at[1] = 1.5f; at[2] = 0.0f; fov = 34.0f; }
    e[0] += 0.04f * sinf(t * 0.45f); e[1] += 0.02f * sinf(t * 0.7f); at[0] += 0.02f * sinf(t * 0.37f);
    {   /* research: NFL2K5_MC_HOME_SIDE_CAM="ex,ey,ez,ax,ay,az,fov" holds one camera */
        const char *pc = getenv("NFL2K5_MC_HOME_SIDE_CAM");
        float v[7];
        if (pc && sscanf(pc, "%f,%f,%f,%f,%f,%f,%f", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &v[6]) == 7) {
            for (k = 0; k < 3; k++) { e[k] = v[k]; at[k] = v[3 + k]; }
            fov = v[6];
        }
    }
    for (k = 0; k < 3; k++) { s_stage.eye[k] = e[k]; s_stage.at[k] = at[k]; }
    s_stage.fov_y = fov;
}

static const XboxHostScene *week_stage(void)
{
    static int built_reporter = -1;
    if (!s_h.host) return NULL;
    if (week_talk() && s_w.press_wait) {          /* the home, or the sideline before the press room, stays up while it fades out */
        if (!s_press_pushed || s_stage_kind == STG_NONE) return NULL;
        s_stage.time = s_h.anim;
        if (podium_model_on() && me_rec()) press_model_camera(0);
        return &s_stage;
    }
    if (s_w.panel == P_PRESSER) {
        if (built_reporter != s_w.reporter) { s_stage_kind = STG_NONE; built_reporter = s_w.reporter; }
        if (press_logo_poll()) s_stage_kind = STG_NONE;          /* the team's logo is in: the backdrop again */
        stage_build(STG_PRESS);
        press_camera();
        if (podium_model_on() && me_rec()) press_model_camera(0);
    } else if (s_w.panel == P_INTERVIEW) {
        if (s_stad.n > 0) { stage_build(STG_SIDELINE); sideline_camera(); }
        else { stage_build(STG_PRESS); press_camera(); }      /* no stadium to be had: in the press room */
        if (podium_model_on() && me_rec()) press_model_camera(0);
    }
    else return NULL;
    s_stage.time = s_h.anim;
    return &s_stage;
}

static void week_stage_guest(void) { if (s_w.panel == P_PRESSER) press_player_draw(); }

/* The model mode: the press conference with the player's own model (NFL2K5_MC_HOME_PODIUM_MODEL).
 * The Edit Player page draws its model on message 8, the game's 3D pass; drawing it in the UI
 * draw (message 7) left freed command-buffer chunks in the list sub_000334E0 walks (0x86868686).
 * So the room's trigger and the model go out on message 8, in that order, under our camera. */
static int week_model_mode(void) { return s_h.host && week_talk() && podium_model_on(); }
static void week_draw_3d(void) { }
static unsigned s_press_seen;                      /* timing log: the press screen's messages seen since the push */
/* SCR_PRESS's 3D pass, before the page's model draw (0x00343EE0, next in the same list): the page's
 * model camera (0xCB8860) is put where our stage camera is, in the model's inches (the model
 * stands at the origin), with the depth mapping for the room; the room's trigger goes out first. */
/* Helmet on at the podium (NFL2K5_MC_HOME_HELMET=1); off by default (helmet_off_slots). */
static int helmet_on(void)
{
    static int v = -1;
    if (v < 0) { const char *e = getenv("NFL2K5_MC_HOME_HELMET"); v = e && e[0] == '1'; }
    return v;
}

static void week_press_3d(void)
{
    const float P[3] = { PODIUM_X, PODIUM_Y + model_hip(), PODIUM_Z };
    float e[3], a[3];
    int i;
    static int lit;
    if (!s_h.shown || !s_h.room) return;
    for (i = 0; i < 3; i++) { e[i] = (s_stage.eye[i] - P[i]) * MODEL_UNITS; a[i] = (s_stage.at[i] - P[i]) * MODEL_UNITS; }
    if (press_flip_x()) { e[0] = -e[0]; a[0] = -a[0]; }
    for (i = 0; i < 3; i++) { MEMF(s_h.eye + (uint32_t)i * 4u) = e[i]; MEMF(s_h.at + (uint32_t)i * 4u) = a[i]; }
    MEMF(s_h.eye + 12u) = 1.0f; MEMF(s_h.at + 12u) = 1.0f;
    (void)lit;
    /* the page's camera becomes ours: press_model_camera (week_stage) keeps s_h.camobj on the stage's
     * shot in the model's inches; a camera is plain data (the game saves and restores it by copy) */
    press_model_camera(0);
    { uint32_t o; for (o = 0; o < 0x2B0u; o += 4) MEM32(0x00CB8860u + o) = MEM32(s_h.camobj + o); }
    MEM32(0x00CB8828u) = 0x00A52888u;                 /* the page's idle pose object */
    gcall(sub_0002AD80, s_h.camsave, 0);
    host_draw_scene();
    gcall(sub_0002AC80, s_h.camsave, 0);
    {
        static int told;
        if (!told++) fprintf(stderr, "[MCHOME] podium: the press screen's 3D pass: camera at %.0f %.0f %.0f cm from the hips (%.2f m up, height byte %u), model draw follows\n", e[0], e[1], e[2], model_hip(), me_rec() ? MEM8(me_rec() + 0x2Bu) : 0u);
    }
}

/* Open / close the press screen around the press conference (model mode): the set-up the mirror
 * does before the edit pages (sub_00346730's), then the push; the page's create runs on it. */
static void press_screen_open(void)
{
    uint32_t rec = me_rec();
    if (s_press_pushed || !rec || !week_model_mode()) return;
    MEM32(0x00CB8B98u) = 0;
    MEM32(0x00CB8B14u) = rec;
    MEM32(0x00CB8820u) = 1;
    MEM32(0x00CB8B10u) = 0;
    MEM32(0x00CB8BA0u) = 1;
    MEM32(0x00CB8B9Cu) = MEM8(rec + 0x35u);
    gcall(sub_000F33C0, 0x00CB8BBCu, MAIN_FSM_EARLY);
    MEM32(0x00CB8BA4u) = gcall(sub_000912E0, rec, 0) ? 1u : 0u;
    MEM32(0x00CB8828u) = 0x00A52888u; MEM32(0x00CB882Cu) = 0;
    MH_LOG("press timing: push at %lu\n", (unsigned long)GetTickCount());
    gcall(sub_0006E390, MAIN_FSM_EARLY, s_h.header[SCR_PRESS]);
    MH_LOG("press timing: push returned at %lu\n", (unsigned long)GetTickCount());
    s_press_seen = 0;
    s_press_pushed = 1;
    fprintf(stderr, "[MCHOME] podium: the press screen pushed (Edit Player create, record %08X)\n", rec);
}
/* More of the game's people in the room (tests: NFL2K5_MC_HOME_PRESS_PEOPLE=n, 1..6): the player
 * renderer restarted with room for 1 + n models (the match uses the same renderer for 22), and
 * after the page's own model, n of the player's teammates drawn in the front row, facing the
 * podium, each with the page's idle pose and a world matrix of ours (sub_00343220's steps). */
#define PRESS_PEOPLE_MAX 6
static int press_people(void)
{
    static int v = -1;
    if (v < 0) { const char *e = getenv("NFL2K5_MC_HOME_PRESS_PEOPLE"); v = e ? atoi(e) : 0; if (v < 0) v = 0; if (v > PRESS_PEOPLE_MAX) v = PRESS_PEOPLE_MAX; }
    return v;
}
static uint32_t s_people_rec[PRESS_PEOPLE_MAX];
static int s_people_n;
/* Research (NFL2K5_MC_HOME_PRESS_SEATED=1, off by default, with NFL2K5_MC_HOME_PRESS_PEOPLE=n): the
 * teammates sit in the front-row chairs instead of standing in front of them. The page's idle
 * pose comes out of sub_000DF700 as 25 joint rotations, 16 bytes each (quaternions w x y z, the
 * clip's channels; the same 25-joint skeleton as SCNE commish01); before the renderer takes the pose
 * the legs are bent by the edits in NFL2K5_MC_HOME_PRESS_POSE ("joint:axis:degrees,...", axis
 * x/y/z, each edit q = r * q, or q * r with a leading "P"; NFL2K5_MC_HOME_PRESS_POSE<i> for
 * teammate i alone) and the model is lowered by NFL2K5_MC_HOME_PRESS_SEAT_DY metres
 * and moved by NFL2K5_MC_HOME_PRESS_SEAT_DZ metres (+ = toward the chair's back). The pose is
 * logged once ([MCHOME] seat pose). Stand-ins are not drawn in those chairs. Found by one-joint
 * edits (2026-11-13): joints 1 / 5 are the thighs (x -60 swings the thigh forward), 2 / 6 the
 * knees (x +60 bends the shin back), z turns a thigh outward; the default edit seats them. */
static int press_seated(void)
{
    static int v = -1;
    if (v < 0) { const char *e = getenv("NFL2K5_MC_HOME_PRESS_SEATED"); v = e && e[0] == '1'; }
    return v;
}
static float env_f(const char *name, float def) { const char *e = getenv(name); return e && *e ? (float)atof(e) : def; }
static void seat_pose(uint32_t buf, int person, int log)
{
    char key[48];
    const char *p;
    int j, post = 0;
    snprintf(key, sizeof key, "NFL2K5_MC_HOME_PRESS_POSE%d", person);
    p = getenv(key);
    if (!p) p = getenv("NFL2K5_MC_HOME_PRESS_POSE");
    if (log) {
        for (j = 0; j < 25; j++) {
            uint32_t q = buf + (uint32_t)j * 16u;
            fprintf(stderr, "[MCHOME] seat pose joint %2d: %+.3f %+.3f %+.3f %+.3f\n", j, MEMF(q), MEMF(q + 4u), MEMF(q + 8u), MEMF(q + 12u));
        }
    }
    if (!p) p = "1:x:-90,2:x:90,5:x:-90,6:x:90";
    if (*p == 'P') { post = 1; p++; }          /* "P..." = each edit q = q * r (the joint's own frame) */
    while (p && *p) {
        int jj = atoi(p), ax;
        const char *c1 = strchr(p, ':'), *c2 = c1 ? strchr(c1 + 1, ':') : NULL;
        if (!c1 || !c2) break;
        ax = c1[1] == 'y' ? 2 : c1[1] == 'z' ? 3 : 1;
        if (jj >= 0 && jj < 25) {
            /* the clip's quaternions are w x y z (the idle pose's are near 1 0 0 0) */
            float a = (float)atof(c2 + 1) * 0.0087266463f, r[4] = { cosf(a), 0, 0, 0 }, q[4], o[4], *L, *R;
            uint32_t qa = buf + (uint32_t)jj * 16u;
            int k;
            r[ax] = sinf(a);
            for (k = 0; k < 4; k++) q[k] = MEMF(qa + 4u * (uint32_t)k);
            L = post ? q : r; R = post ? r : q;
            o[0] = L[0] * R[0] - L[1] * R[1] - L[2] * R[2] - L[3] * R[3];
            o[1] = L[0] * R[1] + L[1] * R[0] + L[2] * R[3] - L[3] * R[2];
            o[2] = L[0] * R[2] - L[1] * R[3] + L[2] * R[0] + L[3] * R[1];
            o[3] = L[0] * R[3] + L[1] * R[2] - L[2] * R[1] + L[3] * R[0];
            for (k = 0; k < 4; k++) MEMF(qa + 4u * (uint32_t)k) = o[k];
        }
        p = strchr(c2, ',');
        if (p) p++;
    }
}
static void rep_load(void);
static void press_people_start(void)
{
    int ti = -1;
    uint32_t me = me_rec(), team = me ? my_team(me, &ti) : 0;
    int n = press_people(), i, cnt;
    s_people_n = 0;
    /* the reporters' packages (blocking, under the fade's black: the disc's c??.iff, ~0.2 MB each);
     * after the press screen's create, so the player renderer has its memory first */
    { uint32_t ebx = g_ebx, esi = g_esi, edi = g_edi, ebp = g_ebp; rep_load(); g_ebx = ebx; g_esi = esi; g_edi = edi; g_ebp = ebp; }
    if (!n || !team) return;
    cnt = (int)MEM32(team + 0x11Cu);
    for (i = 0; i < cnt && i < 64 && s_people_n < n; i++) {
        uint32_t r = MEM32(team + 4u * (uint32_t)i);
        if (r >= 0x10000u && r < 0x04000000u && r != me) s_people_rec[s_people_n++] = r;
    }
    gcall(sub_00091930, 0, 0);
    gcall(sub_00091900, (uint32_t)(1 + s_people_n), 0);
    MEM32(0x00CB8820u) = 1;
    fprintf(stderr, "[MCHOME] podium: the player renderer restarted for %d models ([B65274] %u)\n", 1 + s_people_n, MEM32(0x00B65274u));
}
/* The press screen's models, all in one batch of the player renderer (msg 9, after the room's
 * trigger and our camera in msg 8): the player at the podium (model 0, facing the room) and, when
 * asked (NFL2K5_MC_HOME_PRESS_PEOPLE), his teammates; each as sub_00343220 does it (the page's idle
 * pose, a world matrix of ours). Between the renderer's per-model set-up (sub_000913B0, which shows
 * the helmet's materials again every frame) and its draw (sub_000916F0) the helmet goes: each
 * slot (table [0xB652D0], 0x54 bytes) holds its three scene objects at +0x14 / +0x18 / +0x1C, and
 * 0xB6531C + v * 0x3E + k is the index of material k (the names at 0x4EEE68) in scene v; a
 * material's +8 bit 0 hides it, along its +0x1C chain (sub_0008E3B0). */
static int gaddr_ok(uint32_t a) { return (a >= 0x10000u && a < 0x04000000u) || (a >= 0x80010000u && a < 0x84000000u); }
/* The head scene's own material names (hi_head, scene 2 of a slot) say what is helmet: HI_HELMET_*,
 * HELMET_*_accessories, FACEMASK00..26, LOGO_helmet*, HI_faceshield*, NUMBER_helmet_*,
 * HI_HELMET_flag, MOUTHPIECE*; under it SKIN_skull (shown once the helmet is off). The match is
 * by name and cached per scene object, so a model whose scene changes is matched again. */
static int helmet_mat_kind(uint32_t w)
{
    static const char *const pre[] = { "HI_HELMET", "HELMET_", "FACEMASK", "LOGO_HELMET", "HI_FACESHIELD", "NUMBER_HELMET", "MOUTHPIECE" };
    char b[40];
    int c, k;
    for (c = 0; c < 39 && gaddr_ok(w) && MEM16(w + 2u * (uint32_t)c); c++) b[c] = (char)toupper(MEM16(w + 2u * (uint32_t)c) & 0x7F);
    b[c] = 0;
    if (!strcmp(b, "SKIN_SKULL")) return 2;
    if (!strcmp(b, "SKIN_NECK")) return 3;
    for (k = 0; k < (int)(sizeof pre / sizeof pre[0]); k++) if (!strncmp(b, pre[k], strlen(pre[k]))) return 1;
    return 0;
}
static void helmet_off_slots(int nslots)
{
    enum { CACHE = 8, MAXM = 160 };
    static struct { uint32_t obj; int n; uint32_t m[MAXM]; uint8_t kind[MAXM]; } cache[CACHE];
    static int ncache;
    uint32_t tbl = MEM32(0x00B652D0u);
    int s, v, j, hid = 0;
    if (getenv("NFL2K5_MC_HOME_MATDUMP") && gaddr_ok(tbl)) {   /* research: every material of slot 0's scenes, once */
        static int dumped;
        if (!dumped++)
            for (v = 0; v < 3; v++) {
                uint32_t obj = MEM32(tbl + 0x14u + 4u * (uint32_t)v), cnt, mats;
                if (!gaddr_ok(obj)) continue;
                cnt = MEM32(obj + 0x1Cu); mats = MEM32(obj + 0x20u);
                if (!gaddr_ok(mats) || cnt > 512u) continue;
                for (j = 0; j < (int)cnt; j++) {
                    uint32_t m = mats + (uint32_t)j * 0x80u, w = MEM32(m);
                    char b[48]; int c;
                    for (c = 0; c < 47 && gaddr_ok(w) && MEM16(w + 2u * (uint32_t)c); c++) b[c] = (char)(MEM16(w + 2u * (uint32_t)c) & 0x7F);
                    b[c] = 0;
                    fprintf(stderr, "[MCHOME] matdump scene %d mat %3d %-32s flags %08X tex %08X\n", v, j, b, MEM32(m + 8u), MEM32(m + 0x30u));
                }
            }
    }
    if (helmet_on() || !gaddr_ok(tbl)) return;
    for (s = 0; s < nslots; s++)
        for (v = 0; v < 3; v++) {
            uint32_t obj = MEM32(tbl + (uint32_t)s * 0x54u + 0x14u + 4u * (uint32_t)v), cnt, mats;
            int c;
            if (!gaddr_ok(obj)) continue;
            for (c = 0; c < ncache && cache[c].obj != obj; c++) ;
            if (c == ncache) {                                     /* a scene not seen yet: match its materials */
                cnt = MEM32(obj + 0x1Cu); mats = MEM32(obj + 0x20u);
                if (!gaddr_ok(mats) || cnt > 512u) continue;
                c = ncache < CACHE ? ncache++ : CACHE - 1;
                cache[c].obj = obj; cache[c].n = 0;
                for (j = 0; j < (int)cnt && cache[c].n < MAXM; j++) {
                    int k = helmet_mat_kind(MEM32(mats + (uint32_t)j * 0x80u));
                    if (k) { cache[c].m[cache[c].n] = mats + (uint32_t)j * 0x80u; cache[c].kind[cache[c].n] = (uint8_t)k; cache[c].n++; }
                }
            }
            {
                uint32_t neck_tex = 0;
                for (j = 0; j < cache[c].n; j++) if (cache[c].kind[j] == 3) neck_tex = MEM32(cache[c].m[j] + 0x30u);
                for (j = 0; j < cache[c].n; j++) {
                    if (cache[c].kind[j] == 1) { MEM32(cache[c].m[j] + 8u) |= 1u; hid++; }
                    else if (cache[c].kind[j] == 2) {                  /* the skull under it, in the neck's skin (it has no texture of its own) */
                        MEM32(cache[c].m[j] + 8u) &= ~1u;
                        if (neck_tex) MEM32(cache[c].m[j] + 0x30u) = neck_tex;
                    }
                }
            }
        }
    {
        static int told;
        if (!told++) fprintf(stderr, "[MCHOME] podium: helmet off (%d materials hidden over %d models, skull shown)\n", hid, nslots);
    }
}

/* The press conference's attire (the mirror's "Press Conference" row, careers.ini press_attire):
 * Long Sleeves is the game's own Sleeves accessory (record +0x1C bits 0-1, the undershirt sleeves
 * the Edit Player pages offer) in the team's colour, set for the press conference draw only and
 * put back after it; -1 = as the record has it. Research switch: NFL2K5_MC_HOME_PRESS_SLEEVES=0..3. */
#define SLEEVES_LONG 3u
static int press_sleeves(void)
{
    static int v = -2;
    if (v == -2) { const char *e = getenv("NFL2K5_MC_HOME_PRESS_SLEEVES"); v = e && *e >= '0' && *e <= '3' ? *e - '0' : -1; }
    if (v >= 0) return v;
    return s_c.attire ? (int)SLEEVES_LONG : -1;
}

/* ---- the reporters: the game's own sideline coach models, seated (2026-11-13) ----------------
 * Each reporter is one of the disc's head-coach packages (c00.iff .. c51.iff, SCNE "coach": a
 * 25-joint skinned body in the player skeleton, a 29-joint head in thorax space, a low-detail
 * body), loaded at the press conference by the game's own package loader (sub_00043F50) from the
 * player's disc under a context of ours (MCREP0..), never from any pack, and drawn by the game's
 * scene draw (sub_0002DE60) with the press screen's model camera. Their joint matrices are ours
 * (the draft show's method, src/nfl2k5_eras_draftshow.c actor_write / head_write): the bind pose
 * (the joints' frames are axis-aligned in the file) bent into a chair -- thighs forward, knees
 * down, the angle solved so the feet reach the floor with the hips on the seat -- and both
 * hands put on the thighs by a two-bone arm IK; the one asking raises his right hand while he
 * asks; a slow breath and head turn each, out of phase. Different packages = different faces.
 * NFL2K5_MC_HOME_PRESS_PEOPLE=0 keeps the old stand-in figures; NFL2K5_MC_HOME_PRESS_REPORTERS=n
 * (0..14) how many; if no package loads, the press room falls back to the stand-ins. Unloaded
 * with the home (room_unload). */
#define REP_MAX 14
#define REP_NJ 25
#define REP_NHJ 29
static const char *const k_rep_file[] = { "c00", "c01", "c02", "c03", "c04", "c05", "c06", "c07", "c08", "c09", "c10", "c11",
                                          "c12", "c13", "c14", "c15", "c16", "c17", "c18", "c19", "c20", "c21", "c22", "c23",
                                          "c24", "c25", "c26", "c27", "c28", "c29", "c30", "c33", "c36", "c37", "c50", "c51" };
#define REP_FILES ((int)(sizeof k_rep_file / sizeof k_rep_file[0]))
static struct {
    int tried, n;
    uint32_t ctx[REP_MAX], slot[REP_MAX], file[REP_MAX], scene[REP_MAX], body[REP_MAX], head[REP_MAX], wcoach, wcommish;
    int kind[REP_MAX];                       /* 0 a coach package, 1 the commissioner (ex023_fair.iff, SCNE commish01, a suit) */
    float jl[REP_MAX][REP_NJ][3], hl[REP_MAX][REP_NHJ][3];
    int jp[REP_MAX][REP_NJ], hp[REP_MAX][REP_NHJ], hok[REP_MAX];
    float thigh[REP_MAX];                    /* the solved thigh angle (degrees, about x) */
    int unload_in;                           /* frames until the packages go after the press screen closed */
    int nseat, seat[18], spk[18];            /* the seats taken (r * 6 + c) and whose package sits there */
    float raise[18];                         /* 0..1 the asking hand */
} s_rep;

/* the reporters' heap is above the Xbox's 64 MB (xbox_HeapAlloc): guest addresses up to 256 MB */
static int rep_ok(uint32_t a) { return (a >= 0x10000u && a < 0x10000000u) || (a >= 0x80010000u && a < 0x84000000u); }
static int rep_wanted(void)
{
    static int v = -1;
    if (v < 0) {
        const char *e = getenv("NFL2K5_MC_HOME_PRESS_PEOPLE"), *n = getenv("NFL2K5_MC_HOME_PRESS_REPORTERS");
        v = n && *n ? atoi(n) : REP_MAX;
        if (e && e[0] == '0') v = 0;                    /* the off switch: the stand-ins */
        if (press_people() > 0) v = 0;                  /* the teammates research mode */
        if (v < 0) v = 0; if (v > REP_MAX) v = REP_MAX;
    }
    return v;
}
static int rep_on(void) { return s_rep.n > 0; }
/* how many packages: the front end's heap holds about four next to the press screen's player
 * renderer (2026-11-13: 4 of 14 loaded after its create; 13 before it starved the player's
 * model), so five are asked for and the seats share them (NFL2K5_MC_HOME_PRESS_PACKAGES=n) */
static int rep_loads(void)
{
    const char *e = getenv("NFL2K5_MC_HOME_PRESS_PACKAGES");
    int v = e && *e ? atoi(e) : 5;
    if (v > rep_wanted()) v = rep_wanted();
    return v < 0 ? 0 : v > REP_MAX ? REP_MAX : v;
}

static uint32_t rep_rec(uint32_t scene, uint32_t cnt_off, uint32_t ptr_off, uint32_t stride, const char *name)
{
    uint32_t n = scene ? MEM32(scene + cnt_off) : 0, a = scene ? MEM32(scene + ptr_off) : 0, i;
    if (n > 256 || !rep_ok(a)) return 0;
    for (i = 0; i < n; i++) if (weq(MEM32(a + i * stride), name)) return a + i * stride;
    return 0;
}

static int rep_joints(uint32_t node, int want, float (*jl)[3], int *jp)
{
    uint32_t shape = rep_ok(node) ? MEM32(node + 8u) : 0, tf, i;
    if (!rep_ok(shape) || MEM16(shape + 0x50u) != (uint32_t)want) return 0;
    tf = MEM32(shape + 0x64u);
    if (!rep_ok(tf)) return 0;
    for (i = 0; i < (uint32_t)want; i++) {
        uint32_t r = tf + i * 0x70u;
        jl[i][0] = MEMF(r + 0x50u); jl[i][1] = MEMF(r + 0x54u); jl[i][2] = MEMF(r + 0x58u);
        jp[i] = (int)MEM32(r + 0x64u);
        if (jp[i] >= (int)i || jp[i] < -1) return 0;
    }
    return 1;
}

/* the seats the reporters take: the stand-ins' (stage_build), the asker's included */
static int rep_seat_taken(int r, int c)
{
    return ((r * 7 + c * 5) % 4) != 0 || (r == 1 && c == 1 + (s_w.reporter % 4));
}
static int rep_at(int r, int c)
{
    int i;
    for (i = 0; i < s_rep.nseat; i++) if (s_rep.seat[i] == r * 6 + c) return i;
    return -1;
}
static void rep_seats(void)
{
    int r, c, k = 0, want = rep_wanted();
    s_rep.nseat = 0;
    if (!s_rep.n) return;
    /* the asker first; the packages repeat over the seats so that no two neighbours (side by
     * side or front and back) share a face: package (c + 2 r) mod n, with n >= 3 */
    for (r = 0; r < 3; r++)
        for (c = 0; c < 6 && k < want && k < 18; c++)
            if (rep_seat_taken(r, c)) { s_rep.seat[k] = r * 6 + c; s_rep.spk[k] = (c + 2 * r) % s_rep.n; s_rep.raise[k] = 0.0f; k++; }
    s_rep.nseat = k;
}

static const char *const k_rep_hide[] = {
    "handLeftPointShader1", "handRightPointShader1", "handLeftWaveShader1", "handRightWaveShader1",
    "handLeftRelaxedShader1", "handRightRelaxedShader1", "handLeftFistShader1", "handRightFistShader1",
    "handLeftThumbsUpShader1", "handRightThumbsUpShader1", "shirtLogoShader1", "teamLogoShader1", "jacketLogoShader1",
    "accessoriesShader1",            /* the sideline headset (its atlas also has the shoes: under the chairs) */
};

/* The reporters' own game heap: the front end's heap (0xB04E24) has room for a few packages only
 * (13 coaches before the press screen's create left the player renderer without its model; 4 fit
 * after it), so the packages go into a heap of ours -- 8 MB of guest memory set up once by the
 * game's own heap set-up (sub_00048640: ecx = the 0x9C-byte heap object, edx = base, the size on
 * the stack), the object the package loader takes. NFL2K5_MC_HOME_PRESS_OWNHEAP=0: the game's. */
#define REP_HEAP_SIZE (8u * 1024u * 1024u)
extern uint32_t xbox_ContiguousAlloc(uint32_t size, uint32_t alignment);
static uint32_t rep_heap(void)
{
    static uint32_t obj, mem, size;
    static int tried;
    const char *e = getenv("NFL2K5_MC_HOME_PRESS_OWNHEAP");
    if (!(e && e[0] == '1')) return gcall(sub_00038FB0, 0, 0);
    if (!tried) {
        tried = 1;
        /* in the contiguous (GPU-visible) window like the game's own: from ordinary guest memory
         * above 64 MB the GPU read the packages' vertices from the wrong place (2026-11-13 n14e) */
        size = REP_HEAP_SIZE;
        if (getenv("NFL2K5_MC_HOME_PRESS_CONTIG")) mem = xbox_ContiguousAlloc(size, 4096u);
        if (!mem) mem = xbox_HeapAlloc(size, 128);
        obj = mem ? xbox_HeapAlloc(0x100u, 16) : 0;
        if (obj) {
            uint32_t sp = g_esp;
            PUSH32(g_esp, size);
            gcall(sub_00048640, obj, mem);
            g_esp = sp;
            fprintf(stderr, "[MCHOME] reporters: own heap %u KB at %08X (object %08X)\n", size / 1024u, mem, obj);
        } else fprintf(stderr, "[MCHOME] reporters: no memory for an own heap; the game's heap\n");
    }
    return obj ? obj : gcall(sub_00038FB0, 0, 0);
}

static void rep_load(void)
{
    uint32_t ebx = g_ebx, esi = g_esi, edi = g_edi, ebp = g_ebp, heap;
    int want = rep_wanted(), i, k, base, got = 0, commish;
    const char *ce = getenv("NFL2K5_MC_HOME_PRESS_COMMISH");
    DWORD t0 = GetTickCount();
    if (s_rep.tried || !want) { if (s_rep.n) rep_seats(); return; }
    s_rep.tried = 1;
    if (!s_rep.wcoach) { s_rep.wcoach = h_wstr("coach"); s_rep.wcommish = h_wstr("commish01"); }
    /* one reporter in a suit: the commissioner's model (NFL2K5_MC_HOME_PRESS_COMMISH=0: coaches only) */
    want = rep_loads();
    commish = want >= 3 && ce && ce[0] == '1' ? want - 1 : -1;
    base = (int)((GetTickCount() / 101u) % (unsigned)REP_FILES);
    for (i = 0; i < want; i++) {
        char b[24];
        k = (base + i * 7) % REP_FILES;                  /* 7 and 36 share nothing: never the same coach twice */
        if (!s_rep.ctx[i]) {                             /* the arena is the home's: these once, reused on every visit */
            snprintf(b, sizeof b, "MCREP%d", i); s_rep.ctx[i] = h_wstr(b);
            s_rep.file[i] = h_buf(""); s_rep.slot[i] = h_alloc(0x40u, 16);
        }
        if (i == commish) snprintf(b, sizeof b, "ex023_fair.iff"); else snprintf(b, sizeof b, "%s.iff", k_rep_file[k]);
        h_put(s_rep.file[i], b);
        if (!s_rep.ctx[i] || !s_rep.file[i] || !s_rep.slot[i] || !s_rep.wcoach || !s_rep.wcommish) { want = i; break; }
        { uint32_t q; for (q = 0; q < 0x40u; q += 4) MEM32(s_rep.slot[i] + q) = 0; }
        PUSH32(g_esp, 0); PUSH32(g_esp, 0);
        heap = rep_heap();
        PUSH32(g_esp, heap);
        PUSH32(g_esp, s_rep.slot[i]);
        gcall(sub_00043F50, s_rep.ctx[i], s_rep.file[i]);
    }
    gcall(sub_000432D0, 0, 0);
    for (i = 0; i < want; i++) {
        uint32_t sc = s_rep.ctx[i] ? lookup(s_rep.ctx[i], FOURCC_SCNE, i == commish ? s_rep.wcommish : s_rep.wcoach) : 0, lod = 0, m;
        int n = got, j;
        if (!sc) {
            char nm[24]; int c;
            for (c = 0; c < 23 && MEM16(s_rep.file[i] + 2u * (uint32_t)c); c++) nm[c] = (char)MEM16(s_rep.file[i] + 2u * (uint32_t)c);
            nm[c] = 0;
            fprintf(stderr, "[MCHOME] reporters: %s did not load (no SCNE %s)\n", nm, i == commish ? "commish01" : "coach");
            if (s_rep.ctx[i]) gcall(sub_000432F0, s_rep.ctx[i], 0);
            continue;
        }
        if (n != i) {
            uint32_t t = s_rep.ctx[n]; s_rep.ctx[n] = s_rep.ctx[i]; s_rep.ctx[i] = t;
            t = s_rep.slot[n]; s_rep.slot[n] = s_rep.slot[i]; s_rep.slot[i] = t;
            t = s_rep.file[n]; s_rep.file[n] = s_rep.file[i]; s_rep.file[i] = t;
        }
        s_rep.scene[n] = sc;
        s_rep.kind[n] = i == commish;
        if (i == commish) {                              /* one skinned node: the suit, his own head */
            uint32_t a = MEM32(sc + 0x28u), c = MEM32(sc + 0x24u), q;
            s_rep.body[n] = s_rep.head[n] = 0;
            for (q = 0; q < c && q < 64 && rep_ok(a); q++) {
                uint32_t nd = a + q * 0x60u, sh = MEM32(nd + 8u);
                if (rep_ok(sh) && MEM16(sh + 0x50u) == REP_NJ) { s_rep.body[n] = nd; break; }
            }
        } else {
            s_rep.body[n] = rep_rec(sc, 0x24u, 0x28u, 0x60u, "coachBodyGrp1");
            s_rep.head[n] = rep_rec(sc, 0x24u, 0x28u, 0x60u, "coachHeadGrp1");
            lod = rep_rec(sc, 0x24u, 0x28u, 0x60u, "coachLodGrp1");
        }
        if (!s_rep.body[n] || !rep_joints(s_rep.body[n], REP_NJ, s_rep.jl[n], s_rep.jp[n])) {
            fprintf(stderr, "[MCHOME] reporters: package %d: no 25-joint body; skipped\n", i);
            gcall(sub_000432F0, s_rep.ctx[n], 0);
            continue;
        }
        s_rep.hok[n] = s_rep.head[n] && rep_joints(s_rep.head[n], REP_NHJ, s_rep.hl[n], s_rep.hp[n]);
        if (lod) MEM32(lod + 0x0Cu) |= 0x10u;                                  /* hidden */
        MEM32(s_rep.body[n] + 0x0Cu) |= 0x4u;                                 /* no frustum test: the joints move them */
        if (s_rep.head[n]) { if (s_rep.hok[n]) MEM32(s_rep.head[n] + 0x0Cu) |= 0x4u; else MEM32(s_rep.head[n] + 0x0Cu) |= 0x10u; }
        for (j = 0; j < (int)(sizeof k_rep_hide / sizeof k_rep_hide[0]); j++)
            if ((m = rep_rec(sc, 0x1Cu, 0x20u, 0x80u, k_rep_hide[j]))) MEM32(m + 8u) |= 1u;
        {   /* research: NFL2K5_MC_HOME_PRESS_REP_HIDE="mat,mat" hides more materials */
            const char *e = getenv("NFL2K5_MC_HOME_PRESS_REP_HIDE");
            while (e && *e) {
                char nm[48]; int c = 0;
                while (*e && *e != ',' && c < 47) nm[c++] = *e++;
                nm[c] = 0; if (*e == ',') e++;
                if ((m = rep_rec(sc, 0x1Cu, 0x20u, 0x80u, nm))) MEM32(m + 8u) |= 1u;
            }
        }
        s_rep.thigh[n] = 0.0f;
        got++;
    }
    s_rep.n = got;
    rep_seats();
    g_ebx = ebx; g_esi = esi; g_edi = edi; g_ebp = ebp;
    fprintf(stderr, "[MCHOME] reporters: %d of %d coach packages in from the disc (first %s.iff) in %lu ms\n", got, want,
            k_rep_file[base], (unsigned long)(GetTickCount() - t0));
}

/* the packages go a second after the press conference: the front end's heap is small and the
 * home's other screens need it; the delay keeps them in while the last frames are still drawn */
static void rep_unload_service(void)
{
    if (s_rep.unload_in > 0 && --s_rep.unload_in == 0) rep_unload();
}
static void rep_unload(void)
{
    int i;
    for (i = 0; i < s_rep.n; i++) if (s_rep.ctx[i]) gcall(sub_000432F0, s_rep.ctx[i], 0);
    if (s_rep.n) fprintf(stderr, "[MCHOME] reporters: %d packages unloaded\n", s_rep.n);
    s_rep.n = 0; s_rep.tried = 0; s_rep.nseat = 0; s_rep.unload_in = 0;
    memset(s_rep.scene, 0, sizeof s_rep.scene);
}

static void rep_rot(int ax, float deg, float R[3][3])
{
    float a = deg * 0.017453293f, c = cosf(a), s = sinf(a);
    memset(R, 0, 36);
    R[0][0] = R[1][1] = R[2][2] = 1.0f;
    if (ax == 0) { R[1][1] = c; R[1][2] = -s; R[2][1] = s; R[2][2] = c; }
    else if (ax == 1) { R[0][0] = c; R[0][2] = s; R[2][0] = -s; R[2][2] = c; }
    else { R[0][0] = c; R[0][1] = -s; R[1][0] = s; R[1][1] = c; }
}
static void rep_mul(float a[3][3], float b[3][3], float o[3][3])
{
    int i, j;
    for (i = 0; i < 3; i++) for (j = 0; j < 3; j++) o[i][j] = a[i][0] * b[0][j] + a[i][1] * b[1][j] + a[i][2] * b[2][j];
}
static void rep_vec(float a[3][3], const float v[3], float o[3])
{
    int i;
    for (i = 0; i < 3; i++) o[i] = a[i][0] * v[0] + a[i][1] * v[1] + a[i][2] * v[2];
}
static float rep_dot(const float *a, const float *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
static float rep_norm(float *a) { float l = sqrtf(rep_dot(a, a)); if (l > 1e-6f) { a[0] /= l; a[1] /= l; a[2] /= l; } return l; }
static void rep_between(const float *a, const float *b, float R[3][3])
{
    float k[3] = { a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0] };
    float c = rep_dot(a, b), s2 = rep_dot(k, k), K[3][3], K2[3][3], f;
    int i, j;
    memset(R, 0, 36); R[0][0] = R[1][1] = R[2][2] = 1;
    if (s2 < 1e-10f) return;
    K[0][0] = 0; K[0][1] = -k[2]; K[0][2] = k[1];
    K[1][0] = k[2]; K[1][1] = 0; K[1][2] = -k[0];
    K[2][0] = -k[1]; K[2][1] = k[0]; K[2][2] = 0;
    rep_mul(K, K, K2);
    f = (1.0f - c) / s2;
    for (i = 0; i < 3; i++) for (j = 0; j < 3; j++) R[i][j] += K[i][j] + K2[i][j] * f;
}
static void rep_turn(float Rw[][3][3], float Pw[][3], float R[3][3], const float *pivot, const int *js, int n)
{
    int i, k;
    for (i = 0; i < n; i++) {
        float M[3][3], d[3], t[3];
        int j = js[i];
        if (j < 0) continue;
        rep_mul(R, Rw[j], M);
        memcpy(Rw[j], M, sizeof M);
        for (k = 0; k < 3; k++) d[k] = Pw[j][k] - pivot[k];
        rep_vec(R, d, t);
        for (k = 0; k < 3; k++) Pw[j][k] = pivot[k] + t[k];
    }
}
/* two-bone IK of one arm (humerus, twist, elbow, wrist, hand) onto T, the elbow toward pole p */
static void rep_arm(float Rw[][3][3], float Pw[][3], const int *j, const float *T, const float *pole)
{
    float S[3], E[3], H[3], u[3], v[3], p[3], e2[3], h1[3], a1[3], b1[3], R[3][3], lu, ll, d, ca, sa;
    int k;
    memcpy(S, Pw[j[0]], 12); memcpy(E, Pw[j[2]], 12); memcpy(H, Pw[j[4]], 12);
    for (k = 0; k < 3; k++) { a1[k] = E[k] - S[k]; b1[k] = H[k] - E[k]; u[k] = T[k] - S[k]; p[k] = pole[k]; }
    lu = sqrtf(rep_dot(a1, a1)); ll = sqrtf(rep_dot(b1, b1));
    d = rep_norm(u);
    if (lu < 1.0f || ll < 1.0f) return;
    if (d > lu + ll - 0.5f) d = lu + ll - 0.5f;
    if (d < fabsf(lu - ll) + 1.0f) d = fabsf(lu - ll) + 1.0f;
    ca = (lu * lu + d * d - ll * ll) / (2.0f * lu * d);
    if (ca > 1) ca = 1; if (ca < -1) ca = -1;
    sa = sqrtf(1.0f - ca * ca);
    rep_norm(p);
    { float pd = rep_dot(p, u); for (k = 0; k < 3; k++) v[k] = p[k] - pd * u[k]; }
    rep_norm(v);
    for (k = 0; k < 3; k++) e2[k] = S[k] + lu * (ca * u[k] + sa * v[k]);
    { float x[3], y[3]; for (k = 0; k < 3; k++) { x[k] = E[k] - S[k]; y[k] = e2[k] - S[k]; } rep_norm(x); rep_norm(y); rep_between(x, y, R); }
    rep_turn(Rw, Pw, R, S, j, 5);
    memcpy(h1, Pw[j[4]], 12);
    { float x[3], y[3]; for (k = 0; k < 3; k++) { x[k] = h1[k] - e2[k]; y[k] = S[k] + u[k] * d - e2[k]; } rep_norm(x); rep_norm(y); rep_between(x, y, R); }
    rep_turn(Rw, Pw, R, e2, j + 2, 3);
}

/* the legs only (joints 0..8): hip height above the floor when the lowest foot joint rests at
 * its bind height, for a thigh angle; the knee follows so the shin hangs straight down */
static void rep_fk(int n, const float (*loc)[3][3], float Rw[REP_NJ][3][3], float Pw[REP_NJ][3])
{
    int i;
    for (i = 0; i < REP_NJ; i++) {
        int p = s_rep.jp[n][i];
        if (p < 0) { memcpy(Rw[i], loc[i], 36); memcpy(Pw[i], s_rep.jl[n][i], 12); }
        else {
            float t[3];
            rep_mul(Rw[p], (float (*)[3])loc[i], Rw[i]);
            rep_vec(Rw[p], s_rep.jl[n][i], t);
            Pw[i][0] = Pw[p][0] + t[0]; Pw[i][1] = Pw[p][1] + t[1]; Pw[i][2] = Pw[p][2] + t[2];
        }
    }
}
static void rep_pose(int n, int seat, float thigh, float t, float raise, float Rw[REP_NJ][3][3], float Pw[REP_NJ][3])
{
    /* the coach skeleton (c??.iff): 0 root (hips, the model's origin), 1-4 l femur tibia foot toes,
     * 5-8 the right, 9 waist, 10 thorax, 11 neck, 12 head, 13-18 l collar humerus twist elbow wrist
     * hand, 19-24 the right; bind = T-pose facing +z, the left side on +x */
    static const int armL[5] = { 14, 15, 16, 17, 18 }, armR[5] = { 20, 21, 22, 23, 24 };
    /* commish01: no twist joints, 13-17 l collar humerus elbow wrist hand, 18-22 the right, 23 / 24 shoulder pads */
    static const int carmL[5] = { 14, -1, 15, 16, 17 }, carmR[5] = { 19, -1, 20, 21, 22 };
    float loc[REP_NJ][3][3], ph = 1.7f * (float)seat;
    int i, s;
    for (i = 0; i < REP_NJ; i++) rep_rot(0, 0.0f, loc[i]);
    rep_rot(0, thigh, loc[1]); rep_rot(0, thigh, loc[5]);          /* thighs forward */
    rep_rot(0, -thigh, loc[2]); rep_rot(0, -thigh, loc[6]);        /* knees: the shins straight down */
    rep_rot(0, 4.0f + 1.2f * sinf(t * 1.25f + ph), loc[9]);       /* a slight lean, breathing */
    {   /* the head: toward the podium, a slow look around */
        float R1[3][3], R2[3][3];
        rep_rot(1, 7.0f * sinf(t * 0.31f + ph) + (float)((seat * 5) % 7 - 3), R1);
        rep_rot(0, 3.0f + 2.0f * sinf(t * 0.23f + 2.0f * ph), R2);
        rep_mul(R1, R2, loc[12]);
    }
    rep_fk(n, (const float (*)[3][3])loc, Rw, Pw);
    for (s = 0; s < 2; s++) {
        const int *j = s_rep.kind[n] ? (s ? carmR : carmL) : (s ? armR : armL);
        int hip = s ? 5 : 1, knee = s ? 6 : 2, k;
        float side = s ? -1.0f : 1.0f, T[3], pole[3] = { side * 0.8f, -0.3f, -1.0f };
        for (k = 0; k < 3; k++) T[k] = Pw[hip][k] + (Pw[knee][k] - Pw[hip][k]) * 0.62f;
        T[0] -= side * 2.0f; T[1] += 11.0f;
        if (s == 1 && raise > 0.0f) {                              /* the asker's hand up */
            float U[3] = { Pw[j[0]][0] - 6.0f, Pw[j[0]][1] + 52.0f, Pw[j[0]][2] + 14.0f };
            float w = raise * raise * (3.0f - 2.0f * raise);
            for (k = 0; k < 3; k++) T[k] += (U[k] - T[k]) * w;
            pole[1] = -0.3f - 0.7f * w; pole[2] = -1.0f + 0.8f * w;
        }
        rep_arm(Rw, Pw, j, T, pole);
    }
}

/* the thigh angle that puts the feet on the floor with the hips just above the seat */
static float rep_solve(int n)
{
    float Rw[REP_NJ][3][3], Pw[REP_NJ][3], best = -88.0f, err = 1e9f, a;
    for (a = -100.0f; a <= -60.0f; a += 2.0f) {
        float loc[REP_NJ][3][3], foot = 1e9f, hip;
        int i;
        for (i = 0; i < REP_NJ; i++) rep_rot(0, 0.0f, loc[i]);
        rep_rot(0, a, loc[1]); rep_rot(0, a, loc[5]); rep_rot(0, -a, loc[2]); rep_rot(0, -a, loc[6]);
        rep_fk(n, (const float (*)[3][3])loc, Rw, Pw);
        for (i = 1; i <= 8; i++) if (i != 1 && i != 5 && Pw[i][1] < foot) foot = Pw[i][1];
        hip = Pw[0][1] - foot;                                       /* hips above the lowest foot joint */
        if (fabsf(hip - 55.0f) < err) { err = fabsf(hip - 55.0f); best = a; }   /* the hip joints ~8 cm over the 47 cm seat */
    }
    return best;
}

static void rep_write_mats(uint32_t mats, int nj, float R[][3][3], float P[][3], const float W[3][3], const float off[3])
{
    int i, r, c;
    for (i = 0; i < nj; i++) {
        float M[3][3], T[3];
        uint32_t m = mats + (uint32_t)i * 64u;
        rep_mul((float (*)[3])W, R[i], M);
        rep_vec((float (*)[3])W, P[i], T);
        for (r = 0; r < 3; r++) {
            for (c = 0; c < 3; c++) MEMF(m + (uint32_t)(r * 16 + c * 4)) = M[c][r];
            MEMF(m + (uint32_t)(r * 16 + 12)) = 0.0f;
        }
        MEMF(m + 48u) = T[0] + off[0]; MEMF(m + 52u) = T[1] + off[1]; MEMF(m + 56u) = T[2] + off[2]; MEMF(m + 60u) = 1.0f;
    }
}

/* every reporter, in the press screen's model pass (the page camera 0xCB8860 is active: centimetres
 * from the player's hips at the podium, x mirrored as the room's, press_flip_x) */
static void rep_draw(void)
{
    static int told;
    float t = s_h.anim, dt;
    static float last_t;
    int si;
    if (!rep_on() || !s_h.shown || !s_h.room) return;
    dt = t - last_t; last_t = t;
    if (!(dt > 0.0f && dt < 0.25f)) dt = 1.0f / 60.0f;
    for (si = 0; si < s_rep.nseat; si++) {
        float Rw[REP_NJ][3][3], Pw[REP_NJ][3], W[3][3], off[3], x, z, foot = 1e9f;
        uint32_t mats;
        int r, c, k, asking, i = s_rep.spk[si];
        if (i < 0 || i >= s_rep.n || !s_rep.scene[i]) continue;
        r = s_rep.seat[si] / 6; c = s_rep.seat[si] % 6;
        asking = r == 1 && c == 1 + (s_w.reporter % 4);
        {
            float goal = asking && !s_w.done && s_w.phase == 0 ? 1.0f : 0.0f;
            s_rep.raise[si] += (goal - s_rep.raise[si]) * (dt * 5.0f > 1.0f ? 1.0f : dt * 5.0f);
        }
        if (s_rep.thigh[i] == 0.0f) s_rep.thigh[i] = rep_solve(i);
        rep_pose(i, si, s_rep.thigh[i], t, s_rep.raise[si], Rw, Pw);
        for (k = 1; k <= 8; k++) if (k != 1 && k != 5 && Pw[k][1] < foot) foot = Pw[k][1];
        x = 2.25f + 1.1f * (float)c; z = 4.0f + 1.25f * (float)r;
        /* facing the podium (room -z: a half turn), the hips over the seat a little behind its middle */
        rep_rot(1, 180.0f, W);                       /* z is not mirrored: -z in the game's space too */
        off[0] = (press_flip_x() ? PODIUM_X - x : x - PODIUM_X) * MODEL_UNITS;
        off[1] = -(PODIUM_Y + model_hip()) * MODEL_UNITS + (2.0f - foot);   /* the toes' joint 2 cm above the floor */
        off[2] = (z + 0.04f - PODIUM_Z) * MODEL_UNITS;
        /* the root is at the model's origin in x / z: put it at the seat */
        { float hp[3]; rep_vec(W, Pw[0], hp); off[0] -= hp[0]; off[2] -= hp[2]; }
        mats = MEM32(s_rep.body[i] + 0x14u);
        if (!rep_ok(mats)) continue;
        rep_write_mats(mats, REP_NJ, Rw, Pw, (const float (*)[3])W, off);
        if (s_rep.hok[i] && rep_ok(MEM32(s_rep.head[i] + 0x14u))) {
            static const int body_of[3] = { 10, 11, 12 };
            float R[REP_NHJ][3][3], P[REP_NHJ][3];
            for (k = 0; k < REP_NHJ; k++) {
                if (k < 3) { memcpy(R[k], Rw[body_of[k]], 36); memcpy(P[k], Pw[body_of[k]], 12); }
                else {
                    int p = s_rep.hp[i][k] < 0 ? 0 : s_rep.hp[i][k];
                    float tt[3];
                    memcpy(R[k], R[p], 36);
                    rep_vec(R[p], s_rep.hl[i][k], tt);
                    P[k][0] = P[p][0] + tt[0]; P[k][1] = P[p][1] + tt[1]; P[k][2] = P[p][2] + tt[2];
                }
            }
            rep_write_mats(MEM32(s_rep.head[i] + 0x14u), REP_NHJ, R, P, (const float (*)[3])W, off);
        }
        gcall(sub_0002DE60, s_rep.scene[i], 0);
        if (!told) fprintf(stderr, "[MCHOME] reporters: package %d at seat %d,%d thigh %.0f hips %.0f cm\n", i, r, c, s_rep.thigh[i], Pw[0][1] - foot + 2.0f);
    }
    if (!told++) fprintf(stderr, "[MCHOME] reporters: %d seated from %d packages\n", s_rep.nseat, s_rep.n);
}

static void press_people_draw(void)
{
    static uint32_t req, fr;
    uint32_t ebx = g_ebx, esi = g_esi, edi = g_edi, ebp = g_ebp, keep = MEM32(0x00CB8B14u), sp = g_esp, keep1c;
    int i, drawn = 0;
    if (!s_h.shown || !s_h.room || !me_rec()) return;
    if (!req) { req = h_alloc(0x20u, 16); fr = h_alloc(0x200u, 16); if (!req || !fr) return; }
    if (MEM32(0x00CB8820u)) { MEM32(0x00CB8820u) = 0; gcall(sub_00091320, 0, 0); }   /* as the page's draw does after its create */
    MEM32(0x00CB8828u) = 0x00A52888u;                                                  /* the page's idle pose object */
    gcall(sub_0002AD80, s_h.camsave, 0);
    gcall(sub_0002AC80, 0x00CB8860u, 0);
    keep1c = MEM32(me_rec() + 0x1Cu);
    if (press_sleeves() >= 0) MEM32(me_rec() + 0x1Cu) = (keep1c & ~3u) | (uint32_t)press_sleeves();   /* for this draw only */
    for (i = -1; i < s_people_n; i++) {
        uint32_t rec = i < 0 ? me_rec() : s_people_rec[i], model, k, mtx = fr, buf = fr + 0x40u;
        const int on_stage = i >= 0 && getenv("NFL2K5_MC_HOME_PEOPLE_STAGE") != NULL;   /* research: beside the podium, facing the room */
        float x = PODIUM_X, z = PODIUM_Z, floor_y = PODIUM_Y, dy;
        int facing_room = 1;
        if (i >= 0) {
            x = 2.25f + 1.1f * (float)(i % 6); z = 4.0f; floor_y = 0.0f; facing_room = 0;
            if (on_stage) { static const float sx[6] = { 2.2f, 3.3f, 6.7f, 7.8f, 1.6f, 8.4f }; x = sx[i]; z = 1.3f; floor_y = PODIUM_Y; facing_room = 1; }
        }
        for (k = 0; k < 0x20u; k += 4) MEM32(req + k) = 0;
        MEM32(req) = rec;
        MEM32(req + 0x10u) = 0x05000000u | (MEM32(0x00CB8BB0u) << 27);
        MEM32(req + 0x14u) = MEM32(0x00CB882Cu);
        model = gcall(sub_00091800, req, 0);
        if (!model) { static int nolog; if (nolog++ < 3) fprintf(stderr, "[MCHOME] podium: no model for record %08X (slot %d)\n", rec, i + 1); break; }
        MEM32(0x00CB8B14u) = rec;
        PUSH32(g_esp, buf); PUSH32(g_esp, 0x0051CD70u); PUSH32(g_esp, MEM32(0x00CB882Cu));
        gcall(sub_000DF700, MEM32(0x00CB8828u), 0x01FFFFFFu); g_esp = sp;
        if (i >= 0 && press_seated() && !on_stage) { static int logged; seat_pose(buf, i, !logged++); }
        gcall(sub_00091890, buf, 0);
        PUSH32(g_esp, MEM32(0x00CB882Cu));
        gcall(sub_000DF2F0, MEM32(0x00CB8828u), 0); g_esp = sp;
        dy = (float)g_fp_stack[g_fp_top] - MEMF(0x004E5CACu);
        g_fp_top = (g_fp_top + 1u) & 7u;
        for (k = 0; k < 0x40u; k += 4) MEM32(mtx + k) = 0;
        /* in the page camera's space: centimetres from the player's hips at the podium */
        MEMF(mtx + 0x00u) = facing_room ? 1.0f : -1.0f; MEMF(mtx + 0x14u) = 1.0f; MEMF(mtx + 0x28u) = facing_room ? 1.0f : -1.0f; MEMF(mtx + 0x3Cu) = 1.0f;
        MEMF(mtx + 0x30u) = (press_flip_x() ? PODIUM_X - x : x - PODIUM_X) * MODEL_UNITS;
        MEMF(mtx + 0x34u) = dy + (floor_y - PODIUM_Y) * MODEL_UNITS;
        MEMF(mtx + 0x38u) = (z - PODIUM_Z) * MODEL_UNITS;
        if (i >= 0 && press_seated() && !on_stage) {
            MEMF(mtx + 0x34u) += env_f("NFL2K5_MC_HOME_PRESS_SEAT_DY", -0.45f) * MODEL_UNITS;
            MEMF(mtx + 0x38u) += env_f("NFL2K5_MC_HOME_PRESS_SEAT_DZ", 0.0f) * MODEL_UNITS;
        }
        PUSH32(g_esp, model); gcall(sub_003CA3D0, buf, 0x19u); g_esp = sp;
        gcall(sub_000918D0, rec, model);
        PUSH32(g_esp, model); gcall(sub_00093800, rec, mtx); g_esp = sp;
        PUSH32(g_esp, model); gcall(sub_00093850, rec, 0x01FFFFFFu); g_esp = sp;
        drawn++;
    }
    gcall(sub_000913B0, 0, 0);
    helmet_off_slots(drawn);
    gcall(sub_000916F0, 0, 0);
    gcall(sub_001C3600, 0, 0);
    MEM32(me_rec() + 0x1Cu) = keep1c;                                                  /* the record as it was */
    if (s_stage_kind == STG_PRESS) rep_draw();                                                                        /* the reporters, same camera */
    if (press_cover() > 0.0f) {          /* the models draw after the UI pass: the fade's black goes over them too */
        gcall(sub_0002AC80, gcall(sub_00069180, 0, 0), 0);
        press_cover_rect();
        if (press_cover() >= 0.99f && s_w.w[0]) { h_put(s_w.w[0], s_w.panel == P_INTERVIEW ? "ON THE SIDELINE" : "POSTGAME PRESS CONFERENCE"); text(s_w.w[0], 0, 320.0f, 238.0f, 0xFFFFFFFFu); }
    }
    gcall(sub_0002AC80, s_h.camsave, 0);
    MEM32(0x00CB8B14u) = keep;
    g_esp = sp; g_ebx = ebx; g_esi = esi; g_edi = edi; g_ebp = ebp;
    {
        static int told;
        if (!told++) fprintf(stderr, "[MCHOME] podium: %d models drawn (the player and %d teammates)\n", drawn, drawn - 1);
    }
}

/* The press screen's create (the Edit Player page's, sub_00346B90) queues the player's team and
 * uniform packages (sub_00091940: sub_0004A400 by the team's code, sub_00043F50) and, while any load
 * is pending ([0xB09584] != 0), runs the game's blocking Loading screen (sub_0014E4B0 -> sub_0014E3A0,
 * its test sub_0014D410 -> sub_000432C0). So the same loads are queued here first, the picture fades
 * to black while they stream in on ordinary frames, and the screen goes up once nothing is pending:
 * its create finds the packages in and never shows the Loading box. Then the room fades in. */
static void press_preload(void)
{
    uint32_t rec = me_rec(), ebx = g_ebx, esi = g_esi, edi = g_edi, ebp = g_ebp, tbl, team = 0, queued = 0;
    int i, n;
    {   /* tests / videos: NFL2K5_MC_HOME_REC_SECONDS=n (with NFL2K5_REC=<prefix>) records the press
         * conference from the fade-out on, the presented frames and the game's mix, to MP4 */
        extern void xbox_PresentRecord(int seconds);
        const char *e = getenv("NFL2K5_MC_HOME_REC_SECONDS");
        if (e && atoi(e) > 0) { xbox_PresentRecord(atoi(e)); fprintf(stderr, "[MCHOME] press: recording %d s\n", atoi(e)); }
    }
    s_w.press_wait = 0; s_w.press_wait_t = 0.0f; s_w.press_fade_t = 0.0f;
    if (s_w.panel == P_INTERVIEW) stad_start();
    if (!rec || !week_model_mode()) { press_screen_open(); return; }
    if (s_press_pushed) { s_w.press_wait = 1; return; }      /* from the interview: his uniform is in, only the fade */
    tbl = MEM32(0x00B72918u);
    n = gaddr_ok(tbl) ? (int)MEM32(tbl + 0x18u) : 0;
    for (i = 0; i < n && i < 512; i++) {                  /* as the create: the record's team entry (0x1F4 each) */
        uint32_t e = MEM32(tbl + 0x1Cu) + (uint32_t)i * 0x1F4u;
        if (gcall(sub_000C4060, e, rec)) { team = e; break; }
    }
    MEM32(0x00CB8B14u) = rec;
    MEM32(0x00CB8B10u) = team;
    gcall(sub_00069E60, team, 0);
    if (!gcall(sub_00064BE0, 0, 0)) queued = gcall(sub_00091940, rec, team);
    g_ebx = ebx; g_esi = esi; g_edi = edi; g_ebp = ebp;
    s_w.press_wait = 1;
    MH_LOG("press: uniform packages queued (team entry %08X, queued %u, pending %u) at %lu; fading out\n", team, queued,
           MEM32(0x00B09584u), (unsigned long)GetTickCount());
}

/* true while the press conference waits for its packages (the hub keeps running, fading to black) */
static int press_waiting(uint32_t fsm)
{
    float dt = frame_dt(fsm);
    if (!s_w.press_wait) { s_w.press_fade_t += dt; return 0; }
    s_w.press_wait_t += dt;
    s_w.t = 0.0f;
    if ((MEM32(0x00B09584u) == 0 && stad_ready() && s_w.press_wait_t >= 0.35f) || s_w.press_wait_t > 8.0f) {
        MH_LOG("press: packages in after %.2f s (pending %u); the press screen goes up\n", s_w.press_wait_t, MEM32(0x00B09584u));
        s_w.press_wait = 0;
        press_screen_open();
        s_w.t = 0.0f; s_w.press_fade_t = 0.0f;
    }
    return 1;
}

static void press_cover_rect(void)
{
    float a = press_cover();
    if (a > 0.0f) rect(-100.0f, -20.0f, 840.0f, 520.0f, (uint32_t)(a * 255.0f + 0.5f) << 24);
}

/* the black over the press room: rising while it waits, falling once the room is up */
static float press_cover(void)
{
    float a;
    if (!week_model_mode()) return 0.0f;
    if (s_w.press_wait) { a = s_w.press_wait_t / 0.3f; return a > 1.0f ? 1.0f : a; }
    a = 1.0f - (s_w.press_fade_t - 0.2f) / 0.45f;
    return a > 1.0f ? 1.0f : a < 0.0f ? 0.0f : a;
}

static void press_screen_close(void)
{
    if (!s_press_pushed) return;
    s_press_pushed = 0;
    if (s_rep.n) s_rep.unload_in = 60;
    gcall(sub_0006E450, MAIN_FSM_EARLY, s_h.header[SCR_HUB]);
    fprintf(stderr, "[MCHOME] podium: the press screen popped\n");
}

/* a stage point on the UI's 640 x 480 (as project_host, with the stage's camera) */
static int stage_project(const float p[3], float *sx, float *sy)
{
    float f[3], r[3], u[3], d[3], len, z, tn, ar = s_h.host_ar;
    int i;
    for (i = 0; i < 3; i++) { f[i] = s_stage.at[i] - s_stage.eye[i]; d[i] = p[i] - s_stage.eye[i]; }
    len = sqrtf(f[0] * f[0] + f[1] * f[1] + f[2] * f[2]); if (len <= 0.0f) return 0;
    for (i = 0; i < 3; i++) f[i] /= len;
    r[0] = f[2]; r[1] = 0.0f; r[2] = -f[0];
    len = sqrtf(r[0] * r[0] + r[2] * r[2]); if (len <= 0.0f) return 0;
    r[0] /= len; r[2] /= len;
    u[0] = f[1] * r[2] - f[2] * r[1]; u[1] = f[2] * r[0] - f[0] * r[2]; u[2] = f[0] * r[1] - f[1] * r[0];
    z = d[0] * f[0] + d[1] * f[1] + d[2] * f[2];
    if (z < 0.1f) return 0;
    tn = 1.0f / tanf(s_stage.fov_y * 0.5f * 3.14159265f / 180.0f);
    *sx = (((d[0] * r[0] + d[1] * r[1] + d[2] * r[2]) / z) * tn / ar * 0.5f + 0.5f) * 720.0f - 40.0f;
    *sy = (0.5f - ((d[0] * u[0] + d[1] * u[1] + d[2] * u[2]) / z) * tn * 0.5f) * 480.0f;
    return 1;
}

/* ---- panels: drawing (rects inside the UI camera, text after) ------------------------------- */
static void panel_rects(void)
{
    int m;
    if (!s_w.panel) return;
    if (s_w.panel == P_SOCIAL) { so_panel_rects(); return; }
    if (s_w.panel >= P_RIVALS) { rivals_panel_rects(); return; }
    if (week_talk() && s_w.press_wait) { press_cover_rect(); return; }    /* the home under the fade, nothing else */
    if (s_w.panel == P_PRESSER && s_h.host) {
        /* the 3D press room is under this: a lower third for the question and the answers */
        rect(20.0f, 294.0f, 600.0f, 150.0f, 0xC8000000u);
        rect(20.0f, 294.0f, 600.0f, 3.0f, 0xFFC8202Cu);
        rect(150.0f, 14.0f, 340.0f, 26.0f, 0xA0000000u);              /* the title over the ceiling lights */
    } else if (s_w.panel == P_PRESSER) {
        /* the press room: a step-and-repeat backdrop, the table, the microphones */
        int r, c;
        rect(0.0f, 0.0f, 640.0f, 480.0f, 0xFF0C1630u);
        for (r = 0; r < 6; r++)
            for (c = 0; c < 6; c++) {
                float x = 12.0f + 108.0f * (float)c + ((r & 1) ? 54.0f : 0.0f), y = 18.0f + 48.0f * (float)r;
                rect(x, y, 84.0f, 28.0f, 0xFF15254Au);
                rect(x + 4.0f, y + 4.0f, 10.0f, 20.0f, 0xFFB8202Cu);
            }
        rect(0.0f, 300.0f, 640.0f, 180.0f, 0xFF0A0A10u);
        rect(130.0f, 244.0f, 380.0f, 70.0f, 0xFF1C1C22u);            /* the table */
        rect(130.0f, 244.0f, 380.0f, 6.0f, 0xFF3A3A46u);
        rect(240.0f, 262.0f, 160.0f, 26.0f, 0xFFE8E8E8u);            /* the name card */
        for (c = 0; c < 4; c++) {
            float x = 262.0f + 34.0f * (float)c;
            rect(x, 214.0f, 4.0f, 32.0f, 0xFF101010u);
            rect(x - 5.0f, 204.0f, 14.0f, 14.0f, 0xFF202020u);
            rect(x - 6.0f, 218.0f, 16.0f, 8.0f, c & 1 ? 0xFF2050C0u : 0xFFC03030u);
        }
        rect(250.0f, 96.0f, 140.0f, 116.0f, 0xFF26254Au);            /* the player's frame */
        if (s_h.w_nophoto) {
            uint32_t t = lookup(0, FOURCC_TXTR, s_h.w_nophoto);
            if (t) rect_tex(262.0f, 104.0f, 116.0f, 104.0f, t, 0xFFFFFFFFu);
        }
        rect(20.0f, 294.0f, 600.0f, 150.0f, 0xD0000000u);
        rect(30.0f, 302.0f, 110.0f, 104.0f, 0xFF26254Au);            /* the reporter */
        {
            uint32_t t = lookup(0, FOURCC_TXTR, s_h.w_nophoto);
            if (t) rect_tex(35.0f, 307.0f, 100.0f, 94.0f, t, 0xFFC8D0FFu);
        }
    } else if (s_w.panel == P_INTERVIEW) {
        if (!s_h.host) rect(0.0f, 0.0f, 640.0f, 480.0f, 0x90000000u);
        rect(20.0f, 312.0f, 600.0f, 132.0f, 0xD0080C18u);             /* the lower third */
        rect(20.0f, 286.0f, 290.0f, 26.0f, 0xF0B01824u);              /* her name over it: she is off camera */
        rect(20.0f, 310.0f, 600.0f, 2.0f, 0xFFE8E8E8u);
        rect(20.0f, 24.0f, 300.0f, s_w.phase == 2 || s_w.done ? 170.0f : 60.0f, 0xB0000000u);
    } else rect(40.0f, 40.0f, 560.0f, 360.0f, 0xD0101014u);
    if (s_w.panel == P_STATUS)
        for (m = 0; m < METERS; m++) meter_bar(372.0f, 100.0f + 34.0f * (float)m, m);
    if ((s_w.panel == P_INTERVIEW || s_w.panel == P_PRESSER) && s_w.phase == 1) {
        float y0 = s_w.panel == P_PRESSER ? 352.0f : 362.0f, x0 = s_w.panel == P_PRESSER ? 170.0f : 40.0f;
        rect(x0, y0 - 21.0f + 22.0f * (float)s_w.pick, 610.0f - x0, 20.0f, (uint32_t)(0x90 + (int)(60.0f * sinf(s_h.anim * 5.0f))) << 24 | 0x26254Au);
    }
    if (s_w.panel == P_FILM && s_w.phase == 1)
        rect(70.0f, 176.0f + 30.0f * (float)s_w.pick, 500.0f, 24.0f, (uint32_t)(0x90 + (int)(60.0f * sinf(s_h.anim * 5.0f))) << 24 | 0x26254Au);
    /* the arrows after an answer: on the interview's top-left card, or in the presser's corner */
    if ((s_w.panel == P_INTERVIEW || s_w.panel == P_PRESSER) && (s_w.phase == 2 || s_w.done)) {
        float x = s_w.panel == P_PRESSER ? 606.0f : 298.0f, y = s_w.panel == P_PRESSER ? 112.0f : 92.0f;
        if (s_w.panel == P_PRESSER) rect(350.0f, 90.0f, 276.0f, 124.0f, 0xC0000000u);
        for (m = 0; m < METERS; m++) {
            int d = s_w.done ? s_w.sum[m] : s_w.delta[m];
            if (d) arrow(x, y + 26.0f * (float)m, d > 0, d > 0 ? 0xFF2FD27Eu : 0xFFFF4848u);
        }
    }
    if (week_talk()) press_cover_rect();        /* the fade through black around the uniform's loading */
}

static void panel_text(void)
{
    char b[STR_CHARS], m[32];
    int i, n;
    s_w.wn = 0;
    if (!s_w.panel) return;
    if (s_w.panel == P_SOCIAL) { so_panel_text(); return; }
    if (s_w.panel >= P_RIVALS) { rivals_panel_text(); return; }
    if (week_talk() && press_cover() >= 0.5f) {   /* black: only the title card */
        float a = press_cover();
        if (a >= 0.99f) tx(s_w.panel == P_INTERVIEW ? "ON THE SIDELINE" : "POSTGAME PRESS CONFERENCE", 320.0f, 238.0f, 0xFFFFFFFFu);
        return;
    }
    switch (s_w.panel) {
    case P_STATUS: {
        int g = my_group();
        tx("CAREER STATUS", 320.0f, 60.0f, 0xFFFFD040u);
        for (i = 0; i < METERS; i++) {
            snprintf(b, sizeof b, "%s  %d  %s", k_meter_name[i], s_c.meter[i], meter_word(s_c.meter[i]));
            tx(b, 196.0f, 106.0f + 34.0f * (float)i, 0xFFFFFFFFu);
        }
        snprintf(b, sizeof b, "Attribute points: %d   (earned %d in all)", s_c.sp, s_c.sp_total);
        tx(b, 320.0f, 254.0f, 0xFFFFFFFFu);
        snprintf(b, sizeof b, "This week: %d of %d drill points   Next: %s", s_c.wk_earned, WEEK_CAP, k_day[s_c.dday > DAYS ? DAYS : s_c.dday]);
        tx(b, 320.0f, 278.0f, 0xFFC0C0C0u);
        tx("Coach Trust: more points from drills", 320.0f, 306.0f, 0xFF909090u);
        tx("Chemistry 70+: a captain's point every week", 320.0f, 326.0f, 0xFF909090u);
        tx("Fan Support over 60: weekly endorsement money", 320.0f, 346.0f, 0xFF909090u);
        snprintf(b, sizeof b, "%s", k_group_name[g]);
        (void)b;
        tx("|CROSS| Back", 320.0f, 380.0f, 0xFFC0C0C0u);
        break; }
    case P_DRILLS: {
        int list[8], g = my_group();
        n = drills_for(g, list, 8);
        snprintf(b, sizeof b, "POSITION TRAINING   %s", k_group_name[g]);
        tx(b, 320.0f, 56.0f, 0xFFFFD040u);
        snprintf(b, sizeof b, "%s practice   Points %d   This week %d / %d", k_day[s_c.dday > DAYS ? DAYS : s_c.dday], s_c.sp, s_c.wk_earned, WEEK_CAP);
        tx(b, 320.0f, 80.0f, 0xFFC0C0C0u);
        for (i = 0; i < n; i++) {
            const Drill *d = &k_drills[list[i]];
            char st[40];
            uint32_t col = i == s_w.pick ? 0xFFFFFFFFu : 0xFF909090u;
            snprintf(b, sizeof b, "%s   -   %s", d->name, drill_status(list[i], st, sizeof st));
            tx(b, 320.0f, 116.0f + 44.0f * (float)i, col);
            tx(d->what, 320.0f, 136.0f + 44.0f * (float)i, i == s_w.pick ? 0xFFB0C8FFu : 0xFF707070u);
        }
        if (n) {
            const Drill *d = &k_drills[list[s_w.pick]];
            snprintf(b, sizeof b, "%d snaps an attempt   Gold %.0f  Silver %.0f  Bronze %.0f", DRILL_SNAPS, d->gold, d->silver, d->bronze);
            tx(b, 320.0f, 266.0f, 0xFFC0C0C0u);
        }
        tx("A drill pays 3 times full a week, then less, then 0.", 320.0f, 294.0f, 0xFF909090u);
        tx("Each visit is one practice day (Mon-Fri).", 320.0f, 314.0f, 0xFF909090u);
        tx("Pick your side, play, then quit practice to collect.", 320.0f, 334.0f, 0xFF909090u);
        if (s_w.msg[0]) tx(s_w.msg, 320.0f, 356.0f, 0xFFFF8080u);
        tx("|CROSS| Start drill   |CIRCLE| Back", 320.0f, 380.0f, 0xFFC0C0C0u);
        break; }
    case P_RESULT: {
        tx("PRACTICE REPORT", 320.0f, 60.0f, 0xFFFFD040u);
        snprintf(b, sizeof b, "%s: %d snap%s, %d attempt%s", s_w.armed ? k_drills[s_w.armed - 1].name : "Drill", s_w.snaps, s_w.snaps == 1 ? "" : "s",
                 s_w.attempts, s_w.attempts == 1 ? "" : "s");
        tx(b, 320.0f, 96.0f, 0xFFFFFFFFu);
        for (i = 0; i < s_w.nlog; i++) tx(s_w.log[i], 320.0f, 130.0f + 26.0f * (float)i, 0xFFC0C0C0u);
        if (!s_w.attempts) tx(s_w.snaps ? "Finish five snaps for an attempt to count." : "No snaps run: nothing scored.", 320.0f, 140.0f, 0xFF909090u);
        if (drill_wants_targets() && s_w.snaps) {
            snprintf(b, sizeof b, "Thrown your way %d   Caught %d   Incomplete %d", s_rx_targets, s_rx_catches, s_rx_drops);
            tx(b, 320.0f, 284.0f, 0xFFFFFFFFu);
        }
        snprintf(b, sizeof b, "Earned %d point%s   You have %d   This week %d / %d", s_w.earned, s_w.earned == 1 ? "" : "s", s_c.sp, s_c.wk_earned, WEEK_CAP);
        tx(b, 320.0f, 310.0f, 0xFF80FF80u);
        tx("Spend them: Upgrade Attributes (Mirror or Facility)", 320.0f, 340.0f, 0xFF909090u);
        tx("|CROSS| Continue", 320.0f, 380.0f, 0xFFC0C0C0u);
        break; }
    case P_UPGRADE: {
        int list[8];
        uint32_t rec = me_rec();
        n = upg_list(list);
        snprintf(b, sizeof b, "UPGRADE ATTRIBUTES   %s   Points %d", k_group_name[my_group()], s_c.sp);
        tx(b, 320.0f, 60.0f, 0xFFFFD040u);
        for (i = 0; i < n && rec; i++) {
            int a = list[i], r = MEM8(rec + 0x36u + (uint32_t)a);
            snprintf(b, sizeof b, "%s   %d   %s", k_rating[a], r, r >= 99 ? "MAX" : "");
            if (r < 99) snprintf(b + strlen(b), sizeof b - strlen(b), "+1 for %d pt%s", upg_cost(r), upg_cost(r) == 1 ? "" : "s");
            tx(b, 320.0f, 100.0f + 30.0f * (float)i, i == s_w.pick ? 0xFFFFFFFFu : 0xFF909090u);
        }
        if (s_w.msg[0]) tx(s_w.msg, 320.0f, 336.0f, 0xFF80FF80u);
        tx("|CROSS| Buy +1   |CIRCLE| Back", 320.0f, 380.0f, 0xFFC0C0C0u);
        break; }
    case P_FILM: {
        tx("FILM ROOM", 320.0f, 56.0f, 0xFFFFD040u);
        if (s_w.film_src[0]) tx_wrap(s_w.film_src, 52, 320.0f, 80.0f, 20.0f, 2, 0xFF909090u);
        if (!s_w.nfilm) { tx(s_w.msg[0] ? s_w.msg : "No film.", 320.0f, 200.0f, 0xFFC0C0C0u); tx("|CROSS| Back", 320.0f, 380.0f, 0xFFC0C0C0u); break; }
        if (s_w.done) {
            tx(s_w.msg, 320.0f, 200.0f, 0xFF80FF80u);
            tx("|CROSS| Back", 320.0f, 380.0f, 0xFFC0C0C0u);
            break;
        }
        {
            const QA *a = &s_w.film[s_w.qi];
            snprintf(b, sizeof b, "Question %d of %d", s_w.qi + 1, s_w.nfilm);
            tx(b, 320.0f, 126.0f, 0xFFC0C0C0u);
            tx_wrap(a->q, 64, 320.0f, 150.0f, 20.0f, 2, 0xFFFFFFFFu);
            if (s_w.phase >= 1)
                for (i = 0; i < a->na; i++) {
                    uint32_t col = s_w.phase == 2 ? (a->bonus[i] ? 0xFF60FF60u : i == s_w.chosen ? 0xFFFF6060u : 0xFF707070u)
                                                  : (i == s_w.pick ? 0xFFFFFFFFu : 0xFF909090u);
                    tx(a->a[i], 320.0f, 198.0f + 30.0f * (float)i, col);
                }
            if (s_w.phase == 2) tx(a->bonus[s_w.chosen] ? "Right." : "Not quite: the green one.", 320.0f, 330.0f, a->bonus[s_w.chosen] ? 0xFF60FF60u : 0xFFFF8080u);
            tx(s_w.phase == 1 ? "|CROSS| Answer   |CIRCLE| Leave" : "|CROSS| Continue   |CIRCLE| Leave",
               320.0f, 380.0f, 0xFFC0C0C0u);
        }
        break; }
    case P_INTERVIEW:
    case P_PRESSER: {
        const QA *a = &s_w.qa[s_w.qi];
        int pr = s_w.panel == P_PRESSER, chars = (int)(s_w.t * 45.0f);
        float qy = pr ? 318.0f : 332.0f, ay = pr ? 352.0f : 362.0f, cx = pr ? 385.0f : 320.0f;
        if (pr) {
            char me[48] = "", f[32], l[32];
            uint32_t rec = me_rec();
            tx("POSTGAME PRESS CONFERENCE", 320.0f, 30.0f, 0xFFFFFFFFu);
            if (rec) { rec_name(rec, 0x10, f, sizeof f); rec_name(rec, 0x14, l, sizeof l); snprintf(me, sizeof me, "%c. %s", f[0], l); }
            if (!s_h.host) tx(me, 320.0f, 268.0f, 0xFF101010u);
            else if (press_shot() == SHOT_PODIUM) tx(me, 320.0f, 284.0f, 0xFFFFFFFFu);       /* the player's name, a lower-third tag */
        } else {
            snprintf(b, sizeof b, "%s %d   %s %d", s_w.pg.me, s_w.pg.us, s_w.pg.opp, s_w.pg.them);
            tx("POSTGAME", 170.0f, 46.0f, 0xFFFFD040u);
            tx(b, 170.0f, 70.0f, 0xFFFFFFFFu);
        }
        if (pr) {
            tx(k_reporters[s_w.reporter][0], 102.0f, 424.0f, 0xFFFFFFFFu);
            tx(k_reporters[s_w.reporter][1], 102.0f, 441.0f, 0xFFB0B0B0u);
        } else {
            snprintf(b, sizeof b, "%s  -  %s", k_reporters[s_w.reporter][0], k_reporters[s_w.reporter][1]);
            tx(b, 165.0f, 305.0f, 0xFFFFFFFFu);
        }
        if (s_w.done) {
            tx(pr ? "That's all. Thanks, everybody."
                  : s_w.pg.won > 0 ? "Thanks for your time. Congratulations on the win."
                  : s_w.pg.won < 0 ? "Thanks for your time. Tough one today." : "Thanks for your time. Hard-fought tie.", cx, qy, 0xFFFFFFFFu);
            if (!pr && s_suzy_bye) tx(s_suzy_bye, cx, qy + 22.0f, 0xFFFFFFFFu);   /* her throw back to the booth, in her voice */
            tx("|CROSS| Continue", cx, 430.0f, 0xFFC0C0C0u);
        } else if (s_w.phase == 0) {
            (void)chars;                                       /* the question whole: never part-drawn */
            if (!pr && s_w.qi == 0 && s_suzy_praise_said) {       /* her praise, in her voice, then the question */
                tx(s_suzy_praise_said, cx, qy, 0xFFFFD040u);
                tx_wrap(a->q, pr ? 46 : 58, cx, qy + 24.0f, 20.0f, 3, 0xFFFFFFFFu);
            } else tx_wrap(a->q, pr ? 46 : 58, cx, qy, 20.0f, 3, 0xFFFFFFFFu);
        } else if (s_w.phase == 1) {
            tx_wrap(a->q, pr ? 46 : 58, cx, qy - 4.0f, 17.0f, 2, 0xFFC0C0C0u);
            for (i = 0; i < a->na; i++) tx_fit(a->a[i], pr ? 390.0f : 320.0f, ay + 22.0f * (float)i, pr ? 150.0f : 30.0f, 614.0f, i == s_w.pick ? 0xFFFFFFFFu : 0xFF909090u);
        } else {
            snprintf(b, sizeof b, "\"%s\"", a->a[s_w.chosen]);
            tx_wrap(b, pr ? 46 : 58, cx, qy + 10.0f, 20.0f, 3, 0xFFFFFFFFu);
            tx("|CROSS| Next", cx, 430.0f, 0xFFC0C0C0u);
        }
        if (s_w.phase == 2 || s_w.done) {
            float x = pr ? 592.0f : 284.0f, y = pr ? 118.0f : 98.0f;      /* right edges, clear of the arrows */
            for (i = 0; i < METERS; i++) {
                int d = s_w.done ? s_w.sum[i] : s_w.delta[i];
                snprintf(b, sizeof b, "%s %s%d", k_meter_name[i], d > 0 ? "+" : "", d);
                tx_r(b, x, y + 26.0f * (float)i, d > 0 ? 0xFF60FF60u : d < 0 ? 0xFFFF7070u : 0xFF909090u);
            }
        }
        break; }
    }
    (void)m;
}

/* ---- the Practice Facility list (pushed from the Front Door) --------------------------------- */
static void facility_action(uint32_t fsm, int row)
{
    switch (row) {
    case 0: sound(SND_SELECT); s_w.armed = 0; s_w.pending_result = 0; leave(SD_ACT_PRACTICE); break;           /* Open Practice */
    case 1: sound(SND_SELECT); gcall(sub_0006E450, fsm, s_h.header[SCR_HUB]); panel_open(P_DRILLS); break;
    case 2:
        sound(SND_SELECT);
        if (s_c.dplace >= 0 ? (s_c.dflags & WF_FILM) != 0 : s_c.film_week == season_week() + 1) { gcall(sub_0006E450, fsm, s_h.header[SCR_HUB]); panel_open(P_FILM); s_w.done = 1;
            snprintf(s_w.msg, sizeof s_w.msg, "You've studied this week's film. Come back after the game."); s_w.nfilm = 1; }
        else { gcall(sub_0006E450, fsm, s_h.header[SCR_HUB]); panel_open(P_FILM); }
        break;
    case 3: sound(SND_SELECT); gcall(sub_0006E450, fsm, s_h.header[SCR_HUB]); panel_open(P_UPGRADE); break;
    default: sound(SND_CURSOR); break;                                     /* the weight room: soon */
    }
}

/* The pack's Scrimmage Settings (v0.9 descriptor 0x014F2828, the retail practice rows): with a
 * drill armed, the other side's AI playcalling is switched on through the rows' own get/next
 * (row +0x14 / +0x18), so the snaps run without a second player calling plays. Offence drills
 * turn on the defence's, defence drills the offence's. Everything else stays the player's. */
extern recomp_func_t recomp_lookup(uint32_t xbox_va);
/* a guest function by address: the pack's (interpreted) or the title's (native) */
static uint32_t vcall(uint32_t va, uint32_t ecx, uint32_t edx)
{
    uint32_t esp = g_esp, ebx = g_ebx, esi = g_esi, edi = g_edi, ebp = g_ebp;
    g_ecx = ecx; g_edx = edx;
    PUSH32(g_esp, MH_RET);
    if (recomp_interp_dirty(va)) recomp_interp_call(va);
    else { recomp_func_t f = recomp_lookup(va); if (f) f(); else g_eax = 0; }
    g_esp = esp; g_ebx = ebx; g_esi = esi; g_edi = edi; g_ebp = ebp;
    return g_eax;
}
static void drill_settings(uint32_t fsm, uint32_t desc)
{
    uint32_t rows = MEM32(desc + 0x10u);
    int k, g = s_w.armed ? k_drills[s_w.armed - 1].group : W_QB, defence = g == W_DL || g == W_LB || g == W_DB;
    if (rows < 0x10000u || rows >= 0x04000000u) return;
    for (k = 0; k < 16; k++) {
        char lab[48];
        uint32_t row = rows + 0x34u * (uint32_t)k, get, next;
        int tries;
        if (MEM32(row) == 3) break;
        wtoa(res_ptr(row + 4u), lab, sizeof lab);
        if (MEM32(row) != 5) continue;
        if (_strnicmp(lab, defence ? "Offensive AI" : "Defensive AI", 12) &&
            !(getenv("NFL2K5_MC_HOME_DRILL_BOTH_AI") && strstr(lab, "AI Playcalling"))) continue;     /* tests: CPU vs CPU */
        get = MEM32(row + 0x14u); next = MEM32(row + 0x18u);
        if (!get || !next) continue;
        for (tries = 0; tries < 3; tries++) {
            uint32_t v;
            v = vcall(get, fsm, row) & 0xFFu;
            fprintf(stderr, "[MCHOME] drill settings: \"%s\" = %u (get %08X next %08X)\n", lab, v, get, next);
            if (v == 1) break;
            vcall(next, fsm, row);
        }
    }
    gcall(sub_0014FC60, fsm, 0);                  /* the rows show their new values */
}

/* The practice's Team Select (retail screen 0x005275F8) opens with the pad on the home side,
 * which for a defence drill is the opponent (the MyPlayer's team is away there): the user's
 * pad then sat on the offence and the defence's play call never took input. Each pad's side
 * is the controller table 0xE5FE88 (stride 0x1C, +0: 0 middle, 1 right = home, 2 left = away;
 * get sub_000771F0, set sub_00077200); the screen's pad pictures are their own state at
 * 0xB9C310 (stride 0x30), filled from the table when the screen opens (sub_000ED540 -> per pad
 * sub_000ED490). A pad moved by the d-pad goes through sub_000EE190: the table, the picture,
 * then sub_000ED410 (esi = the pad: the pad's player slot). The teams on screen: [0xACF63C]
 * right, [0xACF640] left (their roster record lists, as the match's team data). Once the screen
 * is up, a drill puts every pad that sits on a team onto the MyPlayer's team the same way: the
 * table, sub_000ED490, sub_000ED410. The user can still move it after that. */
#define SD_TEAMSELECT 0x005275F8u
static uint32_t gcall_esi(uint32_t va, uint32_t ecx, uint32_t esi)
{
    uint32_t esp = g_esp, ebx = g_ebx, si = g_esi, edi = g_edi, ebp = g_ebp;
    g_ecx = ecx; g_esi = esi;
    PUSH32(g_esp, MH_RET);
    if (recomp_interp_dirty(va)) recomp_interp_call(va);
    else { recomp_func_t f = recomp_lookup(va); if (f) f(); else g_eax = 0; }
    g_esp = esp; g_ebx = ebx; g_esi = si; g_edi = edi; g_ebp = ebp;
    return g_eax;
}
static int team_has(uint32_t t, uint32_t rec)
{
    uint32_t k, cnt;
    if (t < 0x10000u || t >= 0x04000000u || !rec) return 0;
    cnt = MEM8(t + 0x11Cu);
    for (k = 0; k < cnt && k < 71; k++) {
        uint32_t p = MEM32(t + 4u * k);
        if (p == rec || (p >= 0x10000u && p < 0x04000000u && same_player(p, rec))) return 1;
    }
    return 0;
}
static void drill_pad_service(void)
{
    static int frames;
    uint32_t idx, rec, right, left, pad;
    int want = 0, moved = 0;
    if (!s_w.armed || s_padset) { frames = 0; return; }
    idx = MEM32(MAIN_FSM + 0x100u);
    if (idx >= 0x20u || MEM32(MAIN_FSM + idx * 8u) != SD_TEAMSELECT) { frames = 0; return; }
    if (++frames < 15) return;                    /* the screen has opened and drawn its pads */
    s_padset = 1;
    rec = s_w.rec ? s_w.rec : me_rec();
    right = MEM32(0x00ACF63Cu); left = MEM32(0x00ACF640u);
    if (team_has(left, rec)) want = 2;
    else if (team_has(right, rec)) want = 1;
    if (!want) { fprintf(stderr, "[MCHOME] drill team select: the MyPlayer is on neither team (%08X / %08X): pads left alone\n", left, right); return; }
    for (pad = 0; pad < 8; pad++) {
        uint32_t a = 0x00E5FE88u + pad * 0x1Cu, side = MEM32(a);
        if (!side || side == (uint32_t)want) continue;    /* not on a team (not plugged in, or in the middle), or already his */
        MEM32(a) = (uint32_t)want;
        gcall_esi(0x000ED490u, pad, 0);               /* the pad picture from the table */
        gcall_esi(0x000ED410u, 0, pad);               /* the pad's player slot, as a d-pad move does */
        moved++;
        fprintf(stderr, "[MCHOME] drill team select: pad %u %s -> %s (the MyPlayer's team)\n", pad, side == 1 ? "right (home)" : "left (away)",
                want == 1 ? "right (home)" : "left (away)");
    }
    if (!moved) fprintf(stderr, "[MCHOME] drill team select: the pad is already on the MyPlayer's team (%s)\n", want == 1 ? "right, home" : "left, away");
}

/* Career Home came back: a finished drill session, or a game to talk about. */
static void week_on_home(void)
{
    if (s_w.pending_result && s_w.armed) {
        s_w.pending_result = 0;
        panel_open(P_RESULT);
        fprintf(stderr, "[MCHOME] practice session over: %s, %d snaps, %d attempts, +%d points\n", k_drills[s_w.armed - 1].name, s_w.snaps,
                s_w.attempts, s_w.earned);
        return;
    }
    if (s_w.pg.valid && s_w.pg.rec == me_rec() && s_c.pg_week != s_w.pg.week + 1) {
        if (week_flags_at(s_w.pg.place) & WF_POSTGAME) {     /* a game replayed from an earlier save: its interview was given */
            fprintf(stderr, "[MCHOME] post-game: this game (place %d) had its interview and press conference on this timeline already: none again\n",
                    s_w.pg.place);
            s_w.pg.valid = 0;
        } else panel_open(P_INTERVIEW);
    }
}
