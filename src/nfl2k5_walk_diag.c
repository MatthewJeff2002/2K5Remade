/* The halftime hang study (My NFL Eras M4 review), moved out of
 * src/nfl2k5_eras_launch.c: it is a game diagnostic, not part of Eras
 * (docs/eras/MOD-PACK-DESIGN.md G8). main.c sets nfl2k5_walk_diag_on from
 * NFL2K5_WALK_DIAG; the gen patches WALK_DIAG_ENTER / WALK_DIAG_STEP call in. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <windows.h>
#include "xbox_memory_layout.h"
#include "recomp_funcs.h"

/* One Eras game froze at the halftime show with the game thread in
 * sub_000561F0: a walk of 4-byte-headed entries (type = bits 13-15, size =
 * bits 0-12, id = the second word) from ecx + 0x10 for the id in dx; type 5 or
 * 7 ends it, type 6 continues at [esi + 8]. A zero size, or a type-6 link
 * back into the same entries, never ends. NFL2K5_WALK_DIAG=1 turns on the gen
 * patches WALK_DIAG_ENTER / WALK_DIAG_STEP: every call's arguments are kept
 * (per thread), and a walk that passes 4M entries is logged once with its
 * arguments, caller, stack and the entries it walks. Off, the patches cost a
 * load and a branch. */
int nfl2k5_walk_diag_on;
static __declspec(thread) uint32_t s_w_arg[4], s_w_steps;

void nfl2k5_walk_enter(uint32_t ecx, uint32_t edx, uint32_t esi, uint32_t esp)
{
    s_w_arg[0] = ecx; s_w_arg[1] = edx; s_w_arg[2] = esi; s_w_arg[3] = esp;
    s_w_steps = 0;
}

static int w_ok(uint32_t a) { a &= 0x7FFFFFFFu; return a >= 0x10000u && a + 16u < 0x04000000u; }

void nfl2k5_walk_step(uint32_t ecx)
{
    char buf[1400];
    size_t o = 0;
    uint32_t p, i, esi = s_w_arg[2], esp = s_w_arg[3];
    if (++s_w_steps != (1u << 22)) return;
    fprintf(stderr, "[WALK] sub_000561F0 spin: %u entries walked; entry ecx=%08X edx=%08X (id %04X) esi=%08X [esi+8]=%08X "
            "caller=%08X now at %08X (header %08X) thread %lu\n",
            s_w_steps, s_w_arg[0], s_w_arg[1], s_w_arg[1] & 0xFFFFu, esi, w_ok(esi) ? MEM32(esi + 8u) : 0u,
            w_ok(esp) ? MEM32(esp) : 0u, ecx, w_ok(ecx) ? MEM32(ecx) : 0u, GetCurrentThreadId());
    if (w_ok(esp)) {
        for (i = 0; i < 24 && o + 12 < sizeof buf; i++) o += (size_t)snprintf(buf + o, sizeof buf - o, " %08X", MEM32(esp + 4u * i));
        fprintf(stderr, "[WALK] stack:%s\n", buf);
    }
    /* the walk as the function makes it, from the entry ecx, 48 steps */
    o = 0; buf[0] = 0;
    for (p = s_w_arg[0] + 0x10u, i = 0; i < 48 && w_ok(p) && o + 40 < sizeof buf; i++) {
        uint32_t h = MEM32(p), t = (h >> 13) & 7u, sz = h & 0x1FFFu;
        o += (size_t)snprintf(buf + o, sizeof buf - o, " %08X:t%u/s%X/id%04X", p, t, sz, MEM16(p + 2u));
        if (t == 5 || t == 7) { o += (size_t)snprintf(buf + o, sizeof buf - o, " END"); break; }
        if (t == 6) { p = w_ok(esi) ? MEM32(esi + 8u) : 0; continue; }
        if (MEM16(p + 2u) == (s_w_arg[1] & 0xFFFFu)) { o += (size_t)snprintf(buf + o, sizeof buf - o, " FOUND"); break; }
        p += sz;
    }
    fprintf(stderr, "[WALK] entries:%s\n", buf);
    if (w_ok(esi)) {
        o = 0;
        for (i = 0; i < 16 && o + 12 < sizeof buf; i++) o += (size_t)snprintf(buf + o, sizeof buf - o, " %08X", MEM32(esi + 4u * i));
        fprintf(stderr, "[WALK] esi block:%s\n", buf);
    }
    fflush(stderr);
}

/* sub_00089930 (reached from a match-update command, sub_000DBC10 case via sub_00067F80) looks for
 * the pad-controlled player among the active ones on the list [0xE60268] (next +0x30, +0x48 = 0
 * active, [[+0x0C]] = pad) and then walks the OTHER team ([player+0x38] + 4, next +0x34) for the
 * nearest one. With no pad-controlled player on the field -- SOFTDRINK MyCareer while the
 * career player is off the field, simulated CPU-vs-CPU -- the search ends with esi = 0 and the
 * game reads [0x38] and [[0x38] + 4]: guest page 0, which is not mapped on the Xbox and here
 * holds whatever is there. In MyCareer test games that ran into memory filled 0x86 and crashed
 * (0x868686CE, 2026-11-12). The gen patch USER_PLAYER_NONE asks here first: with no such player
 * (or a team list that is not memory) the function returns without picking anyone, as it does
 * when the other team has nobody active. */
static int up_ok(uint32_t a) { return a >= 0x10000u && a < 0x08000000u; }

int nfl2k5_no_user_player(uint32_t esi)
{
    static unsigned n_none, n_bad;
    static int trapped = -1;
    uint32_t t = 0;
    if (esi && up_ok(esi)) {
        t = MEM32(esi + 0x38u);
        if (up_ok(t) && (MEM32(t + 4u) == 0 || up_ok(MEM32(t + 4u)))) return 0;
        if (++n_bad <= 8 || n_bad % 1000 == 0)
            fprintf(stderr, "[USERPLAYER] sub_00089930: player %08X has no usable team list (team %08X, first %08X), skipped (%u)\n",
                    esi, t, up_ok(t) ? MEM32(t + 4u) : 0u, n_bad);
        return 1;
    }
    if (++n_none <= 8 || n_none % 1000 == 0) {
        uint32_t p = MEM32(0x00E60268u);
        int k, active = 0;
        char buf[400];
        size_t o = 0;
        buf[0] = 0;
        for (k = 0; k < 64 && up_ok(p); k++, p = MEM32(p + 0x30u)) {
            if (MEM32(p + 0x48u)) continue;
            active++;
            if (o + 20 < sizeof buf && up_ok(MEM32(p + 0x0Cu)))
                o += (size_t)snprintf(buf + o, sizeof buf - o, " %X:%d", p & 0xFFFFu, (int32_t)MEM32(MEM32(p + 0x0Cu)));
        }
        if (trapped < 0) trapped = getenv("RECOMP_TRAP_NULL") != NULL;   /* page 0 faults then: [0x38] not read */
        fprintf(stderr, "[USERPLAYER] sub_00089930: no pad-controlled player on the field (%d active; node:pad%s), "
                "match flow %u state %u, [0x38] = %08X -> skipped (%u)\n",
                active, buf, MEM32(0x00E602B8u), MEM32(0x00B616C0u), trapped ? 0u : MEM32(0x38u), n_none);
        fflush(stderr);
    }
    return 1;
}

/* The game's sound channel update sub_0003DBC0 (gen patch SND_STATE_ONCE) reads
 * channel i's state [0xA6D864 + i*0xC0] twice: once to pick the channel's
 * DirectSound buffer (state 1: the 3D buffer at 0xA70980, else the 2D one at
 * 0xA70880), and again, after several DirectSound calls, to pick what to set
 * on it (state 1: the 3D parameters, sub_00447B14 -> sub_00446B2E). The update
 * runs on three guest threads (the main one and the 0x4D810 / 0x359B0 workers,
 * through the callback pump sub_00038CD0); the state is set by the main thread
 * (sub_0003D290). A worker that gives the guest CPU up at one of those kernel
 * calls (the guest lock's preempt point) can come back to a channel the main
 * thread just turned 3D: the 3D setters then run on the 2D buffer, whose 3D
 * block is NULL, and store the 3D parameters into guest page 0 (floats like
 * 500.0 at 0x80..0xA0) -- the stale page-0 values behind the MyCareer
 * sub_00089930 crash (2026-11-12). The patch keeps the first read for the
 * whole channel, as the single-core Xbox sees it when nothing runs in
 * between. Logged here (first 20, then every 500th). */
uint32_t nfl2k5_snd_state_once(uint32_t ebx, uint32_t first, uint32_t now, uint32_t buffer)
{
    static volatile LONG n;
    LONG k = InterlockedIncrement(&n);
    if (k <= 20 || k % 500 == 0) {
        uint32_t ch = ebx / 0xC0u;
        fprintf(stderr, "[SNDSTATE] sound channel %u state changed %u -> %u during its update (buffer %08X, %s; thread %lu): kept %u (%ld)\n",
                ch, first, now, buffer,
                ch < 64u && buffer == MEM32(0x00A70980u + 4u * ch) ? "3D" : ch < 64u && buffer == MEM32(0x00A70880u + 4u * ch) ? "2D" : "?",
                GetCurrentThreadId(), first, (long)k);
    }
    return first;
}
