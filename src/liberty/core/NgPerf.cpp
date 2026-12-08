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
#ifndef __SYMBIAN32__
#include <chrono>
#endif
#include "ngshell.h"
#include "NgPerf.h"
#include "Font.h"
#include "Streaming.h"
#include "Pools.h"
#include "Frontend.h"
#include "Renderer.h"

extern int32 gNgStreamLoads, gNgStreamRemoves;
extern int32 gNgColLoads, gNgColLoadBytes, gNgColPlaneBuilds;	// Collision.cpp
int NgStreamRegionCount(void);		// ngage.cpp: streamed-object regions held
uint32 NgStreamRegionBytes(void);
#ifdef NGAGE_LOGIC_HZ
extern int32 gNgLogicSteps;	// NgFixedStep.cpp
#endif
extern "C" void ngage_render_stats_take(int *meshes, int *trisIn, int *trisOut);
extern "C" void ngage_render_times_take(int *atomics, int *raster, int *bind);
extern "C" void ngage_render_set_clock(unsigned (*clock)(void));

namespace {

// Section times. The device: ngshell_ms. The PC: a real microsecond clock,
// since the PC shells may simulate ngshell_ms (headless: a fixed 50 ms per
// frame) and a PC frame takes about a millisecond; the per-section figures
// are then microseconds ("us/frame"), which share out the frame in about the
// device's proportions (the engine is the same fixed-point code).
#ifdef __SYMBIAN32__
unsigned PerfClock(void) { return ngshell_ms(); }
const char kUnit[] = "ms";
#else
unsigned PerfClock(void)
{
	using namespace std::chrono;
	return (unsigned)duration_cast<microseconds>(steady_clock::now().time_since_epoch()).count();
}
const char kUnit[] = "us";
#endif

enum { kMaxSections = 20, kMaxDepth = 8, kWindowMs = 2000, kShowMs = 500 };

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
	{
		int meshes, trisIn, trisOut;
		ngage_render_stats_take(&meshes, &trisIn, &trisOut);
		if(n < (int)sizeof(line))
			n += snprintf(line + n, sizeof(line) - n, ", meshes %d, tris %d -> %d",
				meshes / (int)windowFrames, trisIn / (int)windowFrames, trisOut / (int)windowFrames);
		// inside RenderScene: all atomics (transform, clip, bind, raster) /
		// rasteriser alone (all NRenderer draws, 2D too) / texture binding
		int atomics, raster, bind;
		ngage_render_times_take(&atomics, &raster, &bind);
		if(n < (int)sizeof(line))
			n += snprintf(line + n, sizeof(line) - n, ", %s atomics %d raster %d bind %d",
				kUnit, atomics / (int)windowFrames, raster / (int)windowFrames, bind / (int)windowFrames);
	}
	// collision cache churn in the window: triangle blocks read back from the
	// card (and their size) and plane sets built; high counts mean the cache
	// is smaller than what the frames touch
	if(n < (int)sizeof(line))
		n += snprintf(line + n, sizeof(line) - n, ", col reads %d (%d K), planes %d",
			(int)gNgColLoads, (int)(gNgColLoadBytes / 1024), (int)gNgColPlaneBuilds);
	gNgColLoads = gNgColLoadBytes = gNgColPlaneBuilds = 0;
	// regions of streamed objects: should follow "stream"; regions that stay
	// after their object went would show as bytes growing beyond it
	if(n < (int)sizeof(line))
		n += snprintf(line + n, sizeof(line) - n, ", regions %d (%u K)",
			NgStreamRegionCount(), (unsigned)(NgStreamRegionBytes() / 1024));
#ifdef NGAGE_LOGIC_HZ
	// logic steps per second (NgFixedStep: at most NGAGE_LOGIC_HZ)
	if(n < (int)sizeof(line))
		n += snprintf(line + n, sizeof(line) - n, ", logic %u.%u/s",
			(unsigned)(gNgLogicSteps * 1000 / span), (unsigned)(gNgLogicSteps * 10000 / span % 10));
	gNgLogicSteps = 0;
#endif
	gNgStreamLoads = gNgStreamRemoves = 0;
	visibleSum = 0;
	Emit(line);
	// second line, per section: average ms per frame (tenths)
	n = snprintf(line, sizeof(line), "perf %s/frame:", kUnit);
	for(int i = 0; i < numSections && n < (int)sizeof(line); i++){
		uint32 x10 = sections[i].totalMs * 10 / windowFrames;
		n += snprintf(line + n, sizeof(line) - n, " %s %u.%u", sections[i].name, (unsigned)(x10 / 10), (unsigned)(x10 % 10));
		sections[i].totalMs = 0;
		sections[i].calls = 0;
	}
	Emit(line);
	windowStart = now;
	windowFrames = 0;
	worstMs = 0;
}

}

void
NgPerfFrame(void)
{
	uint32 now = ngshell_ms();
	if(prevFrameMs != 0){
		uint32 dt = now - prevFrameMs;
		if(dt > worstMs) worstMs = dt;
		if(dt > showWorst) showWorst = dt;
	}else{
		windowStart = showStart = now;
		ngage_render_set_clock(PerfClock);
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

void
NgPerfBegin(const char *name)
{
	if(depth == kMaxDepth) return;
	stack[depth].section = FindSection(name);
	stack[depth].startMs = PerfClock();
	depth++;
}

void
NgPerfEnd(const char *name)
{
	if(depth == 0) return;
	depth--;
	int s = stack[depth].section;
	if(s < 0) return;
	sections[s].totalMs += PerfClock() - stack[depth].startMs;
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
