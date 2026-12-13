// NgPerf.h - N-Gage performance: the Options > Performance settings, the FPS
// counter, and the performance counter of the build option GTA3_PERF
// (-> NGAGE_PERF).
//
// Options > Performance (Frontend.cpp, saved in gta3.set): CPU clock,
// effects, 3D resolution, traffic, car camera and the FPS counter. The game
// reads the gNgPrefs* values each frame, so a change shows at once. None of
// them writes a trace: trace.txt exists only in GTA3_TRACE builds, whatever
// the menu says, and the FPS row only draws on screen.
//
// GTA3_PERF adds, every 2 s, a breakdown of where the frame time goes, in
// trace.txt on the device (stderr on the PC); the tbStartTimer / tbEndTimer
// markers of timebars.h feed it. Without NGAGE_PERF that is compiled out;
// the FPS counter stays (Options > Performance > FPS).
#pragma once

#ifdef GTA_NGAGE
// Effects: OFF draws none, LOW the ones that tell the player something,
// HIGH all of them.
enum { NG_FX_OFF, NG_FX_LOW, NG_FX_HIGH, NG_FX_LEVELS };
#define NG_FX_LEVEL_PARTICLES     NG_FX_LOW    // fire, smoke, explosions, sparks
#define NG_FX_LEVEL_SPECIAL_FX    NG_FX_LOW    // bullet traces, bright lights
#define NG_FX_LEVEL_CORONAS       NG_FX_LOW    // headlights, street and pickup lights
#define NG_FX_LEVEL_SKIDMARKS     NG_FX_HIGH
#define NG_FX_LEVEL_RAIN          NG_FX_HIGH
#define NG_FX_LEVEL_GLASS         NG_FX_HIGH
#define NG_FX_LEVEL_AMBIENT       NG_FX_HIGH   // rubbish, antennas, moving things
#define NG_FX_LEVEL_FOG           NG_FX_HIGH
#define NG_FX_LEVEL_WATER_CANNONS NG_FX_HIGH
#define NG_FX_LEVEL_CLOUDS        NG_FX_HIGH
#define NG_FX_LEVEL_REFLECTIONS   NG_FX_HIGH
#define NG_FX_LEVEL_MOTION_BLUR   NG_FX_HIGH
#define NG_DRAW_FX(effect) (gNgPrefsEffects >= NG_FX_LEVEL_##effect)

extern uint8 gNgPrefsCpuClock;     // MHz: Classic 104 / 130 / 147, QD 104 / 123
extern uint8 gNgPrefsEffects;      // NG_FX_*
extern uint8 gNgPrefsHalfRes;      // 1: sky and 3D at 88x104, doubled (rwngage.cpp)
extern uint8 gNgPrefsTrafficLow;   // 1: at most 2 random peds and 2 cars
extern uint8 gNgPrefsCarTopDown;   // 1: vehicles always use the top-down camera
extern uint8 gNgPrefsShowFps;      // 1: FPS counter in game
void NgApplyTraffic(void);         // gNgPrefsTrafficLow -> the population caps

void NgFpsFrame(void);             // once per frame, at its start (tbInit)
void NgFpsDraw(void);              // in game, after the fade
#else
#define NG_DRAW_FX(effect) true
#endif

#ifdef NGAGE_PERF
void NgPerfFrame(void);               // once per frame, at its start
void NgPerfBegin(const char *name);   // tbStartTimer
void NgPerfEnd(const char *name);     // tbEndTimer
void NgPerfTotals(char *out, int size); // "perf total: ..." since the start
void NgPerfPools(char *out, int size);  // "perf pools: ..." peaks since the start
#endif
