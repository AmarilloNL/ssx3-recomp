/* What differs between the SSX 3 releases the port builds from: where things are in their
 * default.xbe. Both were built from the same code with the same Xbox SDK (XDK 5558, the same D3D),
 * so only addresses differ; scripts/port-addresses.py finds one release's in the other.
 *
 * src/release/<release>.c defines these, and the hooks under that release's function names;
 * scripts/regen.py picks that file by the XBE's SHA-1 and hands it to the recompiler and the
 * build (src/recomp/gen/ssx3_release.c). */
#ifndef SSX3_RELEASE_H
#define SSX3_RELEASE_H
#include <stdint.h>

extern const char ssx3_release_name[];   /* "SSX 3 (Europe)", "SSX 3 (USA)" */
extern const uint32_t ssx3_entry_va;     /* the XBE's entry point, for the boot log */
extern const uint32_t ssx3_d3d_device;   /* D3D's global device pointer (a guest address) */

/* The hooks' bodies (src/recomp_manual.c), called from the release file's sub_XXXXXXXX shims. */
void ssx3_block_on_time(void);           /* D3D BlockOnTime(fence, flags), before it runs */
void ssx3_movie_present(void);           /* the movie player's present, at its entry */
void ssx3_half_rate(void);               /* the game's half-rate getter, at its entry */

/* Cheats (F1 > Cheats): the game's rule flags (a dword of bits, read by its rule checks); bit 0 is
 * My Rules' "Unlimited boost". */
extern const uint32_t ssx3_rule_flags;

#endif
