// ngage.cpp - platform skeleton for the Nokia N-Gage (GTA_NGAGE), the same
// file for the device and its PC build (GTA_NGAGE_HOST):
//   shell      src/ngage/platform/ngshell.h  (Symbian: active scheduler +
//              CIdle frames; PC: SDL3) - one game-state step per frame
//   renderer   rd::RasterTarget for the librw backend (device: CNRenderer
//              on the window, PC: host NRenderer shown via ngshell_present)
//   sound      opened by sampman_ngage.cpp (ngaudio.h)
// The game loop of the other skeletons (skel/dc/dc.cpp main) is the
// state machine in Step(); unlike them it returns after every step so the
// Symbian active scheduler can run audio and window events in between.
#include "common.h"
#ifdef GTA_NGAGE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef GTA_NGAGE_HOST
#include <errno.h>
#endif
#include "rwcore.h"
#include "skeleton.h"
#include "platform.h"
#include "crossplatform.h"
#include "main.h"
#include "FileMgr.h"
#include "Text.h"
#include "Pad.h"
#include "Timer.h"
#include "DMAudio.h"
#include "ControllerConfig.h"
#include "Frontend.h"
#include "Game.h"
#include "CutsceneMgr.h"
#include "Streaming.h"
#include "Pools.h"
#include "PCSave.h"
#include "Sprite2d.h"
#include "Font.h"
#include "nr_target.h"
#include "NgScreens.h"
#include "PlayerInfo.h"
#include "timebars.h"
#include "NgPerf.h"
extern "C" {
#include "ngshell.h"
}
#ifdef GTA_NGAGE_HOST
#include "nr_target_host.h"
#else
namespace rd { bool OpenNgageTarget(void *nativeWindow, void *wsSession, void *screenDevice); void CloseNgageTarget(); }
#endif

// Game data folder. The device keeps it with the program, as N-Gage
// applications do: the folder gta3.exe was started from (ngshell_app_dir,
// normally E:\System\Apps\GTA3\, where the SIS installs the launcher, the
// executable and the data). The device starts in an undefined directory, so
// it changes there before the engine takes its root from the current
// directory (CFileMgr::Initialise). The PC build runs from the data folder.
#ifndef GTA_NGAGE_HOST
extern "C" int chdir(const char *path);	// ESTLIB (sys/unistd.h; see crossplatform.h for why it is not included)
#endif

// User files (gta3.set and the save games GTA3sf1.b ... GTA3sf8.b): on the
// phone's own drive, in the application's folder there, as Symbian
// applications keep their settings (C:\System\Apps\<App>\). The memory card
// can be changed while the phone is on; saves on C: stay with the phone.
// Created at start if missing. No trailing backslash: C_PcSave appends one.
#ifndef NGAGE_USER_FILES
#ifdef GTA_NGAGE_HOST
#define NGAGE_USER_FILES "userfiles"
#else
#define NGAGE_USER_FILES "C:\\System\\Apps\\GTA3"
#endif
#endif

#ifdef _WIN32
DWORD _dwOperatingSystemVersion = OS_WINXP;   // other classes test it (crossplatform.h: DWORD on Windows)
#else
long _dwOperatingSystemVersion = OS_WINXP;
#endif
RwUInt32 gGameState;

static psGlobalType PsGlobal;
static RwBool RwInitialised = FALSE;
static RwInt32 GcurSelVM = 0;
static rw::EngineOpenParams openParams;
static bool gQuitRequested;

// ---------------------------------------------------------------- ps*

RwUInt32 psTimer(void) { return ngshell_ms(); }

RwBool
psCameraBeginUpdate(RwCamera *camera)
{
	if(!RwCameraBeginUpdate(Scene.camera)) {
		RsEventHandler(rsACTIVATE, (void*)FALSE);
		return FALSE;
	}
	return TRUE;
}

void
psCameraShowRaster(RwCamera *camera)
{
	RwCameraShowRaster(camera, nil, rwRASTERFLIPDONTWAIT);
	// also loading screens, which are shown inside one long frame callback
	ngshell_keep_awake();
}
RwImage *psGrabScreen(RwCamera *) { return nil; }
void psMouseSetPos(RwV2d *) {}
// RenderWare allocations (librw: frames, atomics, animations, materials...)
// reclaim when the heap is full instead of returning nil, which the callers
// mostly do not survive (KERN-EXEC 3 after "anim.cpp: Couldn't allocate"):
// streamed models go first (Streaming.cpp), then cached collision planes.
extern "C" int ngage_reclaim_streaming(void);
#ifdef __SYMBIAN32__
extern "C" int ngage_reclaim_collision_plane(void);
#endif
// Bytes the RenderWare memory functions hold (device: usable cell sizes from
// User::AllocLen, O(1); always 0 on the PC). Streaming charges loads with it
// instead of walking the heap (ngshell_heap_allocated: ~14 ms a call on the
// device, two per load and one per frame cost 30-45 ms a frame).
extern "C" { int gNgRwHeapBytes; }
static void *
NgMalloc(size_t size)
{
	if(size == 0) return nil;
	void *p = malloc(size);
	while(p == nil && ngage_reclaim_streaming())
		p = malloc(size);
#ifdef __SYMBIAN32__
	while(p == nil && ngage_reclaim_collision_plane())
		p = malloc(size);
#endif
	if(p) gNgRwHeapBytes += ngshell_alloc_len(p);
#ifdef __SYMBIAN32__
	else{
		// worth a trace line: the next allocation outside RenderWare may not
		// survive a full heap
		char t[64];
		snprintf(t, sizeof(t), "heap: malloc of %u bytes failed", (unsigned)size);
		ngshell_debug(t);
	}
#endif
	return p;
}
static void
NgFree(void *mem)
{
	if(mem == nil) return;
	gNgRwHeapBytes -= ngshell_alloc_len(mem);
	free(mem);
}
static void *
NgRealloc(void *mem, size_t size)
{
	if(mem == nil) return NgMalloc(size);
	if(size == 0){ NgFree(mem); return nil; }
	int before = ngshell_alloc_len(mem);
	void *p = realloc(mem, size);
	while(p == nil && ngage_reclaim_streaming())
		p = realloc(mem, size);
	if(p) gNgRwHeapBytes += ngshell_alloc_len(p) - before;
	return p;
}
static void *
NgCalloc(size_t num, size_t size)
{
	void *p = NgMalloc(num * size);
	if(p) memset(p, 0, num * size);
	return p;
}
static RwMemoryFunctions ngMemoryFunctions = { NgMalloc, NgFree, NgRealloc, NgCalloc };
RwMemoryFunctions *psGetMemoryFunctions(void) { return &ngMemoryFunctions; }
RwBool psInstallFileSystem(void) { return TRUE; }
RwBool psNativeTextureSupport(void) { return TRUE; }
void _InputTranslateShiftKeyUpDown(RsKeyCodes *) {}
long _InputInitialiseMouse() { return 0; }
void _InputInitialiseJoys() {}
void HandleExit() { if(gQuitRequested) RsGlobal.quit = TRUE; }
const char *_psGetUserFilesFolder() { return NGAGE_USER_FILES; }
void
_psCreateFolder(const char *path)
{
#ifdef GTA_NGAGE_HOST
	(void)path;	// the PC build's userfiles folder comes with the data folder
#else
	int rc = ngshell_make_dir(path);
	if(rc != 0){
		char t[96];
		snprintf(t, sizeof(t), "user files: cannot create %s (Symbian error %d)", path, rc);
		ngshell_debug(t);
	}
#endif
}
RwBool IsForegroundApp() { return PsGlobal.focus; }

void
InitialiseLanguage()
{
	CMenuManager::m_PrefsLanguage = CMenuManager::LANGUAGE_AMERICAN;
	CGame::nastyGame = true;
	CMenuManager::m_PrefsAllowNastyGame = true;
	TheText.Unload();
	TheText.Load();
}

RwBool
psInitialize(void)
{
	RsGlobal.ps = &PsGlobal;
	PsGlobal.focus = TRUE;
	CFileMgr::Initialise();
	CPad::Initialise();
	CPad::GetPad(0)->Mode = 0;
	_psCreateFolder(_psGetUserFilesFolder());	// C:\System\Apps\GTA3 on a first start
	C_PcSave::SetSaveDirectory(_psGetUserFilesFolder());
	InitialiseLanguage();
	FrontEndMenuManager.LoadSettings();
	gGameState = GS_START_UP;
	return TRUE;
}

void psTerminate(void) {}

// One video mode: the screen.
static RwChar *gVideoModes[2];
static RwChar gVideoModeName[32];
RwInt32 _psGetNumVideModes() { return 1; }
RwChar **
_psGetVideoModeList()
{
	RwVideoMode vm;
	RwEngineGetVideoModeInfo(&vm, 0);
	snprintf(gVideoModeName, sizeof(gVideoModeName), "%d X %d X %d", vm.width, vm.height, vm.depth);
	gVideoModes[0] = gVideoModeName;
	gVideoModes[1] = nil;
	return gVideoModes;
}
void _psSelectScreenVM(RwInt32) {}
RwBool _psSetVideoMode(RwInt32, RwInt32) { return TRUE; }

RwBool
psSelectDevice()
{
	if(!RwEngineSetSubSystem(0) || !RwEngineSetVideoMode(GcurSelVM)) return FALSE;
	RwVideoMode vm;
	RwEngineGetVideoModeInfo(&vm, GcurSelVM);
	RsGlobal.maximumWidth = RsGlobal.width = vm.width;
	RsGlobal.maximumHeight = RsGlobal.height = vm.height;
	FrontEndMenuManager.m_nPrefsVideoMode = FrontEndMenuManager.m_nDisplayVideoMode = GcurSelVM;
	return TRUE;
}

// ---------------------------------------------------------------- autotest
#ifdef NGAGE_AUTOTEST
// GTA3_AUTOTEST (profiling builds, with GTA3_AUTOSTART and GTA3_PERF): the
// same run every time, to compare builds in the emulator, where the frame
// times mean little but heap, streaming, reads and triangles are the
// device's. 5 s after the game starts the player is put on a car path node
// of Portland, runs ahead for 3 s and in a circle for 5 s (the view turns
// all the way round), then the next node; after the last one "perf total"
// sums the run up and the game quits ("autotest done" in trace.txt).
#include "PathFind.h"
#include "World.h"
#include "PlayerPed.h"
enum { kAtStops = 12, kAtStartMs = 5000, kAtStopMs = 8000, kAtAheadMs = 3000 };
static int gAtStop = -1;
static uint32 gAtStartMs, gAtStopMs;

static bool
AtPortland(CPathNode &node)
{
	CVector &p = node.GetPosition();
	return p.x > Real(700) && p.y > Real(-1500) && p.y < Real(500);
}

// The last frame drawn (the back buffer, 0x0RGB) as shot_NN.bmp in the game
// folder: to look at what a build draws without watching the emulator.
extern "C" uint16 *ngage_text_target(int *width, int *height, int *stride);	// rwngage.cpp
static void
AutotestShot(int n)
{
	int w, h, stride;
	uint16 *px = ngage_text_target(&w, &h, &stride);
	if(px == nil) return;
	char name[300];
#ifdef GTA_NGAGE_HOST
	snprintf(name, sizeof(name), "shot_%02d.bmp", n);
#else
	snprintf(name, sizeof(name), "%sshot_%02d.bmp", ngshell_app_dir(), n);
#endif
	FILE *f = fopen(name, "wb");
	if(f == nil) return;
	int rowBytes = (w * 3 + 3) & ~3;
	uint32 size = 54 + rowBytes * h;
	uint8 hdr[54] = { 'B', 'M' };
	#define PUT32(o, v) (hdr[o] = (uint8)(v), hdr[o+1] = (uint8)((v) >> 8), hdr[o+2] = (uint8)((v) >> 16), hdr[o+3] = (uint8)((v) >> 24))
	PUT32(2, size); PUT32(10, 54); PUT32(14, 40); PUT32(18, w); PUT32(22, h);
	hdr[26] = 1; hdr[28] = 24; PUT32(34, rowBytes * h);
	#undef PUT32
	fwrite(hdr, 1, 54, f);
	uint8 row[176 * 3 + 4];
	if(w > 176) w = 176;
	for(int y = h - 1; y >= 0; y--){
		memset(row, 0, sizeof(row));
		for(int x = 0; x < w; x++){
			uint16 p = px[y * stride + x];
			row[x*3+0] = (uint8)((p & 15) * 17);
			row[x*3+1] = (uint8)((p >> 4 & 15) * 17);
			row[x*3+2] = (uint8)((p >> 8 & 15) * 17);
		}
		fwrite(row, 1, rowBytes, f);
	}
	fclose(f);
}

// autotest_mhz.txt in the game folder (e.g. "104"): the tour runs at that CPU
// clock instead of the saved Options > Performance one, for A/B runs of one
// build. Not saved to gta3.set.
extern "C" int ngshell_set_cpu_clock(int mhz);
static void
AutotestClock(void)
{
	char name[300];
#ifdef GTA_NGAGE_HOST
	snprintf(name, sizeof(name), "autotest_mhz.txt");
#else
	snprintf(name, sizeof(name), "%sautotest_mhz.txt", ngshell_app_dir());
#endif
	FILE *f = fopen(name, "rb");
	if(f == nil) return;
	char text[16] = { 0 };
	fread(text, 1, sizeof(text) - 1, f);
	fclose(f);
	int mhz = atoi(text);
	char line[64];
	snprintf(line, sizeof(line), "autotest: CPU clock %d MHz (autotest_mhz.txt)", mhz);
	ngshell_debug(line);
	if(mhz > 0){
		gNgPrefsCpuClock = (uint8)mhz;
		ngshell_set_cpu_clock(mhz);
	}
}

// once per frame, before the game state step: moves to the next stop
static void
AutotestStep(void)
{
	if(gGameState != GS_PLAYING_GAME || FrontEndMenuManager.m_bMenuActive || FindPlayerPed() == nil)
		return;
	uint32 now = CTimer::GetTimeInMilliseconds();
	if(gAtStop < 0){
		if(gAtStartMs == 0){
			gAtStartMs = now == 0 ? 1 : now;
			AutotestClock();
		}
		if(now - gAtStartMs < kAtStartMs) return;
		gAtStop = 0;
	}else if(now - gAtStopMs < kAtStopMs)
		return;
	char line[300];
	if(gAtStop > 0 && gAtStop <= kAtStops)
		AutotestShot(gAtStop - 1);	// the view at the end of the stop just done
	if(gAtStop >= kAtStops){
		if(gAtStop == kAtStops){
			NgPerfTotals(line, sizeof(line));
			ngshell_debug(line);
			NgPerfPools(line, sizeof(line));
			ngshell_debug(line);
			ngshell_debug("autotest done");
			gAtStop++;
		}
		RsGlobal.quit = TRUE;
		return;
	}
	int count = 0;
	for(int i = 0; i < ThePaths.m_numCarPathNodes; i++)
		if(AtPortland(ThePaths.m_pathNodes[i])) count++;
	int want = count * gAtStop / kAtStops + count / (2 * kAtStops);
	for(int i = 0; i < ThePaths.m_numCarPathNodes; i++){
		if(!AtPortland(ThePaths.m_pathNodes[i]) || want-- > 0) continue;
		CVector p = ThePaths.m_pathNodes[i].GetPosition();
		bool found = false;
		Real z = CWorld::FindGroundZFor3DCoord(p.x, p.y, p.z + Real(20), &found);
		if(found) p.z = z;
		p.z += Real(1);
		if(gAtStop == kAtStops / 2){
			extern void NgStreamDumpLoaded(void);
			NgStreamDumpLoaded();	// what streaming holds half way
			extern void NgCollisionCensus(const char *when);
			NgCollisionCensus("half way");
		}
		FindPlayerPed()->Teleport(p);
		snprintf(line, sizeof(line), "autotest stop %d: node %d at %d %d %d", gAtStop, i, p.x.ToInt(), p.y.ToInt(), p.z.ToInt());
		ngshell_debug(line);
		break;
	}
	gAtStop++;
	gAtStopMs = now;
}

// the keys the tour holds: sprint ahead, then sprint in a circle
static uint32
AutotestKeys(void)
{
	if(gAtStop <= 0 || gAtStop > kAtStops || gGameState != GS_PLAYING_GAME) return 0;
	uint32 k = (1u << NGS_KEY_UP) | (1u << NGS_KEY_SELECT);
	if(CTimer::GetTimeInMilliseconds() - gAtStopMs >= kAtAheadMs) k |= 1u << NGS_KEY_LEFT;
	return k;
}
#else
static inline void AutotestStep(void) {}
static inline uint32 AutotestKeys(void) { return 0; }
#endif

// ---------------------------------------------------------------- input
// N-Gage keys -> PS2-style pad (CPad's PC path reconciles PCTempJoyState):
//   joystick = left stick + d-pad    joystick press = Circle (fire)
//   5 = Cross (accelerate/sprint/OK) 7 = Square (brake/jump)
//   on foot, playing: 5 = Circle (punch/fire), joystick press = Cross (sprint)
//   4 = Triangle (enter/exit, back)  6 = R1 (handbrake/target)
//   1 = L1 (horn/action)             3 = R2,  9 = L2 (look)
//   8 = Select (camera; not in vehicles with Options > Performance > Car camera TOP-DOWN)
//                                    2 = right stick up (radio), 0 = down
//   soft left = Start (pause menu)   soft right = Select, * = L2, # = R2
static inline bool Held(uint32 keys, ngshell_key k) { return (keys >> k) & 1; }

// Keys pressed since the last CapturePad: a tap that starts and ends between
// two pad reads still counts as held for one read. The pad is read once per
// logic step, which with GTA3_LOGIC_HZ (NgFixedStep.h) can be 100 ms apart.
static uint32 gKeysPressed;
// per perf window (NgPerf.cpp): key presses, and the largest set of keys
// held together, to tell whether the phone reports simultaneous keys
uint32 gNgKeysMostAtOnce, gNgKeyPresses;

static int
KeyCount(uint32 k)
{
	int n = 0;
	for(; k; k &= k - 1) n++;
	return n;
}

void
CapturePad(RwInt32 padID)
{
	if(padID != 0) return;
	CPad *pad = CPad::GetPad(0);
	uint32 k = PsGlobal.focus ? ngshell_keys() | gKeysPressed | AutotestKeys() : 0;
	uint32 pressed = PsGlobal.focus ? gKeysPressed : 0;	// went down since the last frame
	gKeysPressed = 0;
	uint32 held = PsGlobal.focus ? ngshell_keys() | AutotestKeys() : 0;
	if(KeyCount(held) > KeyCount(gNgKeysMostAtOnce))
		gNgKeysMostAtOnce = held;
	CControllerState &s = pad->PCTempJoyState;
	int16 x = Held(k, NGS_KEY_LEFT) ? -128 : Held(k, NGS_KEY_RIGHT) ? 127 : 0;
	int16 y = Held(k, NGS_KEY_UP) ? -128 : Held(k, NGS_KEY_DOWN) ? 127 : 0;
	if(x) s.LeftStickX = x;
	if(y) s.LeftStickY = y;
	s.DPadLeft |= Held(k, NGS_KEY_LEFT) ? 255 : 0;
	s.DPadRight |= Held(k, NGS_KEY_RIGHT) ? 255 : 0;
	s.DPadUp |= Held(k, NGS_KEY_UP) ? 255 : 0;
	s.DPadDown |= Held(k, NGS_KEY_DOWN) ? 255 : 0;
	// On foot 5 punches and fires, and the joystick press sprints: fire on
	// the joystick press was awkward. In vehicles (5 accelerates), menus,
	// cutscenes and whenever the game holds the controls (5 = Cross skips
	// cutscenes and mission waits) the keys stay as above.
	bool onFoot = gGameState == GS_PLAYING_GAME && !FrontEndMenuManager.m_bMenuActive &&
	              !pad->ArePlayerControlsDisabled() && FindPlayerPed() && FindPlayerVehicle() == nil;
	ngshell_key fireKey = onFoot ? NGS_KEY_5 : NGS_KEY_SELECT;
	ngshell_key crossKey = onFoot ? NGS_KEY_SELECT : NGS_KEY_5;
	s.Circle |= Held(k, fireKey) ? 255 : 0;
	s.Cross |= Held(k, crossKey) ? 255 : 0;
	s.Square |= Held(k, NGS_KEY_7) ? 255 : 0;
	s.Triangle |= Held(k, NGS_KEY_4) || Held(k, NGS_KEY_CLEAR) ? 255 : 0;
	s.RightShoulder1 |= Held(k, NGS_KEY_6) ? 255 : 0;
	s.LeftShoulder1 |= Held(k, NGS_KEY_1) ? 255 : 0;
	s.RightShoulder2 |= Held(k, NGS_KEY_3) || Held(k, NGS_KEY_HASH) ? 255 : 0;
	s.LeftShoulder2 |= Held(k, NGS_KEY_9) || Held(k, NGS_KEY_STAR) ? 255 : 0;
	// Options > Performance > Car camera TOP-DOWN: vehicles have one camera,
	// so the camera key (8) does nothing while driving. While driving the
	// right soft key switches that setting (top-down / behind) and saves it.
	bool driving = gGameState == GS_PLAYING_GAME && !FrontEndMenuManager.m_bMenuActive && FindPlayerVehicle() != nil;
	if(driving){
		if(Held(pressed, NGS_KEY_SOFTRIGHT) && !pad->ArePlayerControlsDisabled()){
			gNgPrefsCarTopDown = !gNgPrefsCarTopDown;
			FrontEndMenuManager.SaveSettings();
		}
		if(!gNgPrefsCarTopDown)
			s.Select |= Held(k, NGS_KEY_8) ? 255 : 0;
	}else
		s.Select |= Held(k, NGS_KEY_8) || Held(k, NGS_KEY_SOFTRIGHT) ? 255 : 0;
	s.Start |= Held(k, NGS_KEY_SOFTLEFT) ? 255 : 0;
	if(Held(k, NGS_KEY_2)) s.RightStickY = -128;
	if(Held(k, NGS_KEY_0)) s.RightStickY = 127;
}

static void
HandleEvents(void)
{
	ngshell_event e;
	while(ngshell_poll(&e)) {
		if(e.type == NGS_EVENT_KEY_DOWN && e.key){
			gKeysPressed |= 1u << e.key;
			gNgKeyPresses++;
		}
		else if(e.type == NGS_EVENT_FOCUS_LOST) {
			gKeysPressed = 0;
			PsGlobal.focus = FALSE;
			if(RwInitialised) RsEventHandler(rsACTIVATE, (void*)FALSE);
		} else if(e.type == NGS_EVENT_FOCUS_GAINED) {
			PsGlobal.focus = TRUE;
			if(RwInitialised) RsEventHandler(rsACTIVATE, (void*)TRUE);
		}
	}
}

// ---------------------------------------------------------------- shell callbacks

#ifdef GTA_NGAGE_HOST
static host::HostTarget gHostTarget;
static void PresentHost(const std::uint16_t *px, void *) { ngshell_present(px, host::NRenderer::Width, host::NRenderer::Height); }
#endif

#ifdef GTA_NGAGE_HOST
// The PC build runs from the baked data folder (bake_all.py output, e.g.
// out/ngage-data): the folder given as the first argument or in GTA3_DATA,
// otherwise the current directory (an IDE usually starts in the build folder).
#include <stdlib.h>	// getenv, _Exit
#ifdef _WIN32
#include <direct.h>
#define HostChdir _chdir
#else
#include <unistd.h>
#define HostChdir chdir
#endif
static const char *gHostDataDir;

static bool
HostFindData(void)
{
	if(gHostDataDir == nil) gHostDataDir = getenv("GTA3_DATA");
	if(gHostDataDir && HostChdir(gHostDataDir) != 0) {
		fprintf(stderr, "gta3: cannot change to the data folder %s\n", gHostDataDir);
		return false;
	}
	FILE *f = fopen("models/gta3.dir", "rb");
	if(f == nil) {
		fprintf(stderr, "gta3: no game data in this folder (models/gta3.dir missing).\n"
		                "Run from the baked data folder (tools/ngage/bake/bake_all.py output, e.g. out/ngage-data),\n"
		                "pass that folder as the first argument or set GTA3_DATA.\n");
		return false;
	}
	fclose(f);
	return true;
}
#endif

static bool gOpened;	// Close runs even when Open failed: only shut down what started

static int
Open(const ngshell_info *info, void *)
{
#ifdef GTA_NGAGE_HOST
	if(!HostFindData()) return -1;
#endif
	PsGlobal.window = info->native_window;
#ifndef GTA_NGAGE_HOST
	const char *dataDir = ngshell_app_dir();
	if(chdir(dataDir) != 0) {
		int error = errno;
		ngshell_error("Cannot open data folder", dataDir, error);
		return -1;
	}
	FILE *f = fcaseopen("models\\gta3.dir", "rb");
	if(f == nil) {
		int error = errno;
		ngshell_error("Cannot open models\\gta3.dir", dataDir, error);
		return -1;
	}
	fclose(f);
#endif
#ifdef GTA_NGAGE_HOST
	gHostTarget.OnPresent(PresentHost, nil);
	rd::SetRasterTarget(&gHostTarget);
#else
	if(!rd::OpenNgageTarget(info->native_window, info->ws_session, info->screen_device)) return -1;
#endif
	openParams.window = info->native_window;
	if(RsEventHandler(rsINITIALIZE, nil) == rsEVENTERROR) return -1;
	ControlsManager.MakeControllerActionsBlank();
	ControlsManager.InitDefaultControlConfiguration();
	if(RsEventHandler(rsRWINITIALIZE, &openParams) == rsEVENTERROR) {
		RsEventHandler(rsTERMINATE, nil);
		return -1;
	}
	CPad::GetPad(0)->Clear(true);
	CPad::GetPad(1)->Clear(true);
	RwRect r = { 0, 0, RsGlobal.maximumWidth, RsGlobal.maximumHeight };
	RsEventHandler(rsCAMERASIZE, &r);
	CFileMgr::SetDirMyDocuments();
	int32 set = CFileMgr::OpenFile("gta3.set", "r");
	if(set) {
		ControlsManager.LoadSettings(set);
		CFileMgr::CloseFile(set);
	}
	CFileMgr::SetDir("");
	RwInitialised = TRUE;
	gOpened = true;
	return 0;
}

// After the game loop of the other skeletons ends (quit, restart or load).
// Returns false to quit.
static bool
Restart(void)
{
	RwInitialised = FALSE;
	FrontEndMenuManager.UnloadTextures();
	if(!FrontEndMenuManager.m_bWantToRestart) return false;
	CPad::ResetCheats();
	CPad::StopPadsShaking();
	DMAudio.ChangeMusicMode(MUSICMODE_DISABLE);
	CTimer::Stop();
	if(FrontEndMenuManager.m_bWantToLoad) {
		CGame::ShutDownForRestart();
		CGame::InitialiseWhenRestarting();
		DMAudio.ChangeMusicMode(MUSICMODE_GAME);
		LoadSplash(GetLevelSplashScreen(CGame::currLevel));
		FrontEndMenuManager.m_bWantToLoad = false;
	} else {
		if(gGameState == GS_PLAYING_GAME) CGame::ShutDown();
		CTimer::Stop();
		gGameState = FrontEndMenuManager.m_bFirstTime ? GS_INIT_FRONTEND : GS_INIT_PLAYING_GAME;
	}
	FrontEndMenuManager.m_bFirstTime = false;
	FrontEndMenuManager.m_bWantToRestart = false;
	RwInitialised = TRUE;
	return true;
}

// The N-Gage boot splash: screens\boot.ngs (bake_screens.py), shown before
// the first loading screen for NGAGE_BOOT_SPLASH_MS and at least
// NGAGE_BOOT_SPLASH_FRAMES frames (the first frames after start-up may not
// reach the screen yet), fading in and out. A key pressed while it shows
// skips it; one already held at start (the key that launched the game)
// does not. Without the file the game starts as before. Both cases go to
// the trace.
#define NGAGE_BOOT_SPLASH_MS 3000
#define NGAGE_BOOT_SPLASH_FRAMES 30
#define NGAGE_BOOT_FADE_MS 300

static void
BootTrace(const char *text)
{
#ifdef __SYMBIAN32__
	ngshell_debug(text);
#else
	fprintf(stderr, "gta3: %s\n", text);
#endif
}

static bool
BootSplash(void)
{
	static bool done;
	static uint32 start, heldAtStart, frames;
	if(done) return false;
	if(start == 0) {
		if(!NgScreenAvailable("boot")) {
			BootTrace("boot splash: no screens\\boot.ngs");
			done = true;
			return false;
		}
		start = ngshell_ms() | 1;
		heldAtStart = ngshell_keys();
	}
	uint32 t = ngshell_ms() - start;
	uint32 keys = ngshell_keys();
	heldAtStart &= keys;	// released keys count again when pressed anew
	bool skipped = t > NGAGE_BOOT_FADE_MS && (keys & ~heldAtStart) != 0;
	if((t >= NGAGE_BOOT_SPLASH_MS && frames >= NGAGE_BOOT_SPLASH_FRAMES) || skipped) {
		char line[96];
		snprintf(line, sizeof(line), "boot splash: shown %u ms, %u frames%s",
		         (unsigned)t, (unsigned)frames, skipped ? ", skipped by a key" : "");
		BootTrace(line);
		done = true;
		NgScreenFreeUnbound();	// the boot image is not bound: its 37 KB go now
		return false;
	}
	uint32 left = t < NGAGE_BOOT_SPLASH_MS ? NGAGE_BOOT_SPLASH_MS - t : 0;
	uint32 fade = Min(t, left);
	uint8 level = fade >= NGAGE_BOOT_FADE_MS ? 255 : (uint8)(fade * 255 / NGAGE_BOOT_FADE_MS);
	if(frames < NGAGE_BOOT_SPLASH_FRAMES && left < NGAGE_BOOT_FADE_MS)
		level = 255;	// still short of its frames: stays up, no fade-out
	if(DoRWStuffStartOfFrame(0, 0, 0, 0, 0, 0, 255)) {
		if(!NgScreenDraw("boot", CRGBA(level, level, level, 255)) && frames == 0)
			BootTrace("boot splash: screens\\boot.ngs could not be drawn");
		DoRWStuffEndOfFrame();
		frames++;
	}
	return true;
}

static void
StepGameState(void)
{
	switch(gGameState) {
	case GS_START_UP:
		if(BootSplash()) break;
	case GS_INIT_LOGO_MPEG:
	case GS_LOGO_MPEG:
	case GS_INIT_INTRO_MPEG:
	case GS_INTRO_MPEG:
		gGameState = GS_INIT_ONCE;   // movies are not shipped on the N-Gage
		break;
	case GS_INIT_ONCE:
		LoadingScreen(nil, nil, "loadsc0");
		if(!CGame::InitialiseOnceAfterRW()) RsGlobal.quit = TRUE;
		gGameState = GS_INIT_FRONTEND;
		break;
	case GS_INIT_FRONTEND:
#ifdef NGAGE_AUTOSTART
		// test builds (GTA3_AUTOSTART): straight into a new game, no menu
		gGameState = GS_INIT_PLAYING_GAME;
		break;
#endif
		LoadingScreen(nil, nil, "loadsc0");
		FrontEndMenuManager.m_bGameNotLoaded = true;
		CMenuManager::m_bStartUpFrontEndRequested = true;
		gGameState = GS_FRONTEND;
		break;
	case GS_FRONTEND:
		if(PsGlobal.focus) RsEventHandler(rsFRONTENDIDLE, nil);
		if(!FrontEndMenuManager.m_bMenuActive || FrontEndMenuManager.m_bWantToLoad)
			gGameState = GS_INIT_PLAYING_GAME;
		if(FrontEndMenuManager.m_bWantToLoad) {
			InitialiseGame();
			FrontEndMenuManager.m_bGameNotLoaded = false;
			gGameState = GS_PLAYING_GAME;
		}
		break;
	case GS_INIT_PLAYING_GAME:
		InitialiseGame();
		FrontEndMenuManager.m_bGameNotLoaded = false;
		gGameState = GS_PLAYING_GAME;
		break;
	case GS_PLAYING_GAME:
		if(PsGlobal.focus) RsEventHandler(rsIDLE, (void*)TRUE);
		break;
	}
}

#if defined(__SYMBIAN32__) && defined(NGAGE_TRACE_VERBOSE)
// one line every 5 s: shows where a run stands without step-by-step traces
static void
Heartbeat(void)
{
	static uint32 last;
	uint32 now = ngshell_ms();
	if(now - last < 5000) return;
	last = now;
	char label[160];
	snprintf(label, sizeof(label), "t=%us state=%d frame=%u cutscene=%d streaming=%uK objects=%d peds=%d cars=%d",
		(unsigned)(now / 1000), (int)gGameState, (unsigned)CTimer::GetFrameCounter(),
		(int)CCutsceneMgr::IsRunning(), (unsigned)(CStreaming::ms_memoryUsed / 1024),
		CPools::GetObjectPool()->GetNoOfUsedSpaces(), CPools::GetPedPool()->GetNoOfUsedSpaces(),
		CPools::GetVehiclePool()->GetNoOfUsedSpaces());
	ngshell_heap_debug(label);
	// once, when the heap gets tight: what streaming holds
	static bool dumped;
	extern void NgStreamDumpLoaded(void);
	if(!dumped && ngshell_heap_allocated() > 8 * 1024 * 1024 && gGameState == GS_PLAYING_GAME) {
		dumped = true;
		NgStreamDumpLoaded();
	}
}
#endif

static int
Frame(void *)
{
#if defined(__SYMBIAN32__) && defined(NGAGE_TRACE_VERBOSE)
	Heartbeat();
#endif
	tbStartTimer(0, "Events");	// before the frame's tbInit: counts for the frame ending there
	HandleEvents();
	tbEndTimer("Events");
	AutotestStep();
	if(!RsGlobal.quit && !FrontEndMenuManager.m_bWantToRestart)
		StepGameState();
	if(RsGlobal.quit || FrontEndMenuManager.m_bWantToRestart)
		if(!Restart()) return 0;
	return 1;
}

static void
Close(void *)
{
	if(!gOpened) {
#ifndef GTA_NGAGE_HOST
		rd::CloseNgageTarget();	// may have opened before a later step failed
#endif
		return;
	}
	if(gGameState == GS_PLAYING_GAME) CGame::ShutDown();
	// as skel/win/win.cpp: sound goes while the platform is still up (the
	// global AudioManager's destructor would otherwise reach a closed output)
	DMAudio.Terminate();
	// sprites in global objects (frontend, splash) must go before RenderWare does:
	// their destructors run after Close and would free textures of a closed engine
	FrontEndMenuManager.UnloadTextures();
	DestroySplashScreen();
	CTimer::Stop();
	RsEventHandler(rsRWTERMINATE, nil);
	RsEventHandler(rsTERMINATE, nil);
#ifdef GTA_NGAGE_HOST
	rd::SetRasterTarget(nil);
#else
	rd::CloseNgageTarget();
#endif
}

#if defined(GTA_NGAGE_HOST) && defined(_MSC_VER) && defined(_DEBUG)
#include <crtdbg.h>
#endif

int
main(int argc, char *argv[])
{
#if defined(GTA_NGAGE_HOST) && defined(_MSC_VER) && defined(_DEBUG)
	// GTA3_HEAPCHECK=1: the debug CRT validates the whole heap on every
	// allocation and free (slow), so a heap corruption is reported right
	// after the code that caused it, not when the damaged block is freed
	if(getenv("GTA3_HEAPCHECK"))
		_CrtSetDbgFlag(_CrtSetDbgFlag(_CRTDBG_REPORT_FLAG) | _CRTDBG_CHECK_ALWAYS_DF);
#endif
	for(int i = 1; i < argc; i++) {
#ifdef GTA_NGAGE_HOST
		if(argv[i][0] != '-' && gHostDataDir == nil) { gHostDataDir = argv[i]; continue; }	// data folder
#endif
		RsEventHandler(rsPREINITCOMMANDLINE, argv[i]);
	}
	int rc = ngshell_run(Open, Frame, Close, nil);
#ifdef GTA_NGAGE_HOST
	// the game never started (no data): skip the engine's global destructors
	if(!gOpened) _Exit(1);
#endif
	return rc;
}

#endif // GTA_NGAGE

// Version text on the frontend (Frontend.cpp; skel/dc/dc.cpp has the Dreamcast one)
#ifdef GIT_VERSION
#define NGAGE_VERSION_TAG "gta3-ngage " GIT_VERSION
#else
#define NGAGE_VERSION_TAG "gta3-ngage " __DATE__
#endif
extern "C" const char *getExecutableTag() { return NGAGE_VERSION_TAG; }

// MSVC has no strcasecmp; common.h declares it and the Windows skeleton
// (skel/win/win.cpp) defines it - this skeleton replaces that one
#if defined(_MSC_VER)
#include <string.h>
int strcasecmp(const char *str1, const char *str2)
{
	return _strcmpi(str1, str2);
}
#endif
