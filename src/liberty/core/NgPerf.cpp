// NgPerf.cpp - N-Gage FPS counter and performance counter, see NgPerf.h.
//
// Times come from ngshell_ms(): on the device that is the 1/64 s system tick
// (15.6 ms steps). A single section time is therefore coarse, but averaged
// over the ~2 s window the totals are unbiased, which is what the breakdown
// reports. Frames per second and the slowest frame use the same clock.
#include "common.h"

#ifdef GTA_NGAGE
#include <stdio.h>
#include "ngshell.h"
#include "NgPerf.h"
#include "Font.h"
#include "Frontend.h"

// FPS counter (Options > Performance > FPS): frames per second and the
// slowest frame, both over the last half second
namespace {
enum { kFpsShowMs = 500 };
uint32 fpsPrevMs, fpsStart, fpsFrames, fpsWorst, fpsShownX10, fpsShownWorst;
}

void
NgFpsFrame(void)
{
#ifdef NGAGE_PERF
	NgPerfFrame();
#endif
	uint32 now = ngshell_ms();
	if(fpsPrevMs != 0){
		uint32 dt = now - fpsPrevMs;
		if(dt > fpsWorst) fpsWorst = dt;
	}else{
		fpsStart = now;
	}
	fpsPrevMs = now;
	fpsFrames++;
	if(now - fpsStart >= kFpsShowMs){
		fpsShownX10 = fpsFrames * 10000 / (now - fpsStart);
		fpsShownWorst = fpsWorst;
		fpsStart = now;
		fpsFrames = 0;
		fpsWorst = 0;
	}
}

void
NgFpsDraw(void)
{
	// in game only: the menus run outside the timed frame (FrontendIdle) and
	// keep their build string in the same corner
	if(!gNgPrefsShowFps || FrontEndMenuManager.m_bMenuActive) return;
	char s[40];
	wchar ws[40];
	sprintf(s, "%u.%u FPS %uMS", (unsigned)(fpsShownX10 / 10), (unsigned)(fpsShownX10 % 10), (unsigned)fpsShownWorst);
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

#ifdef NGAGE_PERF
#include <string.h>
#include "ngaudio.h"
#include "NgPerf.h"
#include "Font.h"
#include "Streaming.h"
#include "Pools.h"
#include "Frontend.h"
#include "Renderer.h"

extern int32 gNgStreamLoads, gNgStreamRemoves;
extern int32 gNgCdReads, gNgCdSectors, gNgCdMs;
extern int32 gNgCdWorstMs, gNgCdWorstSectors;
extern int32 gNgFontGlyphs;	// Font.cpp
extern uint32 gNgKeysMostAtOnce, gNgKeyPresses;	// ngage.cpp CapturePad
void NgStreamChurn(char *out, int size);	// Streaming.cpp
extern int32 gNgStreamSkippedVehicles, gNgStreamWastedSectors;	// Streaming.cpp
int NgSfxLoads(void);	// sampman_ngage.cpp
#ifdef NGAGE_LOGIC_HZ
extern int32 gNgLogicSteps;
#endif
extern "C" void ngage_render_stats_take(int *meshes, int *trisIn, int *trisOut, int *detail);
extern "C" void ngage_render_times_take(int *atomics, int *raster, int *bind);
extern "C" void ngage_render_counts_take(int *draws, int *tintMisses);

namespace {

enum { kMaxSections = 64, kMaxDepth = 8, kWindowMs = 2000 };

struct Section { const char *name; uint32 totalMs; uint32 calls; };
Section sections[kMaxSections];
int numSections;
struct Open { int section; uint32 startMs; };
Open stack[kMaxDepth];
int depth;

uint32 windowStart, windowFrames, prevFrameMs, worstMs, visibleSum;
// The slowest frame of the window, section by section (the averages hide
// it): ms per section in the current frame, copied when a frame is the
// window's worst, with the time outside the frame callback (other active
// objects: sound, keys; other processes) and the image reads in it.
uint32 frameMs[kMaxSections], frameTopMs;
// per window: time no top-level section covers and time outside the frame
// callback, summed over its frames (the averages of what "perf worst" shows)
uint32 untimedSum, outsideSum;
uint32 worstSectionMs[kMaxSections], worstTopMs, worstOutsideMs, worstReads, worstReadMs;
int32 frameReadsAt, frameReadMsAt;
// since the start (NgPerfTotals): a whole profiling run on one line
uint32 totWindows, totFrames, totSpanMs, totLoads, totDrops, totReads, totSectors;
uint32 totTrisIn, totTrisOut, totDraws, totMeshes, totPeakStream, totMinBudget;
int totPeakHeap;
int32 totPeakPtrNodes, totPeakEntryInfos, totPeakObjects, totPeakBuildings;	// pool sizing (config.h)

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
	// also written to E:\gta3\trace.txt (lines cut at 318 characters), in one
	// batch at the end of the report (Report: ngshell_trace_flush)
	ngshell_trace_buffered(line);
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
	int geoDetail[8];
	int n = snprintf(line, sizeof(line), "perf: %u.%u fps, worst %u ms, frame %u ms",
		(unsigned)(windowFrames * 1000 / span), (unsigned)(windowFrames * 10000 / span % 10),
		(unsigned)worstMs, (unsigned)(span / windowFrames));
	int heap = ngshell_heap_allocated();
	totWindows++;
	totFrames += windowFrames;
	totSpanMs += span;
	if(heap > totPeakHeap) totPeakHeap = heap;
	if(CStreaming::ms_memoryUsed > totPeakStream) totPeakStream = CStreaming::ms_memoryUsed;
	if(totMinBudget == 0 || CStreaming::ms_memoryAvailable < totMinBudget) totMinBudget = CStreaming::ms_memoryAvailable;
	totLoads += gNgStreamLoads;
	totPeakPtrNodes = Max(totPeakPtrNodes, (int32)CPools::GetPtrNodePool()->GetNoOfUsedSpaces());
	totPeakEntryInfos = Max(totPeakEntryInfos, (int32)CPools::GetEntryInfoNodePool()->GetNoOfUsedSpaces());
	totPeakObjects = Max(totPeakObjects, (int32)CPools::GetObjectPool()->GetNoOfUsedSpaces());
	totPeakBuildings = Max(totPeakBuildings, (int32)CPools::GetBuildingPool()->GetNoOfUsedSpaces());
	totDrops += gNgStreamRemoves;
	totReads += gNgCdReads;
	totSectors += gNgCdSectors;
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
	// reads from the image (a read can hold up to 4 files, and a file read
	// can be thrown away without counting as a load), KB and ms per frame
	if(n < (int)sizeof(line))
		n += snprintf(line + n, sizeof(line) - n, ", reads %d (%d K, %d ms/frame)",
			(int)gNgCdReads, (int)(gNgCdSectors * 2), (int)(gNgCdMs / windowFrames));
	gNgCdReads = gNgCdSectors = gNgCdMs = 0;
	{
		int meshes, trisIn, trisOut;
		ngage_render_stats_take(&meshes, &trisIn, &trisOut, geoDetail);
		totMeshes += meshes;
		totTrisIn += trisIn;
		totTrisOut += trisOut;
		if(n < (int)sizeof(line))
			n += snprintf(line + n, sizeof(line) - n, ", meshes %d, tris %d -> %d",
				meshes / (int)windowFrames, trisIn / (int)windowFrames, trisOut / (int)windowFrames);
		// inside RenderScene: all atomics (transform, clip, bind, raster) /
		// rasteriser alone (all NRenderer draws, 2D too) / tinted and additive
		// texel copies ("texel"); draw calls and tint cache misses per frame
		int atomics, raster, bind, draws, tints;
		ngage_render_times_take(&atomics, &raster, &bind);
		ngage_render_counts_take(&draws, &tints);
		totDraws += draws;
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
	// where the triangles that go in end up (per frame): what the geometry
	// stage costs beyond the pixels ("ms atomics" less "raster")
	{
		int f = (int)windowFrames;
		snprintf(line, sizeof(line), "perf geometry: atomics culled %d, meshes culled %d, facing away %d, verts %d (projected %d), tris off screen %d, back %d, clipped %d",
			geoDetail[6] / f, geoDetail[0] / f, geoDetail[7] / f, geoDetail[1] / f, geoDetail[2] / f, geoDetail[3] / f, geoDetail[4] / f, geoDetail[5] / f);
		Emit(line);
	}
	// stutters and sound: the slowest image read, output underflows and the
	// audio latency target (sampman_ngage.cpp follows the frame time)
	{
		static int lastUnderflows;
		int under = ngaudio_underflows();
		snprintf(line, sizeof(line), "perf io: worst read %d ms (%d K), audio underflows %d, latency %d ms, glyphs %d",
			(int)gNgCdWorstMs, (int)(gNgCdWorstSectors * 2), under - lastUnderflows, ngaudio_latency(),
			(int)(gNgFontGlyphs / (int32)windowFrames));
		lastUnderflows = under;
		gNgFontGlyphs = 0;
		gNgCdWorstMs = gNgCdWorstSectors = 0;
		Emit(line);
	}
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
	// the slowest frame: sections of 4 ms or more (nested ones included,
	// so they overlap their parents), the frame time no section covers,
	// the time outside the frame callback and the image reads in it
	n = snprintf(line, sizeof(line), "perf worst: %u ms:", (unsigned)worstMs);
	for(int i = 0; i < numSections; i++){
		if(worstSectionMs[i] < 4) continue;
		char entry[64];
		int len = snprintf(entry, sizeof(entry), " %s %u", sections[i].name, (unsigned)worstSectionMs[i]);
		if(len >= (int)sizeof(entry)) len = sizeof(entry) - 1;
		if(n + len + 60 >= (int)sizeof(line)){
			Emit(line);
			n = snprintf(line, sizeof(line), "perf worst:");
		}
		memcpy(line + n, entry, len + 1);
		n += len;
	}
	{
		uint32 untimed = worstMs > worstTopMs + worstOutsideMs ? worstMs - worstTopMs - worstOutsideMs : 0;
		uint32 f = windowFrames ? windowFrames : 1;
		snprintf(line + n, sizeof(line) - n, ", untimed %u, outside %u, reads %u (%u ms); per frame untimed %u, outside %u",
			(unsigned)untimed, (unsigned)worstOutsideMs, (unsigned)worstReads, (unsigned)worstReadMs,
			(unsigned)(untimedSum / f), (unsigned)(outsideSum / f));
	}
	Emit(line);
	untimedSum = outsideSum = 0;
	// keys: whether the phone reports keys held together (ngage.cpp CapturePad)
	{
		static const char *names[] = { "", "up", "down", "left", "right", "joy", "softL", "softR",
		                               "0", "1", "2", "3", "4", "5", "6", "7", "8", "9", "*", "#", "C" };
		n = snprintf(line, sizeof(line), "perf keys: %u presses, most held at once:", (unsigned)gNgKeyPresses);
		for(int k = 1; k < (int)(sizeof(names) / sizeof(names[0])); k++)
			if((gNgKeysMostAtOnce >> k) & 1)
				n += snprintf(line + n, sizeof(line) - n, " %s", names[k]);
		if(gNgKeyPresses)
			Emit(line);
		gNgKeysMostAtOnce = gNgKeyPresses = 0;
	}
	memset(worstSectionMs, 0, sizeof(worstSectionMs));
	worstTopMs = worstOutsideMs = worstReads = worstReadMs = 0;
#ifdef __SYMBIAN32__
	ngshell_trace_flush();	// the window's lines in one card write
#endif
	windowStart = now;
	windowFrames = 0;
	worstMs = 0;
}

}

static void NgPerfDescribe(char *out, int size);

// One line for a whole run (the autotest's end): what streaming read and how
// often, the heap's and streaming's peaks, and the work drawn per frame.
void
NgPerfTotals(char *out, int size)
{
	uint32 f = totFrames ? totFrames : 1;
	snprintf(out, size, "perf total: %u s, %u frames, heap peak %d K, stream peak %u K, budget low %u K, "
		"loads %u, drops %u, reads %u (%u K), thrown away %u K, vehicle reads skipped %u, sfx loads %d, "
		"per frame meshes %u, tris %u -> %u, draws %u",
		(unsigned)(totSpanMs / 1000), (unsigned)totFrames, totPeakHeap / 1024, (unsigned)(totPeakStream / 1024),
		(unsigned)(totMinBudget / 1024), (unsigned)totLoads, (unsigned)totDrops, (unsigned)totReads,
		(unsigned)(totSectors * 2), (unsigned)(gNgStreamWastedSectors * 2), (unsigned)gNgStreamSkippedVehicles,
		NgSfxLoads(), (unsigned)(totMeshes / f), (unsigned)(totTrisIn / f), (unsigned)(totTrisOut / f),
		(unsigned)(totDraws / f));
}

// pool peaks over the run, sampled every 2 s, against their sizes (config.h)
void
NgPerfPools(char *out, int size)
{
	snprintf(out, size, "perf pools: ptr nodes %d/%d, entry infos %d/%d, objects %d/%d, buildings %d/%d, dummies %d/%d",
		(int)totPeakPtrNodes, (int)NUMPTRNODES, (int)totPeakEntryInfos, (int)NUMENTRYINFOS, (int)totPeakObjects, (int)NUMOBJECTS,
		(int)totPeakBuildings, (int)NUMBUILDINGSLOADED, (int)CPools::GetDummyPool()->GetNoOfUsedSpaces(), (int)NUMDUMMIES);
}

void
NgPerfFrame(void)
{
	uint32 now = ngshell_ms();
	static bool hooked;
	if(!hooked){
		hooked = true;
		ngshell_set_crash_hook(NgPerfDescribe);
	}
	uint32 outside = ngshell_outside_ms_take();
	if(prevFrameMs != 0){
		uint32 dt = now - prevFrameMs;
		untimedSum += dt > frameTopMs + outside ? dt - frameTopMs - outside : 0;
		outsideSum += outside;
		if(dt > worstMs){
			memcpy(worstSectionMs, frameMs, sizeof(frameMs));
			worstTopMs = frameTopMs;
			worstOutsideMs = outside;
			worstReads = (uint32)(gNgCdReads - frameReadsAt);
			worstReadMs = (uint32)(gNgCdMs - frameReadMsAt);
		}
		if(dt > worstMs) worstMs = dt;
	}else{
		windowStart = now;
	}
	prevFrameMs = now;
	memset(frameMs, 0, sizeof(frameMs));
	frameTopMs = 0;
	windowFrames++;
	visibleSum += CRenderer::NgNumVisibleEntities();	// the previous frame's render list
	depth = 0;	// a section left open by an early return does not leak into the next frame
	if(now - windowStart >= kWindowMs)
		Report(now);
	// reads from here on belong to the next frame (Report resets the counters)
	frameReadsAt = gNgCdReads;
	frameReadMsAt = gNgCdMs;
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
	uint32 ms = ngshell_ms() - stack[depth].startMs;
	sections[s].totalMs += ms;
	sections[s].calls++;
	frameMs[s] += ms;
	if(depth == 0) frameTopMs += ms;
}
#endif
