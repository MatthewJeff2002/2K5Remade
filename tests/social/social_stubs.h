/* What the MyCareer home and the week file give nfl2k5_mycareer_social.inc.c, stubbed for the
 * host harnesses (social_harness.c checks the words, social_render.c records the drawing).
 * The harnesses include the SHIPPING .inc.c after this, so what they test is what ships.
 * Set g_rec and the draw stubs write their calls to it. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <stdint.h>
#include <windows.h>

#define STR_CHARS 256
#define P_NONE    0
#define P_SOCIAL  42
#define BTN_A     0x00000100u
#define BTN_B     0x00000220u
#define BTN_RIGHT 0x08000000u
#define BTN_LEFT  0x04000000u
#define BTN_DOWN  0x02000000u
#define BTN_UP    0x01000000u
#define SND_SELECT 1u
#define SND_CURSOR 2u
#define SCR_PHONE 3
#define SCREENS   8
#define ROWS      7

enum { W_QB, W_RB, W_WR, W_TE, W_DL, W_LB, W_DB, W_OL, W_K, W_P, W_GROUPS };
static const char *const k_group_name[W_GROUPS] = { "Quarterback", "Running Back", "Receiver", "Tight End", "Defensive Line",
                                                    "Linebacker", "Defensive Back", "Offensive Line", "Kicker", "Punter" };
enum { M_COACH, M_TEAM, M_FANS, M_HAPPY, METERS };
#include "nfl2k5_rivals.h"

static struct { int valid; char key[96]; int meter[METERS]; int salary; } s_c = { 1, "harness", { 50, 50, 50, 50 }, 750000 };
static char s_ini[MAX_PATH];
static struct { int panel; } s_w;
static struct { uint32_t rowlab[SCREENS][ROWS]; } s_h;

static int  g_group = W_QB;
static char g_first[32] = "Marcus", g_last[32] = "Vale", g_team[32] = "Jets";
static char g_label[STR_CHARS];                 /* the Phone row's label, as last set */

static uint32_t me_rec(void) { return 1u; }
static void     rec_name(uint32_t r, uint32_t off, char *b, size_t n) { (void)r; snprintf(b, n, "%s", off == 0x10 ? g_first : g_last); }
static int      my_group(void) { return g_group; }
static uint32_t my_team(uint32_t rec, int *idx) { (void)rec; if (idx) *idx = 3; return 0x100000u; }
static void     team_nick(uint32_t slot, char *b, size_t n) { (void)slot; snprintf(b, n, "%s", g_team); }
static void     sound(uint32_t w) { (void)w; }
static void     h_put(uint32_t w, const char *s) { (void)w; snprintf(g_label, sizeof g_label, "%s", s); }
static void money(long long v, char *b, size_t n)
{
    char t[32];
    int len, i, o = 0;
    snprintf(t, sizeof t, "%lld", v < 0 ? -v : v);
    len = (int)strlen(t);
    if (o + 1 < (int)n) b[o++] = '$';
    for (i = 0; i < len && o + 2 < (int)n; i++) {
        b[o++] = t[i];
        if ((len - i - 1) % 3 == 0 && i + 1 < len) b[o++] = ',';
    }
    b[o] = 0;
}

static FILE *g_rec;                             /* set: the draw stubs record their calls there */
static void rect(float x, float y, float w, float h, uint32_t c) { if (g_rec) fprintf(g_rec, "R %.2f %.2f %.2f %.2f %08X\n", x, y, w, h, c); }
static void tx(const char *s, float x, float y, uint32_t c)   { if (g_rec) fprintf(g_rec, "T %.2f %.2f %08X %s\n", x, y, c, s); }
static void tx_l(const char *s, float x, float y, uint32_t c) { if (g_rec) fprintf(g_rec, "L %.2f %.2f %08X %s\n", x, y, c, s); }
static void tx_r(const char *s, float x, float y, uint32_t c) { if (g_rec) fprintf(g_rec, "E %.2f %.2f %08X %s\n", x, y, c, s); }
/* the week file's own wrap, copied: the column counts and stepping come from the panel code */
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
static void tx_wrap(const char *s, int cols, float x, float y, float step, int max, uint32_t c)
{
    char l[8][STR_CHARS];
    int n = wrap_lines(s, cols, l, max > 8 ? 8 : max), i;
    for (i = 0; i < n; i++) tx(l[i], x, y + step * (float)i, c);
}

/* a fresh career directory under %TEMP%\<name> */
static void stub_root(const char *name)
{
    char d[MAX_PATH];
    snprintf(d, sizeof d, "%s\\%s", getenv("TEMP"), name);
    CreateDirectoryA(d, NULL);
    snprintf(s_ini, sizeof s_ini, "%s\\careers.ini", d);
}
