// shelltest.cpp - device test of the game's platform layer before the game
// links: ngshell (active-scheduler frames, key events), ngaudio (low-latency
// CMdaAudioOutputStream) and the sound core (sfx bank cache + mixer), drawn
// through rd::RasterTarget. The same file builds for the PC (SDL3).
//
// Data: the baked audio (tools/ngage/bake/bake_audio.py) in E:\gta3\audio on the
// device, ./audio on the PC. Log: E:\gta3shell.txt / shelltest.txt.
//
// Keys: 1-9 play sounds from the bank, joystick up/down = pitch of the
// looping sound started by 5 (joystick press stops it), 0 = start/stop a
// radio stream, right soft key = quit.
// Screen: one square per held key (top), one bar per playing voice (middle),
// the bottom bar flashes each second; background turns red after an underflow.
#include "nr_target.h"
#include "mixer.h"
#include "sfx_cache.h"
extern "C" {
#include "ngaudio.h"
#include "ngshell.h"
}
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <errno.h>

#ifdef GTA_NGAGE_HOST
#include "nr_target_host.h"
#define DATA "audio/"
#define LOGFILE "shelltest.txt"
#else
namespace rd { bool OpenNgageTarget(void *nativeWindow, void *wsSession, void *screenDevice); void CloseNgageTarget(); }
#define DATA "E:\\gta3\\audio\\"
#define LOGFILE "E:\\gta3shell.txt"
#endif

#ifdef NGAGE_FX_CHECK
void fx::OverflowTrap(const char *) {}
#endif

namespace {

enum { kRate = 8000, kLatencyMs = 100, kPool = 512 * 1024, kSounds = 9 };

FILE *g_log;
ng::Mixer g_mixer(kRate);
ng::SfxCache g_cache;
uint8_t *g_pool;
int g_sounds[kSounds];        // sound ids for keys 1-9
int g_loopSound = -1;         // a looping sound for the pitch test
uint32_t g_loopFreq;
bool g_streamOn;
uint32_t g_frames, g_lastSecond, g_secondFrames, g_fps;
int g_lastUnderflows;
bool g_flash, g_underflowSeen;
uint16_t g_solid[8][4];       // 2x2 solid textures

// Startup probes (logged first): initialised data and a dynamic initialiser
// that must run before main (crt0_exe runs .init_array).
int g_dataProbe = 0x1234;
__attribute__((noinline)) int ProbeValue() { static volatile int v = 0x5678; return v; }
struct CtorProbe { int value; CtorProbe() : value(ProbeValue()) {} };
CtorProbe g_ctorProbe;

void Log(const char *fmt, ...)
{
	if(!g_log) return;
	va_list ap;
	va_start(ap, fmt);
	vfprintf(g_log, fmt, ap);
	va_end(ap);
	fflush(g_log);
}

void Fill(int16_t *out, int n, void *) { g_mixer.Mix(out, n); }

int g_voiceSfx[ng::Mixer::kMaxVoices];   // sound each voice was started with

bool InUse(int sfx, void *)
{
	for(int i = 0; i < ng::Mixer::kMaxVoices; i++)
		if(g_voiceSfx[i] == sfx && g_mixer.GetVoice(i).Playing()) return true;
	return false;
}

void PlaySound(int voice, int sfx, uint32_t freq, int loops)
{
	ngaudio_lock();
	const uint8_t *d = g_cache.Load(sfx, InUse, nullptr);
	const NgSfxEntry *e = g_cache.Entry(sfx);
	if(d && e) {
		ng::Sound s = { d, e->bytes, e->numSamples, e->rate };
		g_mixer.GetVoice(voice).Start(s, freq ? freq : e->rate, 110, e->loopStart, e->loopEnd, loops);
		g_voiceSfx[voice] = sfx;
	}
	ngaudio_unlock();
	Log("play voice %d sfx %d (%s)\n", voice, sfx, d ? "ok" : "load failed");
}

// Mixer cost: 8 voices mixed for at least 2 s of wall time (the clock ticks
// every 15.625 ms, so short runs only measure the tick), reported as output
// samples per second and cycles per voice-sample at 104 MHz.
void MeasureMixer()
{
	int voices = 0;
	for(int v = 0; v < 8; v++) {
		int sfx = g_loopSound >= 0 ? g_loopSound : g_sounds[v % kSounds];
		const uint8_t *d = g_cache.Load(sfx, nullptr, nullptr);
		const NgSfxEntry *e = g_cache.Entry(sfx);
		if(!d) continue;
		ng::Sound s = { d, e->bytes, e->numSamples, e->rate };
		g_mixer.GetVoice(v).Start(s, e->rate + 300 * v, 100, e->loopStart, e->loopEnd, 0);
		voices++;
	}
	static int16_t buf[1024];
	uint32_t t0 = ngshell_ms(), ms = 0, n = 0;
	while(ms < 2000) {
		for(int i = 0; i < 8; i++) { g_mixer.Mix(buf, 1024); n += 1024; }
		ms = ngshell_ms() - t0;
		if(ms == 0 && n > 50u * 1000u * 1000u) break;   // clock not advancing (headless PC run)
	}
	int playing = 0;
	for(int v = 0; v < 8; v++) { playing += g_mixer.GetVoice(v).Playing(); g_mixer.GetVoice(v).Stop(); }
	if(ms == 0) { Log("mixer: clock did not advance, no measurement\n"); return; }
	// the silent fast path (volume 0) costs one step per call, not per sample:
	// a real measurement must mix audibly
	Log("mixer state: rate %u, masters %d/%d\n", g_mixer.Rate(), g_mixer.SfxMaster(), g_mixer.MusicMaster());
	uint32_t perSecond = (uint32_t)((uint64_t)n * 1000u / ms);              // output samples per second
	uint32_t cpu = (uint32_t)((uint64_t)kRate * 1000u / perSecond);       // per mille of the CPU at 8 kHz
	uint32_t cycles = voices ? (uint32_t)(104000000ull / ((uint64_t)perSecond * (uint64_t)voices)) : 0;
	Log("mixer: %d voices (%d still playing), %u output samples in %u ms = %u samples/s -> %u.%u%% CPU at 8 kHz, ~%u cycles per voice-sample at 104 MHz\n",
	    voices, playing, n, ms, perSecond, cpu / 10, cpu % 10, cycles);
}

void PickSounds()
{
	int n = g_cache.Count(), k = 0;
	// the resident bank on the PC is the first 459 sounds: spread the keys over it
	for(int i = 0; i < n && i < 459 && k < kSounds; i += 50) {
		int j = i;
		while(j < n && g_cache.Entry(j)->numSamples < 2000) j++;
		if(j < n) g_sounds[k++] = j;
	}
	while(k < kSounds) g_sounds[k++] = 0;
	for(int i = 0; i < n; i++) {
		const NgSfxEntry *e = g_cache.Entry(i);
		if(e->loopEnd != -1 || e->loopStart > 0) { g_loopSound = i; break; }
	}
	if(g_loopSound < 0) g_loopSound = g_sounds[4];
	Log("keys 1-9 -> sounds");
	for(int i = 0; i < kSounds; i++) Log(" %d", g_sounds[i]);
	Log("; loop sound %d\n", g_loopSound);
}

void Quad(int x, int y, int w, int h, int colour)
{
	rd::RasterTarget *t = rd::GetRasterTarget();
	t->SetTexture(g_solid[colour], 1, 1);
	rd::ScreenVertex v[6];
	const int X[6] = { x, x + w, x, x + w, x + w, x }, Y[6] = { y, y, y + h, y, y + h, y + h };
	for(int i = 0; i < 6; i++) { v[i].x = X[i]; v[i].y = Y[i]; v[i].ooz = 0x10000; v[i].u = v[i].v = 0; v[i].light = 255; }
	t->Draw(v, 2);   // both clockwise on screen (y down)
}

int Open(const ngshell_info *info, void *)
{
	g_log = fopen(LOGFILE, "w");
	Log("shelltest: window %dx%d, %d bits\n", info->width, info->height, info->color_bits);
	Log("startup probes: initialised data %s (0x%x), global constructor %s (0x%x); mixer before Reset: rate %u, masters %d/%d\n",
	    g_dataProbe == 0x1234 ? "ok" : "MISSING", g_dataProbe, g_ctorProbe.value == 0x5678 ? "ran" : "DID NOT RUN", g_ctorProbe.value,
	    g_mixer.Rate(), g_mixer.SfxMaster(), g_mixer.MusicMaster());
	g_mixer.Reset(kRate);
	static const uint16_t colours[8] = { 0x0124, 0x0f00, 0x00f0, 0x000f, 0x0ff0, 0x0fff, 0x0f80, 0x0400 };
	for(int c = 0; c < 8; c++) for(int i = 0; i < 4; i++) g_solid[c][i] = colours[c];
#ifdef GTA_NGAGE_HOST
	static host::HostTarget target;
	target.OnPresent([](const std::uint16_t *px, void *) { ngshell_present(px, 176, 208); }, nullptr);
	rd::SetRasterTarget(&target);
#else
	Log("opening CNRenderer\n");
	if(!rd::OpenNgageTarget(info->native_window, info->ws_session, info->screen_device)) { Log("CNRenderer: open failed\n"); return -1; }
	Log("CNRenderer open\n");
#endif
	g_pool = (uint8_t *)malloc(kPool);
	if(!g_pool || !g_cache.Open(DATA "sfx.sdt", DATA "sfx.raw", g_pool, kPool)) {
		// say which step failed: pool, a missing file, or a bad header
		Log("cannot open the sound bank in %s (pool %s)\n", DATA, g_pool ? "ok" : "malloc failed");
		const char *names[2] = { DATA "sfx.sdt", DATA "sfx.raw" };
		for(int i = 0; i < 2; i++) {
			FILE *f = fopen(names[i], "rb");
			if(!f) { Log("  %s: cannot open (errno %d)\n", names[i], errno); continue; }
			unsigned char h[12] = {};
			size_t n = fread(h, 1, sizeof(h), f);
			fseek(f, 0, SEEK_END);
			Log("  %s: %ld bytes, first bytes %02x %02x %02x %02x %02x %02x %02x %02x (read %d)\n", names[i], ftell(f),
			    h[0], h[1], h[2], h[3], h[4], h[5], h[6], h[7], (int)n);
			fclose(f);
		}
		Log("  expected sfx.sdt to start 4e 53 46 58 01 00 00 01 (NSFX, version 1, 256-byte blocks)\n");
		return 0;   // keep running: shell and keys can still be tested
	}
	Log("sound bank: %d sounds\n", g_cache.Count());   // steps logged so a device crash shows where
	PickSounds();
	MeasureMixer();
	int rc = ngaudio_open(kRate, kLatencyMs, Fill, nullptr);
	Log("ngaudio_open: %d\n", rc);
	return 0;
}

int Frame(void *)
{
	ngshell_event e;
	while(ngshell_poll(&e)) {
		if(e.type == NGS_EVENT_FOCUS_LOST || e.type == NGS_EVENT_FOCUS_GAINED) {
			Log("focus %s\n", e.type == NGS_EVENT_FOCUS_LOST ? "lost" : "gained");
			g_mixer.SetMasterVolume(e.type == NGS_EVENT_FOCUS_LOST ? 0 : 127, e.type == NGS_EVENT_FOCUS_LOST ? 0 : 127);
			continue;
		}
		if(e.type != NGS_EVENT_KEY_DOWN) continue;
		if(e.key == NGS_KEY_SOFTRIGHT) return 0;
		if(!g_cache.Count()) continue;
		if(e.key >= NGS_KEY_1 && e.key <= NGS_KEY_9) {
			int k = e.key - NGS_KEY_1;
			if(k == 4) {
				g_loopFreq = g_cache.Entry(g_loopSound)->rate;
				PlaySound(kSounds, g_loopSound, g_loopFreq, 0);
			} else
				PlaySound(k, g_sounds[k], 0, 1);
		} else if(e.key == NGS_KEY_SELECT) {
			ngaudio_lock(); g_mixer.GetVoice(kSounds).Stop(); ngaudio_unlock();
		} else if(e.key == NGS_KEY_0) {
			ngaudio_lock();
			ng::Stream &s = g_mixer.GetStream(0);
			if(g_streamOn) { s.Close(); g_streamOn = false; }
			else {
				uint32_t t0 = ngshell_ms();
				if(s.Open(DATA "HEAD.wav")) { s.SetVolume(100); s.Play(true); g_streamOn = true; }
				uint32_t dt = ngshell_ms() - t0;   // 15.6 ms resolution; > ~100 ms drains the audio buffer
				ngaudio_unlock();
				Log("stream on: open + first read %u ms\n", dt);
				continue;
			}
			ngaudio_unlock();
			Log("stream %s\n", g_streamOn ? "on" : "off");
		}
	}
	ngaudio_lock();
	g_mixer.Service();   // stream read-ahead: file reads in the frame, not in the audio callback
	int starved = g_mixer.GetStream(0).Starved();
	ngaudio_unlock();
	uint32_t keys = ngshell_keys();
	if(g_mixer.GetVoice(kSounds).Playing() && (keys & (1u << NGS_KEY_UP | 1u << NGS_KEY_DOWN))) {
		g_loopFreq += (keys & 1u << NGS_KEY_UP) ? 60 : -60;
		if(g_loopFreq < 2000) g_loopFreq = 2000;
		if(g_loopFreq > 24000) g_loopFreq = 24000;
		ngaudio_lock(); g_mixer.GetVoice(kSounds).SetFrequency(g_loopFreq); ngaudio_unlock();
	}

	// once per second: fps, underflows, cache
	uint32_t now = ngshell_ms();
	g_frames++; g_secondFrames++;
	if(now - g_lastSecond >= 1000) {
		g_fps = g_secondFrames;
		g_secondFrames = 0;
		g_lastSecond = now;
		g_flash = !g_flash;
		int u = ngaudio_underflows();
		if(u != g_lastUnderflows) { g_underflowSeen = true; g_lastUnderflows = u; }
		Log("t=%u ms frames/s=%u underflows=%d cache loads=%d resident=%u stream starved=%d\n", now, g_fps, u, g_cache.Loads(), g_cache.ResidentBytes(), starved);
	}

	rd::RasterTarget *t = rd::GetRasterTarget();
	t->Begin(g_underflowSeen ? 0x400000 : 0x102040);
	t->SetStates(rd::RasterTarget::ColorWrite | rd::RasterTarget::Texture);
	for(int k = 1; k < NGS_KEY_COUNT; k++)
		if(keys >> k & 1) Quad(4 + (k % 10) * 17, 4 + (k / 10) * 17, 14, 14, 5);
	ngaudio_lock();
	for(int v = 0; v <= kSounds; v++)
		if(g_mixer.GetVoice(v).Playing()) Quad(4 + v * 17, 80, 14, 60, v == kSounds ? 4 : 2);
	bool stream = g_mixer.GetStream(0).Playing();
	ngaudio_unlock();
	if(stream) Quad(4, 150, 168, 10, 3);
	if(g_flash) Quad(4, 190, 168, 10, 6);
	t->Present();
	return 1;
}

void Close(void *)
{
	ngaudio_close();
	g_mixer.GetStream(0).Close();
	g_cache.Close();
	free(g_pool);
	Log("quit after %u frames\n", g_frames);
	if(g_log) fclose(g_log);
#ifdef GTA_NGAGE_HOST
	rd::SetRasterTarget(nullptr);
#else
	rd::CloseNgageTarget();
#endif
}

} // namespace

int main()
{
	return ngshell_run(Open, Frame, Close, nullptr);
}
