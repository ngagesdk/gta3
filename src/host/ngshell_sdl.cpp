// ngshell_sdl.cpp - ngshell.h on SDL3 (PC counterpart of
// src/ngage/platform/ngshell_symbian.cpp). A 176x208 frame scaled 3x;
// keyboard -> N-Gage keys:
//   arrows = joystick, Enter/Space = joystick press, Q/E = soft keys,
//   0-9 (and keypad) = number keys, * and # (or keypad * and /), Backspace = C.
// Window focus changes are reported like calls/menus on the device.
#include "ngshell.h"
#include <SDL3/SDL.h>
#include <stdlib.h>

namespace
{

enum { kQueue = 64, kScale = 1 };

SDL_Window *g_window;
SDL_Renderer *g_renderer;
SDL_Texture *g_texture;
ngshell_event g_queue[kQueue];
int g_head, g_tail;
uint32_t g_keys;

ngshell_key
KeyOf(SDL_Keycode k)
{
	switch(k) {
	case SDLK_UP: return NGS_KEY_UP;
	case SDLK_DOWN: return NGS_KEY_DOWN;
	case SDLK_LEFT: return NGS_KEY_LEFT;
	case SDLK_RIGHT: return NGS_KEY_RIGHT;
	case SDLK_RETURN:
	case SDLK_SPACE:
	case SDLK_KP_ENTER: return NGS_KEY_SELECT;
	case SDLK_Q: return NGS_KEY_SOFTLEFT;
	case SDLK_E: return NGS_KEY_SOFTRIGHT;
	case SDLK_BACKSPACE: return NGS_KEY_CLEAR;
	case SDLK_ASTERISK:
	case SDLK_KP_MULTIPLY: return NGS_KEY_STAR;
	case SDLK_HASH:
	case SDLK_KP_DIVIDE: return NGS_KEY_HASH;
	default: break;
	}
	if(k >= SDLK_0 && k <= SDLK_9) return (ngshell_key)(NGS_KEY_0 + (k - SDLK_0));
	if(k >= SDLK_KP_1 && k <= SDLK_KP_9) return (ngshell_key)(NGS_KEY_1 + (k - SDLK_KP_1));
	if(k == SDLK_KP_0) return NGS_KEY_0;
	return NGS_KEY_NONE;
}

void
Push(ngshell_event_type type, ngshell_key key)
{
	if(type == NGS_EVENT_KEY_DOWN && key) g_keys |= 1u << key;
	if(type == NGS_EVENT_KEY_UP && key) g_keys &= ~(1u << key);
	if(type == NGS_EVENT_FOCUS_LOST) g_keys = 0;
	int next = (g_tail + 1) % kQueue;
	if(next == g_head) return;
	g_queue[g_tail].type = type;
	g_queue[g_tail].key = key;
	g_tail = next;
}

bool
Pump()
{
	SDL_Event e;
	while(SDL_PollEvent(&e)) {
		switch(e.type) {
		case SDL_EVENT_QUIT: return false;
		case SDL_EVENT_KEY_DOWN:
			if(e.key.key == SDLK_ESCAPE) return false;
			if(!e.key.repeat)
				if(ngshell_key k = KeyOf(e.key.key)) Push(NGS_EVENT_KEY_DOWN, k);
			break;
		case SDL_EVENT_KEY_UP:
			if(ngshell_key k = KeyOf(e.key.key)) Push(NGS_EVENT_KEY_UP, k);
			break;
		case SDL_EVENT_WINDOW_FOCUS_LOST: Push(NGS_EVENT_FOCUS_LOST, NGS_KEY_NONE); break;
		case SDL_EVENT_WINDOW_FOCUS_GAINED: Push(NGS_EVENT_FOCUS_GAINED, NGS_KEY_NONE); break;
		default: break;
		}
	}
	return true;
}

} // namespace

extern "C" int
ngshell_run(ngshell_open_fn open, ngshell_frame_fn frame, ngshell_close_fn close, void *user)
{
	if(g_window || !frame) return -1;
	if(!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS)) return -1;
	const int w = 176, h = 208;
	if(!SDL_CreateWindowAndRenderer("GTA III (N-Gage)", w * kScale, h * kScale, 0, &g_window, &g_renderer)) {
		SDL_Quit();
		return -1;
	}
	g_texture = SDL_CreateTexture(g_renderer, SDL_PIXELFORMAT_XRGB4444, SDL_TEXTUREACCESS_STREAMING, w, h);
	SDL_SetTextureScaleMode(g_texture, SDL_SCALEMODE_NEAREST);
	ngshell_info info = {g_window, nullptr, nullptr, w, h, 12};
	int rc = open ? open(&info, user) : 0;
	if(rc == 0)
		while(Pump() && frame(user)) {}
	if(close) close(user);
	SDL_DestroyTexture(g_texture);
	SDL_DestroyRenderer(g_renderer);
	SDL_DestroyWindow(g_window);
	g_texture = nullptr;
	g_renderer = nullptr;
	g_window = nullptr;
	SDL_Quit();
	return rc;
}

extern "C" int
ngshell_poll(ngshell_event *ev)
{
	if(!ev || g_head == g_tail) return 0;
	*ev = g_queue[g_head];
	g_head = (g_head + 1) % kQueue;
	return 1;
}

extern "C" uint32_t
ngshell_keys(void)
{ return g_keys; }
extern "C" uint32_t
ngshell_ms(void)
{ return (uint32_t)SDL_GetTicks(); }

extern "C" void
ngshell_present(const uint16_t *pixels, int width, int height)
{
	if(!g_texture) return;
	// 0x0RGB is XRGB4444
	SDL_UpdateTexture(g_texture, nullptr, pixels, width * 2);
	SDL_RenderClear(g_renderer);
	SDL_RenderTexture(g_renderer, g_texture, nullptr, nullptr);
	SDL_RenderPresent(g_renderer);
	(void)height;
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
