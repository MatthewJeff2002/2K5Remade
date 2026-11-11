/* "Video Settings" inside the game's own Options menu.
 *
 * NFL 2K5's menus are data. A menu header (0x34 bytes) holds the title (a
 * UTF-16 string), a screen handler and, at +0x10, an array of 0x34-byte rows
 * ended by a row of type 3. The Options screens list links (type 0: label at
 * +4, submenu header at +8); a settings screen such as Game Options (header
 * 0x501E48) lists value rows (type 7: "< value >", type 5: Off/On) whose
 * behaviour is seven functions:
 *
 *   +0x0C max   +0x10 min   +0x14 get   +0x18 next   +0x1C previous
 *   +0x20 value string (UTF-16)   +0x24 widest value string (sub_000771A0)
 *
 * so a new settings screen needs no game code: rows whose function pointers
 * are addresses in 0xFEC00000.. that recomp_lookup_manual hands to
 * nfl2k5_video_menu_lookup below, and values from the presenter's video
 * settings (nv2a_gpu_present.inc.c). A "Video Settings" link is appended to
 * each of the four Options menus (front end, two mode variants, the in-game
 * pause menu), in copies of their row arrays. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include "xbox_memory_layout.h"
#include "recomp_funcs.h"
#include "xinput_xbox.h"

extern uint32_t xbox_HeapAlloc(uint32_t size, uint32_t alignment);
extern void xbox_VideoSettingsLoad(void);
extern int xbox_VideoSettingCount(void);
extern const char *xbox_VideoSettingName(int i);
extern int xbox_VideoSettingIsToggle(int i);
extern int xbox_VideoSettingValues(int i);
extern void xbox_VideoSettingValueName(int i, int idx, char *buf, size_t n);
extern int xbox_VideoSettingGet(int i);
extern void xbox_VideoSettingSet(int i, int idx);

/* src/nfl2k5_presentation.cpp */
extern void nfl2k5_presentation_init(void);
extern void nfl2k5_discord_init(void);
extern int nfl2k5_pres_values(int what);
extern int nfl2k5_pres_get(int what);
extern void nfl2k5_pres_set(int what, int v);
extern void nfl2k5_pres_value_name(int what, int idx, char *buf, size_t n);

#define VM_FN_BASE    0xFEC00000u   /* + screen * 0x1000 + row * 0x40 + slot * 4 */
#define VM_ROW        0x34u
#define VM_MAX_ROWS   24            /* Video Settings has 18 (row * 0x40 stays inside a screen's 0x1000) */
#define VM_MAX_VALUES 64
#define VM_STR_CHARS  64
#define GAME_OPTIONS_HEADER 0x00501E48u    /* template for the new screens */

static const uint32_t k_options_headers[] = { 0x00503288u, 0x00503458u, 0x00503628u, 0x005038C8u };
#define MAIN_MENU_HEADER      0x00515660u   /* front-end main menu */
#define COACH_MATCH_UP_HEADER 0x00585474u   /* pre-game menu: Start Game ... VIP */
#define TEAM_OPTIONS_HEADER   0x00526C10u   /* pre-game "Team Options": Stadium, Playbooks, Difficulty, ... */
#define CAMERA_OPTIONS_HEADER 0x0052B8A0u   /* in-game Camera settings: Camera, QB Pivot Mode, Runner Pivot Mode,
                                             * Pass Play Zoom Out (+8 holds the 0xF3FC0 menu magic; rows @ 0x52B700).
                                             * Found by matching the row label strings in the retail XBE. */

/* A settings screen's rows. */
typedef struct {
    const char *title;
    int rows;
    const char *const *labels;
    int (*toggle)(int row);
    int (*values)(int row);
    int (*get)(int row);
    void (*set)(int row, int v);
    void (*name)(int row, int v, char *buf, size_t n);
    /* guest scratch per row: current value string, and the table of all
     * values the width query measures */
    uint32_t cur[VM_MAX_ROWS], table[VM_MAX_ROWS], pool[VM_MAX_ROWS];
} VmScreen;

static uint32_t s_heap, s_heap_used, s_heap_size;
static RECOMP_TLS uint32_t s_called;          /* fake address being called (set by the lookup) */

static uint32_t vm_alloc(uint32_t n)
{
    uint32_t p;
    n = (n + 3u) & ~3u;
    if (s_heap_used + n > s_heap_size) return 0;
    p = s_heap + s_heap_used;
    s_heap_used += n;
    return p;
}

static void vm_put_wstr(uint32_t p, const char *s, uint32_t max_chars)
{
    uint32_t i;
    for (i = 0; i + 1 < max_chars && s[i]; i++)
        MEM16(p + i * 2u) = (uint16_t)(unsigned char)s[i];
    MEM16(p + i * 2u) = 0;
}

static uint32_t vm_wstr(const char *s)
{
    uint32_t n = (uint32_t)strlen(s) + 1u, p = vm_alloc(n * 2u);
    if (p) vm_put_wstr(p, s, n);
    return p;
}

static void vm_copy(uint32_t dst, uint32_t src, uint32_t n)
{
    uint32_t i;
    for (i = 0; i < n; i += 4)
        MEM32(dst + i) = MEM32(src + i);
}

/* ---- Video Settings rows (nv2a_gpu_present.inc.c) ---- */
static int vid_toggle(int r) { return xbox_VideoSettingIsToggle(r); }
static int vid_values(int r) { return xbox_VideoSettingValues(r); }
static int vid_get(int r) { return xbox_VideoSettingGet(r); }
static void vid_set(int r, int v) { xbox_VideoSettingSet(r, v); }
static void vid_name(int r, int v, char *b, size_t n) { xbox_VideoSettingValueName(r, v, b, n); }

/* ---- Presentation rows (nfl2k5_presentation.cpp) ---- */
static const char *const k_pres_labels[] = { "Broadcast Package", "Intro Theme", "Outro Theme",
                                             "Scorebug Animations", "Theme Volume", "Custom Commentary" };
static int pres_toggle(int r) { return r == 3 || r == 5; }
static int pres_values(int r) { return nfl2k5_pres_values(r); }
static int pres_get(int r) { return nfl2k5_pres_get(r); }
static void pres_set(int r, int v) { nfl2k5_pres_set(r, v); }
static void pres_name(int r, int v, char *b, size_t n) { nfl2k5_pres_value_name(r, v, b, n); }

/* ---- Mod Packs rows (nfl2k5_mod_packs.c) ---- */
extern void nfl2k5_modpacks_init(const char *root);
extern int nfl2k5_modpacks_count(void);
extern const char *nfl2k5_modpacks_name(int row);
extern int nfl2k5_modpacks_get(int row);
extern void nfl2k5_modpacks_set(int row, int on);
static int mods_toggle(int r) { (void)r; return 1; }
static int mods_values(int r) { (void)r; return 2; }
extern int nfl2k5_modpacks_is_pack(int row);
extern int nfl2k5_exit_menu_confirm_pack(int on, const char *name, uint32_t screen);
static uint32_t s_mods_header;
static int mods_get(int r) { return nfl2k5_modpacks_get(r); }
static void mods_set(int r, int v)
{
#if !defined(__ANDROID__) && !defined(NFL2K5_UWP)
    /* switching a pack restarts the game: ask first (nfl2k5_exit_menu.c) */
    if (nfl2k5_modpacks_is_pack(r) && (nfl2k5_modpacks_get(r) != 0) != (v != 0) &&
        nfl2k5_exit_menu_confirm_pack(v != 0, nfl2k5_modpacks_name(r), s_mods_header) == 0)
        return;
#endif
    nfl2k5_modpacks_set(r, v != 0);
}
static void mods_name(int r, int v, char *b, size_t n)
{
    (void)r;
    snprintf(b, n, "%s", v ? "On" : "Off");
}

/* ---- Coach Mode rows (nfl2k5_coach_mode.c) ---- */
extern int  nfl2k5_coach_enabled(void);
extern void nfl2k5_coach_set_enabled(int);
extern int  nfl2k5_coach_role(void);
extern void nfl2k5_coach_set_role(int);
extern int  nfl2k5_coach_team_home(void);
extern void nfl2k5_coach_set_team_home(int);
extern int  nfl2k5_coach_camera(void);
extern void nfl2k5_coach_set_camera(int);
static const char *const k_coach_labels[] = { "Coach Mode", "Coaching Role", "Your Team", "Sideline Camera" };
static int coach_toggle(int r) { return r == 0 || r == 3; }
static int coach_values(int r) { return r == 1 ? 3 : 2; }
static int coach_get(int r)
{
    switch (r) {
    case 0: return nfl2k5_coach_enabled() ? 1 : 0;
    case 1: return nfl2k5_coach_role();
    case 2: return nfl2k5_coach_team_home() ? 0 : 1;   /* 0 = Home, 1 = Away */
    case 3: return nfl2k5_coach_camera() ? 1 : 0;
    }
    return 0;
}
static void coach_set(int r, int v)
{
    switch (r) {
    case 0: nfl2k5_coach_set_enabled(v); break;
    case 1: nfl2k5_coach_set_role(v); break;
    case 2: nfl2k5_coach_set_team_home(v == 0); break;
    case 3: nfl2k5_coach_set_camera(v); break;
    }
}
static void coach_name(int r, int v, char *b, size_t n)
{
    static const char *const role[] = { "Head Coach", "Offensive Coord.", "Defensive Coord." };
    static const char *const team[] = { "Home", "Away" };
    if (r == 1) snprintf(b, n, "%s", role[(unsigned)v % 3u]);
    else if (r == 2) snprintf(b, n, "%s", team[(unsigned)v % 2u]);
    else snprintf(b, n, "%s", v ? "On" : "Off");
}

/* ---- Pro Broadcast camera row (nfl2k5_broadcast_cam.c) ---- */
extern int  nfl2k5_broadcast_cam_mode(void);
extern void nfl2k5_broadcast_cam_set_mode(int);
extern int  nfl2k5_broadcast_cam_mode_count(void);
extern const char *nfl2k5_broadcast_cam_mode_name(int);
extern int  nfl2k5_broadcast_cam_follow(void);
extern void nfl2k5_broadcast_cam_set_follow(int);
extern int  nfl2k5_broadcast_cam_follow_count(void);
extern const char *nfl2k5_broadcast_cam_follow_name(int);
/* row 1: which way My Camera's saved spot turns (Your Team / Offense / Fixed Side) */
static const char *const k_bcast_labels[] = { "Pro Broadcast", "My Camera Follows" };
static int bcast_toggle(int r) { (void)r; return 0; }   /* type 7: a value selector */
static int bcast_values(int r) { return r ? nfl2k5_broadcast_cam_follow_count() : nfl2k5_broadcast_cam_mode_count(); }
static int bcast_get(int r) { return r ? nfl2k5_broadcast_cam_follow() : nfl2k5_broadcast_cam_mode(); }
static void bcast_set(int r, int v) { if (r) nfl2k5_broadcast_cam_set_follow(v); else nfl2k5_broadcast_cam_set_mode(v); }
static void bcast_name(int r, int v, char *b, size_t n)
{ snprintf(b, n, "%s", r ? nfl2k5_broadcast_cam_follow_name(v) : nfl2k5_broadcast_cam_mode_name(v)); }

#ifdef __ANDROID__
/* ---- Phone Settings rows (src/platform/android/android_settings.c) ---- */
extern int nfl2k5_phone_rows(void);
extern const char *nfl2k5_phone_label(int r);
extern int nfl2k5_phone_toggle(int r);
extern int nfl2k5_phone_values(int r);
extern int nfl2k5_phone_get(int r);
extern void nfl2k5_phone_set(int r, int v);
extern void nfl2k5_phone_value_name(int r, int v, char *b, size_t n);
static void phone_name(int r, int v, char *b, size_t n) { nfl2k5_phone_value_name(r, v, b, n); }
static const char *s_phone_labels[VM_MAX_ROWS];
#endif

/* NFL2K5_MENU_GPU_ROWS: Android; a Linux test build can define it too */
#if defined(__ANDROID__) && !defined(NFL2K5_MENU_GPU_ROWS)
#define NFL2K5_MENU_GPU_ROWS 1
#endif
#ifdef NFL2K5_MENU_GPU_ROWS
/* ---- GPU Driver rows (src/nfl2k5_gpu_driver.c) ---- */
extern int nfl2k5_gpu_rows(void);
extern const char *nfl2k5_gpu_row_label(int r);
extern int nfl2k5_gpu_row_toggle(int r);
extern int nfl2k5_gpu_row_values(int r);
extern int nfl2k5_gpu_row_get(int r);
extern void nfl2k5_gpu_row_set(int r, int v);
extern void nfl2k5_gpu_row_name(int r, int v, char *b, size_t n);
static const char *s_gpu_labels[VM_MAX_ROWS];
#endif


/* ---- Controls rows (src/nfl2k5_controls.c): vibration, dead zones, prompts,
 * button remapping ---- */
extern int nfl2k5_ctlmenu_rows(void);
extern const char *nfl2k5_ctlmenu_label(int r);
extern int nfl2k5_ctlmenu_toggle(int r);
extern int nfl2k5_ctlmenu_values(int r);
extern int nfl2k5_ctlmenu_get(int r);
extern void nfl2k5_ctlmenu_set(int r, int v);
extern void nfl2k5_ctlmenu_value_name(int r, int v, char *b, size_t n);
static void ctl_name(int r, int v, char *b, size_t n) { nfl2k5_ctlmenu_value_name(r, v, b, n); }
static const char *s_ctl_labels[VM_MAX_ROWS];

static const char *s_video_labels[VM_MAX_ROWS];
static const char *s_mod_labels[VM_MAX_ROWS];
/* Rows after the 37 retail celebrations. "Carnell Stomp" (the dance by Carnell
 * Nichols, hand-keyed: custom-animations\tool\carnell_stomp.py) took the unused
 * clip ANM_CELEBRATE_USER_L_25 in place, keeping its name, so its row names that
 * clip (custom-animations\tool\install_same_name.py). */
static const char *const k_custom_labels[] = { "Griddy", "Slide", "Stank", "Slickback", "Carnell Stomp" };
/* Each custom dance sits in an unused retail clip slot under that clip's own
 * name (the old ANM_CUSTOM_* names were in no bank, so those rows played a
 * fallback): Griddy USER_R_27, Slide USER_L_27, Stank USER_R_26, Slickback
 * USER_L_26, Carnell Stomp USER_L_25. */
static const char *const k_custom_resources[] = { "ANM_CELEBRATE_USER_R_27", "ANM_CELEBRATE_USER_L_27",
                                                  "ANM_CELEBRATE_USER_R_26", "ANM_CELEBRATE_USER_L_26",
                                                  "ANM_CELEBRATE_USER_L_25" };
/* The rows above are the built-in default. custom-animations\celebrations.txt
 * in the game folder replaces them when present (one "Menu name = clip slot"
 * per line, # comments), so the Dance Editor
 * (E:\NFL2K5-PC\custom-animations\Dance Editor.cmd) adds and renames rows
 * without a rebuild. Read once, at start-up. */
#define CUSTOM_MAX 24u
#define CUSTOM_CELEBRATIONS custom_rows_count()
#define CUSTOM_END (37u + CUSTOM_CELEBRATIONS)
static char s_custom_label_text[CUSTOM_MAX][32];
static char s_custom_resource_text[CUSTOM_MAX][64];
static uint32_t s_custom_rows = (uint32_t)-1;
static uint32_t s_custom_label_names[CUSTOM_MAX];
static uint32_t s_custom_resource_names[CUSTOM_MAX];
static uint32_t s_custom_selector_rows;

static char *custom_trim(char *s)
{
    char *e;
    while (*s == ' ' || *s == '\t') s++;
    e = s + strlen(s);
    while (e > s && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r' || e[-1] == '\n')) *--e = 0;
    return s;
}

static uint32_t custom_rows_count(void)
{
    FILE *f;
    char line[256];
    uint32_t n = 0, i;
    if (s_custom_rows != (uint32_t)-1) return s_custom_rows;
    f = fopen("custom-animations/celebrations.txt", "r");
    if (f) {
        while (n < CUSTOM_MAX && fgets(line, sizeof line, f)) {
            char *hash = strchr(line, '#'), *eq, *label, *slot, *c;
            int ok = 1;
            if (hash) *hash = 0;
            if ((eq = strrchr(line, '=')) == NULL) continue;
            *eq = 0;
            label = custom_trim(line);
            slot = custom_trim(eq + 1);
            if (!*label || strlen(label) >= sizeof s_custom_label_text[0] ||
                strlen(slot) >= sizeof s_custom_resource_text[0] || strncmp(slot, "ANM_CELEBRATE_", 14) != 0) ok = 0;
            for (c = slot; ok && *c; c++)
                if (!((*c >= 'A' && *c <= 'Z') || (*c >= '0' && *c <= '9') || *c == '_')) ok = 0;
            for (c = label; ok && *c; c++)
                if ((unsigned char)*c < 0x20 || (unsigned char)*c > 0x7E) ok = 0;
            if (!ok) {
                fprintf(stderr, "[CELEBRATIONS] celebrations.txt: skipped a bad row \"%s\"\n", label);
                continue;
            }
            snprintf(s_custom_label_text[n], sizeof s_custom_label_text[n], "%s", label);
            snprintf(s_custom_resource_text[n], sizeof s_custom_resource_text[n], "%s", slot);
            n++;
        }
        fclose(f);
        fprintf(stderr, "[CELEBRATIONS] %u custom row(s) from custom-animations\\celebrations.txt\n", (unsigned)n);
    } else {
        for (i = 0; i < (uint32_t)(sizeof k_custom_labels / sizeof k_custom_labels[0]); i++, n++) {
            snprintf(s_custom_label_text[n], sizeof s_custom_label_text[n], "%s", k_custom_labels[i]);
            snprintf(s_custom_resource_text[n], sizeof s_custom_resource_text[n], "%s", k_custom_resources[i]);
        }
    }
    s_custom_rows = n;
    return n;
}

uint32_t nfl2k5_celebration_custom_count(void) { return CUSTOM_CELEBRATIONS; }

uint32_t nfl2k5_celebration_label(uint32_t index)
{
    static int logs;
    if (logs++ < 16)
        fprintf(stderr, "[CELEBRATIONS] label index=%u ptr=%08X first=%04X\n",
                (unsigned)index,
                (unsigned)(index >= 37u && index < CUSTOM_END ? s_custom_label_names[index - 37u] : 0),
                (unsigned)(index >= 37u && index < CUSTOM_END && s_custom_label_names[index - 37u]
                    ? MEM16(s_custom_label_names[index - 37u]) : 0));
    if (index < 37u) return MEM32(0x005858D4u + index * 8u);
    return index < CUSTOM_END ? s_custom_label_names[index - 37u] : 0;
}

uint32_t nfl2k5_celebration_selector_row(uint32_t index)
{
    if (index < 37u) return 0x0050CFC8u + index * 12u;
    return index < CUSTOM_END ? s_custom_selector_rows + (index - 37u) * 12u : 0;
}

uint32_t nfl2k5_celebration_resource(uint32_t index)
{
    uint32_t row = nfl2k5_celebration_selector_row(index);
    static int logs;
    if (logs++ < 16)
        fprintf(stderr, "[CELEBRATIONS] resource index=%u row=%08X name=%08X first=%04X\n",
                (unsigned)index, (unsigned)row, (unsigned)(row ? MEM32(row + 4u) : 0),
                (unsigned)(row && MEM32(row + 4u) ? MEM16(MEM32(row + 4u)) : 0));
    return row ? MEM32(row + 4u) : 0;
}

/* Team touchdown celebrations always two dancers (the custom duos such as My
 * World replace both two-dancer clips). NFL2K5_FORCE_DUO=0/1 or
 * custom-animations\team.ini "force_duo = 1". */
int nfl2k5_team_force_duo(void)
{
    static int force = -1;
    if (force < 0) {
        const char *e = getenv("NFL2K5_FORCE_DUO");
        force = 0;
        if (e) {
            force = atoi(e) != 0;
        } else {
            FILE *f = fopen("custom-animations\\team.ini", "r");
            char line[128];
            int v;
            if (f) {
                while (fgets(line, sizeof line, f))
                    if (sscanf(line, " force_duo = %d", &v) == 1) { force = v != 0; break; }
                fclose(f);
            }
        }
        fprintf(stderr, "[CELEBRATIONS] team celebrations: %s\n", force ? "always the duo (My World)" : "game's own mix");
    }
    return force;
}

/* Custom solo celebrations that take an unused retail clip's slot (keeping its
 * name) live in a copy of the celebration bank, never in the disc files:
 * <disc dir>\VC_53450030.celebrations\VC_53450030\ holds that bank as 3 and
 * hard links to the other banks (custom-animations\tool\install_same_name.py
 * in the old tree writes it). When the folder is complete, D:\VC_53450030
 * reads from it, so original\vc_53450030 stays the clean retail disc a mod
 * pack install verifies, and deleting the folder restores the retail clips.
 * A mod pack's overlay still applies: it knows its banks by the path's tail
 * "VC_53450030\<n>". Called at archive setup (nfl2k5_archive_extend) with
 * map = 1. With NFL2K5_PRIVATE_PACKS (tests) it runs with map = 0 and the
 * private folder links its banks from the returned folder instead (the first
 * mapping of a name wins, so mapping both would hide the private one).
 * Returns the folder, or NULL when it is not installed or incomplete.
 * NFL2K5_NO_CUSTOM_BANK=1 skips it. */
const WCHAR *nfl2k5_celebration_bank_dir(int map)
{
#ifdef _WIN32
    extern BOOL xbox_translate_path(const char *xbox_path, WCHAR *host, DWORD n);
    extern void xbox_path_map_disc_dir(const char *name, const char *host_dir);
    static int done;
    static WCHAR dir[MAX_PATH];
    static const WCHAR *result;
    WCHAR b0[MAX_PATH], src[MAX_PATH], dst[MAX_PATH], *slash;
    WIN32_FILE_ATTRIBUTE_DATA a, r;
    char d8[MAX_PATH * 3];
    int k;
    if (done++) return result;
    if (getenv("NFL2K5_NO_CUSTOM_BANK") && *getenv("NFL2K5_NO_CUSTOM_BANK") == '1') return NULL;
    if (!xbox_translate_path("D:\\VC_53450030\\0", b0, MAX_PATH)) return NULL;
    if ((slash = wcsrchr(b0, L'\\')) == NULL) return NULL;
    *slash = 0;                                     /* ...\vc_53450030 */
    if ((slash = wcsrchr(b0, L'\\')) == NULL) return NULL;
    _snwprintf_s(dir, MAX_PATH, _TRUNCATE, L"%.*s\\VC_53450030.celebrations\\VC_53450030", (int)(slash - b0), b0);
    _snwprintf_s(dst, MAX_PATH, _TRUNCATE, L"%s\\3", dir);
    _snwprintf_s(src, MAX_PATH, _TRUNCATE, L"%s\\3", b0);
    if (!GetFileAttributesExW(dst, GetFileExInfoStandard, &a)) return NULL;     /* not installed */
    if (!GetFileAttributesExW(src, GetFileExInfoStandard, &r) || a.nFileSizeLow != r.nFileSizeLow ||
        a.nFileSizeHigh != r.nFileSizeHigh) {
        fprintf(stderr, "[CELEBRATIONS] custom bank: 3 is not the retail bank's size; retail bank used\n");
        return NULL;
    }
    for (k = 0; k < 16; k++) {                      /* the other banks: hard links, made if missing */
        if (k == 3) continue;
        _snwprintf_s(src, MAX_PATH, _TRUNCATE, L"%s\\%X", b0, k);
        _snwprintf_s(dst, MAX_PATH, _TRUNCATE, L"%s\\%X", dir, k);
        if (GetFileAttributesW(dst) == INVALID_FILE_ATTRIBUTES && !CreateHardLinkW(dst, src, NULL)) {
            fprintf(stderr, "[CELEBRATIONS] custom bank: no link for bank %X (error %lu); retail bank used\n",
                    k, (unsigned long)GetLastError());
            return NULL;
        }
    }
    {   /* the added-content pack G (rewritten in place each boot when its list changes) */
        static const WCHAR *const extra[] = { L"G", L"G.list" };
        for (k = 0; k < 2; k++) {
            _snwprintf_s(src, MAX_PATH, _TRUNCATE, L"%s\\%s", b0, extra[k]);
            _snwprintf_s(dst, MAX_PATH, _TRUNCATE, L"%s\\%s", dir, extra[k]);
            if (GetFileAttributesW(dst) == INVALID_FILE_ATTRIBUTES && GetFileAttributesW(src) != INVALID_FILE_ATTRIBUTES)
                CreateHardLinkW(dst, src, NULL);
        }
    }
    WideCharToMultiByte(CP_UTF8, 0, dir, -1, d8, sizeof d8, NULL, NULL);
    if (map) xbox_path_map_disc_dir("VC_53450030", d8);
    fprintf(stderr, "[CELEBRATIONS] custom bank: %s%s\n", map ? "D:\\VC_53450030 -> " : "private archive links from ", d8);
    result = dir;
    return result;
#else
    (void)map;
    return NULL;
#endif
}

/* A mod pack's overlay (kernel_overlay.c) reads the bytes it keeps from the
 * retail files at <disc root>\<rel>, its own path, not through the D:\VC_53450030
 * mapping above. SOFTDRINK keeps the whole celebration bank from the retail
 * bank 3, so with the pack on, a custom clip's slot played the retail clip
 * it replaced (ANM_CELEBRATE_USER_L_25 is a run-and-flip: "he's doing
 * flips"). When the custom bank is installed, the overlay gets the folder
 * above it as its disc root instead: <disc dir>\VC_53450030.celebrations\ with
 * hard links to default.xbe, update.xbe and dashupdate.xbe (made if missing)
 * and the bank folder as its vc_53450030. Returns game_dir when not installed. */
const char *nfl2k5_celebration_disc_root(const char *game_dir)
{
#ifdef _WIN32
    static char root8[MAX_PATH * 3];
    static const WCHAR *const xbes[] = { L"default.xbe", L"update.xbe", L"dashupdate.xbe" };
    WCHAR root[MAX_PATH], gd[MAX_PATH], src[MAX_PATH], dst[MAX_PATH], *slash;
    const char *pv = getenv("NFL2K5_PRIVATE_PACKS");
    const WCHAR *bank = nfl2k5_celebration_bank_dir(!(pv && *pv == '1'));
    int k;
    if (!bank || (pv && *pv == '1')) return game_dir;     /* private test copies keep the retail root */
    _snwprintf_s(root, MAX_PATH, _TRUNCATE, L"%s", bank);
    if ((slash = wcsrchr(root, L'\\')) == NULL) return game_dir;
    *slash = 0;                                                       /* ...\VC_53450030.celebrations */
    MultiByteToWideChar(CP_UTF8, 0, game_dir, -1, gd, MAX_PATH);
    for (k = 0; k < 3; k++) {
        _snwprintf_s(src, MAX_PATH, _TRUNCATE, L"%s\\%s", gd, xbes[k]);
        _snwprintf_s(dst, MAX_PATH, _TRUNCATE, L"%s\\%s", root, xbes[k]);
        if (GetFileAttributesW(src) == INVALID_FILE_ATTRIBUTES) continue;
        if (GetFileAttributesW(dst) == INVALID_FILE_ATTRIBUTES && !CreateHardLinkW(dst, src, NULL)) {
            fprintf(stderr, "[CELEBRATIONS] custom bank: no link for %S (error %lu); mod pack reads the retail bank\n",
                    xbes[k], (unsigned long)GetLastError());
            return game_dir;
        }
    }
    WideCharToMultiByte(CP_UTF8, 0, root, -1, root8, sizeof root8, NULL, NULL);
    fprintf(stderr, "[CELEBRATIONS] custom bank: mod pack overlay reads its retail files from %s\n", root8);
    return root8;
#else
    return game_dir;
#endif
}

uint32_t nfl2k5_celebration_after_retail(uint32_t remaining)
{
    return remaining < CUSTOM_CELEBRATIONS ? 37u + remaining : CUSTOM_END;
}

static VmScreen s_screens[] = {
    { "Video Settings", 0, s_video_labels, vid_toggle, vid_values, vid_get, vid_set, vid_name },
    { "Presentation", 6, k_pres_labels, pres_toggle, pres_values, pres_get, pres_set, pres_name },
    { "Mod Packs", 0, s_mod_labels, mods_toggle, mods_values, mods_get, mods_set, mods_name },
    { "Coach Mode", 4, k_coach_labels, coach_toggle, coach_values, coach_get, coach_set, coach_name },
    { "Pro Broadcast", 2, k_bcast_labels, bcast_toggle, bcast_values, bcast_get, bcast_set, bcast_name },
#ifdef __ANDROID__
    { "Phone Settings", 0, s_phone_labels, nfl2k5_phone_toggle, nfl2k5_phone_values, nfl2k5_phone_get, nfl2k5_phone_set, phone_name },
#endif
#ifdef NFL2K5_MENU_GPU_ROWS
    /* keep next to last: VM_GPU */
    { "GPU Driver", 0, s_gpu_labels, nfl2k5_gpu_row_toggle, nfl2k5_gpu_row_values, nfl2k5_gpu_row_get, nfl2k5_gpu_row_set, nfl2k5_gpu_row_name },
#endif
    /* keep last: VM_CONTROLS */
    { "Controls", 0, s_ctl_labels, nfl2k5_ctlmenu_toggle, nfl2k5_ctlmenu_values, nfl2k5_ctlmenu_get, nfl2k5_ctlmenu_set, ctl_name },
};
#define VM_SCREENS ((int)(sizeof s_screens / sizeof s_screens[0]))
#define VM_CONTROLS (VM_SCREENS - 1)
#define VM_GPU (VM_SCREENS - 2)

#define ML_FN_BASE 0xFEC0E000u   /* Music Player song list: + row * 0x40, the rows' A action */
#define ML_ROWS    7             /* the rows a link list shows (layout "navigation") */
static recomp_func_t ml_lookup(uint32_t address);
static uint32_t ml_install(void);

/* One function for every row slot: the lookup remembers which address the
 * game is calling. Plain `ret`, results in eax. Value strings are written
 * on demand, because some lists (the themes of the selected package)
 * change while the screen is open. */
static void vm_row_fn(void)
{
    uint32_t off = s_called - VM_FN_BASE;
    VmScreen *sc = &s_screens[off / 0x1000u];
    int row = (int)((off % 0x1000u) / 0x40u), slot = (int)((off % 0x40u) / 4u);
    int n = sc->values(row), v = sc->get(row);
    char name[VM_STR_CHARS];
    if (n > VM_MAX_VALUES) n = VM_MAX_VALUES;
    if (n < 1) n = 1;
    switch (slot) {
    case 0: g_eax = (uint32_t)(n - 1); break;
    case 1: g_eax = 0; break;
    case 2: g_eax = (uint32_t)v; break;
    case 3: sc->set(row, v + 1 >= n ? 0 : v + 1); g_eax = 1; break;
    case 4: sc->set(row, v <= 0 ? n - 1 : v - 1); g_eax = 1; break;
    case 5:
        sc->name(row, v, name, sizeof name);
        vm_put_wstr(sc->cur[row], name, VM_STR_CHARS);
        g_eax = sc->cur[row];
        if (getenv("NFL2K5_MENU_LOG")) {
            static DWORD last[8][8];
            if (GetTickCount() - last[off / 0x1000u & 7][row & 7] > 2000) {
                last[off / 0x1000u & 7][row & 7] = GetTickCount();
                fprintf(stderr, "[VIDEOMENU] %s row %d value %d/%d \"%s\" -> %08X\n",
                        sc->title, row, v, n, name, (unsigned)g_eax);
            }
        }
        break;
    case 6: {
        /* Same as the game's own rows: widest string of table[0..n-1] in
         * the font passed in ecx. sub_000771A0 pops its two arguments. */
        int k;
        for (k = 0; k < n; k++) {
            uint32_t p = sc->pool[row] + (uint32_t)k * VM_STR_CHARS * 2u;
            sc->name(row, k, name, sizeof name);
            vm_put_wstr(p, name, VM_STR_CHARS);
            MEM32(sc->table[row] + (uint32_t)k * 4u) = p;
        }
        PUSH32(g_esp, sc->table[row]);
        PUSH32(g_esp, (uint32_t)(n - 1));
        g_edx = 0;
        PUSH32(g_esp, VM_FN_BASE);
        sub_000771A0();
        if (getenv("NFL2K5_MENU_LOG"))
            fprintf(stderr, "[VIDEOMENU] %s row %d width of %d values -> %u\n", sc->title, row, n, (unsigned)g_eax);
        break;
    }
    default: g_eax = 0; break;
    }
    g_esp += 4;
}

recomp_func_t nfl2k5_video_menu_lookup(uint32_t address)
{
    uint32_t off = address - VM_FN_BASE, scr = off / 0x1000u;
    if ((address & 0xFFFFF000u) == ML_FN_BASE) return ml_lookup(address);
    if (scr >= (uint32_t)VM_SCREENS || (off % 0x1000u) / 0x40u >= (uint32_t)s_screens[scr].rows ||
        (off % 0x40u) / 4u > 6u)
        return NULL;
    s_called = address;
    return vm_row_fn;
}

static uint32_t vm_build_screen(int index)
{
    VmScreen *sc = &s_screens[index];
    uint32_t title, rows, header;
    int i;
    if (sc->rows > VM_MAX_ROWS) sc->rows = VM_MAX_ROWS;
    title = vm_wstr(sc->title);
    rows = vm_alloc(VM_ROW * (uint32_t)(sc->rows + 1));
    header = vm_alloc(VM_ROW);
    if (!title || !rows || !header) return 0;
    for (i = 0; i < sc->rows; i++) {
        uint32_t r = rows + VM_ROW * (uint32_t)i, k;
        for (k = 0; k < VM_ROW; k += 4) MEM32(r + k) = 0;
        MEM32(r + 0x00) = sc->toggle(i) ? 5u : 7u;
        MEM32(r + 0x04) = vm_wstr(sc->labels[i]);
        for (k = 0; k < 7; k++)
            MEM32(r + 0x0C + k * 4u) = VM_FN_BASE + (uint32_t)index * 0x1000u + (uint32_t)i * 0x40u + k * 4u;
        sc->cur[i] = vm_alloc(VM_STR_CHARS * 2u);
        sc->table[i] = vm_alloc(VM_MAX_VALUES * 4u);
        sc->pool[i] = vm_alloc(VM_MAX_VALUES * VM_STR_CHARS * 2u);
        if (!sc->cur[i] || !sc->table[i] || !sc->pool[i]) return 0;
    }
    /* End row and header copied from Game Options. */
    vm_copy(rows + VM_ROW * (uint32_t)sc->rows, GAME_OPTIONS_HEADER - VM_ROW, VM_ROW);
    MEM32(rows + VM_ROW * (uint32_t)sc->rows) = 3;
    vm_copy(header, GAME_OPTIONS_HEADER, VM_ROW);
    MEM32(header + 0x00) = title;
    MEM32(header + 0x10) = rows;
    return header;
}

/* Copy a link menu's rows, add the link before the end row, repoint. */
static int vm_add_link(uint32_t menu_header, uint32_t screen, uint32_t label)
{
    uint32_t old = MEM32(menu_header + 0x10), copy, link;
    int n = 0;
    while (n < 32 && MEM32(old + VM_ROW * (uint32_t)n) != 3) n++;
    if (n >= 32) return 0;
    copy = vm_alloc(VM_ROW * (uint32_t)(n + 2));
    if (!copy) return 0;
    vm_copy(copy, old, VM_ROW * (uint32_t)n);
    link = copy + VM_ROW * (uint32_t)n;
    {
        uint32_t k;
        for (k = 0; k < VM_ROW; k += 4) MEM32(link + k) = 0;
    }
    MEM32(link + 0x04) = label;
    MEM32(link + 0x08) = screen;
    vm_copy(link + VM_ROW, old + VM_ROW * (uint32_t)n, VM_ROW);   /* end row */
    MEM32(menu_header + 0x10) = copy;
    /* Link menus show seven rows; header flag 0x4 (set on the settings
     * screens, 0x15 vs 0x11) makes the list scroll, so more are reachable. */
    MEM32(menu_header + 0x28) |= 0x4u;
    return n + 1;
}

/* Append a settings screen's VALUE rows directly onto an existing menu's row
 * array (e.g. Coach Mode rows onto the pre-game Team Options screen), before
 * its type-3 end row. The screen's per-row scratch (cur/table/pool) must
 * already be allocated (call vm_build_screen for it first). */
static int vm_append_value_rows(uint32_t menu_header, int index)
{
    VmScreen *sc = &s_screens[index];
    uint32_t old = MEM32(menu_header + 0x10), copy;
    int n = 0, i;
    if (!old) return 0;
    while (n < 32 && MEM32(old + VM_ROW * (uint32_t)n) != 3u) n++;
    if (n >= 32) return 0;
    copy = vm_alloc(VM_ROW * (uint32_t)(n + sc->rows + 1));
    if (!copy) return 0;
    vm_copy(copy, old, VM_ROW * (uint32_t)n);
    for (i = 0; i < sc->rows; i++) {
        uint32_t r = copy + VM_ROW * (uint32_t)(n + i), k;
        for (k = 0; k < VM_ROW; k += 4) MEM32(r + k) = 0;
        MEM32(r + 0x00) = sc->toggle(i) ? 5u : 7u;
        MEM32(r + 0x04) = vm_wstr(sc->labels[i]);
        for (k = 0; k < 7; k++)
            MEM32(r + 0x0C + k * 4u) = VM_FN_BASE + (uint32_t)index * 0x1000u + (uint32_t)i * 0x40u + k * 4u;
    }
    vm_copy(copy + VM_ROW * (uint32_t)(n + sc->rows), old + VM_ROW * (uint32_t)n, VM_ROW);   /* end row */
    MEM32(menu_header + 0x10) = copy;
    MEM32(menu_header + 0x28) |= 0x4u;     /* let the extra rows scroll into view */
    return n + sc->rows;
}

/* Resolve a main-menu link by its existing label.  This avoids hard-coding
 * the Extras submenu address and leaves the visible main-menu rows intact. */
static int vm_row_label_is(uint32_t row, const char *label)
{
    uint32_t text = MEM32(row + 0x04);
    const char *p = label;
    if (!text || !label) return 0;
    while (*p && MEM16(text) == (uint16_t)(unsigned char)*p) {
        ++p;
        text += 2u;
    }
    return !*p && MEM16(text) == 0u;
}

static int vm_row_label_starts(uint32_t row, const char *prefix)
{
    uint32_t text = MEM32(row + 0x04);
    const char *p = prefix;
    if (!text || !prefix) return 0;
    while (*p && MEM16(text) == (uint16_t)(unsigned char)*p) {
        ++p;
        text += 2u;
    }
    return !*p;
}

static uint32_t vm_link_target(uint32_t menu_header, const char *label)
{
    uint32_t rows = MEM32(menu_header + 0x10);
    int n;
    if (!rows || !label) return 0;
    for (n = 0; n < 32; n++) {
        uint32_t row = rows + VM_ROW * (uint32_t)n;
        if (MEM32(row + 0x00) == 3u) break;
        if (MEM32(row + 0x00) == 0u && vm_row_label_is(row, label))
            return MEM32(row + 0x08);
    }
    return 0;
}

/* Keep Extras short enough that its native menu does not scroll. */
static int vm_remove_links(uint32_t menu_header, const char *first, const char *second)
{
    uint32_t old = MEM32(menu_header + 0x10), copy;
    int n = 0, out = 0, removed = 0;
    if (!old) return 0;
    while (n < 32 && MEM32(old + VM_ROW * (uint32_t)n) != 3u) n++;
    if (n >= 32) return 0;
    copy = vm_alloc(VM_ROW * (uint32_t)(n + 1));
    if (!copy) return 0;
    for (int i = 0; i < n; ++i) {
        uint32_t row = old + VM_ROW * (uint32_t)i;
        if (MEM32(row) == 0u && (vm_row_label_is(row, first) || vm_row_label_is(row, second) || vm_row_label_starts(row, "ESPN"))) {
            removed++;
            continue;
        }
        vm_copy(copy + VM_ROW * (uint32_t)out++, row, VM_ROW);
    }
    vm_copy(copy + VM_ROW * (uint32_t)out, old + VM_ROW * (uint32_t)n, VM_ROW);
    if (removed) MEM32(menu_header + 0x10) = copy;
    return removed;
}

/* ---- Options > Music Player: the song list (2026-11-10) ---------------------
 * "fix the song player to where i dont have to skip them one by one but
 * instead scroll threw". A screen of the game's own link-list kind (a copy of
 * the Features menu, as the Exit screen in src/nfl2k5_exit_menu.c) whose seven
 * rows are a window onto a list of any length:
 *
 *   Playlist < name (songs) >   Left/Right, LT/RT (or A) change the playlist
 *   Shuffle All                 (Play for the game's music and the Jukebox)
 *   Next Song, Previous Song
 *   Song Titles < Short | Full File Name >   Left/Right or A switch it
 *   1. Title - Artist ...       every song of the playlist; A plays it, and on
 *
 * The game draws the rows from label buffers rewritten here, so the list
 * scrolls under a cursor kept here: the pad is read in the input layer before
 * the game sees it (nfl2k5_music_list_input, from src/nfl2k5_input_hle.c), Up/
 * Down move one row and repeat faster the longer they are held, LB/RB (Page Up/
 * Page Down) a page, and the game's own cursor (the screen stack entry's
 * selected row) is written to match. A, START and B stay the game's: A runs the
 * row's type-9 action (ml_fn), B goes back. The playing song is marked with
 * '>'; a name too long for the row scrolls while it is selected. The songs come
 * from src/nfl2k5_local_music.cpp, which also carries out the pick: one made in
 * a match waits for the menus, as before. */
extern int nfl2k5_music_source_count(void);
extern void nfl2k5_music_source_name(int source, char *out, size_t n);
extern int nfl2k5_music_song_count(int source);
extern void nfl2k5_music_song_text(int source, int song, char *out, size_t n);
extern int nfl2k5_music_now(int *source, int *song);
extern void nfl2k5_music_now_text(char *out, size_t n);
extern void nfl2k5_music_play(int source, int song, int shuffle);
extern void nfl2k5_music_skip(int dir);
extern int nfl2k5_music_titles_full(void);
extern void nfl2k5_music_set_titles_full(int full);

#define ML_FSM        0x00A84B18u   /* the front end's screen stack (the pause menu's too) */
#define ML_CHARS      96            /* a row's label buffer, UTF-16 characters */
#define ML_SND_SELECT 0x00E7FD70u   /* L"Ambient: Menu Select" (retail) */
#define ML_SND_CURSOR 0x00E7FD3Cu   /* L"Ambient: Menu Move Cursor" (retail) */
enum { ML_PLAYLIST, ML_SHUFFLE, ML_NEXT, ML_PREV, ML_TITLES, ML_FIXED };

static struct {
    uint32_t header, label[ML_ROWS], sub;
    char shown[ML_ROWS][ML_CHARS], sub_shown[ML_CHARS];
    int source, sel, top, count, active, opened_once, sounds, width;
    uint16_t space;                  /* what a space is written as (see ml_put) */
    uint32_t saved_sub, runtime;
    int marquee_sel, marquee_pos;
    DWORD marquee_at, refresh_at;
    int sound;                       /* 1 cursor, played by nfl2k5_music_list_service */
    WORD prev_buttons[4];
    BYTE prev_analog[4][8];
    int prev_sx[4];
    int repeat_dir[4];
    DWORD repeat_at[4], held_since[4];
} s_ml;
static RECOMP_TLS uint32_t s_ml_called;

static int ml_depth(void)
{
    uint32_t d = MEM32(ML_FSM + 0x100u);
    return d < 0x20u ? (int)d : -1;
}

static int ml_on_top(void)
{
    int d = ml_depth();
    return s_ml.header && d >= 0 && MEM32(ML_FSM + (uint32_t)d * 8u) == s_ml.header;
}

int nfl2k5_music_list_active(void) { return s_ml.active && ml_on_top(); }

static int ml_count(void) { return ML_FIXED + nfl2k5_music_song_count(s_ml.source); }

static void ml_text(int v, char *out, size_t n)
{
    char name[ML_CHARS];
    int ns = -1, ng = -1;
    out[0] = 0;
    if (v < 0 || v >= s_ml.count) return;
    switch (v) {
    case ML_PLAYLIST:
        nfl2k5_music_source_name(s_ml.source, name, sizeof name);
        if (s_ml.source >= 2) snprintf(out, n, "Playlist < %s (%d) >", name, s_ml.count - ML_FIXED);
        else snprintf(out, n, "Playlist < %s >", name);
        break;
    case ML_SHUFFLE: snprintf(out, n, "%s", s_ml.source >= 2 ? "Shuffle All" : "Play"); break;
    case ML_NEXT: snprintf(out, n, "Next Song"); break;
    case ML_PREV: snprintf(out, n, "Previous Song"); break;
    case ML_TITLES: snprintf(out, n, "Song Titles < %s >", nfl2k5_music_titles_full() ? "Full File Name" : "Short"); break;
    default:
        nfl2k5_music_song_text(s_ml.source, v - ML_FIXED, name, sizeof name);
        snprintf(out, n, "%s%d. %s",
                 nfl2k5_music_now(&ns, &ng) && ns == s_ml.source && ng == v - ML_FIXED ? "> " : "",
                 v - ML_FIXED + 1, name);
        break;
    }
}

/* The row's text in its width: a selected long name scrolls (after a pause),
 * others end in "...". */
static void ml_fit(char *t, int selected, DWORD now)
{
    int len = (int)strlen(t), w = selected ? s_ml.width : s_ml.width + 8;   /* the selected row's letters are bigger */
    if (len <= w) return;
    if (!selected) { strcpy(t + w - 3, "..."); return; }
    {
        char loop[ML_CHARS * 2], out[ML_CHARS];
        int L, i;
        snprintf(loop, sizeof loop, "%s     ", t);
        L = (int)strlen(loop);
        if (now >= s_ml.marquee_at) {
            s_ml.marquee_pos = (s_ml.marquee_pos + 1) % L;
            s_ml.marquee_at = now + (s_ml.marquee_pos == 0 ? 1500u : 200u);
        }
        for (i = 0; i < w; i++) out[i] = loop[(s_ml.marquee_pos + i) % L];
        out[w] = 0;
        strcpy(t, out);
    }
}

/* The first space of "Next Song", "Shuffle All" and "Previous Song" stays a
 * real one: those rows look like the game's own ("NEXTSONG", bold then light). */
static int ml_word_break(const char *t, uint32_t i)
{
    return (i == 4 && !strncmp(t, "Next Song", 9)) || (i == 7 && !strncmp(t, "Shuffle All", 11)) ||
           (i == 8 && !strncmp(t, "Previous Song", 13)) || (i == 8 && !strncmp(t, "Playlist <", 10)) || (i == 4 && !strncmp(t, "Song Titles", 11));
}

static void ml_put(uint32_t p, const char *t, char *shown, int nbsp)
{
    if (!strcmp(shown, t)) return;
    uint32_t i;
    snprintf(shown, ML_CHARS, "%s", t);
    /* The link list draws each word of a label in turn, bold then light, and
     * leaves the spaces out ("GAMEOPTIONS"): a song's name keeps its spaces
     * as no-break spaces, which the font draws as a gap. */
    for (i = 0; i + 1 < ML_CHARS && t[i]; i++)
        MEM16(p + i * 2u) = t[i] == ' ' && nbsp && !ml_word_break(t, i) ? s_ml.space : (uint16_t)(unsigned char)t[i];
    MEM16(p + i * 2u) = 0;
}

/* Rows, the game's cursor and the "Now Playing" line, from the list's state. */
static void ml_refresh(void)
{
    DWORD now = GetTickCount();
    int d = ml_depth(), r, maxtop;
    char t[ML_CHARS * 2];
    if (d < 0) return;
    s_ml.count = ml_count();
    if (s_ml.sel >= s_ml.count) s_ml.sel = s_ml.count - 1;
    if (s_ml.sel < 0) s_ml.sel = 0;
    if (s_ml.sel < s_ml.top) s_ml.top = s_ml.sel;
    if (s_ml.sel >= s_ml.top + ML_ROWS) s_ml.top = s_ml.sel - ML_ROWS + 1;
    maxtop = s_ml.count > ML_ROWS ? s_ml.count - ML_ROWS : 0;
    if (s_ml.top > maxtop) s_ml.top = maxtop;
    if (s_ml.top < 0) s_ml.top = 0;
    MEM32(ML_FSM + (uint32_t)d * 8u + 4u) = (uint32_t)(s_ml.sel - s_ml.top);
    if (s_ml.marquee_sel != s_ml.sel) {
        s_ml.marquee_sel = s_ml.sel;
        s_ml.marquee_pos = 0;
        s_ml.marquee_at = now + 1200u;
    }
    for (r = 0; r < ML_ROWS; r++) {
        ml_text(s_ml.top + r, t, sizeof t);
        ml_fit(t, s_ml.top + r == s_ml.sel, now);
        ml_put(s_ml.label[r], t, s_ml.shown[r], 1);
    }
    /* the line under the title (the runtime's +0x59C, as the VIP screen's "Active VIP") */
    s_ml.runtime = MEM32(ML_FSM + 0x10Cu);
    if (s_ml.runtime && s_ml.runtime < 0x04000000u) {
        char np[ML_CHARS];
        nfl2k5_music_now_text(np, sizeof np);
        snprintf(t, sizeof t, "Now Playing: %s", np);
        if (strlen(t) > 60) strcpy(t + 57, "...");
        if (strcmp(t, s_ml.sub_shown)) {
            ml_put(s_ml.sub, t, s_ml.sub_shown, 0);
            MEM32(0xA83F14u) = 1;
        }
        if (MEM32(s_ml.runtime + 0x59Cu) != s_ml.sub) {
            s_ml.saved_sub = MEM32(s_ml.runtime + 0x59Cu);
            MEM32(s_ml.runtime + 0x59Cu) = s_ml.sub;
            MEM32(0xA83F14u) = 1;
        }
    }
}

/* The screen came up: open on the playing song's playlist, the song selected. */
static void ml_open(void)
{
    int ns, ng, n = nfl2k5_music_source_count();
    s_ml.active = 1;
    if (nfl2k5_music_now(&ns, &ng)) {
        s_ml.source = ns;
        s_ml.sel = ML_FIXED + ng;
    } else {
        if (!s_ml.opened_once && n > 2) s_ml.source = 2;    /* the first folder, the first time */
        if (s_ml.source >= n) s_ml.source = 0;
        s_ml.sel = ML_PLAYLIST;
    }
    s_ml.opened_once = 1;
    s_ml.count = ml_count();
    s_ml.top = s_ml.sel - ML_ROWS / 2;
    s_ml.marquee_sel = -1;
    memset(s_ml.shown, 0x7F, sizeof s_ml.shown);            /* rewrite every row */
    s_ml.sub_shown[0] = 0;
    fprintf(stderr, "[MUSICLIST] open: playlist %d, %d rows, row %d\n", s_ml.source, s_ml.count, s_ml.sel);
}

static void ml_leave(void)
{
    s_ml.active = 0;
    if (s_ml.runtime && s_ml.runtime < 0x04000000u && MEM32(s_ml.runtime + 0x59Cu) == s_ml.sub) {
        MEM32(s_ml.runtime + 0x59Cu) = s_ml.saved_sub;
        MEM32(0xA83F14u) = 1;
    }
    fprintf(stderr, "[MUSICLIST] closed\n");
}

static void ml_move(int step, int wrap)
{
    int old = s_ml.sel;
    s_ml.sel += step;
    if (s_ml.sel < 0) s_ml.sel = wrap ? s_ml.count - 1 : 0;
    if (s_ml.sel >= s_ml.count) s_ml.sel = wrap ? 0 : s_ml.count - 1;
    if (s_ml.sel != old) s_ml.sound = 1;
}

static void ml_page(int dir)
{
    int old = s_ml.sel, maxtop = s_ml.count > ML_ROWS ? s_ml.count - ML_ROWS : 0;
    s_ml.sel += dir * ML_ROWS;
    s_ml.top += dir * ML_ROWS;                               /* the cursor keeps its place on screen */
    if (s_ml.top > maxtop) s_ml.top = maxtop;
    if (s_ml.top < 0) s_ml.top = 0;
    if (s_ml.sel < 0) s_ml.sel = 0;
    if (s_ml.sel >= s_ml.count) s_ml.sel = s_ml.count - 1;
    if (s_ml.sel != old) s_ml.sound = 1;
}

static void ml_playlist(int dir)
{
    int n = nfl2k5_music_source_count(), ns, ng;
    if (n < 1) return;
    s_ml.source = (s_ml.source + n + dir) % n;
    s_ml.count = ml_count();
    if (s_ml.sel >= ML_FIXED) {                              /* on a song: the new list's playing or first song */
        s_ml.sel = nfl2k5_music_now(&ns, &ng) && ns == s_ml.source ? ML_FIXED + ng : ML_FIXED;
        if (s_ml.sel >= s_ml.count) s_ml.sel = ML_PLAYLIST;
        s_ml.top = s_ml.sel - ML_ROWS / 2;
    }
    s_ml.sound = 1;
    fprintf(stderr, "[MUSICLIST] playlist %d: %d songs\n", s_ml.source, s_ml.count - ML_FIXED);
}

/* The pad, before the game reads it (any port; src/nfl2k5_input_hle.c). */
void nfl2k5_music_list_input(int port, XBOX_GAMEPAD *g)
{
    WORD b, pb;
    DWORD now;
    int vdir, sx, hstep = 0, step = 0, wrap = 0, page = 0;
    if (!s_ml.header || port < 0 || port > 3) return;
    if (!ml_on_top()) {
        if (s_ml.active) ml_leave();
        s_ml.prev_buttons[port] = g->wButtons;
        memcpy(s_ml.prev_analog[port], g->bAnalogButtons, 8);
        s_ml.prev_sx[port] = 0;
        s_ml.repeat_dir[port] = 0;
        return;
    }
    if (!s_ml.active) ml_open();
    now = GetTickCount();
    b = g->wButtons;
    pb = s_ml.prev_buttons[port];
    vdir = (b & 0x01) || g->sThumbLY > 16000 ? -1 : (b & 0x02) || g->sThumbLY < -16000 ? 1 : 0;
    sx = g->sThumbLX < -16000 ? -1 : g->sThumbLX > 16000 ? 1 : 0;
    if (vdir) {
        if (vdir != s_ml.repeat_dir[port]) {                 /* a new press: one row, wrapping at the ends */
            step = vdir;
            wrap = 1;
            s_ml.repeat_dir[port] = vdir;
            s_ml.held_since[port] = now;
            s_ml.repeat_at[port] = now + 380u;
        } else if ((int)(now - s_ml.repeat_at[port]) >= 0) { /* held: faster and faster, stopping at the ends */
            DWORD held = now - s_ml.held_since[port];
            step = vdir;
            s_ml.repeat_at[port] = now + (held > 2500u ? 25u : held > 1200u ? 50u : 100u);
        }
    } else {
        s_ml.repeat_dir[port] = 0;
    }
    if (((b & 0x04) && !(pb & 0x04)) || (sx < 0 && s_ml.prev_sx[port] >= 0) ||
        (g->bAnalogButtons[6] > 128 && s_ml.prev_analog[port][6] <= 128)) hstep = -1;
    if (((b & 0x08) && !(pb & 0x08)) || (sx > 0 && s_ml.prev_sx[port] <= 0) ||
        (g->bAnalogButtons[7] > 128 && s_ml.prev_analog[port][7] <= 128)) hstep = 1;
    if (g->bAnalogButtons[5] > 128 && s_ml.prev_analog[port][5] <= 128) page = -1;   /* LB (White) */
    if (g->bAnalogButtons[4] > 128 && s_ml.prev_analog[port][4] <= 128) page = 1;    /* RB (Black) */
    s_ml.prev_buttons[port] = b;
    memcpy(s_ml.prev_analog[port], g->bAnalogButtons, 8);
    s_ml.prev_sx[port] = sx;
    s_ml.count = ml_count();
    if (hstep && s_ml.sel == ML_TITLES) { nfl2k5_music_set_titles_full(!nfl2k5_music_titles_full()); s_ml.sound = 1; }
    else if (hstep) ml_playlist(hstep);
    else if (page) ml_page(page);
    else if (step) ml_move(step, wrap);
    /* the list's buttons stop here; A, START, B and the rest go on to the game */
    g->wButtons &= (WORD)~0x0Fu;
    g->bAnalogButtons[4] = g->bAnalogButtons[5] = g->bAnalogButtons[6] = g->bAnalogButtons[7] = 0;
    g->sThumbLX = g->sThumbLY = 0;
    if (port == 0 || hstep || page || step) ml_refresh();
}

/* Every front-end frame, on the guest thread (nfl2k5_music_frame_service):
 * the cursor sound of a move. */
void nfl2k5_music_list_service(void)
{
    uint32_t keep_eax, keep_ecx, keep_edx, keep_ebx, keep_esi, keep_edi, keep_ebp;
    if (!s_ml.sound) return;
    s_ml.sound = 0;
    if (!s_ml.sounds || !ml_on_top()) return;
    keep_eax = g_eax; keep_ecx = g_ecx; keep_edx = g_edx; keep_ebx = g_ebx;
    keep_esi = g_esi; keep_edi = g_edi; keep_ebp = g_ebp;
    g_ecx = ML_SND_CURSOR; g_edx = 0;
    PUSH32(g_esp, ML_FN_BASE);
    sub_0014D390();
    g_eax = keep_eax; g_ecx = keep_ecx; g_edx = keep_edx; g_ebx = keep_ebx;
    g_esi = keep_esi; g_edi = keep_edi; g_ebp = keep_ebp;
}

/* A (or START) on a row: the game calls the row's action (ecx = FSM, edx = the item). */
static void ml_fn(void)
{
    int row = (int)((s_ml_called - ML_FN_BASE) / 0x40u), v = s_ml.top + row;
    uint32_t keep_ebx = g_ebx, keep_esi = g_esi, keep_edi = g_edi, keep_ebp = g_ebp;
    s_ml.count = ml_count();
    fprintf(stderr, "[MUSICLIST] A on row %d (list row %d of %d, playlist %d)\n", row, v, s_ml.count, s_ml.source);
    if (v >= 0 && v < s_ml.count) {
        if (v == ML_PLAYLIST) ml_playlist(1);
        else if (v == ML_SHUFFLE) nfl2k5_music_play(s_ml.source, -1, s_ml.source >= 2);
        else if (v == ML_NEXT) nfl2k5_music_skip(1);
        else if (v == ML_PREV) nfl2k5_music_skip(-1);
        else if (v == ML_TITLES) nfl2k5_music_set_titles_full(!nfl2k5_music_titles_full());
        else nfl2k5_music_play(s_ml.source, v - ML_FIXED, 0);
        if (s_ml.sounds && v != ML_PLAYLIST) {
            g_ecx = ML_SND_SELECT; g_edx = 0;
            PUSH32(g_esp, ML_FN_BASE);
            sub_0014D390();
        }
        if (s_ml.active) ml_refresh();
    }
    g_ebx = keep_ebx; g_esi = keep_esi; g_edi = keep_edi; g_ebp = keep_ebp;
    g_esp += 4;                                              /* plain ret */
}

static recomp_func_t ml_lookup(uint32_t address)
{
    if (!s_ml.header || (address - ML_FN_BASE) / 0x40u >= ML_ROWS || (address & 0x3Fu)) return NULL;
    s_ml_called = address;
    return ml_fn;
}

static int ml_wstr_is(uint32_t text, const char *s)
{
    while (*s && MEM16(text) == (uint16_t)(unsigned char)*s) { s++; text += 2u; }
    return !*s && MEM16(text) == 0;
}

/* The screen: a copy of the Features menu's header with seven action rows. */
static uint32_t ml_install(void)
{
    uint32_t tmpl = vm_link_target(MAIN_MENU_HEADER, "Features"), header, rows, k;
    int i;
    const char *w = getenv("NFL2K5_MUSIC_LIST_WIDTH");
    if (!tmpl) { fprintf(stderr, "[MUSICLIST] off: no Features menu to copy (a mod pack's layout?)\n"); return 0; }
    s_ml.width = w && atoi(w) >= 12 && atoi(w) < ML_CHARS ? atoi(w) : 30;
    {
        const char *sp = getenv("NFL2K5_MUSIC_LIST_SPACE");   /* test: another character for a space */
        s_ml.space = sp && strtoul(sp, NULL, 0) ? (uint16_t)strtoul(sp, NULL, 0) : 0x00A0u;
    }
    header = vm_alloc(VM_ROW);
    rows = vm_alloc(VM_ROW * (ML_ROWS + 1u));
    s_ml.sub = vm_alloc(ML_CHARS * 2u);
    if (!header || !rows || !s_ml.sub) return 0;
    vm_copy(header, tmpl, VM_ROW);
    MEM32(header + 0x00) = vm_wstr("Music Player");
    MEM32(header + 0x04) = 0;                                /* no event table: the template's runs Features code */
    MEM32(header + 0x0C) = 0;                                /* no help bar */
    MEM32(header + 0x10) = rows;
    for (i = 0; i <= ML_ROWS; i++)
        for (k = 0; k < VM_ROW; k += 4) MEM32(rows + VM_ROW * (uint32_t)i + k) = 0;
    for (i = 0; i < ML_ROWS; i++) {
        uint32_t r = rows + VM_ROW * (uint32_t)i;
        s_ml.label[i] = vm_alloc(ML_CHARS * 2u);
        if (!s_ml.label[i]) return 0;
        vm_put_wstr(s_ml.label[i], "", ML_CHARS);
        MEM32(r + 0x00) = 9;                                 /* action row */
        MEM32(r + 0x04) = s_ml.label[i];
        MEM32(r + 0x28) = ML_FN_BASE + (uint32_t)i * 0x40u;
    }
    MEM32(rows + VM_ROW * ML_ROWS) = 3;                      /* end row */
    vm_put_wstr(s_ml.sub, "", ML_CHARS);
    if (!MEM32(header)) return 0;
    s_ml.sounds = ml_wstr_is(ML_SND_SELECT, "Ambient: Menu Select") && ml_wstr_is(ML_SND_CURSOR, "Ambient: Menu Move Cursor");
    s_ml.header = header;
    return header;
}

/* Debug: NFL2K5_MEMDUMP=addr:len[,addr:len...] writes guest memory to
 * logs\memdump_<addr>.bin after NFL2K5_MEMDUMP_DELAY seconds (default 60),
 * then every 10 s -- used to read the menu layout the game builds at run
 * time. */
static DWORD WINAPI vm_memdump_thread(void *arg)
{
    const char *spec = getenv("NFL2K5_MEMDUMP"), *d = getenv("NFL2K5_MEMDUMP_DELAY");
    (void)arg;
    Sleep((d ? (DWORD)atoi(d) : 60u) * 1000u);
    for (;;) {
        const char *p = spec;
        while (p && *p) {
            char *end;
            uint32_t a = (uint32_t)strtoul(p, &end, 16), n = 0, i;
            if (*end == ':') n = (uint32_t)strtoul(end + 1, &end, 16);
            if (n) {
                char path[96];
                FILE *f;
                snprintf(path, sizeof path, "logs\\memdump_%08X.bin", (unsigned)a);
                if ((f = fopen(path, "wb")) != NULL) {
                    for (i = 0; i < n; i++) { uint8_t b = MEM8(a + i); fwrite(&b, 1, 1, f); }
                    fclose(f);
                }
            }
            p = (*end == ',') ? end + 1 : NULL;
        }
        Sleep(10000);
    }
    return 0;   /* not reached */
}

void nfl2k5_video_menu_install(void)
{
    uint32_t video, pres, mods = 0;
    char root[MAX_PATH];
    unsigned k;
    int i;
    if (getenv("NFL2K5_MEMDUMP"))
        CloseHandle(CreateThread(NULL, 0, vm_memdump_thread, NULL, 0, NULL));
    xbox_VideoSettingsLoad();
    nfl2k5_presentation_init();
    nfl2k5_discord_init();
    if (!GetCurrentDirectoryA(sizeof(root), root)) snprintf(root, sizeof(root), ".");
    nfl2k5_modpacks_init(root);
    if (getenv("NFL2K5_NO_VIDEO_MENU")) return;
    s_heap_size = 1024u * 1024u;   /* each row keeps ~8 KB of value strings; Controls adds 24 rows */
    s_heap = xbox_HeapAlloc(s_heap_size, 16);
    if (!s_heap) { fprintf(stderr, "[VIDEOMENU] no guest memory\n"); return; }
    s_custom_selector_rows = vm_alloc((CUSTOM_CELEBRATIONS ? CUSTOM_CELEBRATIONS : 1u) * 12u);
    if (!s_custom_selector_rows) { fprintf(stderr, "[VIDEOMENU] no celebration rows\n"); return; }
    for (i = 0; i < (int)CUSTOM_CELEBRATIONS; ++i) {
        uint32_t row = s_custom_selector_rows + (uint32_t)i * 12u;
        s_custom_label_names[i] = vm_wstr(s_custom_label_text[i]);
        s_custom_resource_names[i] = vm_wstr(s_custom_resource_text[i]);
        MEM32(row) = 0;
        MEM32(row + 4u) = s_custom_resource_names[i];
        /* Same as retail row 2 (ANM_CELEBRATE_USER_34), the clip every
         * custom record was built from: no left-hand variant, field 0x15. */
        MEM32(row + 8u) = 0x15u;
        fprintf(stderr, "[CELEBRATIONS] init %d label=%08X/%04X resource=%08X/%04X row=%08X\n",
                i, (unsigned)s_custom_label_names[i], (unsigned)MEM16(s_custom_label_names[i]),
                (unsigned)s_custom_resource_names[i], (unsigned)MEM16(s_custom_resource_names[i]),
                (unsigned)row);
    }
    s_screens[0].rows = xbox_VideoSettingCount();
    for (i = 0; i < s_screens[0].rows && i < VM_MAX_ROWS; i++)
        s_video_labels[i] = xbox_VideoSettingName(i);
    s_screens[2].rows = nfl2k5_modpacks_count();
    for (i = 0; i < s_screens[2].rows && i < VM_MAX_ROWS; i++)
        s_mod_labels[i] = nfl2k5_modpacks_name(i);
    video = vm_build_screen(0);
    pres = vm_build_screen(1);
    /* Coach Mode: build the screen (allocates its per-row scratch), then add its
     * rows straight onto the pre-game Team Options screen. */
    if (vm_build_screen(3)) {
        int cn = vm_append_value_rows(TEAM_OPTIONS_HEADER, 3);
        fprintf(stderr, "[VIDEOMENU] Coach Mode: %d rows on Team Options %08X\n", cn, (unsigned)TEAM_OPTIONS_HEADER);
    }
    /* Pro Broadcast is a camera choice, so it goes on the in-game Camera
     * settings screen (right under Camera / QB Pivot / Runner Pivot / Pass Play
     * Zoom Out), NOT on Team Options. */
    if (vm_build_screen(4)) {
        int bn = vm_append_value_rows(CAMERA_OPTIONS_HEADER, 4);
        fprintf(stderr, "[VIDEOMENU] Pro Broadcast: %d rows on Camera settings %08X\n", bn, (unsigned)CAMERA_OPTIONS_HEADER);
    }
    /* Build this even when no packs are currently installed.  The main-menu
     * entry should always be present so players can find it, and a pack that
     * is discovered on the next launch will populate this same screen. */
    if (!getenv("NFL2K5_NO_MODPACK_MENU")) s_mods_header = mods = vm_build_screen(2);
    if (!video || !pres) { fprintf(stderr, "[VIDEOMENU] build failed\n"); return; }
    for (k = 0; k < sizeof k_options_headers / sizeof k_options_headers[0]; k++) {
        int n = vm_add_link(k_options_headers[k], video, vm_wstr("Video Settings"));
        fprintf(stderr, "[VIDEOMENU] Options menu %08X: %d rows\n", (unsigned)k_options_headers[k], n);
    }
    if (!getenv("NFL2K5_NO_CONTROLS_MENU")) {   /* "Controls" right under Video Settings */
        uint32_t controls;
        s_screens[VM_CONTROLS].rows = nfl2k5_ctlmenu_rows();
        for (i = 0; i < s_screens[VM_CONTROLS].rows && i < VM_MAX_ROWS; i++)
            s_ctl_labels[i] = nfl2k5_ctlmenu_label(i);
        controls = vm_build_screen(VM_CONTROLS);
        for (k = 0; controls && k < sizeof k_options_headers / sizeof k_options_headers[0]; k++)
            vm_add_link(k_options_headers[k], controls, vm_wstr("Controls"));
        fprintf(stderr, "[VIDEOMENU] Controls %08X: %d rows\n", (unsigned)controls, s_screens[VM_CONTROLS].rows);
    }
#ifdef __ANDROID__
    {   /* touch controls, battery saver, pausing, adding songs: under Video Settings */
        uint32_t phone;
        s_screens[5].rows = nfl2k5_phone_rows();
        for (i = 0; i < s_screens[5].rows && i < VM_MAX_ROWS; i++)
            s_phone_labels[i] = nfl2k5_phone_label(i);
        phone = vm_build_screen(5);
        for (k = 0; phone && k < sizeof k_options_headers / sizeof k_options_headers[0]; k++)
            vm_add_link(k_options_headers[k], phone, vm_wstr("Phone Settings"));
    }
#endif
    if (!getenv("NFL2K5_NO_MUSIC_LIST")) {   /* Options > Music Player: the song list, every platform */
        uint32_t music = ml_install();
        for (k = 0; music && k < sizeof k_options_headers / sizeof k_options_headers[0]; k++)
            vm_add_link(k_options_headers[k], music, vm_wstr("Music Player"));
        fprintf(stderr, "[VIDEOMENU] Music Player %08X: a song list of %d rows\n", (unsigned)music, ML_ROWS);
    }
#ifdef NFL2K5_MENU_GPU_ROWS
    {   /* A link in Options, like the screens around it. Never a link inside a
         * screen of value rows: the game calls every row's value functions there,
         * a link row has none, and Phone Settings crashed on opening (test31). */
        uint32_t gpu;
        s_screens[VM_GPU].rows = nfl2k5_gpu_rows();
        for (i = 0; i < s_screens[VM_GPU].rows && i < VM_MAX_ROWS; i++)
            s_gpu_labels[i] = nfl2k5_gpu_row_label(i);
        gpu = vm_build_screen(VM_GPU);
        for (k = 0; gpu && k < sizeof k_options_headers / sizeof k_options_headers[0]; k++)
            vm_add_link(k_options_headers[k], gpu, vm_wstr("GPU Driver"));
        fprintf(stderr, "[VIDEOMENU] GPU Driver %08X: %d rows\n", (unsigned)gpu, s_screens[VM_GPU].rows);
    }
#endif
    /* "Presentation" right under VIP on the pre-game screen. */
    fprintf(stderr, "[VIDEOMENU] Coach Match Up: %d rows\n",
            vm_add_link(COACH_MATCH_UP_HEADER, pres, vm_wstr("Presentation")));
    if (mods) {
        uint32_t extras = vm_link_target(MAIN_MENU_HEADER, "Extras");
        int removed = extras ? vm_remove_links(extras, "Game Registration", "ESPN Videogames") : 0;
        fprintf(stderr, "[VIDEOMENU] Extras menu %08X: removed %d, Mods row %d\n",
                (unsigned)extras, removed, extras ? vm_add_link(extras, mods, vm_wstr("Mods")) : 0);
    }
    fprintf(stderr, "[VIDEOMENU] Video Settings %08X, Presentation %08X, Mod Packs %08X, Celebrations 37-%u, %u bytes\n",
            (unsigned)video, (unsigned)pres, (unsigned)mods, (unsigned)(CUSTOM_END - 1u), (unsigned)s_heap_used);
}
