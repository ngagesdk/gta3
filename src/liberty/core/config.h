#pragma once

// disables (most) stuff that wasn't in original gta3.exe
#ifdef __MWERKS__
#define VANILLA_DEFINES
#endif

enum Config {
	NUMPLAYERS = 1,	// 4 on PS2

	NUMCDIMAGES = 2, // gta3.img duplicates (not used on PC)
	MAX_CDIMAGES = 2, // additional cdimages
	MAX_CDCHANNELS = 2,

	MODELINFOSIZE = 5500,	// 3150 on PS2
#ifdef VANILLA_DEFINES
	TXDSTORESIZE = 850,
#else
	TXDSTORESIZE = 1024,	// for Xbox map
#endif
	EXTRADIRSIZE = 128,
	CUTSCENEDIRSIZE = 512,
	#if !defined(RW_DC_SLOW)
	SIMPLEMODELSIZE = 2916 /* RW_DC: is this enough? */, //5000,	// 2910 on PS2
	#else
	SIMPLEMODELSIZE = 5000,	// 2910 on PS2
	#endif
	MLOMODELSIZE = 1,
	MLOINSTANCESIZE = 1,
	TIMEMODELSIZE = 30,
	CLUMPMODELSIZE = 5,
	PEDMODELSIZE = 90,
	VEHICLEMODELSIZE = 120,	// 70 on PS2
	XTRACOMPSMODELSIZE = 2,
#ifdef GTA_NGAGE
	TWODFXSIZE = 1250,	// 1199 in the IDE files (2000 on PC, 1210 on PS2); 39 KB of static RAM
#else
	TWODFXSIZE = 2000,	// 1210 on PS2
#endif

	#if defined(GTA_NGAGE)
	MAXVEHICLESLOADED = 6, // docs/NGAGE_MEMORY.md: streaming budget
	#elif !defined(RW_DC_SLOW)
	MAXVEHICLESLOADED = 35, // 70 on mobile
	#else
	MAXVEHICLESLOADED = 50, // 70 on mobile
	#endif

	NUMOBJECTINFO = 168, // object.dat

	// Pool sizes
#ifdef GTA_NGAGE
	// docs/NGAGE_MEMORY.md: 2,734 entry infos in use after level load. Ptr
	// nodes: 25,299 with every island's buildings, 13,100-14,700 with one
	// island in memory (NgIsland.h).
	NUMPTRNODES = 18500,  // 26000 on PS2
	NUMENTRYINFOS = 3400, // 3200 on PS2
#else
	NUMPTRNODES = 30000,  // 26000 on PS2
	NUMENTRYINFOS = 5400, // 3200 on PS2
#endif

	#if defined(GTA_NGAGE)
	NUMPEDS = 32,         // population capped to 10 (IniFile.h) + mission peds
	NUMVEHICLES = 32,     // 13 train carriages + traffic capped to 8 + mission cars
	#elif !defined(RW_DC_SLOW)
	NUMPEDS = 110,        // 90 on PS2
	NUMVEHICLES = 90,    // 70 on PS2
	#else
	NUMPEDS = 140,        // 90 on PS2
	NUMVEHICLES = 110,    // 70 on PS2
	#endif

	NUMBUILDINGS = 5500,  // 4915 on PS2
#ifdef GTA_NGAGE
	// NUMBUILDINGS stays the size of the global index space (CULLZONE.DAT,
	// save games); the pool holds the LODs, generic instances and one
	// island's detailed buildings (NgIsland.h). Measured: 1017 LOD and
	// generic, Portland 1458, Staunton 1630, Shoreside 966 detailed.
	NUMBUILDINGSLOADED = 3100,
#endif
	NUMTREADABLES = 1214,
#ifdef GTA_NGAGE
	NUMOBJECTS = 200,   // pickups get objects near the player only (Pickups.h), dummies within 40 m
#else
	NUMOBJECTS = 450,
#endif
#ifdef GTA_NGAGE
	// dummies are made only from the IPL files at level load (2,336), and save
	// games refer to them by pool index (Script5.cpp): every island's are
	// resident, so the size only has to hold them all; 42 KB less
	NUMDUMMIES = 2400,
#else
	NUMDUMMIES = 2802, // 2368 on PS2
#endif
	NUMAUDIOSCRIPTOBJECTS = 256,
	NUMCUTSCENEOBJECTS = 50,

	NUMANIMBLOCKS = 2,
	NUMANIMATIONS = 250,

	NUMTEMPOBJECTS = 30,

	// Path data
	NUM_PATHNODES = 4930,
	NUM_CARPATHLINKS = 2076,
	NUM_MAPOBJECTS = 1250,
	NUM_PATHCONNECTIONS = 10260,

	// Link list lengths
	NUMALPHALIST = 20,
	NUMALPHAENTITYLIST = 150,
	NUMCOLCACHELINKS = 200,
	NUMREFERENCES = 800,

	// Zones
	NUMAUDIOZONES = 36,
	NUMZONES = 50,
	NUMMAPZONES = 25,

	// Cull zones
	NUMCULLZONES = 512,
	NUMATTRIBZONES = 288,
#ifdef GTA_NGAGE
	// CULLZONE.DAT holds 55,000 index slots and its zones use 33,205: the
	// rest is skipped when it is read (ZoneCull.cpp); 43 KB of static RAM
	NUMZONEINDICES = 33300,
	NUMZONEINDICES_FILE = 55000,
#else
	NUMZONEINDICES = 55000,
#endif

	PATHNODESIZE = 4500,

	NUMWEATHERS = 4,
	NUMHOURS = 24,

	NUMEXTRADIRECTIONALS = 4,
	NUMANTENNAS = 8,
	NUMCORONAS = 56,
	NUMPOINTLIGHTS = 32,
	NUM3DMARKERS = 32,
	NUMBRIGHTLIGHTS = 32,
	NUMSHINYTEXTS = 32,
	NUMMONEYMESSAGES = 16,
	NUMPICKUPMESSAGES = 16,
	NUMBULLETTRACES = 16,
	NUMMBLURSTREAKS = 4,
	NUMSKIDMARKS = 32,

	NUMONSCREENTIMERENTRIES = 1,
	NUMRADARBLIPS = 32,
	NUMGENERALPICKUPS = 320,
	NUMSCRIPTEDPICKUPS = 16,
	NUMPICKUPS = NUMGENERALPICKUPS + NUMSCRIPTEDPICKUPS,
	NUMCOLLECTEDPICKUPS = 20,
	NUMPACMANPICKUPS = 256,
	NUMEVENTS = 64,

	NUM_CARGENS = 160,

	NUM_PATH_NODES_IN_AUTOPILOT = 8,

	NUM_ACCIDENTS = 20,
	NUM_FIRES = 40,
	NUM_GARAGES = 32,
	NUM_PROJECTILES = 32,

	NUM_GLASSPANES = 45,
	NUM_GLASSENTITIES = 32,
	NUM_WATERCANNONS = 3,

	NUMPEDROUTES = 200,
	NUMPHONES = 50,
	NUMPEDGROUPS = 31,
	NUMMODELSPERPEDGROUP = 8,
	NUMSHOTINFOS = 100,

	NUMROADBLOCKS = 600,

	NUMVISIBLEENTITIES = 2000,
	NUMINVISIBLEENTITIES = 150,

	NUM_AUDIOENTITY_EVENTS = 4,
	NUM_PED_COMMENTS_SLOTS = 20,

	NUM_SOUND_QUEUES = 2,
	NUM_AUDIOENTITIES = 200,

	NUM_SCRIPT_MAX_ENTITIES = 40,

	NUM_GARAGE_STORED_CARS = 6,

	NUM_CRANES = 8,

	NUM_EXPLOSIONS = 48,
};

// We don't expect to compile for PS2 or Xbox
// but it might be interesting for documentation purposes
#define GTA_PC
//#define GTA_PS2
//#define GTA_XBOX

// Version defines
#define GTA3_PS2_140	300
#define GTA3_PS2_160	301
#define GTA3_PC_10	310
#define GTA3_PC_11	311
#define GTA3_PC_STEAM	312
// TODO? maybe something for xbox or android?

#define GTA_VERSION GTA3_PC_11

// Enable configuration for handheld console ports
#if defined(__SWITCH__) || defined(PSP2)
	#define GTA_HANDHELD
#endif

#if defined GTA_PS2
#	define GTA_PS2_STUFF
#	define RANDOMSPLASH
#	define USE_CUSTOM_ALLOCATOR
#	define VU_COLLISION
#	define PS2_MENU
#elif defined GTA_PC
#	define EXTERNAL_3D_SOUND
// #	define AUDIO_REFLECTIONS
#	ifndef GTA_HANDHELD
#		define PC_PLAYER_CONTROLS	// mouse player/cam mode
#	endif
// #	define GTA_REPLAY
#	define GTA_SCENE_EDIT
#	define PC_MENU
#elif defined GTA_XBOX
#endif

// This is enabled for all released games.
// any debug stuff that isn't left in any game is not in FINAL
//#define FINAL

// This is enabled for all released games except mobile
// any debug stuff that is only left in mobile, is not in MASTER
//#define MASTER

// once and for all:
// pc: FINAL & MASTER
// mobile: FINAL

// MASTER builds must be FINAL
#ifdef MASTER
#define FINAL
#endif

// these are placed here to work with VANILLA_DEFINES for compatibility
#define NO_CDCHECK // skip audio CD check
// #define DEFAULT_NATIVE_RESOLUTION // Set default video mode to your native resolution (fixes Windows 10 launch)

#ifdef VANILLA_DEFINES
#if !defined(_WIN32) || defined(__LP64__) || defined(_WIN64)
#error Vanilla can only be built for win-x86
#endif

#define FINAL
#define MASTER
//#define USE_MY_DOCUMENTS
#define THIS_IS_STUPID
#define PC_PARTICLE
#define DONT_FIX_REPLAY_BUGS
#define USE_TXD_CDIMAGE // generate and load textures from txd.img
//#define USE_TEXTURE_POOL // not possible because R* used custom RW33
#else
// This enables things from the PS2 version on PC
#define GTA_PS2_STUFF

// quality of life fixes that should also be in FINAL
#define NASTY_GAME	// nasty game for all languages

// those infamous texts
#define DRAW_GAME_VERSION_TEXT
#ifdef DRAW_GAME_VERSION_TEXT
	// unlike R* development builds, ours has runtime switch on debug menu & .ini, and disabled as default.
	// If you disable this then game will fetch version from peds.col, as R* did while in development.
	//#define USE_OUR_VERSIONING // enabled from buildfiles by default
#endif
//#define DRAW_MENU_VERSION_TEXT

// Memory allocation and compression
// #define USE_CUSTOM_ALLOCATOR		// use CMemoryHeap for allocation. use with care, not finished yet
#define COMPRESSED_COL_VECTORS	// use compressed vectors for collision vertices

#if defined GTA_PC && defined GTA_PS2_STUFF
#	define USE_PS2_RAND
#	define RANDOMSPLASH	// use random splash as on PS2
#	define PS2_MATFX
#endif

#ifdef VU_COLLISION
#define COMPRESSED_COL_VECTORS	// currently need compressed vectors in this code
#endif

#ifdef MASTER
	// only in master builds
	#undef DRAW_GAME_VERSION_TEXT
#else
	// not in master builds
	#define VALIDATE_SAVE_SIZE

	#define DEBUGMENU
#endif

#ifdef FINAL
	// in all games
#	define USE_MY_DOCUMENTS	// use my documents directory for user files
#else
	// not in any game
#	define CHATTYSPLASH	// print what the game is loading
#	define TIMEBARS		// print debug timers
#endif

#define FIX_BUGS		// fixes bugs that we've came across during reversing. You can undefine this only on release builds.
// #define MORE_LANGUAGES		// Add more translations to the game
#define COMPATIBLE_SAVES // this allows changing structs while keeping saves compatible, and keeps saves compatible between platforms, needs to be enabled on 64bit builds!
// #define FIX_INCOMPATIBLE_SAVES // try to fix incompatible saves, requires COMPATIBLE_SAVES
#define LOAD_INI_SETTINGS // as the name suggests. fundamental for CUSTOM_FRONTEND_OPTIONS

#define NO_MOVIES	// add option to disable intro videos

#define EXTENDED_OFFSCREEN_DESPAWN_RANGE // Use onscreen despawn range for offscreen peds and vehicles to avoid them despawning in the distance when you look
                                         // away

#if defined(__LP64__) || defined(_WIN64)
#define FIX_BUGS_64 // Must have fixes to be able to run 64 bit build
#endif

#define ASCII_STRCMP // use faster ascii str comparisons

#if !defined _WIN32 || defined __MINGW32__ 
#undef ASCII_STRCMP
#endif

// Just debug menu entries
#ifdef DEBUGMENU
#define MISSION_SWITCHER // from debug menu
#endif

// Rendering/display
#define EXTRA_MODEL_FLAGS	// from mobile to optimize rendering
# define HARDCODED_MODEL_FLAGS	// sets the flags enabled above from hardcoded model names.
				// NB: keep this enabled unless your map IDEs have these flags baked in
#define ASPECT_RATIO_SCALE	// Not just makes everything scale with aspect ratio, also adds support for all aspect ratios
#define PROPER_SCALING		// use original DEFAULT_SCREEN_WIDTH/DEFAULT_SCREEN_HEIGHT from PS2 instead of PC(R* changed HEIGHT here to make radar look better, but broke other hud elements aspect ratio).
// #define DEFAULT_NATIVE_RESOLUTION	// Set default video mode to your native resolution (fixes Windows 10 launch)
// #define USE_TXD_CDIMAGE		// generate and load textures from txd.img
// #define PS2_ALPHA_TEST		// emulate ps2 alpha test 
// #define IMPROVED_VIDEOMODE	// save and load videomode parameters instead of a magic number
// #define DISABLE_LOADING_SCREEN // disable the loading screen which vastly improves the loading time
#ifdef DISABLE_LOADING_SCREEN
// enable the PC splash
#undef RANDOMSPLASH
#endif
#define DISABLE_VSYNC_ON_TEXTURE_CONVERSION // make texture conversion work faster by disabling vsync
#define ANISOTROPIC_FILTERING	// set all textures to max anisotropic filtering
//#define USE_TEXTURE_POOL
#ifdef LIBRW
// #define EXTENDED_COLOURFILTER		// more options for colour filter (replaces mblur)
// #define EXTENDED_PIPELINES		// custom render pipelines (includes Neo)
// #define SCREEN_DROPLETS			// neo water droplets
//#define NEW_RENDERER		// leeds-like world rendering, needs librw
#endif

#define FIX_SPRITES	// fix sprites aspect ratio(moon, coronas, particle etc)

#ifndef EXTENDED_COLOURFILTER
#undef SCREEN_DROPLETS		// we need the backbuffer for this effect
#endif

// Particle
//#define PC_PARTICLE
//#define PS2_ALTERNATIVE_CARSPLASH // unused on PS2

// Pad
#if !defined(RW_GL3) && defined(_WIN32)
#define XINPUT
#endif
#if defined XINPUT || (defined RW_GL3 && !defined LIBRW_SDL2 && !defined GTA_HANDHELD)
#define DETECT_JOYSTICK_MENU // Then we'll expect user to enter Controller->Detect joysticks if his joystick isn't detected at the start.
#endif
#define DETECT_PAD_INPUT_SWITCH // Adds automatic switch of pad related stuff between controller and kb/m
#define KANGAROO_CHEAT
#define ALLCARSHELI_CHEAT
#define ALT_DODO_CHEAT
#define REGISTER_START_BUTTON
#define BIND_VEHICLE_FIREWEAPON // Adds ability to rebind fire key for 'in vehicle' controls
#define BUTTON_ICONS // use textures to show controller buttons

// Hud, frontend and radar
//#define PS2_HUD
#define HUD_ENHANCEMENTS	// Adjusts some aspects to make the HUD look/behave a little bit better.
// #define BETA_SLIDING_TEXT
#define TRIANGULAR_BLIPS	// height indicating triangular radar blips, as in VC
#define FIX_RADAR			// use radar size from early version before R* broke it
// #define XBOX_SUBTITLES	// the infamous outlines
#define RADIO_OFF_TEXT
#define PC_MENU

#ifndef PC_MENU
#	define PS2_MENU
//#	define PS2_MENU_USEALLPAGEICONS
#else

#	if defined(XINPUT) || defined(GTA_HANDHELD)
#		define GAMEPAD_MENU		// Add gamepad menu
#	endif

#	define SCROLLABLE_STATS_PAGE	// only draggable by mouse atm
#	define TRIANGLE_BACK_BUTTON
//#	define CIRCLE_BACK_BUTTON
//#	define PS2_LIKE_MENU	// An effort to recreate PS2 menu, cycling through tabs, different bg etc.
//#	define PS2_SAVE_DIALOG		// PS2 style save dialog with transparent black box
#	define CUSTOM_FRONTEND_OPTIONS

#	ifdef CUSTOM_FRONTEND_OPTIONS
#		define MENU_MAP			// VC-like menu map. Won't appear if you don't have our menu.txd
#		define GRAPHICS_MENU_OPTIONS // otherwise Display settings will be scrollable
#		define NO_ISLAND_LOADING  // disable loadscreen between islands via loading all island data at once, consumes more memory and CPU
#		define CUTSCENE_BORDERS_SWITCH
#		define MULTISAMPLING		// adds MSAA option
#		define INVERT_LOOK_FOR_PAD // add bInvertLook4Pad from VC
#		define PED_CAR_DENSITY_SLIDERS
#	endif
#endif

// Script
#define USE_DEBUG_SCRIPT_LOADER	// Loads main.scm by default. Hold R for main_freeroam.scm and D for main_d.scm
#define USE_MEASUREMENTS_IN_METERS // makes game use meters instead of feet in script
#define USE_PRECISE_MEASUREMENT_CONVERTION // makes game convert feet to meeters more precisely
#ifdef PC_MENU
//#	define MISSION_REPLAY // mobile feature
#endif
//#define SIMPLIER_MISSIONS // apply simplifications from mobile
#define USE_ADVANCED_SCRIPT_DEBUG_OUTPUT
#define SCRIPT_LOG_FILE_LEVEL 0 // 0 == no log, 1 == overwrite every frame, 2 == full log

#if SCRIPT_LOG_FILE_LEVEL == 0
#undef USE_ADVANCED_SCRIPT_DEBUG_OUTPUT
#endif

#ifndef USE_ADVANCED_SCRIPT_DEBUG_OUTPUT
#define USE_BASIC_SCRIPT_DEBUG_OUTPUT
#endif

#ifdef MASTER
#undef USE_ADVANCED_SCRIPT_DEBUG_OUTPUT
#undef USE_BASIC_SCRIPT_DEBUG_OUTPUT
#endif

// Replay
//#define DONT_FIX_REPLAY_BUGS // keeps various bugs in CReplay, some of which are fairly cool!
//#define USE_BETA_REPLAY_MODE // adds another replay mode, a few seconds slomo (caution: buggy!)

// Vehicles
#define EXPLODING_AIRTRAIN	// can blow up jumbo jet with rocket launcher
//#define REMOVE_TREADABLE_PATHFIND

// Pickups
//#define MONEY_MESSAGES
#define CAMERA_PICKUP

// Peds
#define PED_SKIN		// support for skinned geometry on peds, requires COMPATIBLE_SAVES
#define ANIMATE_PED_COL_MODEL
// #define VC_PED_PORTS			// various ports from VC's CPed, mostly subtle
// #define NEW_WALK_AROUND_ALGORITHM	// to make walking around vehicles/objects less awkward
#define CANCELLABLE_CAR_ENTER
//#define PEDS_REPORT_CRIMES_ON_PHONE // requires COMPATIBLE_SAVES

// Camera
//#define PS2_CAM_TRANSITION	// old way of transitioning between cam modes
#define IMPROVED_CAMERA		// Better Debug cam, and maybe more in the future
#define FREE_CAM		// Rotating cam

// Audio
//#define EXTERNAL_3D_SOUND // use external engine to simulate 3d audio spatialization. OpenAL would not work without it (because it works in a 3d space
                          // originally and making it work in 2d only requires more resource). Will not work on PS2
#define AUDIO_REFLECTIONS // Enable audio reflections. Disabled on mobile, didn't exist yet on PS2.
#define RADIO_SCROLL_TO_PREV_STATION
//#define AUDIO_CACHE
#define PS2_AUDIO_CHANNELS // increases the maximum number of audio channels to PS2 value of 44 (PC has 28 originally)
// #define PS2_AUDIO_PATHS // changes audio paths for cutscenes and radio to PS2 paths (needs vbdec on MSS builds)
//#define AUDIO_OAL_USE_SNDFILE // use libsndfile to decode WAVs instead of our internal decoder
// #define AUDIO_OAL_USE_MPG123 // use mpg123 to support mp3 files
#define PAUSE_RADIO_IN_FRONTEND // pause radio when game is paused
#define ATTACH_RELEASING_SOUNDS_TO_ENTITIES // sounds would follow ped and vehicles coordinates if not being queued otherwise
#define USE_TIME_SCALE_FOR_AUDIO // slow down/speed up sounds according to the speed of the game
#define MULTITHREADED_AUDIO // for streams. requires C++11 or later

#ifdef AUDIO_OPUS
#define AUDIO_OAL_USE_OPUS // enable support of opus files
#define OPUS_AUDIO_PATHS // changes audio paths to opus paths (doesn't work if AUDIO_OAL_USE_OPUS isn't enabled)
#define OPUS_SFX  // enable if your sfx.raw is encoded with opus (doesn't work if AUDIO_OAL_USE_OPUS isn't enabled)

#ifndef AUDIO_OAL_USE_OPUS
#undef OPUS_AUDIO_PATHS
#undef OPUS_SFX
#endif

#endif

// Streaming
#if !defined(_WIN32) && !defined(__SWITCH__)
	//#define ONE_THREAD_PER_CHANNEL // Don't use if you're not on SSD/Flash - also not utilized too much right now(see commented LoadAllRequestedModels in Streaming.cpp)
	// Dreamcast doesn't support aborts on read, does it?
	//#define FLUSHABLE_STREAMING // Make it possible to interrupt reading when processing file isn't needed anymore.
#endif
#define BIG_IMG // Not complete - allows to read larger img files

#define SQUEEZE_PERFORMANCE
#ifdef SQUEEZE_PERFORMANCE
	#undef PS2_ALPHA_TEST
	#undef NO_ISLAND_LOADING
	// #undef PS2_AUDIO_CHANNELS
	#undef EXTENDED_OFFSCREEN_DESPAWN_RANGE
	#define PC_PARTICLE
	#define VC_PED_PORTS // To not process collisions always. But should be tested if that's really beneficial
	#define VC_RAIN_NERF // Reduces number of rain particles
#endif

// if these defines are enabled saves are not vanilla compatible without COMPATIBLE_SAVES
#ifndef COMPATIBLE_SAVES
#undef PED_SKIN
#undef PEDS_REPORT_CRIMES_ON_PHONE
#endif

#ifdef GTA_HANDHELD
	#define IGNORE_MOUSE_KEYBOARD // ignore mouse & keyboard input
#endif

#ifdef __SWITCH__
	#define USE_UNNAMED_SEM // named semaphores are unsupported on the switch
#endif

#ifdef GTA_NGAGE
	// sound: src/liberty/audio/sampman_ngage.cpp (mixer + on-demand sound bank,
	// 8 kHz mono IMA ADPCM baked by tools/ngage/bake/bake_audio.py)
	#define AUDIO_NGAGE
	#define PC_AUDIO_PATHS      // stream names from the PC table (baked to audio/NAME.wav)
	#undef MULTITHREADED_AUDIO  // single-threaded on the device
	#undef AUDIO_REFLECTIONS    // extra channels per sound: too much CPU at 104 MHz
	#undef PS2_AUDIO_CHANNELS   // the PC's 28 channels
	#undef EXTERNAL_3D_SOUND    // the game computes distance volume itself (PS2 path); the mixer is mono
	#undef DEBUGMENU            // PC developer menu (keyboard driven): not on the N-Gage
	// settings: the original binary gta3.set instead of re3.ini (no std::string/map on the device),
	// so none of the .ini-backed custom menu options either
	#undef LOAD_INI_SETTINGS
	#undef CUSTOM_FRONTEND_OPTIONS
	#undef MENU_MAP
	#undef GRAPHICS_MENU_OPTIONS
	#undef NO_ISLAND_LOADING
	#undef CUTSCENE_BORDERS_SWITCH
	#undef MULTISAMPLING
	#undef INVERT_LOOK_FOR_PAD
	#undef PED_CAR_DENSITY_SLIDERS
	#undef TIMEBARS             // float profiler overlay (timebars.cpp is not built)
	#define NO_HUD_RADAR        // no radar map: its tiles are never loaded (a few unreadable pixels at 176x208)
	#define NGAGE_BLIP_RADAR    // Radar.cpp: the radar with blips only, at a fixed size in pixels, and an arrow at the screen edge to a mission blip off the radar
	#define NGAGE_FAR_CLIP 200.0f // Timecycle.cpp: keeps far LODs out of memory (and fewer to draw); 250 -> 200: shorter draw distance for the frame budget
	#define NGAGE_LOD_DIST_SCALE 0.5f // Camera.cpp: low-detail models closer in (memory, drawing time); 0.7 -> 0.5: 40% fewer triangles at the intro (host count)
	// Frame budget (docs/NGAGE_PORT.md, "Frame budget"): less work per frame, not only faster code.
	#ifndef NGAGE_MAX_PEDS
	#define NGAGE_MAX_PEDS 4.0f   // IniFile.h: random peds at once (was 6); float literal, the caps are Real maths
	#endif
	#ifndef NGAGE_MAX_CARS
	#define NGAGE_MAX_CARS 3.0f   // IniFile.h: random + parked + police + emergency cars (was 4); mission cars are not capped
	#endif
	#ifndef NGAGE_TOPDOWN_HEIGHT
	#define NGAGE_TOPDOWN_HEIGHT 26.0f // Cam.cpp: the top-down car camera's height over its target, at any speed (was 24 standing to 37 at speed)
	#endif
	#ifndef NGAGE_TOPDOWN_PROP_RADIUS
	#define NGAGE_TOPDOWN_PROP_RADIUS 1.5f // Renderer.cpp: in the top-down views, props smaller than this (collision sphere radius: bins, bollards, hydrants, parking meters) are neither streamed nor drawn
	#endif
	#ifndef NGAGE_TRI_BUDGET
	#define NGAGE_TRI_BUDGET 1000 // Camera.cpp: triangles drawn per frame; above it the LOD distances shrink (0 = off)
	#endif
	#ifndef NGAGE_MAX_SOUNDS
	#define NGAGE_MAX_SOUNDS 8    // AudioManager.cpp: sounds mixed at once (was 27); the player's engine and police radio come on top
	#endif
	// #define NGAGE_NO_CUTSCENES  // cutscenes end as soon as they start (no animations, camera or music loaded)
	#define NGAGE_CUTSCENE_STILL_HEADS  // CutsceneMgr.cpp: cutscene heads keep their rest pose (no facial .anm, up to 100 KB each)
	#define NGAGE_NO_CHASE_RECORDINGS   // Record.cpp: the intro's recorded convoy (up to 20 cars, about 1 MB of recordings) is not played
	#undef XINPUT               // input comes from the ngshell key map, on the PC build too
	#undef DETECT_JOYSTICK_MENU
	#undef GAMEPAD_MENU
#endif

#endif // VANILLA_DEFINES

#if defined(AUDIO_OAL) && !defined(EXTERNAL_3D_SOUND)
#error AUDIO_OAL cannot work without EXTERNAL_3D_SOUND
#endif
#if defined(GTA_PS2) && defined(EXTERNAL_3D_SOUND)
#error EXTERNAL_3D_SOUND cannot work on PS2
#endif
#if defined(AUDIO_REFLECTIONS) && GTA_VERSION < GTA3_PC_10
#error AUDIO_REFLECTIONS cannot work with versions below GTA3_PC_10
#endif