/* MyCareer: play as a current player (included by nfl2k5_mycareer_home.c after the Rivals file).
 *
 * SOFTDRINK v0.9's MyCareer menu (0x014F27A4) gets one more row, "Play as a current player",
 * under "Undrafted free agent". It opens a list of the 32 teams (the pack's own Choose Team
 * look: its descriptor's header, cloned), then the team's position groups, then the group's
 * players (position, name, number, an overall estimate; the game's list object holds 32 rows,
 * a roster has 53+, hence the groups), and A on a player asks the game's own confirm box (sub_0014E540, the one
 * the pack's Sign asks) and starts the career with that player.
 *
 * Starting it is the end of the pack's Sign (0x014E8FDD) without the created player:
 *   - the new-franchise set-up the Sign runs after its confirm box: 0x148C60, [0xE6011C] = 0,
 *     0x10EA10, 0x13EE10;
 *   - the user team: sub_0013EC90(team slot), [0x014F312C] = team index;
 *   - the pack's career start 0x014E78F3 (eax = record): the career block at 0x014F26B0 (magic
 *     "MCQB0001", state 3, roster index, name and identity fields the pack's save keeps and
 *     its load matches), then its state update (the user team flag 0xE5775C[team]);
 *   - sub_0013F1B0 (the franchise's begin), which pushes the franchise menu 0x00522190; the
 *     pack's push hook turns that into its Career Home.
 * Left out on purpose: the record copy / contract / add-to-team / free agent list steps (the
 * player is already on the team, with his own contract, age, number and look) and 0x014EA916
 * (the pack moves a new MyPlayer on his team's depth chart: a real player keeps his place).
 * Every position the pack lets a created player have (0..16, all 17) can be picked.
 */

#define SD_MYCAREER       0x014F27A4u   /* the MyCareer menu */
#define SD_CHOOSE_TEAM    0x014F27FCu   /* the pack's Choose Team list: its header is cloned */
#define SD_ACT_UNDRAFTED  0x014E8B95u   /* MyCareer row 1 */
#define SD_PROSPECT_RET   0x014E72E9u   /* the ret after the pack writes the Prospect row's label */
#define SD_FSM_OWNER      0x014F3120u   /* the FSM the pack's MyCareer runs on */
#define SD_PENDING        0x014F3124u   /* a created player waiting to be signed */
#define SD_DRAFTING       0x01505000u   /* the pack's draft in progress */
#define SD_SIGN_TEAM      0x014F312Cu   /* the team index the Sign signs with */
#define SD_CAREER_BEGIN   0x014E78F3u   /* the pack: start a career with the record in eax */
#define SD_CAREER_STATE   0x014F26C8u
#define PICK_ROW_FN       (MH_FN_BASE + 0xC10u)
#define PICK_TEAM_FN      (MH_FN_BASE + 0xD00u)   /* + row * 4: 32 teams */
#define PICK_PLAYER_FN    (MH_FN_BASE + 0xE00u)   /* + row * 4: up to PICK_MAX players */
#define PICK_TEAMS        32
#define PICK_MAX          96
#define PICK_MENU_MAX     12
#define PICK_GROUP_FN     (MH_FN_BASE + 0xD80u)   /* + group * 4 */
#define PICK_GROUPS       9
#define PICK_LIST_ROWS    32                      /* the game's list object holds 32 rows */

static struct {
    int ok;
    uint32_t menu_rows, pack_rows;   /* our MyCareer rows (the pack's + ours) and the pack's we copied */
    int npack;
    uint32_t row_label;
    uint32_t team_desc, team_rows, team_lab[PICK_TEAMS], team_title;
    uint32_t grp_desc, grp_rows, grp_lab[PICK_GROUPS], grp_title;
    uint32_t pl_desc, pl_rows, pl_lab[PICK_MAX], pl_rec[PICK_MAX], pl_title;
    int pl_n, team;
    uint32_t ask;                     /* the confirm box's text */
} s_pk;

static const char *const k_pk_pos[17] = { "QB", "K", "P", "WR", "CB", "FS", "SS", "HB", "FB", "TE", "OLB", "MLB", "C", "G", "T", "DT", "DE" };
static const char *const k_pk_pos_long[17] = { "Quarterback", "Kicker", "Punter", "Wide Receiver", "Cornerback", "Free Safety", "Strong Safety",
    "Halfback", "Fullback", "Tight End", "Outside Linebacker", "Middle Linebacker", "Center", "Guard", "Tackle", "Defensive Tackle", "Defensive End" };
static const char *const k_pk_group[PICK_GROUPS] = { "Quarterbacks", "Running Backs", "Wide Receivers", "Tight Ends", "Offensive Line",
    "Defensive Line", "Linebackers", "Defensive Backs", "Kickers and Punters" };
/* the roster's order: offence, defence, kickers */
static const int k_pk_order[17] = { 0, 7, 8, 3, 9, 14, 13, 12, 16, 15, 10, 11, 4, 5, 6, 1, 2 };

/* An overall estimate from the record's 28 ratings (+0x36, the order of k_rating): the Mod Tools'
 * position weights (as nfl2k5_eras_draft.c's overall()). The game shows no single overall. */
static int pk_overall(uint32_t rec)
{
    enum { SPD, AGI, ARM, STA, KPW, DUR, STR, JMP, COV, RTE, TKL, BTK, ACC, RCV, CAT, RBK, PBK, HLD, PRS, RCO, KAC, KST, LDR, PWR, CMP, SCR, CNS, AGG };
    static const signed char w[17][10][2] = {
        /* QB */ { {ACC,28},{RCV,22},{ARM,18},{CMP,10},{SCR,6},{SPD,6},{AGI,5},{CNS,5},{-1,0} },
        /* K  */ { {KPW,50},{KAC,50},{-1,0} },
        /* P  */ { {KPW,50},{KAC,50},{-1,0} },
        /* WR */ { {CAT,28},{RTE,22},{SPD,20},{AGI,12},{JMP,10},{HLD,8},{-1,0} },
        /* CB */ { {COV,30},{SPD,24},{AGI,16},{JMP,10},{CAT,6},{TKL,8},{RCO,6},{-1,0} },
        /* FS */ { {COV,26},{SPD,20},{TKL,18},{AGI,14},{JMP,10},{RCO,12},{-1,0} },
        /* SS */ { {COV,22},{TKL,24},{SPD,20},{AGI,14},{JMP,10},{STR,10},{-1,0} },
        /* HB */ { {SPD,20},{AGI,18},{BTK,18},{STR,10},{CAT,8},{HLD,8},{RBK,6},{JMP,5},{STA,5},{-1,0} },
        /* FB */ { {RBK,24},{STR,18},{BTK,16},{SPD,12},{CAT,10},{AGI,10},{HLD,10},{-1,0} },
        /* TE */ { {CAT,24},{RBK,18},{RTE,16},{SPD,12},{PBK,10},{STR,10},{AGI,10},{-1,0} },
        /* OLB*/ { {TKL,26},{RCO,20},{COV,16},{PRS,14},{SPD,12},{STR,12},{-1,0} },
        /* MLB*/ { {TKL,26},{RCO,20},{COV,16},{PRS,14},{SPD,12},{STR,12},{-1,0} },
        /* C  */ { {RBK,38},{PBK,38},{STR,16},{AGI,8},{-1,0} },
        /* G  */ { {RBK,38},{PBK,38},{STR,16},{AGI,8},{-1,0} },
        /* T  */ { {RBK,38},{PBK,38},{STR,16},{AGI,8},{-1,0} },
        /* DT */ { {PRS,28},{TKL,22},{STR,22},{RCO,16},{AGI,6},{SPD,6},{-1,0} },
        /* DE */ { {PRS,32},{TKL,20},{STR,18},{RCO,14},{SPD,10},{AGI,6},{-1,0} },
    };
    unsigned pos = MEM8(rec + 0x35u) & 0x1Fu;
    long tot = 0, ws = 0;
    int i;
    if (pos > 16) return 0;
    for (i = 0; i < 10 && w[pos][i][0] >= 0; i++) { tot += (long)MEM8(rec + 0x36u + (uint32_t)w[pos][i][0]) * w[pos][i][1]; ws += w[pos][i][1]; }
    return ws ? (int)((tot + ws / 2) / ws) : 0;
}

static int pk_rank(uint32_t rec)
{
    int p, pos = (int)(MEM8(rec + 0x35u) & 0x1Fu);
    for (p = 0; p < 17 && k_pk_order[p] != pos; p++) ;
    return p;
}

static uint32_t pk_team_slot(int t)
{
    uint32_t r = MEM32(0x00B72918u), n, tbl;
    if (r < 0x10000u || r >= 0x04000000u) return 0;
    n = MEM32(r + 0x18u); tbl = MEM32(r + 0x1Cu);
    if (t < 0 || (uint32_t)t >= n || n > 0x80u || tbl < 0x10000u || tbl >= 0x04000000u) return 0;
    return tbl + (uint32_t)t * 0x1F4u;
}

/* a guest function with eax set too (the pack passes its record in eax) */
static uint32_t pk_call(uint32_t va, uint32_t eax, uint32_t ecx, uint32_t edx)
{
    g_eax = eax;
    return vcall(va, ecx, edx);
}

/* The pack writes the Prospect row's label pointer into its own rows (0x014E72E4); our copy
 * follows the pack's rows each time, only for rows that still hold the same action. */
static void pk_sync_labels(void)
{
    int k;
    if (!s_pk.pack_rows || MEM32(SD_MYCAREER + 0x10u) != s_pk.menu_rows) return;
    for (k = 0; k < s_pk.npack; k++) {
        uint32_t src = s_pk.pack_rows + 0x34u * (uint32_t)k, dst = s_pk.menu_rows + 0x34u * (uint32_t)(k < 2 ? k : k + 1);
        if (MEM32(src) == MEM32(dst) && MEM32(src + 0x28u) == MEM32(dst + 0x28u)) MEM32(dst + 4u) = MEM32(src + 4u);
    }
}

static uint32_t ih_prospect_label(void)
{
    pk_sync_labels();
    return 0;
}


/* The MyCareer menu on top (any message): our rows in place of the pack's, our row third. */
static void pick_menu_patch(void)
{
    uint32_t rows = MEM32(SD_MYCAREER + 0x10u), k, n, r;
    if (!s_pk.ok) return;
    if (rows == s_pk.menu_rows) { pk_sync_labels(); return; }
    if (rows >= s_pk.menu_rows && rows < s_pk.menu_rows + 0x34u * (PICK_MENU_MAX + 1u)) return;
    if (rows < 0x10000u || rows >= 0x04000000u) return;
    for (n = 0; n < PICK_MENU_MAX && MEM32(rows + 0x34u * n) != 3u; n++) ;
    if (n < 2 || n >= PICK_MENU_MAX - 1) return;
    if (MEM32(rows + 0x34u + 0x28u) != SD_ACT_UNDRAFTED) {
        fprintf(stderr, "[MCPICK] MyCareer menu row 1 is not Undrafted (%08X): no Play as a current player row\n", MEM32(rows + 0x34u + 0x28u));
        s_pk.ok = 0;
        return;
    }
    s_pk.pack_rows = rows;
    s_pk.npack = (int)n;
    for (k = 0; k <= n; k++) {                          /* the pack's rows and terminator, ours after Undrafted */
        uint32_t dst = s_pk.menu_rows + 0x34u * (k < 2 ? k : k + 1);
        for (r = 0; r < 0x34u; r += 4) MEM32(dst + r) = MEM32(rows + 0x34u * k + r);
    }
    for (r = 0; r < 0x34u; r += 4) MEM32(s_pk.menu_rows + 0x68u + r) = MEM32(rows + 0x34u + r);
    MEM32(s_pk.menu_rows + 0x68u + 0x04u) = s_pk.row_label;
    MEM32(s_pk.menu_rows + 0x68u + 0x08u) = 0;
    MEM32(s_pk.menu_rows + 0x68u + 0x28u) = PICK_ROW_FN;
    MEM32(SD_MYCAREER + 0x10u) = s_pk.menu_rows;
    fprintf(stderr, "[MCPICK] MyCareer menu: %u rows + Play as a current player (rows %08X -> %08X)\n", n, rows, s_pk.menu_rows);
}

/* The menu's list is built from the rows once (sub_0014FF80 into the list object sub_0006E2D0 returns,
 * +8 count, items from +0x10 every 0x2C, +4 the row); built from the pack's rows: built again. */
static void pick_menu_list(uint32_t fsm)
{
    uint32_t l, rows = MEM32(SD_MYCAREER + 0x10u);
    if (!s_pk.ok) return;
    l = MEM32(fsm + 0x10Cu);                                 /* sub_0006E2D0: the FSM's list object */
    if (l < 0x10000u || l >= 0x04000000u) return;
    if (rows != s_pk.menu_rows) {                             /* the pack's rows: once its list is built from them */
        if (MEM32(l + 0x14u) != rows) return;
        pick_menu_patch();
        if (MEM32(SD_MYCAREER + 0x10u) != s_pk.menu_rows) return;
    } else pk_sync_labels();
    if (MEM32(l + 0x14u) == s_pk.menu_rows || MEM32(l + 0x14u) != s_pk.pack_rows) return;
    {   /* called from the handler hook: the handler's registers (ecx FSM, edx message) must survive */
        uint32_t ra = g_eax, rc = g_ecx, rd = g_edx, rb = g_ebx, rs = g_esi, ri = g_edi, rp = g_ebp, sp = g_esp;
        gcall(sub_0014FF80, fsm, 0);
        g_eax = ra; g_ecx = rc; g_edx = rd; g_ebx = rb; g_esi = rs; g_edi = ri; g_ebp = rp; g_esp = sp;
    }
    fprintf(stderr, "[MCPICK] MyCareer list built again with our rows: %u rows\n",MEM32(l + 8u));
}

/* a list screen of ours with the pack's Choose Team look */
static void pk_desc(uint32_t desc, uint32_t title, uint32_t rows)
{
    uint32_t r;
    for (r = 0; r < 0x2Cu; r += 4) MEM32(desc + r) = MEM32(SD_CHOOSE_TEAM + r);
    MEM32(desc + 0x00u) = title;
    MEM32(desc + 0x10u) = rows;
}

static int pk_mycareer_ready(uint32_t fsm, const char *what)
{
    if (MEM32(SD_FSM_OWNER) == fsm && !MEM32(SD_PENDING) && !MEM32(SD_DRAFTING)) return 1;
    fprintf(stderr, "[MCPICK] %s: MyCareer not ready (owner %08X fsm %08X, pending %08X, draft %u)\n", what,
            MEM32(SD_FSM_OWNER), fsm, MEM32(SD_PENDING), MEM32(SD_DRAFTING));
    sound(SND_CURSOR);
    return 0;
}

/* MyCareer > Play as a current player: the 32 teams */
static void pick_open(uint32_t fsm)
{
    int t, n = 0;
    char b[STR_CHARS], city[32], nick[32];
    if (!pk_mycareer_ready(fsm, "open")) return;
    if (MEM32(SD_CHOOSE_TEAM + 0x08u) != SD_HANDLER) { fprintf(stderr, "[MCPICK] the pack's Choose Team list is not set up\n"); sound(SND_CURSOR); return; }
    for (t = 0; t < PICK_TEAMS; t++) {
        uint32_t slot = pk_team_slot(t), row = s_pk.team_rows + 0x34u * (uint32_t)n, r;
        if (!slot) break;
        wtoa(res_ptr(slot + 0x138u), city, sizeof city);
        wtoa(res_ptr(slot + 0x104u), nick, sizeof nick);
        snprintf(b, sizeof b, "%s%s%s", city, city[0] ? " " : "", nick);
        h_put(s_pk.team_lab[n], b);
        for (r = 0; r < 0x34u; r += 4) MEM32(row + r) = 0;
        MEM32(row + 0x00u) = 9;
        MEM32(row + 0x04u) = s_pk.team_lab[n];
        MEM32(row + 0x28u) = PICK_TEAM_FN + 4u * (uint32_t)t;
        n++;
    }
    if (!n) { fprintf(stderr, "[MCPICK] no teams in the roster\n"); sound(SND_CURSOR); return; }
    MEM32(s_pk.team_rows + 0x34u * (uint32_t)n) = 3;
    pk_desc(s_pk.team_desc, s_pk.team_title, s_pk.team_rows);
    sound(SND_SELECT);
    fprintf(stderr, "[MCPICK] team list: %d teams\n", n);
    gcall(sub_0006E390, fsm, s_pk.team_desc);
}

/* A team: its position groups (the game's lists show 32 rows at most, a roster has 53+). */
static int pk_group(unsigned pos)
{
    static const signed char g[17] = { 0, 8, 8, 2, 7, 7, 7, 1, 1, 3, 6, 6, 4, 4, 4, 5, 5 };
    return pos < 17 ? g[pos] : -1;
}

static void pick_team(uint32_t fsm, int t)
{
    uint32_t slot = pk_team_slot(t), cnt, j;
    int have[PICK_GROUPS] = { 0 }, g, n = 0;
    char b[STR_CHARS], nick[32];
    if (!slot || !pk_mycareer_ready(fsm, "team")) return;
    cnt = MEM8(slot + 0x11Cu);
    for (j = 0; j < cnt && j < 0x46u; j++) {
        uint32_t rec = res_ptr(slot + 4u * j);
        if (rec && pk_group(MEM8(rec + 0x35u) & 0x1Fu) >= 0) have[pk_group(MEM8(rec + 0x35u) & 0x1Fu)]++;
    }
    for (g = 0; g < PICK_GROUPS; g++) {
        uint32_t row = s_pk.grp_rows + 0x34u * (uint32_t)n, r;
        if (!have[g]) continue;
        snprintf(b, sizeof b, "%s (%d)", k_pk_group[g], have[g]);
        h_put(s_pk.grp_lab[n], b);
        for (r = 0; r < 0x34u; r += 4) MEM32(row + r) = 0;
        MEM32(row + 0x00u) = 9;
        MEM32(row + 0x04u) = s_pk.grp_lab[n];
        MEM32(row + 0x28u) = PICK_GROUP_FN + 4u * (uint32_t)g;
        n++;
    }
    MEM32(s_pk.grp_rows + 0x34u * (uint32_t)n) = 3;
    s_pk.team = t;
    wtoa(res_ptr(slot + 0x104u), nick, sizeof nick);
    snprintf(b, sizeof b, "%s Roster", nick);
    h_put(s_pk.grp_title, b);
    pk_desc(s_pk.grp_desc, s_pk.grp_title, s_pk.grp_rows);
    sound(SND_SELECT);
    fprintf(stderr, "[MCPICK] team %d %s: %u players in %d position groups\n", t, nick, cnt, n);
    if (n) gcall(sub_0006E390, fsm, s_pk.grp_desc);
}

/* a position group of the team: its players by position, then overall */
static void pick_group(uint32_t fsm, int grp)
{
    uint32_t slot = pk_team_slot(s_pk.team), cnt, j;
    int n = 0, i, k;
    int ovr[PICK_MAX];
    char b[STR_CHARS], first[32], last[32], nick[32];
    if (!slot || grp < 0 || grp >= PICK_GROUPS || !pk_mycareer_ready(fsm, "group")) return;
    cnt = MEM8(slot + 0x11Cu);
    for (j = 0; j < cnt && j < 0x46u && n < PICK_MAX; j++) {
        uint32_t rec = res_ptr(slot + 4u * j);
        if (!rec || pk_group(MEM8(rec + 0x35u) & 0x1Fu) != grp) continue;
        s_pk.pl_rec[n] = rec;
        ovr[n] = pk_overall(rec);
        n++;
    }
    for (i = 1; i < n; i++) {                          /* insertion sort: position order, then overall */
        uint32_t r = s_pk.pl_rec[i];
        int o = ovr[i], ki = pk_rank(r);
        for (k = i - 1; k >= 0; k--) {
            int kk = pk_rank(s_pk.pl_rec[k]);
            if (kk < ki || (kk == ki && ovr[k] >= o)) break;
            s_pk.pl_rec[k + 1] = s_pk.pl_rec[k]; ovr[k + 1] = ovr[k];
        }
        s_pk.pl_rec[k + 1] = r; ovr[k + 1] = o;
    }
    if (n > PICK_LIST_ROWS) { fprintf(stderr, "[MCPICK] %d players in the group: the list shows the first %d\n", n, PICK_LIST_ROWS); n = PICK_LIST_ROWS; }
    for (i = 0; i < n; i++) {
        uint32_t rec = s_pk.pl_rec[i], row = s_pk.pl_rows + 0x34u * (uint32_t)i, r;
        unsigned pos = MEM8(rec + 0x35u) & 0x1Fu, num = (MEM32(rec + 0x20u) >> 3) & 0x7Fu;
        rec_name(rec, 0x10, first, sizeof first);
        rec_name(rec, 0x14, last, sizeof last);
        snprintf(b, sizeof b, "%s - %s %s - #%u - OVR %d", k_pk_pos[pos], first, last, num, ovr[i]);   /* the menu font draws no spaces */
        h_put(s_pk.pl_lab[i], b);
        for (r = 0; r < 0x34u; r += 4) MEM32(row + r) = 0;
        MEM32(row + 0x00u) = 9;
        MEM32(row + 0x04u) = s_pk.pl_lab[i];
        MEM32(row + 0x28u) = PICK_PLAYER_FN + 4u * (uint32_t)i;
    }
    MEM32(s_pk.pl_rows + 0x34u * (uint32_t)n) = 3;
    s_pk.pl_n = n;
    wtoa(res_ptr(slot + 0x104u), nick, sizeof nick);
    snprintf(b, sizeof b, "%s %s", nick, k_pk_group[grp]);
    h_put(s_pk.pl_title, b);
    pk_desc(s_pk.pl_desc, s_pk.pl_title, s_pk.pl_rows);
    sound(SND_SELECT);
    fprintf(stderr, "[MCPICK] team %d %s, %s: %d players\n", s_pk.team, nick, k_pk_group[grp], n);
    if (n) gcall(sub_0006E390, fsm, s_pk.pl_desc);
}

/* a player: the game's confirm box, then the career */
static void pick_player(uint32_t fsm, int i)
{
    uint32_t rec, slot, k;
    char first[32], last[32], city[32], nick[32], msg[200];
    unsigned pos;
    if (i < 0 || i >= s_pk.pl_n || !pk_mycareer_ready(fsm, "player")) return;
    rec = s_pk.pl_rec[i];
    slot = pk_team_slot(s_pk.team);
    if (!slot || !gcall(sub_000C4060, slot, rec)) { fprintf(stderr, "[MCPICK] record %08X is no longer on team %d\n", rec, s_pk.team); sound(SND_CURSOR); return; }
    pos = MEM8(rec + 0x35u) & 0x1Fu;
    rec_name(rec, 0x10, first, sizeof first);
    rec_name(rec, 0x14, last, sizeof last);
    wtoa(res_ptr(slot + 0x138u), city, sizeof city);
    wtoa(res_ptr(slot + 0x104u), nick, sizeof nick);
    snprintf(msg, sizeof msg, "Start a MyCareer as %s %s, %s of the %s %s? Any unsaved data will be lost.",
             first, last, k_pk_pos_long[pos], city, nick);
    for (k = 0; msg[k] && k < 199u; k++) MEM16(s_pk.ask + 2u * k) = (uint16_t)(unsigned char)msg[k];
    MEM16(s_pk.ask + 2u * k) = 0;
    sound(SND_SELECT);
    fprintf(stderr, "[MCPICK] asking: %s\n", msg);
    if (!vcall(0x0014E540u, fsm, s_pk.ask)) { fprintf(stderr, "[MCPICK] no\n"); return; }
    if (!pk_mycareer_ready(fsm, "start")) return;
    /* the Sign's new-franchise set-up (after its confirm box) */
    vcall(0x00148C60u, 0, 0);
    MEM32(0x00E6011Cu) = 0;
    vcall(0x0010EA10u, 0, 0);
    vcall(0x0013EE10u, 0, 0);
    /* the user team and the pack's career */
    vcall(0x0013EC90u, slot, 0);
    MEM32(SD_SIGN_TEAM) = (uint32_t)s_pk.team;
    pk_call(SD_CAREER_BEGIN, rec, 0, 0);
    fprintf(stderr, "[MCPICK] career started: %s %s (%s, %s %s), record %08X, team %d; pack state %u, MyPlayer %08X, user team %08X\n",
            first, last, k_pk_pos[pos], city, nick, rec, s_pk.team, MEM32(SD_CAREER_STATE), MEM32(SD_PLAYER), MEM32(0x00E3C0A0u));
    vcall(0x0013F1B0u, fsm, 0);                        /* the franchise's begin: on to Career Home */
}

static void pick_install(void)
{
    int i;
    s_pk.ok = 0;
    if (MEM8(SD_PROSPECT_RET) != 0xC3u || MEM32(SD_PROSPECT_RET - 4u) != 0x014F2928u || MEM8(SD_CAREER_BEGIN) != 0x57u
        || MEM32(SD_CAREER_BEGIN + 0x0Fu) != 0x014F26B0u) {
        fprintf(stderr, "[MCPICK] off: not the SOFTDRINK v0.9 code this expects\n");
        return;
    }
    s_pk.menu_rows = h_alloc(0x34u * (PICK_MENU_MAX + 1u), 4);
    s_pk.row_label = h_wstr("Play as a current player");
    s_pk.team_desc = h_alloc(MH_ROW, 4);
    s_pk.team_rows = h_alloc(0x34u * (PICK_TEAMS + 1u), 4);
    s_pk.team_title = h_wstr("Choose Team");
    for (i = 0; i < PICK_TEAMS; i++) s_pk.team_lab[i] = h_buf("");
    s_pk.grp_desc = h_alloc(MH_ROW, 4);
    s_pk.grp_rows = h_alloc(0x34u * (PICK_GROUPS + 1u), 4);
    s_pk.grp_title = h_buf("");
    for (i = 0; i < PICK_GROUPS; i++) s_pk.grp_lab[i] = h_buf("");
    s_pk.pl_desc = h_alloc(MH_ROW, 4);
    s_pk.pl_rows = h_alloc(0x34u * (PICK_MAX + 1u), 4);
    s_pk.pl_title = h_buf("");
    for (i = 0; i < PICK_MAX; i++) s_pk.pl_lab[i] = h_buf("");
    s_pk.ask = h_alloc(2u * 200u, 4);
    if (!s_pk.ask) { fprintf(stderr, "[MCPICK] off: out of guest memory\n"); return; }
    recomp_interp_add_hook(SD_PROSPECT_RET, 0, ih_prospect_label);
    s_pk.ok = 1;
    fprintf(stderr, "[MCPICK] on: MyCareer > Play as a current player\n");
}
