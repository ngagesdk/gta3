/* ngaudio.h - audio output for the N-Gage sound backend (pull model).
 *
 * The platform calls fill(out, n, user) whenever it needs n more mono 16-bit
 * samples at the opened rate. Implementations:
 *   device: src/ngage/platform/ngaudio_symbian.cpp - CMdaAudioOutputStream
 *           with the low-latency scheme of Nokia's AudioLatency example
 *           (write only up to the latency target, min write target/8, max
 *           target/2, re-check after target/8 ms or on MaoscBufferCopied).
 *           Its callbacks are active-object events: the game loop must run
 *           inside the active scheduler (one frame per CIdle/timer RunL).
 *   PC:     src/host/ngaudio_sdl.cpp - SDL3 audio stream; fill runs on SDL's
 *           audio thread, so changes to the mixer go between ngaudio_lock()
 *           and ngaudio_unlock() (no-ops on the device, single-threaded).
 */
#ifndef NGAUDIO_H
#define NGAUDIO_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

typedef void (*ngaudio_fill_fn)(int16_t *out, int n, void *user);

/* Starts opening the output (asynchronous on the device). 0 = ok. */
int  ngaudio_open(int rate, int latency_ms, ngaudio_fill_fn fill, void *user);
void ngaudio_close(void);
void ngaudio_lock(void);
void ngaudio_unlock(void);
/* Output volume in percent of the device maximum. Default NGAUDIO_DEFAULT_VOLUME:
 * 15 % on the device (Nokia's AudioLatency example uses MaxVolume()/4, which
 * was still too loud; full volume is far too loud), 100 % on the PC. The game's own volume settings
 * act on the mixer's master volumes, not on this. */
#ifdef GTA_NGAGE_HOST
#define NGAUDIO_DEFAULT_VOLUME 100
#else
#define NGAUDIO_DEFAULT_VOLUME 15
#endif
void ngaudio_set_volume(int percent);
/* Latency target in ms (clamped to NGAUDIO_MAX_LATENCY_MS). The device writes
 * only between frames: the target must cover the longest frame or the output
 * runs dry every frame. No effect on the PC. */
#define NGAUDIO_MAX_LATENCY_MS 500
void ngaudio_set_latency(int ms);
int  ngaudio_latency(void);
/* Underflows since open (diagnostics, written to the log). */
int  ngaudio_underflows(void);

#ifdef __cplusplus
}
#endif
#endif
