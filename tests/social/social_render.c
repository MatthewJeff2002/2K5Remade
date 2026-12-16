/* A render harness over the real nfl2k5_mycareer_social.inc.c.
 *
 * It includes the shipping file behind stubs that RECORD the draw calls (social_stubs.h)
 * instead of discarding them, builds a feed by running the real event code (a welcome, three
 * games with their press quotes, a rival, a rating, a contract), then records the panel frame
 * by frame while the D-pad walks down the feed and back. So every rectangle and string in the
 * dump is one the game emits. tools/social_render.py paints it; the game's own font and the
 * room behind the panel are not reproduced, so the pictures are faithful in layout, not glyphs.
 *
 *   social_render.exe <out.txt>
 */
#include "social_stubs.h"
#include "nfl2k5_mycareer_social.inc.c"

static void game(int result, int us, int them, const float *me, int sw, const char *opp)
{
    so_score(us, them);
    so_after_game(sw, result, me, opp);
}

static void frame(int *f, const char *what)
{
    fprintf(g_rec, "FRAME %d %.3f %s\n", *f, (float)*f / 15.0f, what);
    so_panel_rects();
    so_panel_text();
    fputs("END\n", g_rec);
    (*f)++;
}

int main(int argc, char **argv)
{
    const char *path = argc > 1 ? argv[1] : "ops.txt";
    float me[RV_NSTAT];
    int f = 0, i, sw = 2004 * 100;
    FILE *out;
    char d[MAX_PATH];

    stub_root("social_render");
    snprintf(d, sizeof d, "%s\\social_render\\social\\harness.feed.txt", getenv("TEMP"));
    DeleteFileA(d);
    out = fopen(path, "wb");
    if (!out) { puts("cannot open the output"); return 1; }

    /* the empty feed first */
    g_rec = out;
    so_ready();
    frame(&f, "empty");
    g_rec = NULL;

    so_on_home();
    memset(me, 0, sizeof me); me[RV_PYD] = 184; me[RV_PINT] = 3; me[RV_ATT] = 38;
    game(-1, 10, 27, me, sw + 1, "Chicago Bears");
    so_press_answer(NULL, "That's on me. I have to protect the ball.", 4, 1);
    so_press_done();
    so_new_rival("Brian Rook (Chicago Bears) picked off M. Vale twice", "Brian Rook", "Chicago Bears");
    so_practice_gold("Pocket Rhythm");
    so_rating("Throw Power", 85);
    memset(me, 0, sizeof me); me[RV_PYD] = 268; me[RV_PTD] = 2; me[RV_ATT] = 31;
    game(1, 24, 20, me, sw + 2, "Miami Dolphins");
    so_press_answer("on his contract", "Every penny. And I'll prove it every Sunday.", -1, 4);
    so_press_done();
    so_rivalry_week(sw + 3, "Brian Rook", "Chicago Bears");
    memset(me, 0, sizeof me); me[RV_PYD] = 397; me[RV_PTD] = 5; me[RV_ATT] = 41;
    game(1, 41, 17, me, sw + 3, "Chicago Bears");
    so_rival_goal("No picks by Rook", 1, "Chicago Bears");
    so_press_answer(NULL, "We can beat anybody. Write that down.", -1, 4);
    so_press_done();

    so_phone_label();
    printf("Phone row: \"%s\", %d posts\n", g_label, s_so.n);

    g_rec = out;
    so_panel_opened();
    for (i = 0; i < 8; i++) frame(&f, "top");
    for (i = 0; i < s_so.n + 1; i++) {               /* down the feed, a post every half second */
        int k;
        so_panel_frame(BTN_DOWN);
        for (k = 0; k < 8; k++) frame(&f, "down");
    }
    for (i = 0; i < 3; i++) { int k; so_panel_frame(BTN_LEFT); for (k = 0; k < 8; k++) frame(&f, "page up"); }
    fclose(out);
    printf("%d frames -> %s\n", f, path);
    return 0;
}
