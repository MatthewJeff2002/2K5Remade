/* A host harness over the real nfl2k5_mycareer_social.inc.c (the MyCareer Phone's Social feed).
 *
 * It does NOT copy the shipping code: it includes the file itself behind the stubs in
 * social_stubs.h. So the grading, the stat-line wording, every post's text, the accounts, the
 * badge and the save/load round trip checked here are the ones that ship.
 *
 *   cl /nologo /W4 /Isrc /Fe:build\social_harness.exe /Fo:build\ tests\social\social_harness.c
 *   build\social_harness.exe            (prints every post it made, then the checks)
 */
#include "social_stubs.h"
#include "nfl2k5_mycareer_social.inc.c"

static int fails, checks;
static void check(int ok, const char *what) { checks++; if (!ok) { printf("  FAIL: %s\n", what); fails++; } }

static void fresh(const char *name)
{
    char d[MAX_PATH];
    stub_root(name);
    snprintf(d, sizeof d, "%s\\%s\\social", getenv("TEMP"), name);
    {   /* an empty feed: the career's file from an earlier run goes */
        char f[MAX_PATH];
        snprintf(f, sizeof f, "%s\\harness.feed.txt", d);
        DeleteFileA(f);
    }
    memset(&s_so, 0, sizeof s_so);
    s_so.press_w = -1;
}

/* every post in the feed obeys the house rules */
static const char *const k_bad[] = {
    "1 touchdowns", "1 picks", "1 catches", "1 tackles", "1 carries", "1 sacks", " 0 pick", " 0 touchdown", "and 0 ", " 0 catch",
    ".0 sack", "Hall of Fame", "Canton", "gold jacket", "shit", "Coach JB", "COACH JB", "basement", "SON.", "  ", NULL
};
/* pat found in s as its own words ("31 carries" is not "1 carries") */
static int bad_hit(const char *s, const char *pat)
{
    const char *at = s;
    while ((at = strstr(at, pat)) != NULL) {
        if (at == s || !isdigit((unsigned char)at[-1]) || !isdigit((unsigned char)pat[0])) return 1;
        at++;
    }
    return 0;
}

static void rules(const char *where)
{
    int i, k;
    for (i = 0; i < s_so.n; i++) {
        const SoPost *p = &s_so.p[i];
        char l[8][STR_CHARS], msg[256];
        int nl = wrap_lines(p->text, SO_COLS, l, 8);
        snprintf(msg, sizeof msg, "%s: post %d fits the feed's %d lines (\"%s\")", where, i, SO_LINES, p->text);
        check(nl <= SO_LINES, msg);
        snprintf(msg, sizeof msg, "%s: post %d has no separator or control character", where, i);
        check(!strchr(p->text, '|') && !strchr(p->name, '|') && !strchr(p->handle, '|'), msg);
        snprintf(msg, sizeof msg, "%s: post %d is from a fictional account (%s %s)", where, i, p->name, p->handle);
        check(p->handle[0] == '@' && p->kind >= 0 && p->kind < SO_KINDS && p->name[0], msg);
        for (k = 0; k_bad[k]; k++) {
            snprintf(msg, sizeof msg, "%s: no \"%s\" in \"%s\"", where, k_bad[k], p->text);
            check(!bad_hit(p->text, k_bad[k]), msg);
        }
        snprintf(msg, sizeof msg, "%s: post %d has reach (%u likes, %u reposts)", where, i, p->likes, p->reposts);
        check(p->likes > 0 && p->reposts <= p->likes, msg);
    }
}

static void dump(const char *title)
{
    int r;
    printf("\n--- %s: the feed, newest first ---\n", title);
    for (r = 0; r < s_so.n; r++) {
        const SoPost *p = so_at(r);
        char ago[16];
        so_ago(p, ago, sizeof ago);
        printf("  %-22s %-24s %4s  %s\n", p->name, p->handle, ago, p->text);
    }
}

static int count_kind(int kind)
{
    int i, n = 0;
    for (i = 0; i < s_so.n; i++) n += s_so.p[i].kind == kind;
    return n;
}

static int has_text(const char *needle)
{
    int i;
    for (i = 0; i < s_so.n; i++) if (strstr(s_so.p[i].text, needle)) return 1;
    return 0;
}

static void game(int group, int result, int us, int them, const float *me, int sw)
{
    g_group = group;
    so_score(us, them);
    so_after_game(sw, result, me, "Chicago Bears");
}

int main(void)
{
    float me[RV_NSTAT];
    char st[96];
    int k, sw = 2004 * 100;

    puts("=== the grading curve: an ordinary day is not a headline ===");
    memset(me, 0, sizeof me); me[RV_PYD] = 250; me[RV_PTD] = 2;
    check(so_grade(W_QB, me, 1, st, sizeof st) == SO_SOLID, "QB 250 and 2 in a win is SOLID, not BIG");
    memset(me, 0, sizeof me); me[RV_PYD] = 397; me[RV_PTD] = 5;
    check(so_grade(W_QB, me, 1, st, sizeof st) == SO_BIG, "QB 397 and 5 in a win is BIG");
    memset(me, 0, sizeof me); me[RV_PYD] = 184; me[RV_PINT] = 3;
    check(so_grade(W_QB, me, -1, st, sizeof st) == SO_ROUGH, "QB 184 and 3 picks in a loss is ROUGH");
    memset(me, 0, sizeof me); me[RV_PYD] = 203; me[RV_PTD] = 1; me[RV_PINT] = 1;
    check(so_grade(W_QB, me, -1, st, sizeof st) == SO_QUIET, "QB 203, 1 and 1 in a loss is QUIET");
    memset(me, 0, sizeof me); me[RV_REC] = 2; me[RV_CYD] = 19;
    check(so_grade(W_WR, me, -1, st, sizeof st) == SO_QUIET, "a quiet WR who kept hold of it is QUIET, not ROUGH");
    memset(me, 0, sizeof me); me[RV_REC] = 2; me[RV_CYD] = 19; me[RV_FUM] = 1;
    check(so_grade(W_WR, me, -1, st, sizeof st) == SO_ROUGH, "the same day with a fumble IS ROUGH");
    memset(me, 0, sizeof me); me[RV_TKL] = 12; me[RV_SCK] = 3; me[RV_DINT] = 1; me[RV_FF] = 1;
    check(so_grade(W_LB, me, 1, st, sizeof st) == SO_BIG, "a defender who wrecked it is BIG");
    memset(me, 0, sizeof me);
    check(so_grade(W_OL, me, -1, st, sizeof st) == SO_QUIET && !st[0], "a lineman gets no stat line and no grade to pile on");
    check(so_grade(W_K, me, 1, st, sizeof st) == SO_SOLID && !st[0], "a kicker in a win: no stat line, no headline");

    puts("\n=== plurals and numbers read like a person wrote them ===");
    memset(me, 0, sizeof me); me[RV_PYD] = 203; me[RV_PTD] = 1; me[RV_PINT] = 1;
    so_grade(W_QB, me, -1, st, sizeof st); printf("  %s\n", st);
    check(!strcmp(st, "203 yards, 1 touchdown and 1 pick"), "QB 1 and 1: singulars");
    memset(me, 0, sizeof me); me[RV_PYD] = 184; me[RV_PINT] = 3;
    so_grade(W_QB, me, -1, st, sizeof st); printf("  %s\n", st);
    check(!strcmp(st, "184 yards, no touchdowns and 3 picks"), "QB no TD: \"no touchdowns\", not \"0 touchdowns\"");
    memset(me, 0, sizeof me); me[RV_TKL] = 12; me[RV_SCK] = 3; me[RV_DINT] = 1;
    so_grade(W_LB, me, 1, st, sizeof st); printf("  %s\n", st);
    check(!strcmp(st, "12 tackles, 3 sacks and 1 pick"), "no \"3.0 sacks\", no \"1 picks\"");
    memset(me, 0, sizeof me); me[RV_TKL] = 6; me[RV_SCK] = 2.5f;
    so_grade(W_LB, me, 1, st, sizeof st); printf("  %s\n", st);
    check(strstr(st, "2.5 sacks") != NULL, "half a sack still prints as 2.5");
    memset(me, 0, sizeof me); me[RV_TKL] = 1; me[RV_SCK] = 1;
    so_grade(W_DL, me, 1, st, sizeof st); printf("  %s\n", st);
    check(!strcmp(st, "1 tackle and 1 sack"), "one tackle, one sack");
    memset(me, 0, sizeof me); me[RV_REC] = 1; me[RV_CYD] = 8;
    so_grade(W_WR, me, -1, st, sizeof st); printf("  %s\n", st);
    check(!strcmp(st, "1 catch for 8 yards"), "one catch, not one catches");
    memset(me, 0, sizeof me);
    so_grade(W_WR, me, -1, st, sizeof st); printf("  %s\n", st);
    check(!strcmp(st, "no catches"), "no catches, not \"0 catches for 0 yards\"");
    memset(me, 0, sizeof me); me[RV_RYD] = 31; me[RV_CAR] = 14;
    so_grade(W_RB, me, -1, st, sizeof st); printf("  %s\n", st);
    check(!strstr(st, " 0 ") && !strstr(st, "and"), "no \"and 0 in\" when he did not score");
    memset(me, 0, sizeof me); me[RV_RYD] = 4; me[RV_CAR] = 1; me[RV_RTD] = 1;
    so_grade(W_RB, me, -1, st, sizeof st); printf("  %s\n", st);
    check(!strcmp(st, "4 yards on 1 carry and 1 touchdown"), "one carry, one touchdown");

    puts("\n=== a career: welcome, two games, the press, practice, ratings, a contract, a trade ===");
    fresh("social_harness");
    so_on_home();
    check(s_so.n == 1 && strstr(s_so.p[0].text, "Welcome to the Jets, Marcus Vale") != NULL, "the first home posts the team's welcome");
    so_on_home();
    check(s_so.n == 1, "the same home again posts nothing");

    memset(me, 0, sizeof me); me[RV_PYD] = 184; me[RV_PINT] = 3; me[RV_ATT] = 38;
    game(W_QB, -1, 10, 27, me, sw + 1);
    rules("game 1");
    check(has_text("Final: Bears 27, Jets 10. Marcus Vale: 184 yards, no touchdowns and 3 picks."), "the team posts the real final and his real line");
    check(count_kind(SO_TEAM) == 2 && count_kind(SO_FAN) == 1 && count_kind(SO_BEAT) == 1 && count_kind(SO_RIVALFAN) == 1,
          "a game: team, home fan, beat writer, the other side's fan");
    check(count_kind(SO_LEAGUE) == 0, "a three-pick loss is not league news");
    check(s_so.unseen == 5, "the badge counts the new posts");
    so_phone_label();
    printf("  Phone row: \"%s\"\n", g_label);
    check(!strcmp(g_label, "Social  (5 new)"), "the Phone row says how many are new");
    {
        int before = s_so.n;
        game(W_QB, -1, 10, 27, me, sw + 1);
        check(s_so.n == before, "the same week twice posts once");
    }

    so_press_answer(NULL, "We'll watch the film and get better. Simple.", 3, 1);
    so_press_answer("on his own game", "I want more. Feed me and we win.", -4, 3);
    so_press_answer("on his contract", "Money isn't why I play. Winning is.", 3, 2);
    so_press_done();
    check(has_text("Marcus Vale on his own game: \"I want more. Feed me and we win.\""), "the loudest answer of the day is the one quoted");
    check(has_text("Locker-room watch"), "an answer the coaches will hate makes the league account");
    so_press_done();
    check(!has_text("after the loss to the Bears: \"We'll"), "only one quote per press conference");

    so_panel_opened();
    so_phone_label();
    check(s_so.unseen == 0 && !strcmp(g_label, "Social"), "opening the feed clears the badge");

    so_practice_gold("Pocket Rhythm");
    so_practice_gold("Pocket Rhythm");
    check(count_kind(SO_TEAM) == 3, "a gold medal posts once per drill a week");
    so_film_perfect(5);
    check(has_text("went 5 for 5"), "a perfect Film Room is posted");

    so_rating("Throw Power", 84);
    check(!has_text("Throw Power"), "84 is not a round number: no post");
    so_rating("Throw Power", 85);
    check(has_text("Throw Power is up to 85."), "85 is posted");
    so_rating("Throw Power", 90);
    check(has_text("Throw Power is up to 90.") && !has_text("up to 85."), "buying on in the same week updates the post, not a new one");

    memset(me, 0, sizeof me); me[RV_PYD] = 397; me[RV_PTD] = 5; me[RV_ATT] = 41;
    game(W_QB, 1, 41, 17, me, sw + 2);
    rules("game 2");
    check(has_text("FINAL: Jets 41, Bears 17. Marcus Vale: 397 yards and 5 touchdowns, no picks."), "a win reads as a win");
    check(has_text("Around the league: Marcus Vale (Jets) against the Bears: 397 yards and 5 touchdowns, no picks."), "a huge line is league news");
    {
        const SoPost *newest = so_at(0), *old = so_at(s_so.n - 1);
        char a[16], b[16];
        so_ago(newest, a, sizeof a); so_ago(old, b, sizeof b);
        printf("  newest \"%s\", oldest \"%s\"\n", a, b);
        check(!strcmp(b, "2w"), "the welcome is two games old");
        check(a[strlen(a) - 1] == 'm' || a[strlen(a) - 1] == 'h', "the newest post is minutes or hours old");
    }

    so_new_rival("Brian Rook (Chicago Bears) sacked M. Vale twice", "Brian Rook", "Chicago Bears");
    check(has_text("Rivalry alert: Brian Rook (Chicago Bears) sacked M. Vale twice. That one is personal now."), "a new rival is news");
    so_rivalry_week(sw + 3, "Brian Rook", "Chicago Bears");
    so_rivalry_week(sw + 3, "Brian Rook", "Chicago Bears");
    check(has_text("Rivalry week. Brian Rook and the Bears are next."), "the rivalry week is announced");
    {
        int i, n = 0;
        for (i = 0; i < s_so.n; i++) n += strstr(s_so.p[i].text, "Rivalry week.") != NULL;
        check(n == 1, "once");
    }
    so_rival_goal("No sacks by Rook", 1, "Chicago Bears");
    so_rival_goal("No picks by Rook", 0, "Chicago Bears");
    check(has_text("Rivalry goal met: No sacks by Rook. Checked off."), "a goal met: the team");
    check(has_text("No picks by Rook? Not today."), "a goal missed: their fans");

    so_trade_request();
    check(has_text("Sources: Marcus Vale's agent has started taking calls about a trade away from the Jets."), "the trade request leaks");
    s_c.salary = 2400000;
    so_on_home();
    check(has_text("Contract news: Marcus Vale and the Jets agree on a new deal, $2,400,000 a year."), "a new contract is news");
    snprintf(g_team, sizeof g_team, "Bears");
    so_on_home();
    check(has_text("Transaction: Marcus Vale is now a member of the Bears."), "a trade is news");
    check(has_text("Good luck with the Bears, Marcus Vale. You'll need it."), "his old team's fans see him off");
    {
        int i, ok = 0;
        for (i = 0; i < s_so.n; i++) if (!strcmp(s_so.p[i].handle, "@JetsTilIDie") || !strcmp(s_so.p[i].handle, "@RealJetsFan") || !strcmp(s_so.p[i].handle, "@JetsNation")) ok = 1;
        check(ok, "the old team's fans post under the old team's name");
    }
    rules("the career");
    dump("the career");

    puts("\n=== every group, every result, long names: the rules hold ===");
    {
        static const char *const firsts[2] = { "Al", "Christopher-James" };
        static const char *const lasts[2] = { "Ng", "Montgomery-Abernathy III" };
        int gidx, res, nm, day, before = fails;
        for (nm = 0; nm < 2; nm++)
            for (gidx = 0; gidx < W_GROUPS; gidx++)
                for (res = -1; res <= 1; res++)
                    for (day = 0; day < 3; day++) {
                        char where[96];
                        fresh("social_sweep");
                        snprintf(g_first, sizeof g_first, "%s", firsts[nm]);
                        snprintf(g_last, sizeof g_last, "%s", lasts[nm]);
                        snprintf(g_team, sizeof g_team, nm ? "Buccaneers" : "Jets");
                        memset(me, 0, sizeof me);
                        if (day == 1) { me[RV_PYD] = 250; me[RV_PTD] = 2; me[RV_RYD] = 88; me[RV_CAR] = 19; me[RV_RTD] = 1; me[RV_REC] = 6; me[RV_CYD] = 71; me[RV_CTD] = 1; me[RV_TKL] = 7; me[RV_SCK] = 1; }
                        if (day == 2) { me[RV_PYD] = 512; me[RV_PTD] = 6; me[RV_PINT] = 1; me[RV_RYD] = 244; me[RV_CAR] = 31; me[RV_RTD] = 4; me[RV_REC] = 13; me[RV_CYD] = 233; me[RV_CTD] = 3;
                                        me[RV_TKL] = 14; me[RV_SCK] = 3.5f; me[RV_DINT] = 2; me[RV_FF] = 1; }
                        game(gidx, res, res > 0 ? 31 : 13, res < 0 ? 31 : 13, me, sw + 10 + day);
                        so_press_answer("on the trade talk", "My agent speaks for me. Ask him.", -3, -2);
                        so_press_done();
                        snprintf(where, sizeof where, "%s %s day %d (%s)", k_group_name[gidx], res > 0 ? "won" : res < 0 ? "lost" : "tied", day, lasts[nm]);
                        rules(where);
                        if (gidx == W_OL || gidx == W_K || gidx == W_P) check(count_kind(SO_LEAGUE) <= 1 && !has_text("Around the league"), "no box-score headline for a lineman or specialist");
                        if (day == 1) check(!has_text("Around the league") && !has_text("IS HIM"), "an ordinary good day is not a headline");
                    }
        printf("  %d combinations, %s\n", 2 * W_GROUPS * 3 * 3, fails == before ? "all clean" : "FAILURES above");
        snprintf(g_first, sizeof g_first, "Marcus"); snprintf(g_last, sizeof g_last, "Vale"); snprintf(g_team, sizeof g_team, "Jets");
    }

    puts("\n=== the save round trip ===");
    {
        SoPost want[SO_POSTS];
        int wn, wg, wu, i;
        fresh("social_rt");
        so_ready();
        so_on_home();
        memset(me, 0, sizeof me); me[RV_PYD] = 268; me[RV_PTD] = 2;
        game(W_QB, 1, 24, 20, me, sw + 1);
        memcpy(want, s_so.p, sizeof want);
        wn = s_so.n; wg = s_so.games; wu = s_so.unseen;
        memset(s_so.p, 0, sizeof s_so.p);
        s_so.n = s_so.games = s_so.unseen = 0;
        so_load();
        check(s_so.n == wn && s_so.games == wg && s_so.unseen == wu, "posts, games and the badge came back");
        check(!strcmp(s_so.team, "Jets") && s_so.salary == s_c.salary && s_so.game_sw == sw + 1, "the career's state came back");
        for (i = 0; i < s_so.n && i < wn; i++)
            check(!memcmp(&s_so.p[i], &want[i], sizeof want[i]) || (!strcmp(s_so.p[i].text, want[i].text) && s_so.p[i].likes == want[i].likes
                  && s_so.p[i].clock == want[i].clock && !strcmp(s_so.p[i].handle, want[i].handle)), "each post came back whole");
        printf("  %d posts written and read back from %s\n", s_so.n, s_so.path);
        check(strstr(s_so.path, "\\social\\harness.feed.txt") != NULL, "the career's own file, under social\\");
    }

    puts("\n=== a missing or damaged file is not a crash ===");
    {
        FILE *f;
        snprintf(s_so.path, sizeof s_so.path, "%s\\social_rt\\nope.txt", getenv("TEMP"));
        s_so.n = 7; s_so.games = 3;
        so_load();
        check(s_so.n == 0 && s_so.games == 0, "a missing file is an empty feed");
        snprintf(s_so.path, sizeof s_so.path, "%s\\social_rt\\bad.txt", getenv("TEMP"));
        f = fopen(s_so.path, "wb");
        fputs("version=2\nunseen=999\npost=\npost=1|77|5|10|2|Name|@h|ok text\npost=2|1|\nclip=700|9|old|format\nnonsense\n", f);
        fclose(f);
        so_load();
        printf("  %d posts survived, badge %d\n", s_so.n, s_so.unseen);
        check(s_so.n == 1, "only the one usable post is kept");
        check(s_so.p[0].kind >= 0 && s_so.p[0].kind < SO_KINDS, "an out-of-range account kind is brought back in range");
        check(s_so.unseen <= s_so.n, "a nonsense badge is brought back in range");
    }

    puts("\n=== the samples never reach a career ===");
    {
        FILE *f;
        char p[MAX_PATH];
        fresh("social_test");
        _putenv("NFL2K5_MC_SOCIAL_TEST=1");
        so_ready();
        _putenv("NFL2K5_MC_SOCIAL_TEST=");
        printf("  %d sample posts\n", s_so.n);
        check(s_so.test && s_so.n >= 8, "the samples fill an empty feed");
        rules("samples");
        snprintf(p, sizeof p, "%s", s_so.path);
        f = fopen(p, "rb");
        check(f == NULL, "and are not written");
        if (f) fclose(f);
        memset(me, 0, sizeof me); me[RV_PYD] = 268; me[RV_PTD] = 2;
        game(W_QB, 1, 24, 20, me, sw + 1);
        check(!s_so.test && !has_text("Sample") && s_so.games == 1, "the first real game drops them");
    }

    puts("\n=== the feed scrolls and keeps the cursor on screen ===");
    {
        int i, n;
        fresh("social_scroll");
        so_ready();
        for (k = 0; k < 6; k++) { memset(me, 0, sizeof me); me[RV_PYD] = 200.0f + 30.0f * (float)k; me[RV_PTD] = (float)(k % 3); game(W_QB, k & 1 ? 1 : -1, 20, 17, me, sw + 20 + k); }
        n = s_so.n;
        check(n == SO_POSTS || n >= 24, "a season's posts are held");
        so_panel_opened();
        for (i = 0; i < n + 3; i++) {
            so_panel_frame(BTN_DOWN);
            check(s_so.pick >= s_so.top && s_so.pick < s_so.top + so_fits(s_so.top), "the cursor stays on screen going down");
        }
        check(s_so.pick == n - 1, "the cursor stops at the oldest post");
        so_panel_frame(BTN_LEFT);
        check(s_so.pick < n - 1 && s_so.pick >= s_so.top, "left pages back up");
        for (i = 0; i < n + 3; i++) so_panel_frame(BTN_UP);
        check(s_so.pick == 0 && s_so.top == 0, "and back to the newest");
        check(so_fits(0) >= 3, "at least three posts fit on the panel");
        s_w.panel = P_SOCIAL;
        so_panel_frame(BTN_B);
        check(s_w.panel == P_NONE, "B closes the feed");
        printf("  %d posts, %d fit on the first screen\n", n, so_fits(0));
    }

    printf("\n%s (%d of %d checks failed)\n", fails ? "FAILURES" : "all checks passed", fails, checks);
    return fails ? 1 : 0;
}
