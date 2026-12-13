/* ngshell.h - application shell for the game: window, key events, frame pump.
 *
 * ngshell_run() opens a full-screen window, calls open(info) once, then calls
 * frame() repeatedly until it returns 0, then close().
 *   device: ngshell_symbian.cpp (GCC2). Frames run from a CIdle inside the
 *           active scheduler, so active objects (CMdaAudioOutputStream
 *           callbacks in ngaudio_symbian.cpp, window events) are serviced
 *           between frames; window-server events are read by an active
 *           object (a bare WaitForRequest under a running scheduler would be
 *           a stray signal).
 *   PC:     src/host/ngshell_sdl.cpp (SDL3 window scaled up, keyboard mapped
 *           to the N-Gage keys, frames presented through ngshell_present()).
 */
#ifndef NGSHELL_H
#define NGSHELL_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

typedef enum ngshell_key {
	NGS_KEY_NONE = 0,
	NGS_KEY_UP, NGS_KEY_DOWN, NGS_KEY_LEFT, NGS_KEY_RIGHT,
	NGS_KEY_SELECT,                 /* joystick press */
	NGS_KEY_SOFTLEFT, NGS_KEY_SOFTRIGHT,
	NGS_KEY_0, NGS_KEY_1, NGS_KEY_2, NGS_KEY_3, NGS_KEY_4,
	NGS_KEY_5, NGS_KEY_6, NGS_KEY_7, NGS_KEY_8, NGS_KEY_9,
	NGS_KEY_STAR, NGS_KEY_HASH,
	NGS_KEY_CLEAR,                  /* "C" */
	NGS_KEY_COUNT
} ngshell_key;

typedef enum ngshell_event_type {
	NGS_EVENT_KEY_DOWN = 1,
	NGS_EVENT_KEY_UP,
	NGS_EVENT_FOCUS_LOST,           /* call, alarm, menu on top: pause */
	NGS_EVENT_FOCUS_GAINED
} ngshell_event_type;

typedef struct ngshell_event { ngshell_event_type type; ngshell_key key; } ngshell_event;

typedef struct ngshell_info {
	void *native_window;            /* RWindow* on the device, SDL_Window* on the PC */
	void *ws_session;               /* device: RWsSession* (no CONE: pass to nr_set_display) */
	void *screen_device;            /* device: CWsScreenDevice* */
	int width, height;              /* 176 x 208 */
	int color_bits;                 /* 12 on the N-Gage */
} ngshell_info;

typedef int  (*ngshell_open_fn)(const ngshell_info *info, void *user);   /* 0 = ok */
typedef int  (*ngshell_frame_fn)(void *user);                            /* 0 = quit */
typedef void (*ngshell_close_fn)(void *user);

/* Runs the application; returns 0 on a normal exit. */
int ngshell_run(ngshell_open_fn open, ngshell_frame_fn frame, ngshell_close_fn close, void *user);
/* Next queued event (1) or none (0). */
int ngshell_poll(ngshell_event *ev);
/* Keys currently held (bit per ngshell_key). */
uint32_t ngshell_keys(void);
/* Milliseconds since start (device: 1/64 s ticks scaled, PC: SDL ticks). */
uint32_t ngshell_ms(void);
/* Device only: the game's folder, where the running executable is installed,
 * with a trailing backslash (normally E:\\System\\Apps\\GTA3\\). The game data
 * and trace.txt are there. */
const char *ngshell_app_dir(void);
/* Device only: create a folder and its parents; 0 (KErrNone) when it exists
 * afterwards, otherwise a Symbian error code. */
int ngshell_make_dir(const char *path);
/* Backlight: on (1, the default) the phone's inactivity timer is reset on every
 * frame and every shown loading screen (User::ResetInactivityTime, as SDL's
 * N-Gage port does while the screen saver is suspended), so the backlight and
 * screen saver stay off; off (0) the phone's own timeout applies. The PC
 * builds ignore it. ngshell_keep_awake does the reset when it is on. */
void ngshell_set_backlight_always_on(int on);
void ngshell_keep_awake(void);
/* CPU clock in MHz (Display > CPU clock): 104 is the phone's own clock; the
 * others are raised with the ROM driver PLD01, the way the Pulse app does it,
 * on the N-Gage and the N-Gage QD. Only the clocks that run the game well are
 * accepted: 104, 130 and 147 on the Classic, 104 and 123 on the QD. Returns 0
 * (KErrNone) once the clock is set, otherwise a Symbian error code (no driver, a clock the model does not have).
 * ngshell_run sets 104 MHz again when the game closes (from its menu, or from
 * the task list: the shutdown event ends the frame loop). The PC builds
 * ignore it. */
#define NGS_CPU_CLOCK_STOCK 104
int ngshell_set_cpu_clock(int mhz);
/* 1 on the original ("Classic") N-Gage, machine UID 0x101f8c19; 0 on the
 * N-Gage QD. The Options > Performance defaults depend on it (Frontend.cpp).
 * The PC builds return 1, or 0 when the environment variable GTA3_MODEL is
 * "qd" (to try the QD defaults). */
int ngshell_is_classic_model(void);
/* Device only: send a diagnostic line to Symbian debug output (and trace.txt).
 * With GTA3_TRACE=OFF (NGAGE_NO_TRACE) this and the other trace calls do
 * nothing. */
void ngshell_debug(const char *message);
/* Device only: a trace line kept in RAM until ngshell_trace_flush (or the
 * next ngshell_debug line, or a full buffer): one card write and flush for a
 * batch of lines instead of one per line. */
void ngshell_trace_buffered(const char *message);
void ngshell_trace_flush(void);
/* Device only: report the current thread's Symbian heap usage. */
void ngshell_heap_debug(const char *stage);
/* Bytes allocated on the current thread's heap (device; the PC returns 0).
 * Slow on the device: the heap is walked cell by cell (~14 ms with ~16,000
 * cells, measured). Never call it every frame. */
int ngshell_heap_allocated(void);
/* Usable size of a block from malloc (device: User::AllocLen, O(1); the PC returns 0). */
int ngshell_alloc_len(const void *block);
// ms spent between frame callbacks since the last call (other active
// objects - sound, keys - and other processes; 0 where not measured)
uint32_t ngshell_outside_ms_take(void);
// Free system RAM in bytes (what the heap can still grow into), -1 if unknown
int ngshell_ram_free(void);
/* Device only: called on a CPU exception (KERN-EXEC 3 and the like) to describe
   where the game was; its text goes to the trace before the panic. */
void ngshell_set_crash_hook(void (*describe)(char *out, int size));
/* Current size of the thread's heap, its free cells included (device; the PC returns 0). */
int ngshell_heap_size(void);
/* Device only: show a startup error until dismissed; returns a Symbian error code. */
int ngshell_error(const char *message, const char *path, int error);
/* Device only: read-only files through the file server (RFile), for the
 * streaming image. Each read is one file server request that copies straight
 * into the caller's buffer: no C library buffer, no separate seek.
 * open takes a full path (E:\\System\\Apps\\GTA3\\models\\gta3.img) and returns 0 on failure;
 * read_at returns the bytes read or -1; size returns -1 on failure. */
void *ngshell_file_open(const char *path);
int ngshell_file_read_at(void *file, unsigned long pos, void *buffer, int size);
long ngshell_file_size(void *file);
void ngshell_file_close(void *file);
/* PC only: show a 0x0RGB frame (the device draws straight into the window). */
void ngshell_present(const uint16_t *pixels, int width, int height);

#ifdef __cplusplus
}
#endif
#endif
