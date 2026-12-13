// sampman_ngage.cpp - cSampleManager for the N-Gage (AUDIO_NGAGE), and its PC
// build: the same file on both, over
//   ng::SfxCache  - baked sound bank, every sound loaded on demand into a pool
//   ng::Mixer     - integer mono mixer at 8 kHz (voices = channels, 2 streams)
//   ngaudio_*     - output: CMdaAudioOutputStream on the device
//                   (src/ngage/platform/ngaudio_symbian.cpp), SDL3 on the PC
//                   (src/host/ngaudio_sdl.cpp)
// Data (tools/ngage/bake/bake_audio.py): audio/sfx.sdt, audio/sfx.raw and
// audio/<NAME>.wav streams, relative to the data root.
//
// Units: sample lengths and loop points are in output samples (the bank
// stores them so); stream positions and lengths in milliseconds, as on the PC.
// The output is mono: pan is ignored.
#include "common.h"
#ifdef AUDIO_NGAGE
#include "sampman.h"
#include "AudioManager.h"
#include "mixer.h"
#include "sfx_cache.h"
#include "ngaudio.h"
#include "ngshell.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Sound files are opened while CFileMgr may have changed the current directory
// (SetDir("DATA") etc.), so the device uses an absolute path: the game's
// folder (ngshell_app_dir, normally E:\System\Apps\GTA3\); the PC build runs
// from the data folder.
#ifndef NGAGE_DATA_ROOT
#ifdef __SYMBIAN32__
#define NGAGE_DATA_ROOT ngshell_app_dir()
#else
#define NGAGE_DATA_ROOT ""
#endif
#endif
#ifdef __SYMBIAN32__
#define NGAGE_AUDIO_DIR "audio\\"
#else
#define NGAGE_AUDIO_DIR "audio/"
#endif
#ifndef NGAGE_SFX_POOL_BYTES
#define NGAGE_SFX_POOL_BYTES (256 * 1024)
#endif
#define NGAGE_AUDIO_RATE    8000
#define NGAGE_AUDIO_LATENCY 100      // ms; the AudioLatency example's device target
// Radio first: while it plays, a sound not in memory yet is read from the card
// only if it is the first such read this frame and at most this big (~4 s of
// 8 kHz ADPCM); others are not played. Each read lengthens the frame, and the
// output is topped up only between frames: a frame longer than what it holds
// ran it dry, a gap in the radio (and a restart of the output stream).
#define NGAGE_RADIO_MAX_LOAD_BYTES (16 * 1024)
#define NGAGE_RADIO_LOADS_PER_FRAME 1
#define NGAGE_RADIO_LATENCY_MARGIN 100   // ms more output buffered while the radio plays

cSampleManager SampleManager;
bool8 _bSampmanInitialised = FALSE;
uint32 BankStartOffset[MAX_SFX_BANKS];
uint32 nNumMP3s;

namespace {

ng::Mixer gMixer(NGAGE_AUDIO_RATE);
ng::SfxCache gCache;
}
// sounds read from sfx.raw since the start (NgPerf's "perf total")
int NgSfxLoads(void) { return gCache.Loads(); }
namespace {
uint8_t *gPool;
bool gOutputOpen;

struct Channel {
	int32 sfx = -1;
	uint32 freq = 0;
	uint32 volume = 0;
	uint32 loopStart = 0;
	int32 loopEnd = -1;
	uint32 loopCount = 1;
};
Channel gChannels[NUM_CHANNELS];
static_assert((int)NUM_CHANNELS <= (int)ng::Mixer::kMaxVoices, "more channels than mixer voices");

uint8 gStreamFile[MAX_STREAMS];
bool gStreamPaused[MAX_STREAMS];

// only while the output is open: after Terminate there is no audio thread to
// exclude, and the PC output (an SDL stream) no longer exists
struct Lock {
	bool held;
	Lock() : held(gOutputOpen) { if(held) ngaudio_lock(); }
	~Lock() { if(held) ngaudio_unlock(); }
};

void Fill(int16_t *out, int n, void *)
{
	gMixer.Mix(out, n);
}

bool InUse(int sfx, void *)
{
	for(int i = 0; i < NUM_CHANNELS; i++)
		if(gChannels[i].sfx == sfx && gMixer.GetVoice(i).Playing()) return true;
	return false;
}

const NgSfxEntry *Entry(uint32 nSfx) { return gCache.Entry((int)nSfx); }

// The radio is stream 0 played as music: cutscene audio, announcements and the
// city/water ambience use it as an effect stream, mission audio is stream 1.
bool RadioPlaying()
{
	ng::Stream &s = gMixer.GetStream(0);
	return s.Playing() && !s.Effect();
}

int gLoadsThisFrame;   // sounds read from the card since the last Service()

// gCache.Load, held back while the radio plays (NGAGE_RADIO_MAX_LOAD_BYTES)
const uint8_t *LoadSound(uint32 nSfx)
{
	if(gCache.IsLoaded((int)nSfx)) return gCache.Data((int)nSfx);
	if(RadioPlaying()) {
		const NgSfxEntry *e = Entry(nSfx);
		if(!e || e->bytes > NGAGE_RADIO_MAX_LOAD_BYTES || gLoadsThisFrame >= NGAGE_RADIO_LOADS_PER_FRAME)
			return nil;
	}
	gLoadsThisFrame++;
	return gCache.Load((int)nSfx, InUse, nil);
}

// "AUDIO\HEAD.WAV" (PC table) -> "<root>audio/HEAD.wav" (baked)
void StreamPath(uint8 nFile, char *out, size_t size)
{
	const char *s = StreamedNameTable[nFile];
	const char *base = strrchr(s, '\\');
	base = base ? base + 1 : s;
	char name[32];
	size_t n = 0;
	for(; base[n] && base[n] != '.' && n < sizeof(name) - 1; n++) name[n] = base[n];
	name[n] = 0;
	snprintf(out, size, "%s" NGAGE_AUDIO_DIR "%s.wav", NGAGE_DATA_ROOT, name);
}

} // namespace

cSampleManager::cSampleManager(void)
{
	m_nEffectsVolume = m_nMusicVolume = MAX_VOLUME;
	m_nEffectsFadeVolume = m_nMusicFadeVolume = MAX_VOLUME;
	m_nMonoMode = TRUE;
	m_bInitialised = FALSE;
	m_nNumberOfProviders = 0;
}

cSampleManager::~cSampleManager(void) {}

bool8 cSampleManager::IsMP3RadioChannelAvailable(void) { return FALSE; }
void cSampleManager::ReleaseDigitalHandle(void) {}
void cSampleManager::ReacquireDigitalHandle(void) {}

bool8
cSampleManager::Initialise(void)
{
	if(m_bInitialised) return TRUE;
	gMixer.Reset(NGAGE_AUDIO_RATE);   // do not rely on the global's constructor (see mixer.h)
	if(!InitialiseSampleBanks()) return FALSE;
	for(int i = 0; i < MAX_STREAMS; i++) { gStreamFile[i] = NO_TRACK; gStreamPaused[i] = false; }
	gOutputOpen = ngaudio_open(NGAGE_AUDIO_RATE, NGAGE_AUDIO_LATENCY, Fill, nil) == 0;
	if(!gOutputOpen) { debug("sampman: no audio output\n"); }
	UpdateEffectsVolume();
	UpdateStreamsVolume();
	m_bInitialised = TRUE;
	_bSampmanInitialised = TRUE;
	return TRUE;
}

void
cSampleManager::Terminate(void)
{
	if(gOutputOpen) ngaudio_close();
	gOutputOpen = false;
	for(int i = 0; i < MAX_STREAMS; i++) gMixer.GetStream(i).Close();
	for(int i = 0; i < NUM_CHANNELS; i++) gMixer.GetVoice(i).Stop();
	gCache.Close();
	free(gPool);
	gPool = nil;
	m_bInitialised = FALSE;
	_bSampmanInitialised = FALSE;
}

bool8
cSampleManager::InitialiseSampleBanks(void)
{
	if(gCache.Count()) return TRUE;
	char sdt[96], raw[96];
	snprintf(sdt, sizeof(sdt), "%s" NGAGE_AUDIO_DIR "sfx.sdt", NGAGE_DATA_ROOT);
	snprintf(raw, sizeof(raw), "%s" NGAGE_AUDIO_DIR "sfx.raw", NGAGE_DATA_ROOT);
	if(!gPool) gPool = (uint8_t*)malloc(NGAGE_SFX_POOL_BYTES);
	if(!gPool || !gCache.Open(sdt, raw, gPool, NGAGE_SFX_POOL_BYTES)) {
		debug("sampman: cannot open %s\n", sdt);
		return FALSE;
	}
	if(gCache.Count() != TOTAL_AUDIO_SAMPLES)
		debug("sampman: bank has %d sounds, the engine expects %d\n", gCache.Count(), (int)TOTAL_AUDIO_SAMPLES);
	for(int i = 0; i < MAX_SFX_BANKS; i++) BankStartOffset[i] = 0;
	return TRUE;
}

// Called by cAudioManager every frame: stream file reads happen here, never in
// the audio callback (ng::Stream). The lock only matters on the PC.
void
cSampleManager::Service(void)
{
	Lock l;
	gMixer.Service();
	gLoadsThisFrame = 0;
	// The device output is written only between frames: keep its latency
	// target above the recent longest frame (the peak decays 4 ms a frame),
	// so it does not run dry during a slow frame. Sounds start up to that
	// much later; at 5-8 fps the game lags as much anyway.
	static uint32 lastMs, peakMs;
	uint32 now = ngshell_ms();
	if(lastMs != 0){
		uint32 dt = now - lastMs;
		peakMs = peakMs > 4 ? peakMs - 4 : 0;
		if(dt > peakMs) peakMs = dt;
		int want = (int)(peakMs + peakMs / 4) + 40;
		if(RadioPlaying()) want += NGAGE_RADIO_LATENCY_MARGIN;   // room for a sound read in a frame
		if(want < NGAGE_AUDIO_LATENCY) want = NGAGE_AUDIO_LATENCY;
		int cur = ngaudio_latency();
		if(want > cur || cur - want >= 40)
			ngaudio_set_latency(want);
	}
	lastMs = now;
}

bool8 cSampleManager::CheckForAnAudioFileOnCD(void) { return TRUE; }
char cSampleManager::GetCDAudioDriveLetter(void) { return 'E'; }

void
cSampleManager::UpdateEffectsVolume(void)
{
	Lock l;
	gMixer.SetMasterVolume(m_nEffectsVolume * m_nEffectsFadeVolume / MAX_VOLUME,
	                       m_nMusicVolume * m_nMusicFadeVolume / MAX_VOLUME);
}

void cSampleManager::UpdateStreamsVolume(void) { UpdateEffectsVolume(); }
void cSampleManager::SetEffectsMasterVolume(uint8 nVolume) { m_nEffectsVolume = nVolume; UpdateEffectsVolume(); }
void cSampleManager::SetMusicMasterVolume(uint8 nVolume) { m_nMusicVolume = nVolume; UpdateEffectsVolume(); }
void cSampleManager::SetEffectsFadeVolume(uint8 nVolume) { m_nEffectsFadeVolume = nVolume; UpdateEffectsVolume(); }
void cSampleManager::SetMusicFadeVolume(uint8 nVolume) { m_nMusicFadeVolume = nVolume; UpdateEffectsVolume(); }
void cSampleManager::SetMonoMode(bool8 nMode) { m_nMonoMode = nMode; }

// Sounds load on demand (sfx_cache.h): banks are always "loaded".
bool8 cSampleManager::LoadSampleBank(uint8 nBank) { return nBank < MAX_SFX_BANKS; }
void cSampleManager::UnloadSampleBank(uint8) {}
void cSampleManager::UnloadUnusedSampleBank() {}
int8 cSampleManager::IsSampleBankLoaded(uint8 nBank) { return nBank < MAX_SFX_BANKS ? LOADING_STATUS_LOADED : LOADING_STATUS_NOT_LOADED; }

uint8
cSampleManager::IsPedCommentLoaded(uint32 nComment)
{
	return gCache.IsLoaded((int)nComment) ? LOADING_STATUS_LOADED : LOADING_STATUS_NOT_LOADED;
}

int32 cSampleManager::_GetPedCommentSlot(uint32 nComment) { return gCache.IsLoaded((int)nComment) ? 0 : -1; }

bool8
cSampleManager::LoadPedComment(uint32 nComment)
{
	Lock l;   // the pool may be rewritten: keep the mixer out meanwhile
	return LoadSound(nComment) != nil;
}

int32 cSampleManager::GetBankContainingSound(uint32) { return SFX_BANK_0; }

uint32 cSampleManager::GetSampleBaseFrequency(uint32 nSample) { const NgSfxEntry *e = Entry(nSample); return e ? e->rate : NGAGE_AUDIO_RATE; }
uint32 cSampleManager::GetSampleLoopStartOffset(uint32 nSample) { const NgSfxEntry *e = Entry(nSample); return e ? (uint32)e->loopStart : 0; }
int32 cSampleManager::GetSampleLoopEndOffset(uint32 nSample) { const NgSfxEntry *e = Entry(nSample); return e ? e->loopEnd : -1; }
uint32 cSampleManager::GetSampleLength(uint32 nSample) { const NgSfxEntry *e = Entry(nSample); return e ? e->numSamples : 0; }

bool8 cSampleManager::UpdateReverb(void) { return FALSE; }
void cSampleManager::SetChannelReverbFlag(uint32, bool8) {}

bool8
cSampleManager::InitialiseChannel(uint32 nChannel, uint32 nSfx, uint8 nBank)
{
	if(nChannel >= NUM_CHANNELS || nSfx >= (uint32)gCache.Count()) return FALSE;
	Lock l;
	gMixer.GetVoice(nChannel).Stop();
	Channel &c = gChannels[nChannel];
	c.sfx = -1;
	if(!LoadSound(nSfx)) return FALSE;
	const NgSfxEntry *e = Entry(nSfx);
	c.sfx = (int32)nSfx;
	c.freq = e->rate;
	c.loopStart = 0;
	c.loopEnd = -1;
	c.loopCount = 1;
	return TRUE;
}

void
cSampleManager::SetChannelVolume(uint32 nChannel, uint32 nVolume)
{
	if(nChannel >= NUM_CHANNELS) return;
	Lock l;
	gChannels[nChannel].volume = nVolume > MAX_VOLUME ? MAX_VOLUME : nVolume;
	gMixer.GetVoice(nChannel).SetVolume((int)gChannels[nChannel].volume);
}

void cSampleManager::SetChannelPan(uint32, uint32) {}   // mono output

void
cSampleManager::SetChannelFrequency(uint32 nChannel, uint32 nFreq)
{
	if(nChannel >= NUM_CHANNELS) return;
	Lock l;
	gChannels[nChannel].freq = nFreq;
	gMixer.GetVoice(nChannel).SetFrequency(nFreq);
}

void
cSampleManager::SetChannelLoopPoints(uint32 nChannel, uint32 nLoopStart, int32 nLoopEnd)
{
	if(nChannel >= NUM_CHANNELS) return;
	gChannels[nChannel].loopStart = nLoopStart;
	gChannels[nChannel].loopEnd = nLoopEnd;
}

void
cSampleManager::SetChannelLoopCount(uint32 nChannel, uint32 nLoopCount)
{
	if(nChannel >= NUM_CHANNELS) return;
	gChannels[nChannel].loopCount = nLoopCount;   // 0 = forever, 1 = once
}

bool8
cSampleManager::GetChannelUsedFlag(uint32 nChannel)
{
	if(nChannel >= NUM_CHANNELS) return FALSE;
	Lock l;
	return gMixer.GetVoice(nChannel).Playing();
}

void
cSampleManager::StartChannel(uint32 nChannel)
{
	if(nChannel >= NUM_CHANNELS) return;
	Channel &c = gChannels[nChannel];
	Lock l;
	const uint8_t *data = c.sfx >= 0 ? gCache.Data(c.sfx) : nil;
	if(!data) return;   // evicted since InitialiseChannel (pool too small)
	const NgSfxEntry *e = Entry((uint32)c.sfx);
	ng::Sound s = { data, e->bytes, e->numSamples, e->rate };
	gMixer.GetVoice(nChannel).Start(s, c.freq, (int)c.volume, (int32)c.loopStart, c.loopEnd, (int)c.loopCount);
}

void
cSampleManager::StopChannel(uint32 nChannel)
{
	if(nChannel >= NUM_CHANNELS) return;
	Lock l;
	gMixer.GetVoice(nChannel).Stop();
}

// ---------------------------------------------------------------- streams

void
cSampleManager::PreloadStreamedFile(uint8 nFile, uint8 nStream, uint32_t)
{
	if(nFile >= TOTAL_STREAMED_SOUNDS || nStream >= MAX_STREAMS) return;
	char path[96];
	StreamPath(nFile, path, sizeof(path));
	Lock l;
	ng::Stream &s = gMixer.GetStream(nStream);
	gStreamFile[nStream] = s.Open(path) ? nFile : NO_TRACK;
	gStreamPaused[nStream] = false;
}

void
cSampleManager::PauseStream(bool8 nPauseFlag, uint8 nStream)
{
	if(nStream >= MAX_STREAMS) return;
	Lock l;
	ng::Stream &s = gMixer.GetStream(nStream);
	if(nPauseFlag && s.Playing()) { s.Play(false); gStreamPaused[nStream] = true; }
	else if(!nPauseFlag && gStreamPaused[nStream]) { s.Play(true); gStreamPaused[nStream] = false; }
}

void
cSampleManager::StartPreloadedStreamedFile(uint8 nStream)
{
	if(nStream >= MAX_STREAMS) return;
	Lock l;
	gMixer.GetStream(nStream).Play(true);
}

bool8
cSampleManager::StartStreamedFile(uint8 nFile, uint32 nPos, uint8 nStream)
{
	if(nFile >= TOTAL_STREAMED_SOUNDS || nStream >= MAX_STREAMS) return FALSE;
	PreloadStreamedFile(nFile, nStream);
	Lock l;
	ng::Stream &s = gMixer.GetStream(nStream);
	if(!s.IsOpen()) return FALSE;
	s.Seek(nPos);
	s.Play(true);
	return TRUE;
}

void
cSampleManager::StopStreamedFile(uint8 nStream)
{
	if(nStream >= MAX_STREAMS) return;
	Lock l;
	gMixer.GetStream(nStream).Close();
	gStreamFile[nStream] = NO_TRACK;
	gStreamPaused[nStream] = false;
}

int32
cSampleManager::GetStreamedFilePosition(uint8 nStream)
{
	if(nStream >= MAX_STREAMS) return 0;
	Lock l;
	return (int32)gMixer.GetStream(nStream).PositionMs();
}

void
cSampleManager::SetStreamedVolumeAndPan(uint8 nVolume, uint8, bool8 nEffectFlag, uint8 nStream)
{
	if(nStream >= MAX_STREAMS) return;
	Lock l;
	ng::Stream &s = gMixer.GetStream(nStream);
	s.SetVolume(nVolume > MAX_VOLUME ? MAX_VOLUME : nVolume);
	s.SetEffect(nEffectFlag != 0);
}

// The argument is a stream FILE (track) index, despite its name in sampman.h
// (MusicManager asks for every track at start, as sampman_oal's length table).
// Measured from the WAV header on first use and cached.
static uint32 gStreamLengthMs[TOTAL_STREAMED_SOUNDS];	// 0 = not measured yet

int32
cSampleManager::GetStreamedFileLength(uint8 nFile)
{
	if(nFile >= TOTAL_STREAMED_SOUNDS) return 1;
	if(gStreamLengthMs[nFile] == 0) {
		char path[96];
		StreamPath(nFile, path, sizeof(path));
		uint32 ms = ng::WavLengthMs(path);
		gStreamLengthMs[nFile] = ms ? ms : 1;	// missing file: callers take positions modulo the length
	}
	return (int32)gStreamLengthMs[nFile];
}

bool8
cSampleManager::IsStreamPlaying(uint8 nStream)
{
	if(nStream >= MAX_STREAMS) return FALSE;
	Lock l;
	return gMixer.GetStream(nStream).Playing() || gStreamPaused[nStream];
}

#endif // AUDIO_NGAGE
