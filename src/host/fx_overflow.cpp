// fx_overflow.cpp - fx::OverflowTrap for the PC build of the game (GTA_NGAGE_HOST).
//
// With NGAGE_FX_CHECK (always on in the host CMake) every Real operation that
// leaves Q16.16 calls fx::OverflowTrap. The device has no check: the value
// just wraps. Here the game keeps running; the first traps of each kind are
// printed to stderr and fx_overflow_count() reports the total (the headless
// shell prints it at exit). Set FX_TRAP_ABORT=1 to stop at the first trap
// under a debugger instead.
#include "fx_real.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned long g_traps;

namespace {
struct Site { const char *what; unsigned long count; };
Site g_sites[64];
int g_numSites;
}

void fx::OverflowTrap(const char *what)
{
	g_traps++;
	static int abortOnTrap = -1;
	if (abortOnTrap < 0) { const char *e = getenv("FX_TRAP_ABORT"); abortOnTrap = e && *e == '1'; }
	if (abortOnTrap) { fprintf(stderr, "fx overflow: %s\n", what); abort(); }

	Site *s = nullptr;
	for (int i = 0; i < g_numSites; i++)
		if (g_sites[i].what == what || strcmp(g_sites[i].what, what) == 0) { s = &g_sites[i]; break; }
	if (!s && g_numSites < 64) { s = &g_sites[g_numSites++]; s->what = what; s->count = 0; }
	if (s && s->count++ < 3)
		fprintf(stderr, "fx overflow: %s%s\n", what, s->count == 3 ? " (further ones counted)" : "");
}

extern "C" unsigned long fx_overflow_count(void) { return g_traps; }
