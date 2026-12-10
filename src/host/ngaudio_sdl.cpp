// ngaudio_sdl.cpp - ngaudio.h on an SDL3 audio stream (PC counterpart of
// src/ngage/platform/ngaudio_symbian.cpp). SDL pulls from its audio thread;
// the mixer is guarded by the stream lock (ngaudio_lock/unlock).
#include "ngaudio.h"
#include <SDL3/SDL.h>
#include <vector>

namespace {
SDL_AudioStream *g_stream;
ngaudio_fill_fn g_fill;
void *g_user;
int g_underflows;
std::vector<int16_t> g_buf;

void SDLCALL Callback(void *, SDL_AudioStream *stream, int additional, int)
{
	int n = additional / 2;
	if(n <= 0) return;
	if((int)g_buf.size() < n) g_buf.resize(n);
	g_fill(g_buf.data(), n, g_user);   // SDL holds the stream lock here
	SDL_PutAudioStreamData(stream, g_buf.data(), n * 2);
}
} // namespace

extern "C" int ngaudio_open(int rate, int latency_ms, ngaudio_fill_fn fill, void *user)
{
	if(g_stream || !fill) return -1;
	if(!SDL_WasInit(SDL_INIT_AUDIO) && !SDL_InitSubSystem(SDL_INIT_AUDIO)) return -1;
	// device latency close to the N-Gage target: request small device buffers
	char frames[16];
	SDL_snprintf(frames, sizeof(frames), "%d", rate * latency_ms / 1000 / 2);
	SDL_SetHint(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES, frames);
	SDL_AudioSpec spec = { SDL_AUDIO_S16, 1, rate };
	g_fill = fill; g_user = user; g_underflows = 0;
	g_stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, Callback, nullptr);
	if(!g_stream) return -1;
	ngaudio_set_volume(NGAUDIO_DEFAULT_VOLUME);
	SDL_ResumeAudioStreamDevice(g_stream);
	return 0;
}

extern "C" void ngaudio_close(void)
{
	if(g_stream) SDL_DestroyAudioStream(g_stream);
	g_stream = nullptr;
}

extern "C" void ngaudio_set_volume(int percent)
{
	if(percent < 0) percent = 0;
	if(percent > 100) percent = 100;
	if(g_stream) SDL_SetAudioStreamGain(g_stream, percent / 100.0f);
}

extern "C" void ngaudio_lock(void) { if(g_stream) SDL_LockAudioStream(g_stream); }
extern "C" void ngaudio_unlock(void) { if(g_stream) SDL_UnlockAudioStream(g_stream); }
extern "C" int ngaudio_underflows(void) { return g_underflows; }
extern "C" void ngaudio_set_latency(int) {}   // SDL's own thread keeps the device fed
extern "C" int ngaudio_latency(void) { return 0; }
