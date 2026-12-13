// ngshell_headless.cpp - ngshell.h without a window: for automated runs on the
// PC (CI, the VM). Frames run back to back on a simulated 20 fps clock.
//   NGSHELL_FRAMES=n      number of frames (default 200)
//   NGSHELL_KEYS=script   key presses: "frame:key[+],..." where key is a
//                         digit, u/d/l/r (joystick), s (press), a/b (left/right
//                         soft), c; a trailing '+' holds it until the next
//                         entry for the same key, otherwise it is released
//                         one frame later. Example: "10:5,20:u+,40:u,60:0"
//   NGSHELL_PPM=prefix    write every 50th presented frame as prefix_NNNN.ppm
//   NGSHELL_FRAME_MS=ms   simulated frame time (default 50)
//   NGSHELL_TICK=1        report time in 1/64 s steps, like the device clock
// ngshell_ms() advances a fixed time per frame, so timing is reproducible.
#include "ngshell.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace {

enum { kQueue = 64, kMaxScript = 256 };
struct Press { int frame; ngshell_key key; bool hold; };
Press g_script[kMaxScript];
int g_scriptLen;
ngshell_event g_queue[kQueue];
int g_head, g_tail;
uint32_t g_keys, g_frame, g_presented;
const char *g_ppm;

void Push(ngshell_event_type t, ngshell_key k)
{
	if(t == NGS_EVENT_KEY_DOWN) g_keys |= 1u << k;
	if(t == NGS_EVENT_KEY_UP) g_keys &= ~(1u << k);
	int next = (g_tail + 1) % kQueue;
	if(next == g_head) return;
	g_queue[g_tail].type = t; g_queue[g_tail].key = k; g_tail = next;
}

ngshell_key KeyOf(char c)
{
	if(c >= '0' && c <= '9') return (ngshell_key)(NGS_KEY_0 + (c - '0'));
	switch(c) {
	case 'u': return NGS_KEY_UP; case 'd': return NGS_KEY_DOWN;
	case 'l': return NGS_KEY_LEFT; case 'r': return NGS_KEY_RIGHT;
	case 's': return NGS_KEY_SELECT; case 'a': return NGS_KEY_SOFTLEFT;
	case 'b': return NGS_KEY_SOFTRIGHT; case 'c': return NGS_KEY_CLEAR;
	case '*': return NGS_KEY_STAR; case '#': return NGS_KEY_HASH;
	default: return NGS_KEY_NONE;
	}
}

void ParseScript(const char *s)
{
	while(s && *s && g_scriptLen < kMaxScript) {
		int f = atoi(s);
		const char *c = strchr(s, ':');
		if(!c || !c[1]) break;
		Press p = { f, KeyOf(c[1]), c[2] == '+' };
		if(p.key) g_script[g_scriptLen++] = p;
		s = strchr(c, ',');
		if(s) s++;
	}
}

void Step(uint32_t frame)
{
	for(int i = 0; i < g_scriptLen; i++) {
		const Press &p = g_script[i];
		if((int)frame == p.frame) {
			if(g_keys >> p.key & 1) Push(NGS_EVENT_KEY_UP, p.key);   // entry ends a hold
			else Push(NGS_EVENT_KEY_DOWN, p.key);
		}
		if((int)frame == p.frame + 1 && !p.hold && (g_keys >> p.key & 1)) {
			bool held = false;   // released unless this entry started a hold
			for(int j = 0; j < i; j++) if(g_script[j].key == p.key && g_script[j].hold && g_script[j].frame < p.frame) held = true;
			if(!held) Push(NGS_EVENT_KEY_UP, p.key);
		}
	}
}

} // namespace

// ngaudio_wav.cpp fills its output once per frame when it is linked
extern "C" void ngaudio_pump(void) __attribute__((weak));

extern "C" int ngshell_run(ngshell_open_fn open, ngshell_frame_fn frame, ngshell_close_fn close, void *user)
{
	uint32_t frames = getenv("NGSHELL_FRAMES") ? (uint32_t)atoi(getenv("NGSHELL_FRAMES")) : 200;
	ParseScript(getenv("NGSHELL_KEYS"));
	g_ppm = getenv("NGSHELL_PPM");
	ngshell_info info = { nullptr, nullptr, nullptr, 176, 208, 12 };
	int rc = open ? open(&info, user) : 0;
	if(rc == 0)
		for(g_frame = 0; g_frame < frames; g_frame++) {
			Step(g_frame);
			if(!frame(user)) break;
			if(ngaudio_pump) ngaudio_pump();
		}
	if(close) close(user);
	return rc;
}

extern "C" int ngshell_poll(ngshell_event *ev)
{
	if(!ev || g_head == g_tail) return 0;
	*ev = g_queue[g_head];
	g_head = (g_head + 1) % kQueue;
	return 1;
}

extern "C" uint32_t ngshell_keys(void) { return g_keys; }
// NGSHELL_FRAME_MS: simulated frame time (default 50 ms = 20 fps); 150-250
// matches the N-Gage's frame rate, so the game runs the same time steps
extern "C" uint32_t ngshell_ms(void)
{
	static uint32_t ms = getenv("NGSHELL_FRAME_MS") ? (uint32_t)atoi(getenv("NGSHELL_FRAME_MS")) : 50;
	// NGSHELL_TICK=1: time in 1/64 s steps like the device's User::TickCount
	// (with a short NGSHELL_FRAME_MS some frames then measure 0 ms)
	static int tick = getenv("NGSHELL_TICK") ? atoi(getenv("NGSHELL_TICK")) : 0;
	uint32_t t = g_frame * ms;
	if(tick) t = (uint32_t)((uint64_t)t * 64 / 1000 * 1000 / 64);
	return t;
}

extern "C" void ngshell_present(const uint16_t *px, int w, int h)
{
	// NGSHELL_PPM_EVERY: write every n-th presented frame (default 50)
	static int every = getenv("NGSHELL_PPM_EVERY") ? atoi(getenv("NGSHELL_PPM_EVERY")) : 50;
	if(!g_ppm || every <= 0 || (g_presented++ % every) != 0) return;
	char name[256];
	snprintf(name, sizeof(name), "%s_%04u.ppm", g_ppm, g_frame);
	FILE *f = fopen(name, "wb");
	if(!f) return;
	fprintf(f, "P6\n%d %d\n255\n", w, h);
	for(int i = 0; i < w * h; i++) {
		unsigned char rgb[3] = { (unsigned char)((px[i] >> 8 & 15) * 17), (unsigned char)((px[i] >> 4 & 15) * 17), (unsigned char)((px[i] & 15) * 17) };
		fwrite(rgb, 1, 3, f);
	}
	fclose(f);
}

/* Device only (the PC returns 0; callers fall back to file sizes): bytes allocated on the heap. */
extern "C" int
ngshell_heap_allocated(void)
{
	return 0;
}

/* Device only (the PC returns 0): current heap size. */
extern "C" int
ngshell_heap_size(void)
{
	return 0;
}

/* Device only (the PC returns 0): usable size of a malloc block. */
extern "C" int
ngshell_alloc_len(const void *)
{
	return 0;
}

extern "C" uint32_t
ngshell_outside_ms_take(void)
{
	return 0;
}

extern "C" int
ngshell_ram_free(void)
{
	return -1;
}

extern "C" void
ngshell_set_crash_hook(void (*)(char *, int))
{
}

// the PC has no backlight timeout to hold off (ngshell.h)
extern "C" void ngshell_set_backlight_always_on(int) {}
extern "C" void ngshell_keep_awake(void) {}
// the PC's clock is not ours to change (ngshell.h)
extern "C" int ngshell_set_cpu_clock(int) { return 0; }

// the PC plays the Classic unless GTA3_MODEL=qd (ngshell.h)
extern "C" int ngshell_is_classic_model(void)
{
	const char *model = getenv("GTA3_MODEL");
	return !(model && (model[0] == 'q' || model[0] == 'Q') && (model[1] == 'd' || model[1] == 'D') && model[2] == 0);
}
