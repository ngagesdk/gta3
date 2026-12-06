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
/* Underflows since open (diagnostics, written to the log). */
int  ngaudio_underflows(void);

#ifdef __cplusplus
}
#endif
#endif
