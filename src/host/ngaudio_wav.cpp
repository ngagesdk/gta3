// ngaudio_wav.cpp - ngaudio.h without a sound device: pulls the mixer in
// step with the headless shell's clock and writes the output to a WAV file
// (NGAUDIO_WAV, default ngaudio_out.wav). Pair with ngshell_headless.cpp.
// ngaudio_pump() must be called once per frame (it fills rate*50 ms).
#include "ngaudio.h"
#include <stdio.h>
#include <stdlib.h>
#include <vector>

namespace {
ngaudio_fill_fn g_fill;
void *g_user;
FILE *g_wav;
int g_rate;
unsigned g_samples;

void Header()
{
	unsigned bytes = g_samples * 2;
	unsigned v[] = { 0x46464952, 36 + bytes, 0x45564157, 0x20746d66, 16, 0x00010001, (unsigned)g_rate, (unsigned)g_rate * 2, 0x00100002, 0x61746164, bytes };
	fseek(g_wav, 0, SEEK_SET);
	fwrite(v, 4, 11, g_wav);
	fseek(g_wav, 0, SEEK_END);
}
} // namespace

extern "C" int ngaudio_open(int rate, int, ngaudio_fill_fn fill, void *user)
{
	if(g_fill || !fill) return -1;
	g_fill = fill; g_user = user; g_rate = rate; g_samples = 0;
	const char *path = getenv("NGAUDIO_WAV") ? getenv("NGAUDIO_WAV") : "ngaudio_out.wav";
	g_wav = fopen(path, "wb");
	if(g_wav) Header();
	return 0;
}

extern "C" void ngaudio_pump(void)
{
	if(!g_fill) return;
	static std::vector<int16_t> buf;
	int n = g_rate / 20;   // 50 ms, the headless frame
	buf.resize(n);
	g_fill(buf.data(), n, g_user);
	if(g_wav) { fwrite(buf.data(), 2, n, g_wav); g_samples += n; }
}

extern "C" void ngaudio_close(void)
{
	if(g_wav) { Header(); fclose(g_wav); }
	g_wav = nullptr; g_fill = nullptr;
}

extern "C" void ngaudio_set_volume(int) {}   // the WAV keeps the mixer output as is
extern "C" void ngaudio_lock(void) {}
extern "C" void ngaudio_unlock(void) {}
extern "C" int ngaudio_underflows(void) { return 0; }
extern "C" void ngaudio_set_latency(int) {}
extern "C" int ngaudio_latency(void) { return 0; }
