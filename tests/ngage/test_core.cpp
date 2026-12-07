// Core conversion checks (built twice by run_core_test.sh: fixed point with the
// Dreamcast platform paths, and float). One "name value" line per case;
// compare_core.py compares the builds.
//  * CTimer::Update (linked from Timer.cpp): smoothed game time against the
//    double-based FIX_BUGS version driven by a smoothed clock, and raw-clock
//    counters against the unsmoothed version, over ticks, pauses and long gaps
//  * cutscene clock: ms summed in a RealAccum over 3 minutes of frames
//  * FindSplinePathPositionFloat (linked from Cam.cpp) on splines up to 100 s
//  * CCullZone::CalcDistToCullZoneSquared (linked from ZoneCull.cpp), far points
//  * RealMulFrac / RealAccum helpers
#include "common.h"
#include "Timer.h"
#include "Record.h"
#include "ZoneCull.h"
#undef printf
#include <cstdio>
#include <cmath>
#include <cstring>
#ifdef GTA_NGAGE
void fx::OverflowTrap(const char *w) { std::printf("TRAP %s\n", w); }
static double D(Real r) { return r.raw / 65536.0; }
static double DW(Wide w) { return w.raw / 4294967296.0; }
#define R(x) (Real::FromRaw((int32)std::lround((x) * 65536.0)))
#else
static double D(float r) { return r; }
static double DW(float w) { return w; }
#define R(x) ((float)(x))
#endif
uint8 CRecordDataForChase::Status;
uint16 CRecordDataForGame::RecordingState;

// the platform clock the timer reads
#ifdef GTA_NGAGE
static uint32 gClock;
RwUInt32 RsTimer(void) { return gClock; }
#else
static double gClock;
double RsTimer(void) { return gClock; }
#endif
extern uint32 _nCyclesPerMS;
extern
#ifdef GTA_NGAGE
uint32
#else
double
#endif
oldPcTimer;

void FindSplinePathPositionFloat(Real *out, Real *spline, uint32 time, uint32 &marker);

int main(int argc, char **argv)
{
#ifndef GTA_NGAGE
	const bool smoothClock = argc == 2 && std::strcmp(argv[1], "--smooth-clock") == 0;
	double history[8] = {};
	int historyPos = 0;
	bool historyReady = false;
#endif
	// timer: start state as CTimer::Initialise leaves it (without DMAudio)
	_nCyclesPerMS = 0;
	CTimer::SetTimeScale(1.0f); CTimer::SetTimeStep(1.0f);
	CTimer::SetTimeInMilliseconds(1); CTimer::SetPreviousTimeInMilliseconds(0);
	CTimer::SetTimeInMillisecondsNonClipped(0); CTimer::SetFrameCounter(0);
	gClock = 1000; oldPcTimer = gClock;
	for(int f = 0; f < 3000; f++) {
		uint32 dt;
		if(f < 200) dt = (f % 2 == 0) ? 0 : ((f % 8 == 3) ? 15 : 16); // sub-tick frames
		else if(f < 600) dt = (f % 4 == 3) ? 15 : 16;   // the N-Gage 15.625 ms tick
		else if(f < 900) dt = 31 + (f % 2);               // 2 ticks per frame
		else if(f < 1200) dt = 47;                        // 3 ticks
		else if(f < 1300) dt = 120;                       // hitch (clamped)
		else if(f == 1300) dt = 9000;                     // long gap (the N-Gage clamps gaps above 10 s)
		else if(f == 2200) dt = 250;                      // smoothing threshold
		else if(f == 2201) dt = 251;                      // bypass threshold
		else dt = 16 + (f * 7) % 21;                      // jitter 16..36 ms
		if(f == 1500) CTimer::SetTimeScale(0.5f);       // slow motion
		if(f == 1800) CTimer::SetTimeScale(0.333f);
		if(f == 2100) CTimer::SetTimeScale(1.0f);
		if(f == 2400) CTimer::StartUserPause();
		if(f == 2500) CTimer::EndUserPause();
#ifndef GTA_NGAGE
		if(smoothClock && dt <= 250) {
			if(!historyReady) {
				for(int i = 0; i < 8; i++) history[i] = dt;
				historyReady = true;
			}
			history[historyPos] = dt;
			historyPos = (historyPos + 1) % 8;
			double sum = 0;
			for(int i = 0; i < 8; i++) sum += history[i];
			gClock += sum / 8.0;
		} else
#endif
			gClock += dt;
		CTimer::Update();
		std::printf("tms f%d %u\n", f, CTimer::GetTimeInMilliseconds());
		std::printf("tmsnc f%d %u\n", f, CTimer::GetTimeInMillisecondsNonClipped());
		std::printf("tstep f%d %.6f\n", f, D(CTimer::GetTimeStep()));
		std::printf("tstepnc f%d %.6f\n", f, D(CTimer::GetTimeStepNonClipped()));
		std::printf("tlogical f%d %u\n", f, CTimer::GetLogicalFrameCounter());
		std::printf("tpause f%d %u\n", f, CTimer::GetTimeInMillisecondsPauseMode());
		std::printf("tstepms f%d %u\n", f, CTimer::GetTimeStepInMilliseconds());
	}
	// cutscene clock: 3 minutes of non-clipped ms steps (as Process_FlyBy sums them)
	{
		RealAccum clock = RealAccumFromInt(0);
		Real steps[] = { R(1.0), R(0.9375), R(1.5625), R(0.78125), R(2.34375) };   // 20, 18.75, 31.25, 15.6, 46.9 ms
		for(int f = 0; f < 9000; f++) {
			CTimer::SetTimeStepNonClipped(steps[(f / 1000) % 5]);
			clock += CTimer::GetTimeStepNonClippedInMilliseconds();
			if(f % 250 == 0) std::printf("cutclock f%d %d\n", f, RealAccumToInt(clock));
		}
		std::printf("cutclock end %d\n", RealAccumToInt(clock));
	}
	// spline: numFrames, then per key: time(s), value, in-tangent, out-tangent
	{
		const int N = 12;
		Real spline[1 + 4 * N + 8];
		spline[0] = R(N);
		for(int k = 0; k < N; k++) {
			double t = k * 9.0;                       // keys every 9 s, last at 99 s
			spline[1 + 4*k] = R(t);
			spline[2 + 4*k] = R(40.0 + 30.0 * sin(k));
			spline[3 + 4*k] = R(40.0 + 30.0 * sin(k) - 5);
			spline[4 + 4*k] = R(40.0 + 30.0 * sin(k) + 5);
		}
		for(int i = 0; i < 8; i++) spline[1 + 4*N + i] = R(0.0);
		uint32 marker = 5;
		for(uint32 tm = 0; tm < 99000; tm += 437) {
			while(tm >= (uint32)RealMulToInt(spline[marker] - spline[1], 1000) && marker < 4*(N-1)+1) marker += 4;
			Real out;
			FindSplinePathPositionFloat(&out, spline, tm, marker);
			std::printf("spline t%u %.5f\n", tm, D(out));
		}
	}
	// cull zone distance squared, points up to 2,500 units away
	{
		CCullZone z;
		z.minx = R(-100); z.maxx = R(250); z.miny = R(30); z.maxy = R(400);
		double px[] = { 0, -300, 600, 2500, -2400, 120 }, py[] = { 50, -900, 2000, 410, 20, -1800 };
		for(int i = 0; i < 6; i++) for(int j = 0; j < 6; j++)
			std::printf("culld x%d y%d %.3f\n", i, j, DW(z.CalcDistToCullZoneSquared(R(px[i]), R(py[j]))));
	}
	return 0;
}
