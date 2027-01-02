/**
 * Manual function overrides and ICALL diagnostics
 *
 * This file provides:
 *   - recomp_lookup_manual()  : intercept specific Xbox VAs with hand-written code
 *   - recomp_icall_fail_log() : log when an indirect call target can't be resolved
 *   - ICALL trace ring buffer  : globals used by the RECOMP_ICALL macro
 *
 * The recomp pipeline generates an auto-dispatch table (recomp_lookup) that
 * resolves most function addresses. recomp_lookup_manual() is called FIRST,
 * giving you a chance to override any function with a custom implementation.
 *
 * Common reasons to add manual overrides:
 *   - Trace a function to understand call flow (wrap the generated version)
 *   - Fix a function the lifter translated incorrectly
 *   - Stub out a function that crashes (return early, set eax to a safe value)
 *   - Redirect a function to a native implementation (e.g., skip CRT init)
 *   - Intercept D3D/audio calls for custom rendering or sound
 */

#include <stdio.h>
#include <stdint.h>
#include <stddef.h>   /* ptrdiff_t */
#include <stdlib.h>   /* getenv */
#include <string.h>   /* memcpy */

/* The guest registers are thread-local, as the runtime defines them. */
#ifdef _WIN32
#define SSX3_TLS __declspec(thread)
#else
#define SSX3_TLS __thread
#endif

/* ── ICALL trace ring buffer ───────────────────────────────── */

/*
 * These globals are written by the RECOMP_ICALL macro (defined in
 * recomp_types.h) every time an indirect call is dispatched. When a
 * crash occurs, the VEH handler or recomp_icall_fail_log() can dump
 * the last 16 call targets to help you trace what happened.
 *
 * The runtime owns them: xbox_kernel defines all three in
 * src/kernel/xbox_memory_layout.c, and recomp_types.h declares them extern.
 * Declare, do not define -- a definition here as well is a duplicate symbol,
 * and a project copied from this template failed to link on all three:
 *
 *   xbox_memory_layout.obj : error LNK2005: g_icall_count already defined
 *                            in recomp_manual.obj
 */
extern volatile uint32_t g_icall_trace[16];
extern volatile uint32_t g_icall_trace_idx;
extern volatile uint64_t g_icall_count;

typedef void (*recomp_func_t)(void);

/* ── Register state (defined in xbox_memory_layout.c) ──────── */

extern SSX3_TLS uint32_t g_eax;
extern ptrdiff_t g_xbox_mem_offset;

/* ── Manual function overrides ─────────────────────────────── */

/*
 * Return a function pointer to override the given Xbox VA, or NULL
 * to fall through to the auto-generated dispatch table.
 *
 * This is called on every indirect call (RECOMP_ICALL) and every
 * direct call through the dispatch table, so keep it fast. A chain
 * of if-statements on uint32_t compiles to a simple comparison
 * sequence; for large override tables, consider a sorted array
 * with binary search.
 *
 * Examples of common override patterns:
 *
 *   // Trace wrapper: log entry/exit around the generated function
 *   extern void sub_00012345(void);
 *   static void traced_sub_00012345(void) {
 *       fprintf(stderr, "[TRACE] sub_00012345 entered, eax=0x%08X\n", g_eax);
 *       sub_00012345();
 *       fprintf(stderr, "[TRACE] sub_00012345 returned, eax=0x%08X\n", g_eax);
 *   }
 *
 *   // Stub: skip a function entirely (return 0 in eax)
 *   static void stub_00067890(void) {
 *       g_eax = 0;
 *   }
 *
 *   // Fix: replace a broken lifted function with correct C
 *   static void fixed_sub_000ABCDE(void) {
 *       // Read arguments from stack/registers per calling convention
 *       uint32_t arg1 = g_ecx;
 *       uint32_t arg2 = MEM32(g_esp + 4);
 *       // ... correct implementation ...
 *       g_eax = result;
 *   }
 */
recomp_func_t recomp_lookup_manual(uint32_t xbox_va)
{
    /*
     * TODO: Add your overrides here. Examples:
     *
     * if (xbox_va == 0x00012345) return traced_sub_00012345;
     * if (xbox_va == 0x00067890) return stub_00067890;
     * if (xbox_va == 0x000ABCDE) return fixed_sub_000ABCDE;
     */

    (void)xbox_va;
    return (recomp_func_t)0;
}

/* ── ICALL failure logging ─────────────────────────────────── */

/*
 * Called when RECOMP_ICALL cannot resolve a target address.
 * This usually means one of:
 *   - A vtable dispatch to an address not in the dispatch table
 *   - A function pointer loaded from uninitialized or corrupt memory
 *   - A kernel thunk address that the bridge doesn't handle
 *
 * During early bring-up you will see many of these. Most are harmless
 * (the ICALL macro pops the dummy return address and continues).
 * Focus on the ones that cause crashes or incorrect behavior.
 */
void recomp_icall_fail_log(uint32_t va)
{
    fprintf(stderr, "[ICALL] Failed to resolve VA 0x%08X (total calls: %llu)\n",
            va, (unsigned long long)g_icall_count);

    /* Dump last 16 call targets from the ring buffer */
    fprintf(stderr, "  Recent ICALL targets:\n");
    for (int i = 0; i < 16; i++) {
        int idx = (g_icall_trace_idx - 16 + i) & 15;
        if (g_icall_trace[idx])
            fprintf(stderr, "    [%2d] 0x%08X\n", i, g_icall_trace[idx]);
    }
    fflush(stderr);
}

/* An indirect call whose target is not code: a null or wild function pointer.
 *
 * Skipping these is right -- calling a data address is worse -- but skipping
 * them *silently* is not. They almost always arrive inside a loop, so the
 * symptom is a hang with no output rather than a diagnosable null vtable call.
 *
 * Rate-limited per address: a spin can produce millions of these, and the
 * useful information is which addresses occur, not how often.
 */
void recomp_icall_not_code_log(uint32_t va)
{
    enum { SLOTS = 16 };
    static uint32_t seen[SLOTS];
    static uint64_t hits[SLOTS];
    static int count;
    int i;

    for (i = 0; i < count; i++)
        if (seen[i] == va)
            break;
    if (i == count) {
        if (count == SLOTS)
            return;
        seen[count] = va;
        hits[count] = 0;
        count++;
    }
    hits[i]++;
    /* Report at 1, 10, 100, 1000 ... rather than once. A single line says a
     * wild pointer was skipped; the progression says it is being skipped in a
     * loop, which is the difference between a curiosity and the reason the
     * title is hung. */
    {
        uint64_t n = hits[i];
        while (n >= 10 && n % 10 == 0)
            n /= 10;
        if (n != 1)
            return;
    }
    fprintf(stderr, "[ICALL] target 0x%08X is not code -- skipped %llu time(s) "
                    "(null or wild function pointer, at call #%llu)\n",
            va, (unsigned long long)hits[i],
            (unsigned long long)g_icall_count);
    fflush(stderr);
}

/* ── Untranslated instructions ───────────────────────────────────────────
 *
 * The lifter emits RECOMP_UNIMPL(text, va) at every instruction it has no
 * translation for, in place of the bare comment it used to leave. The
 * instruction is still a no-op; this only stops the omission being silent.
 * RECOMP_UNIMPL_TRAP=1 aborts at the first hit, at the guest address of the
 * cause rather than wherever the damage surfaces. */
#include <stdlib.h>

void recomp_unimpl(const char *text, uint32_t va)
{
    static int printed;
    const char *trap = getenv("RECOMP_UNIMPL_TRAP");
    int stop = trap && *trap && *trap != '0';

    if (printed < 50 || stop) {
        printed++;
        fprintf(stderr,
                "[UNIMPL] untranslated instruction REACHED: `%s` at 0x%08X"
                " (a no-op; set RECOMP_UNIMPL_TRAP=1 to stop here)\n",
                text, va);
        fflush(stderr);
    }
    if (stop) abort();
}

/* ── SSX 3 (XDK 5558): the hooks ─────────────────────────────────────────
 *
 * Their bodies, for every release: src/release/<release>.c calls them from the
 * game's functions there (sub_XXXXXXXX names are that release's addresses) and
 * says where D3D's device pointer is (ssx3_release.h). Below, function names
 * and addresses are the Europe release's. */
#include "ssx3_release.h"

#define SSX3_MEM32(va) (*(volatile uint32_t *)((uintptr_t)g_xbox_mem_offset + (uint32_t)(va)))

/* D3D's global device pointer (ssx3_d3d_device). device+0x2C is the newest
 * fence it inserted, device+0x30 points at the semaphore word the GPU writes
 * its progress to. */

extern void nv2a_pb_set_semaphore_target(uint32_t guest_va);
extern SSX3_TLS uint32_t g_esp;

/* Point the pushbuffer executor's BACK_END_WRITE_SEMAPHORE_RELEASE writes at
 * the word D3D reads GPU progress from. Re-checked on every call because D3D
 * rewrites the field on device reset. */
static void ssx3_sync_gpu_semaphore(void)
{
    static uint32_t current;
    uint32_t dev = SSX3_MEM32(ssx3_d3d_device);
    uint32_t sem = dev ? SSX3_MEM32(dev + 0x30) : 0;

    if (sem && sem != current) {
        current = sem;
        nv2a_pb_set_semaphore_target(sem);
        fprintf(stderr, "[D3D] GPU semaphore at 0x%08X (device 0x%08X)\n", sem, dev);
    }
}

/* D3D BlockOnTime(fence, flags) (sub_00234BE0): waits until the GPU semaphore
 * reaches fence. This runs first, then the game's own code. */
extern SSX3_TLS uint32_t g_esp;
extern int32_t g_xbox_guest_cpu_preempt;
void xbox_GuestCpuPreempt(uint32_t va);
#ifdef _WIN32
__declspec(dllimport) void __stdcall Sleep(unsigned long ms);
#else
void Sleep(unsigned int ms);   /* the toolkit's (platform/win32_compat.h) */
#endif
volatile uint32_t g_ssx3_last_fence;    /* read by the hang sampler in main.c */

/* The GPU semaphore has reached fence: the game's own check. */
static int ssx3_fence_passed(uint32_t dev, uint32_t fence)
{
    uint32_t newest = SSX3_MEM32(dev + 0x2C);
    return newest - fence >= newest - SSX3_MEM32(SSX3_MEM32(dev + 0x30));
}

/* The wait itself. With the fence 9 KB or more ahead of the GPU, the game's code puts a software
 * method in the pushbuffer and sleeps on an event that the GPU's interrupt for it sets. There is no
 * such interrupt here, so when the renderer's thread was held up at that moment (a PC with few cores)
 * the game slept for good (#20). So wait here as the game does for a nearer fence, watching the
 * semaphore; its own code then finds the fence passed. */
static void ssx3_fence_wait(uint32_t fence)
{
    uint32_t dev = SSX3_MEM32(ssx3_d3d_device);

    if (!dev || !SSX3_MEM32(dev + 0x30) || ssx3_fence_passed(dev, fence))
        return;
    if (fence == SSX3_MEM32(dev + 0x2C)) {        /* not sent to the GPU yet */
        g_esp -= 4;
        SSX3_MEM32(g_esp) = 0;                    /* the argument */
        g_esp -= 4;
        SSX3_MEM32(g_esp) = 0;                    /* the return address (never used) */
        ssx3_d3d_kickoff();                       /* takes both off the stack */
    }
    while (!ssx3_fence_passed(dev, fence)) {
        if (*(volatile int32_t *)&g_xbox_guest_cpu_preempt)
            xbox_GuestCpuPreempt(0);              /* the other guest threads' turn */
        Sleep(0);                                 /* the renderer's, when it has no core */
    }
}

static void ssx3_lightning_tick(void);

/* D3D KickOff's hand-over to the GPU (Europe sub_00234A10), as generated, less its PFB flush and the
 * spin waiting for it */
extern SSX3_TLS uint32_t g_ecx, g_edx, g_esi, g_eflags, g_ebp, g_seh_ebp;
void ssx3_kickoff_nowait(void)
{
    const uint32_t ebp = g_seh_ebp;
    uint32_t dev, flags;

    g_esp -= 4;                       /* push esi */
    SSX3_MEM32(g_esp) = g_esi;
    dev = g_esi = g_ecx;
    flags = SSX3_MEM32(dev + 8);
    g_eax = flags;
    g_edx = (flags & 4u) ? SSX3_MEM32(dev + 0x76C) : SSX3_MEM32(dev);
    if (!(flags & 0x2000u)) {
        g_edx &= 0x0FFFFFFFu;
        g_ecx = SSX3_MEM32(dev + 0x1C10);
        SSX3_MEM32(g_ecx + 0x40) = g_edx;             /* PUT */
        g_eax = SSX3_MEM32(ssx3_kick_pending);
        if (g_eax) {
            do {
                g_ebp = ebp;
                g_seh_ebp = ebp;
                g_esp -= 4;
                SSX3_MEM32(g_esp) = ssx3_kick_ret;
                ssx3_kick_wait();
                if (g_eax && *(volatile int32_t *)&g_xbox_guest_cpu_preempt)
                    xbox_GuestCpuPreempt(ssx3_kick_ret + 2u);
            } while (g_eax);
            {   /* or dword [esi+8], 0x2000, and its flags */
                uint32_t r = SSX3_MEM32(g_esi + 8) | 0x2000u, p = r & 0xFFu;
                SSX3_MEM32(g_esi + 8) = r;
                p ^= p >> 4; p ^= p >> 2; p ^= p >> 1;
                g_eflags = (g_eflags & ~0x8C5u) | ((~p & 1u) ? 0x4u : 0u) | (r == 0 ? 0x40u : 0u) |
                           ((r & 0x80000000u) ? 0x80u : 0u);
            }
        }
    } else {
        g_eax = SSX3_MEM32(dev) & 0x0FFFFFFFu;
        g_ecx = ssx3_kick_mirror;
        SSX3_MEM32(dev + 0x1C10) = g_ecx;
        SSX3_MEM32(g_ecx + 0x40) = g_eax;
        g_edx = SSX3_MEM32(dev + 0x1C10);
        SSX3_MEM32(g_edx + 0x44) = g_eax;
        g_eax = SSX3_MEM32(dev + 0x2C) - 2u;
        g_ecx = SSX3_MEM32(dev + 0x30);
        SSX3_MEM32(g_ecx) = g_eax;
        g_edx = SSX3_MEM32(dev + 0x2468);
        SSX3_MEM32(dev + 0x1DD4) = g_edx;
    }
    g_esi = SSX3_MEM32(g_esp);        /* pop esi */
    g_esp += 4;
    g_ebp = ebp;
    g_seh_ebp = ebp;
    g_esp += 4;                       /* ret */
}

void ssx3_block_on_time(void)
{
    ssx3_sync_gpu_semaphore();
    ssx3_cheats_tick();
    ssx3_lightning_tick();
    g_ssx3_last_fence = SSX3_MEM32(g_esp + 4);  /* [esp] = return address */
    ssx3_fence_wait(g_ssx3_last_fence);
}

/* Unlock all (F1 > Cheats): the game's own cheat codes, put through its own check, so every unlock
 * is the one the game makes for that code (and is saved with the profile as usual). On the game's
 * thread, between its calls (BlockOnTime's entry: no register carries anything in), every 5 s while
 * the option is on: a loaded save brings its own unlocks back, and the next run unlocks them again.
 * Each string below is one the check accepts: the 16 secret riders, all peaks, then music, the
 * trading cards, artwork, videos and the two other lists. The game's two event-completing codes are
 * left out (they would finish career events). */
#include <time.h>
#include "ssx3_settings.h"

static const char *const kSsx3Codes[] = {
    "zenmaster", "worm", "bronco", "zenhne", "slicksuit", "brokenleg", "a0bnhe", "windmilldunk",
    "milkemdaisy", "wheresyourtail", "tankengine", "boneyardreject", "9xlklen", "9wglnie", "8diepin",
    "greatwhitenorth", "biggerthank7", "djsuperstar", "24onomc", "gotitgotitneedit", "naturalconcept",
    "nhpfid", "myeyesaredim",
};

/* The game's main thread (main.c): Unlock all runs there only. A loading screen is drawn by another
 * thread while the main one sets the next event up -- with the codes put through the check there,
 * "Next event" after a won race stayed on "Loading..." for good. */
unsigned long g_ssx3_main_thread;
#ifdef _WIN32
__declspec(dllimport) unsigned long __stdcall GetCurrentThreadId(void);
#else
unsigned int GetCurrentThreadId(void);   /* the toolkit's (platform/win32_compat.h) */
#endif

void ssx3_cheats_tick(void)
{
    static time_t last;
    static int said;
    time_t now;
    uint32_t sp;
    size_t i, took = 0;

    /* the byte after the pointer: 1 once the managers are all made (the game draws loading
     * screens, so BlockOnTime runs, while it makes them) */
    if (!g_ssx3_settings.cheat_unlock || GetCurrentThreadId() != g_ssx3_main_thread || !SSX3_MEM32(ssx3_managers) ||
        (SSX3_MEM32(ssx3_managers + 4) & 0xFFu) != 1)
        return;
    now = time(NULL);
    if (now - last < 5)
        return;
    last = now;
    sp = g_esp;
    for (i = 0; i < sizeof kSsx3Codes / sizeof kSsx3Codes[0]; i++) {
        uint32_t str = (sp - 0x100u) & ~3u;       /* below the live stack: free */
        /* The music code puts every song back in the playlist too: once per set of unlock managers
         * (a new game, a loaded save), or no song could be taken out of the playlist for good. */
        /* The music code unlocks every song and also puts every song back in each rider's playlist:
         * run every 5 s, no song could be taken out of a playlist for good. Each rider's record (0xF88
         * bytes from ssx3_money) has the unlocked songs at +0x4AC and the playlist at +0x4B4 (a bit per
         * song, 8 bytes): a playlist keeps what it had, plus only the songs the code unlocked now. */
        int music = !strcmp(kSsx3Codes[i], "djsuperstar");
        uint32_t had[20][4];
        size_t r, k;
        if (music)
            for (r = 0; r < 20; r++)
                for (k = 0; k < 4; k++)
                    had[r][k] = SSX3_MEM32(ssx3_money + 0xF88u * r + 0x4ACu + 4u * k);
        memcpy((void *)((uintptr_t)g_xbox_mem_offset + str), kSsx3Codes[i], strlen(kSsx3Codes[i]) + 1);
        g_esp = str - 4;
        SSX3_MEM32(g_esp) = str;                  /* the argument */
        g_esp -= 4;
        SSX3_MEM32(g_esp) = 0;                    /* the return address (never used) */
        ssx3_cheat_check();
        g_esp = sp;
        took += (g_eax & 0xFFu) == 1;
        if (music)
            for (r = 0; r < 20; r++)
                for (k = 0; k < 2; k++) {
                    uint32_t at = ssx3_money + 0xF88u * r + 0x4ACu + 4u * k;
                    uint32_t unlocked_now = SSX3_MEM32(at) & ~had[r][k];
                    SSX3_MEM32(at + 8u) = had[r][2 + k] | unlocked_now;
                }
    }
    if (!said) {
        said = 1;
        fprintf(stderr, "[CHEAT] Unlock all: the game took %u of %u codes\n", (unsigned)took, (unsigned)i);
    }
}

/* F1 > Graphics > Lightning off: the level's "Enable Lightning" held at 0 */
static void ssx3_lightning_tick(void)
{
    if (!g_ssx3_settings.lightning)
        SSX3_MEM32(ssx3_lightning) = 0;
}

/* Player 1's rider, for Max uber / Max super uber (main.c): the race start hands each player's rider
 * to its rules (sub_00013370(rider, player)); the rider's first word (its vtable) is kept too, so a
 * rider freed after the event is not written to. */
volatile uint32_t g_ssx3_rider1, g_ssx3_rider1_vt;

void ssx3_rider_rules(void)
{
    uint32_t rider = SSX3_MEM32(g_esp + 4), player = SSX3_MEM32(g_esp + 8);   /* [esp] = return address */
    if (player == 0 && rider) {
        g_ssx3_rider1_vt = SSX3_MEM32(rider);
        g_ssx3_rider1 = rider;
    }
}

/* The movie player's present (sub_00171410: the intro and other .mad movies,
 * once per shown frame). Counted so the widescreen option shows those frames
 * 4:3, pillarboxed, instead of stretched (ssx3_menu.cpp, per flip). */
volatile long g_ssx3_movie_frames;

/* The movie player decodes into two buffers in turn (sub_001717B0: frame n
 * into one, n+1 into the other) and presents each one, but the one D3D
 * texture its quad samples (device +0xF78, bound once when the movie starts)
 * keeps the first buffer's pixels: every other frame never reached the
 * screen, and the 25 fps intro played at 12.5. So the buffer being presented
 * is copied into the bound one when they differ. Only when both are the same
 * linear image (the D3D resource's Size word against the buffer's header),
 * inside contiguous memory. SSX3_MOVIE_COPY=0 turns it off. */
extern SSX3_TLS uint32_t g_ecx;

static void ssx3_movie_show(uint32_t obj)
{
    static int on = -1;
    uint32_t hdr, dev, res, size, w, h, pitch, wh, bound, shown;
    if (on < 0) {
        const char *e = getenv("SSX3_MOVIE_COPY");
        on = !(e && *e == '0');
    }
    if (!on || !obj)
        return;
    hdr = SSX3_MEM32(obj + 4);                 /* the buffer's image header */
    dev = SSX3_MEM32(ssx3_d3d_device);
    res = dev ? SSX3_MEM32(dev + 0xF78) : 0;   /* D3D texture, stage 0 */
    if (!hdr || !res)
        return;
    size = SSX3_MEM32(res + 0x10);              /* D3D Size: w-1, h-1, pitch/64-1 */
    w = (size & 0xFFFu) + 1;
    h = ((size >> 12) & 0xFFFu) + 1;
    pitch = ((size >> 24) + 1) * 64;
    wh = SSX3_MEM32(hdr + 4);                   /* the header's 16-bit w, h */
    if ((wh & 0xFFFFu) != w || (wh >> 16) != h || pitch != w * 2)
        return;
    bound = (SSX3_MEM32(res + 4) & 0x0FFFFFFFu) | 0x80000000u;
    shown = hdr + 0x10;
    if (shown == bound || (shown & 0xF0000000u) != 0x80000000u ||
        (shown & 0x0FFFFFFFu) + pitch * h > 0x04000000u ||
        (bound & 0x0FFFFFFFu) + pitch * h > 0x04000000u)
        return;
    memcpy((void *)((uintptr_t)g_xbox_mem_offset + bound),
           (const void *)((uintptr_t)g_xbox_mem_offset + shown), (size_t)pitch * h);
}

void ssx3_movie_present(void)
{
    g_ssx3_movie_frames++;
    ssx3_movie_show(g_ecx);
}

/* The game's 30 fps lock: a byte at +0x38 of its main loop's object ([ssx3_main_loop]; the loop is
 * sub_001AD880 in the European release). While it is on, the loop draws only every second 60 Hz tick
 * (the game itself still steps every tick, two steps a frame). The race's per-frame update
 * (sub_000CC8F0) turns it on with two players (split screen) and, with one, while a course value goes
 * over 0.9: parts of a course marked for 30 fps (Metro City's tunnel), the console's way through its
 * heavy places. Its normal mode is 60 and a PC has the headroom, so right after that update this
 * puts the lock off again, before the loop reads it. SSX3_FPS30=1 keeps the original drops.
 * (It sat on a getter of that byte, sub_000A62F0, which nothing calls: the loop reads the byte
 * itself, and the game kept dropping to 30 for 20 seconds at a time.) */
/* Race frames so far (ssx3_menu.cpp: they show wider than 16:9): the race update's check (sub_000CBB10)
 * says 1 while the race runs; not before the start (the event's panel) nor while paused (the pause menu
 * shows as the other menus). */
/* The race's players, from the race update ([this+0x84]+0x10, what its 30 fps lock reads) */
volatile uint32_t g_ssx3_players;
void ssx3_race_update_enter(void)
{
    uint32_t o = g_ecx ? SSX3_MEM32(g_ecx + 0x84) : 0;
    g_ssx3_players = o ? SSX3_MEM32(o + 0x10) : 0;
}

/* Split screen wider than 16:9: each player's race HUD moved toward their own screen edge, where its
 * items reach the 2D renderer's quad and text methods. */
volatile long g_ssx3_hud2d_moves, g_ssx3_hud2d_draws;   /* items moved, race HUD draws (a race frame) */
static int s_h2_depth;
static uint32_t s_h2_p, s_h2_n, s_h2_ra;
static float s_h2_s, s_h2_x[64];

static int ssx3_stack_has(uint32_t lo, uint32_t hi)
{
    uint32_t i;
    for (i = 0; i < 320; i++) {
        uint32_t v = SSX3_MEM32(g_esp + 4u * i);
        if (v >= lo && v < hi)
            return 1;
    }
    return 0;
}

/* a race HUD draw, not one of its shared items (timer, song title, progress bar); s_h2_ra: its call */
static int ssx3_hud2d_own(void)
{
    uint32_t i, first = 0;
    for (i = 0; i < 320; i++) {
        uint32_t v = SSX3_MEM32(g_esp + 4u * i);
        if (v >= ssx3_hud_code[0] && v < ssx3_hud_code[1]) {
            if (!first)
                first = v;
            if ((v >= ssx3_hud_shared[0][0] && v < ssx3_hud_shared[0][1]) ||
                (v >= ssx3_hud_shared[1][0] && v < ssx3_hud_shared[1][1]))
                return 0;
        }
    }
    s_h2_ra = first;
    return first && first != ssx3_hud_bar_ret;
}

/* items the HUD centres itself: trick names, combo, the FINISH! banner and time */
static int ssx3_hud2d_centred(void)
{
    return ssx3_stack_has(ssx3_hud_text_items[0][0], ssx3_hud_text_items[0][1]) ||
           ssx3_stack_has(ssx3_hud_text_items[1][0], ssx3_hud_text_items[1][1]);
}

static int ssx3_hud2d_is(const uint32_t *calls, int n)
{
    int i;
    for (i = 0; i < n; i++)
        if (s_h2_ra == calls[i])
            return i + 1;
    return 0;
}

/* player 1's left, player 2's right (mirrored about x = 320; d = 160 (k - 1), the middle of the half):
 * the player's HUD 3d as one block, kept at its 21:9 place on the screen when wider; the places stay;
 * the combo and the recovery prompt d; the points flying from the combo to the score in between */
static float ssx3_hud2d_shift(float x0, float y0, float y1, double k)
{
    const double k0 = 1.34375;                         /* 21:9 */
    double m = x0 < 320.0f ? -1.0 : 1.0, e = x0 < 320.0f ? 0.0 : 640.0, c = m * 160.0 * (k - 1.0), b, t;
    int i;
    if (ssx3_hud2d_is(ssx3_hud_places, 6) && y1 < 100.0f && x0 > 200.0f && x0 < 440.0f)
        return 0.0f;                                   /* (their call also draws the SUPER/UBER glows) */
    b = k <= k0 ? 3.0 * c : (e + 3.0 * m * 160.0 * (k0 - 1.0) - 320.0) * (k / k0) + 320.0 - e;
    if (ssx3_hud2d_is(ssx3_hud_recover, 6))
        return (float)c;
    i = ssx3_hud2d_is(ssx3_hud_combo, 5);
    if (!i)
        return (float)b;
    t = i == 1 ? (y0 >= 40.0f) : i == 2 ? (y0 - 20.0) / 70.0 : 1.0;   /* 1: the score too, at y 20 */
    t = t < 0.0 ? 0.0 : t > 1.0 ? 1.0 : t;
    return (float)(b + (c - b) * t);
}

void ssx3_hud2d_enter(int kind)
{
    extern double xbox_video_aspect(void);
    double k;
    float d, x, y, x0 = 1e30f, x1 = -1e30f, y0 = 1e30f, y1 = -1e30f;
    uint32_t n, p, i;
    int own, half;
    if (s_h2_depth++ > 0)                              /* text draws its letters as quads */
        return;
    own = ssx3_hud2d_own();
    g_ssx3_hud2d_draws += own;
    if (g_ssx3_players < 2 || g_ssx3_settings.widescreen != 2)
        return;
    k = xbox_video_aspect() * 9.0 / 16.0;
    if (k < 1.001)
        return;
    d = (float)(160.0 * (k - 1.0));
    if (kind == 1) {                                   /* text (font, x, y, ...) */
        if (!own)
            return;
        memcpy(&x, (void *)((uintptr_t)g_xbox_mem_offset + g_esp + 8u), 4);
        memcpy(&y, (void *)((uintptr_t)g_xbox_mem_offset + g_esp + 12u), 4);
        x += ssx3_hud2d_centred() ? (x < 320.0f ? -d : d) : ssx3_hud2d_shift(x, y, y, k);
        memcpy((void *)((uintptr_t)g_xbox_mem_offset + g_esp + 8u), &x, 4);
        g_ssx3_hud2d_moves++;
        return;
    }
    n = SSX3_MEM32(g_esp + 4u);                        /* quad (n, verts: 48 bytes, x y at +32) */
    p = SSX3_MEM32(g_esp + 8u);
    if (!p || n == 0 || n > 64)
        return;
    for (i = 0; i < n; i++) {
        memcpy(&x, (void *)((uintptr_t)g_xbox_mem_offset + p + 32u + 48u * i), 4);
        memcpy(&y, (void *)((uintptr_t)g_xbox_mem_offset + p + 36u + 48u * i), 4);
        if (x < x0) x0 = x;
        if (x > x1) x1 = x;
        if (y < y0) y0 = y;
        if (y > y1) y1 = y;
    }
    /* a player's whole half, the whole height (the shade after the finish, not the HUD's): to the edge */
    half = x0 > -1.0f && x1 < 641.0f && (x1 < 321.0f || x0 > 319.0f) && x1 - x0 > 319.0f && y0 < 1.0f && y1 > 479.0f;
    if (!half && (!own || !(x0 > -320.0f && x1 < 960.0f) || x1 - x0 >= 300.0f))
        return;
    if (!half)
        s_h2_s = ssx3_hud2d_centred() ? (x0 < 320.0f ? -d : d) : ssx3_hud2d_shift(x0, y0, y1, k);
    for (i = 0; i < n; i++) {
        uint8_t *v = (uint8_t *)((uintptr_t)g_xbox_mem_offset + p + 32u + 48u * i);
        memcpy(&x, v, 4);
        s_h2_x[i] = x;
        x = half ? (float)(320.0 + (x - 320.0) * k) : x + s_h2_s;
        memcpy(v, &x, 4);
    }
    s_h2_p = p;
    s_h2_n = n;
    g_ssx3_hud2d_moves++;
}

/* the quad's vertices back: the HUD draws one array again (shadow, then picture) */
void ssx3_hud2d_exit(void)
{
    uint32_t i;
    if (s_h2_depth > 0 && --s_h2_depth > 0)
        return;
    if (!s_h2_p)
        return;
    for (i = 0; i < s_h2_n; i++)
        memcpy((void *)((uintptr_t)g_xbox_mem_offset + s_h2_p + 32u + 48u * i), &s_h2_x[i], 4);
    s_h2_p = 0;
}

volatile long g_ssx3_race_frames;
void ssx3_race_running(void)
{
    if ((g_eax & 0xFFu) == 1)
        g_ssx3_race_frames++;
}
void ssx3_half_rate(void)
{
    static int keep30 = -1, said;
    uint32_t loop = SSX3_MEM32(ssx3_main_loop);
    volatile uint8_t *flag;
    if (!loop)
        return;
    flag = (volatile uint8_t *)((uintptr_t)g_xbox_mem_offset + loop + 0x38);
    if (keep30 < 0) {
        const char *e = getenv("SSX3_FPS30");
        keep30 = e && *e == '1';
    }
    if (*flag && !said) {
        said = 1;
        fprintf(stderr, "[FPS] the game asked for its 30 fps mode (split screen or a course area)%s\n",
                keep30 ? "" : "; kept at 60");
    }
    if (!keep30) *flag = 0;
}

/* Development: SSX3_TRACE_OPEN=<part of a file name>: when the game opens a file whose Xbox path has it,
 * the code addresses on the guest stack (return addresses: who asked for it), newest first. */
extern SSX3_TLS uint32_t g_esp;
void ssx3_trace_open(const char *xbox_path)
{
    static const char *want;
    uint32_t i;
    if (!want)
        want = getenv("SSX3_TRACE_OPEN");
    if (!want || !strstr(xbox_path, want))
        return;
    fprintf(stderr, "[TRACE] %s opened; code addresses on the stack from esp 0x%08X:", xbox_path, g_esp);
    for (i = 0; i < 160; i++) {
        uint32_t v = SSX3_MEM32(g_esp + 4 * i);
        if (v >= 0x00011000u && v < 0x00300000u)
            fprintf(stderr, " +%u:%08X", 4 * i, v);
    }
    fprintf(stderr, "\n");
    fflush(stderr);
}

/* Wider than 16:9 (F1 > Aspect ratio, "Fit the screen"): the game's screen mode (sub_001E7270, thiscall
 * (mode): 0 4:3, 1 letterbox, 2 widescreen) puts the 3D view's horizontal factor at this+0x16CC, 0.75 for
 * 16:9; its projection (sub_001EAB40) takes the viewport's aspect divided by it, and its culling the
 * projection, each frame. In a race, (4/3) / aspect widens the view to the screen's aspect (Hor+); the rest
 * keeps 0.75 and shows at 16:9 (ssx3_menu.cpp). 4:3 and 16:9 keep the game's own values. */
double xbox_video_aspect(void);
static uint32_t s_screen_mode_this, s_screen_mode;
void ssx3_screen_mode_enter(void)
{
    s_screen_mode_this = g_ecx;
    s_screen_mode = SSX3_MEM32(g_esp + 4);
}
static volatile int s_screen_race;
void ssx3_screen_mode(void)
{
    ssx3_screen_view(s_screen_race);
}
/* race: the 3D view at the screen's aspect, else at 16:9 (per flip, ssx3_menu.cpp) */
void ssx3_screen_view(int race)
{
    double aspect = xbox_video_aspect();
    float f;
    s_screen_race = race;
    if (s_screen_mode != 2 || !s_screen_mode_this || aspect < 16.0 / 9.0 + 0.01)
        return;
    f = (float)(race ? 4.0 / 3.0 / aspect : 0.75);
    memcpy((void *)((uintptr_t)g_xbox_mem_offset + s_screen_mode_this + 0x16CCu), &f, 4);
}
