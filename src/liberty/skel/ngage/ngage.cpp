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
extern "C" {
#include "ngshell.h"
#include "ng_region.h"
}
#ifdef GTA_NGAGE_HOST
#include "nr_target_host.h"
#else
namespace rd { bool OpenNgageTarget(void *nativeWindow, void *wsSession, void *screenDevice); void CloseNgageTarget(); }
#endif

// Game data folder: the PC build runs from it; the device starts in an
// undefined directory, so it changes there before the engine takes its
// root from the current directory (CFileMgr::Initialise).
#ifndef NGAGE_DATA_DIR
#define NGAGE_DATA_DIR "E:\\gta3\\"
#endif
#ifndef GTA_NGAGE_HOST
extern "C" int chdir(const char *path);	// ESTLIB (sys/unistd.h; see crossplatform.h for why it is not included)
#endif

#ifndef NGAGE_USER_FILES
#ifdef GTA_NGAGE_HOST
#define NGAGE_USER_FILES "userfiles"
#else
#define NGAGE_USER_FILES "E:\\gta3\\userfiles"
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

void psCameraShowRaster(RwCamera *camera) { RwCameraShowRaster(camera, nil, rwRASTERFLIPDONTWAIT); }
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
static void *
NgHeapAlloc(size_t size)
{
	if(size == 0) return nil;
	void *p = malloc(size);
	while(p == nil && ngage_reclaim_streaming())
		p = malloc(size);
#ifdef __SYMBIAN32__
	while(p == nil && ngage_reclaim_collision_plane())
		p = malloc(size);
#endif
	return p;
}

// Streamed models and texture dictionaries: everything allocated while one is
// converted comes from its own region (ng_region.h), one heap cell that goes
// back as a whole when the object is unloaded. Streaming.cpp opens and closes
// the session (NgStreamRegionBegin/End) around each conversion.
static void *ngRegionTable[1536];
static NgRegions ngRegions;
static bool ngRegionsReady;
static NgRegions &
Regions(void)
{
	if(!ngRegionsReady){
		ngRegions.Init(ngRegionTable, (int)(sizeof(ngRegionTable) / sizeof(ngRegionTable[0])), NgHeapAlloc, free);
		ngRegionsReady = true;
	}
	return ngRegions;
}
void NgStreamRegionBegin(uint32 firstBytes, uint32 chunkBytes) { Regions().Begin(firstBytes, chunkBytes); }
uint32 NgStreamRegionEnd(void) { return Regions().End(); }
int NgStreamRegionCount(void) { return Regions().Count(); }
uint32 NgStreamRegionBytes(void) { return Regions().Bytes(); }

static void *
NgMalloc(size_t size)
{
	if(size == 0) return nil;
	if(ngRegionsReady && ngRegions.Active()){
		void *p = ngRegions.Alloc(size);
		if(p) return p;
	}
	return NgHeapAlloc(size);
}
static void
NgFree(void *mem)
{
	if(mem == nil) return;
	if(ngRegionsReady && ngRegions.Free(mem)) return;
	free(mem);
}
static void *
NgRealloc(void *mem, size_t size)
{
	size_t old;
	if(mem && ngRegionsReady && ngRegions.BlockSize(mem, old)){
		// a region block: in place when it is the last one, else moved
		if(size == 0){ NgFree(mem); return nil; }
		if(ngRegions.TryResize(mem, size)) return mem;
		void *p = NgMalloc(size);
		if(p == nil) return nil;
		memcpy(p, mem, old < size ? old : size);
		NgFree(mem);
		return p;
	}
	void *p = realloc(mem, size);
	while(p == nil && size && ngage_reclaim_streaming())
		p = realloc(mem, size);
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
void _psCreateFolder(const char *) {}   // the user files folder is made by the installer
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

// ---------------------------------------------------------------- input
// N-Gage keys -> PS2-style pad (CPad's PC path reconciles PCTempJoyState):
//   joystick = left stick + d-pad    joystick press = Circle (fire)
//   5 = Cross (accelerate/sprint/OK) 7 = Square (brake/jump)
//   4 = Triangle (enter/exit, back)  6 = R1 (handbrake/target)
//   1 = L1 (horn/action)             3 = R2,  9 = L2 (look)
//   8 = Select (camera)              2 = right stick up (radio), 0 = down
//   soft left = Start (pause menu)   soft right = Select, * = L2, # = R2
static inline bool Held(uint32 keys, ngshell_key k) { return (keys >> k) & 1; }

// Keys pressed since the last CapturePad: a tap that starts and ends between
// two pad reads still counts as held for one read. The pad is read once per
// logic step, which with GTA3_LOGIC_HZ (NgFixedStep.h) can be 100 ms apart.
static uint32 gKeysPressed;

void
CapturePad(RwInt32 padID)
{
	if(padID != 0) return;
	CPad *pad = CPad::GetPad(0);
	uint32 k = PsGlobal.focus ? ngshell_keys() | gKeysPressed : 0;
	gKeysPressed = 0;
	CControllerState &s = pad->PCTempJoyState;
	int16 x = Held(k, NGS_KEY_LEFT) ? -128 : Held(k, NGS_KEY_RIGHT) ? 127 : 0;
	int16 y = Held(k, NGS_KEY_UP) ? -128 : Held(k, NGS_KEY_DOWN) ? 127 : 0;
	if(x) s.LeftStickX = x;
	if(y) s.LeftStickY = y;
	s.DPadLeft |= Held(k, NGS_KEY_LEFT) ? 255 : 0;
	s.DPadRight |= Held(k, NGS_KEY_RIGHT) ? 255 : 0;
	s.DPadUp |= Held(k, NGS_KEY_UP) ? 255 : 0;
	s.DPadDown |= Held(k, NGS_KEY_DOWN) ? 255 : 0;
	s.Circle |= Held(k, NGS_KEY_SELECT) ? 255 : 0;
	s.Cross |= Held(k, NGS_KEY_5) ? 255 : 0;
	s.Square |= Held(k, NGS_KEY_7) ? 255 : 0;
	s.Triangle |= Held(k, NGS_KEY_4) || Held(k, NGS_KEY_CLEAR) ? 255 : 0;
	s.RightShoulder1 |= Held(k, NGS_KEY_6) ? 255 : 0;
	s.LeftShoulder1 |= Held(k, NGS_KEY_1) ? 255 : 0;
	s.RightShoulder2 |= Held(k, NGS_KEY_3) || Held(k, NGS_KEY_HASH) ? 255 : 0;
	s.LeftShoulder2 |= Held(k, NGS_KEY_9) || Held(k, NGS_KEY_STAR) ? 255 : 0;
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
		if(e.type == NGS_EVENT_KEY_DOWN && e.key)
			gKeysPressed |= 1u << e.key;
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

#ifndef GTA_NGAGE_HOST
// Data baked by an older tools/ngage/bake still stores IEEE floats where the
// game now reads Q16.16 ('ANPV' animations, 'COLC' collision): it would load
// as garbage, so say so before anything is read.
static bool
NgDataCurrent(const char *path, const char *ident)
{
	FILE *f = fcaseopen(path, "rb");
	if(f == nil) return true;	// missing files are reported where they are loaded
	char got[4] = { 0 };
	size_t n = fread(got, 1, 4, f);
	fclose(f);
	if(n == 4 && memcmp(got, ident, 4) == 0) return true;
	char message[96];
	snprintf(message, sizeof(message), "%s: old format, bake the data again", path);
	ngshell_error(message, NGAGE_DATA_DIR, 0);
	return false;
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
	if(chdir(NGAGE_DATA_DIR) != 0) {
		int error = errno;
		ngshell_error("Cannot open data folder", NGAGE_DATA_DIR, error);
		return -1;
	}
	FILE *f = fcaseopen("models\\gta3.dir", "rb");
	if(f == nil) {
		int error = errno;
		ngshell_error("Cannot open models\\gta3.dir", NGAGE_DATA_DIR, error);
		return -1;
	}
	fclose(f);
#endif
#ifdef GTA_NGAGE_HOST
	gHostTarget.OnPresent(PresentHost, nil);
#ifdef NGAGE_SOFT_RASTER
	gHostTarget.UseSoftRaster(true);	// the device's rasteriser (CMake GTA3_SOFT_RASTER)
#endif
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

static void
StepGameState(void)
{
	switch(gGameState) {
	case GS_START_UP:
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
	HandleEvents();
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
