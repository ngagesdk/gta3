// NgPerf.cpp - N-Gage performance counter, see NgPerf.h.
//
// Times come from ngshell_ms(): on the device that is the 1/64 s system tick
// (15.6 ms steps). A single section time is therefore coarse, but averaged
// over the ~2 s window the totals are unbiased, which is what the breakdown
// reports. Frames per second and the slowest frame use the same clock.
#include "common.h"

#ifdef NGAGE_PERF
#include <stdio.h>
#include <string.h>
#include "ngshell.h"
#include "NgPerf.h"
#include "Font.h"
#include "Streaming.h"
#include "Pools.h"
#include "Frontend.h"
#include "Renderer.h"

extern int32 gNgStreamLoads, gNgStreamRemoves;
void NgStreamChurn(char *out, int size);	// Streaming.cpp
#ifdef NGAGE_LOGIC_HZ
extern int32 gNgLogicSteps;
#endif
extern "C" void ngage_render_stats_take(int *meshes, int *trisIn, int *trisOut);
extern "C" void ngage_render_times_take(int *atomics, int *raster, int *bind);
extern "C" void ngage_render_counts_take(int *draws, int *tintMisses);
extern "C" void ngage_render_skin_take(int *skinMs, int *verts);
extern "C" void ngage_render_cull_peek(int *rejected, int *backface, int *clipped, int *meshesCulled);
extern int32 gNgTrisByKind[4];	// Renderer.cpp
extern int32 gNgMixMs;		// sampman_ngage.cpp

namespace {

enum { kMaxSections = 32, kMaxDepth = 8, kWindowMs = 2000, kShowMs = 500 };

struct Section { const char *name; uint32 totalMs; uint32 calls; };
Section sections[kMaxSections];
int numSections;
struct Open { int section; uint32 startMs; };
Open stack[kMaxDepth];
int depth;

uint32 windowStart, windowFrames, prevFrameMs, worstMs, visibleSum;
uint32 showStart, showFrames, showWorst, shownFpsX10, shownWorst;

int
FindSection(const char *name)
{
	for(int i = 0; i < numSections; i++)
		if(sections[i].name == name || strcmp(sections[i].name, name) == 0)
			return i;
	if(numSections == kMaxSections) return -1;
	sections[numSections].name = name;
	sections[numSections].totalMs = 0;
	sections[numSections].calls = 0;
	return numSections++;
}

void
Emit(const char *line)
{
#ifdef __SYMBIAN32__
	ngshell_debug(line);	// also written to E:\gta3\trace.txt (lines cut at 318 characters)
#else
	fprintf(stderr, "%s\n", line);
#endif
}

void
Report(uint32 now)
{
	uint32 span = now - windowStart;
	if(span == 0 || windowFrames == 0) return;
	char line[300];
	int n = snprintf(line, sizeof(line), "perf: %u.%u fps, worst %u ms, frame %u ms",
		(unsigned)(windowFrames * 1000 / span), (unsigned)(windowFrames * 10000 / span % 10),
		(unsigned)worstMs, (unsigned)(span / windowFrames));
	int heap = ngshell_heap_allocated();
	if(heap > 0 && n < (int)sizeof(line))
		n += snprintf(line + n, sizeof(line) - n, ", heap %d K", heap / 1024);
	if(n < (int)sizeof(line))
		n += snprintf(line + n, sizeof(line) - n, ", stream %u K, peds %d, cars %d",
			(unsigned)(CStreaming::ms_memoryUsed / 1024), CPools::GetPedPool()->GetNoOfUsedSpaces(),
			CPools::GetVehiclePool()->GetNoOfUsedSpaces());
	// streaming churn (loads and removals in the window) and entities drawn per frame
	if(n < (int)sizeof(line))
		n += snprintf(line + n, sizeof(line) - n, ", loads %d, drops %d, drawn %u",
			(int)gNgStreamLoads, (int)gNgStreamRemoves, (unsigned)(visibleSum / windowFrames));
	char line2[300];
	{
		int meshes, trisIn, trisOut, skinMs, verts, rejected, backface, clipped, meshesCulled;
		ngage_render_skin_take(&skinMs, &verts);	// before the stats are cleared
		ngage_render_cull_peek(&rejected, &backface, &clipped, &meshesCulled);
		ngage_render_stats_take(&meshes, &trisIn, &trisOut);
		if(n < (int)sizeof(line))
			n += snprintf(line + n, sizeof(line) - n, ", meshes %d, verts %d, tris %d -> %d, ms skin %d",
				meshes / (int)windowFrames, verts / (int)windowFrames, trisIn / (int)windowFrames,
				trisOut / (int)windowFrames, skinMs / (int)windowFrames);
		// second line: triangles out per kind of entity, what happened to the
		// triangles that did not come out, sound mixing and the time spent
		// between frame callbacks (other active objects and processes)
		int f = (int)windowFrames, kinds = 0;
		for(int k = 0; k < 4; k++) kinds += gNgTrisByKind[k];
		snprintf(line2, sizeof(line2),
			"perf render: tris out roads %d world %d cars %d peds %d other %d; off-screen %d, back %d, clipped %d, meshes culled %d; ms mix %d, outside %d",
			gNgTrisByKind[0] / f, gNgTrisByKind[1] / f, gNgTrisByKind[2] / f, gNgTrisByKind[3] / f,
			(trisOut - kinds) / f, rejected / f, backface / f, clipped / f, meshesCulled / f,
			(int)gNgMixMs / f, (int)ngshell_outside_ms_take() / f);
		for(int k = 0; k < 4; k++) gNgTrisByKind[k] = 0;
		gNgMixMs = 0;
		// inside RenderScene: all atomics (transform, clip, bind, raster) /
		// rasteriser alone (all NRenderer draws, 2D too) / tinted and additive
		// texel copies ("texel"); draw calls and tint cache misses per frame
		int atomics, raster, bind, draws, tints;
		ngage_render_times_take(&atomics, &raster, &bind);
		ngage_render_counts_take(&draws, &tints);
		if(n < (int)sizeof(line))
			n += snprintf(line + n, sizeof(line) - n, ", ms atomics %d raster %d texel %d, draws %d, tints %d",
				atomics / (int)windowFrames, raster / (int)windowFrames, bind / (int)windowFrames,
				draws / (int)windowFrames, tints / (int)windowFrames);
	}
#ifdef NGAGE_LOGIC_HZ
	if(n < (int)sizeof(line))
		n += snprintf(line + n, sizeof(line) - n, ", logic %u.%u/s",
			(unsigned)(gNgLogicSteps * 1000 / span), (unsigned)(gNgLogicSteps * 10000 / span % 10));
	gNgLogicSteps = 0;
#endif
	bool churned = gNgStreamLoads || gNgStreamRemoves;
	gNgStreamLoads = gNgStreamRemoves = 0;
	visibleSum = 0;
	Emit(line);
	Emit(line2);
	if(churned){
		NgStreamChurn(line, sizeof(line));
		Emit(line);
	}
	// Per section: average ms per frame (tenths), split before the trace line limit.
	n = snprintf(line, sizeof(line), "perf ms/frame:");
	for(int i = 0; i < numSections; i++){
		uint32 x10 = sections[i].totalMs * 10 / windowFrames;
		char entry[100];
		int len = snprintf(entry, sizeof(entry), " %s %u.%u", sections[i].name, (unsigned)(x10 / 10), (unsigned)(x10 % 10));
		if(len >= (int)sizeof(entry)) len = sizeof(entry) - 1;
		if(n + len >= (int)sizeof(line)){
			Emit(line);
			n = snprintf(line, sizeof(line), "perf ms/frame:");
		}
		memcpy(line + n, entry, len + 1);
		n += len;
		sections[i].totalMs = 0;
		sections[i].calls = 0;
	}
	Emit(line);
	windowStart = now;
	windowFrames = 0;
	worstMs = 0;
}

}

static void NgPerfDescribe(char *out, int size);

void
NgPerfFrame(void)
{
	uint32 now = ngshell_ms();
	static bool hooked;
	if(!hooked){
		hooked = true;
		ngshell_set_crash_hook(NgPerfDescribe);
	}
	if(prevFrameMs != 0){
		uint32 dt = now - prevFrameMs;
		if(dt > worstMs) worstMs = dt;
		if(dt > showWorst) showWorst = dt;
	}else{
		windowStart = showStart = now;
	}
	prevFrameMs = now;
	windowFrames++;
	visibleSum += CRenderer::NgNumVisibleEntities();	// the previous frame's render list
	showFrames++;
	depth = 0;	// a section left open by an early return does not leak into the next frame
	if(now - showStart >= kShowMs){
		shownFpsX10 = showFrames * 10000 / (now - showStart);
		shownWorst = showWorst;
		showStart = now;
		showFrames = 0;
		showWorst = 0;
	}
	if(now - windowStart >= kWindowMs)
		Report(now);
}

// for ngshell's crash hook: the sections open when the CPU faulted
static void
NgPerfDescribe(char *out, int size)
{
	int n = snprintf(out, size, "frame");
	for(int i = 0; i < depth && n < size; i++){
		int s = stack[i].section;
		n += snprintf(out + n, size - n, " > %s", s >= 0 ? sections[s].name : "?");
	}
}

void
NgPerfBegin(const char *name)
{
	if(depth == kMaxDepth) return;
	stack[depth].section = FindSection(name);
	stack[depth].startMs = ngshell_ms();
	depth++;
}

void
NgPerfEnd(const char *name)
{
	if(depth == 0) return;
	depth--;
	int s = stack[depth].section;
	if(s < 0) return;
	sections[s].totalMs += ngshell_ms() - stack[depth].startMs;
	sections[s].calls++;
}

void
NgPerfDraw(void)
{
	// in game only: the menus run outside the timed frame (FrontendIdle) and
	// keep their build string in the same corner
	if(FrontEndMenuManager.m_bMenuActive) return;
	char s[40];
	wchar ws[40];
	sprintf(s, "%u.%u FPS %uMS", (unsigned)(shownFpsX10 / 10), (unsigned)(shownFpsX10 % 10), (unsigned)shownWorst);
	AsciiToUnicode(s, ws);
	CFont::SetFontStyle(FONT_BANK);
	CFont::SetScale(0.5f, 0.5f);	// pixel font scale 1
	CFont::SetPropOn();
	CFont::SetBackgroundOff();
	CFont::SetCentreOff();
	CFont::SetRightJustifyOff();
	CFont::SetJustifyOff();
	CFont::SetDropShadowPosition(0);
	CFont::SetColor(CRGBA(255, 255, 0, 255));
	CFont::PrintString(Real(2), SCREEN_HEIGHT - Real(10), ws);
	CFont::DrawFonts();
}
#endif
