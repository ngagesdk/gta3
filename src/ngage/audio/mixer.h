// mixer.h - integer software mixer for the N-Gage sound backend (and its PC
// counterpart): mono 16-bit output at one rate (8 kHz on the device).
//
// Voices play IMA ADPCM sounds from memory (NgSfxEntry layout, ima_adpcm.h)
// with a pitch (source Hz), volume 0..127 and optional loop region; streams
// play WAVE_FORMAT_IMA_ADPCM files from disk block by block. Decoding is
// done one 505-sample block at a time into a per-voice buffer, resampling
// is linear interpolation with a Q16 step. Cost at 8 kHz: ~30-40 cycles per
// voice per output sample (16 voices ~ 5 M cycles/s on the ARM920T).
#pragma once
#include <stdint.h>
#include <stdio.h>
#include "ima_adpcm.h"

namespace ng {

enum { kMixBlockBytes = 256, kMixBlockSamples = 505 };

struct Sound
{
	const uint8_t *adpcm;   // kMixBlockBytes blocks, last one may be short
	uint32_t bytes;
	uint32_t numSamples;
	uint32_t rate;          // base frequency, Hz
};

class Voice
{
public:
	void Start(const Sound &s, uint32_t freq, int volume, int32_t loopStart, int32_t loopEnd, int loopCount);
	void Stop() { m_playing = false; }
	bool Playing() const { return m_playing; }
	void SetFrequency(uint32_t freq);
	void SetVolume(int volume) { m_volume = volume < 0 ? 0 : volume > 127 ? 127 : volume; }
	void SetLoop(int32_t loopStart, int32_t loopEnd, int loopCount);   // loopCount 0 = forever, 1 = no loop
	// Adds n samples (scaled by volume*master/127/127) into acc.
	void Mix(int32_t *acc, int n, int master);
	uint32_t Position() const { return m_pos; }   // in source samples

private:
	// Decoded sample i. Only a block change divides (ARMv4T has no divide
	// instruction: a division per sample made the first device run cost
	// ~139 cycles per voice-sample).
	int16_t Sample(uint32_t i)
	{
		uint32_t k = i - m_blockStart;
		return k < (uint32_t)kMixBlockSamples ? m_buf[k] : SampleSlow(i);
	}
	int16_t SampleSlow(uint32_t i);                 // decodes the block holding sample i
	bool EndOfRegion();
	Sound m_sound = {};
	uint32_t m_outRate = 8000;
	uint32_t m_step = 0;                            // Q16 source samples per output sample
	uint32_t m_pos = 0, m_frac = 0;                // source position
	uint32_t m_loopStart = 0, m_loopEnd = 0;       // [start, end) in samples
	int m_loopsLeft = 1;                            // 0 = forever
	int m_volume = 0;
	bool m_playing = false;
	int m_block = -1;
	uint32_t m_blockStart = kNoBlock;               // first sample in m_buf
	int16_t m_buf[kMixBlockSamples];
	static constexpr uint32_t kNoBlock = 0x80000000u;   // no sound is that long
	friend class Mixer;
};

// Length of a WAV IMA ADPCM file in ms from its header only (0 if it cannot be
// read). The game asks for every track's length at start (cMusicManager).
uint32_t WavLengthMs(const char *path);

// A WAV IMA ADPCM file played from disk (radio, cutscene audio, scanner).
// The file is read only by Service() (game loop), in large reads into a ring
// of compressed blocks (8 KB = ~2 s at 8 kHz); Mix() (audio callback) decodes
// from memory only. With reads in the audio path, MMC seeks underflowed the
// 100 ms output buffer whenever a stream started (device run 5).
class Stream
{
public:
	~Stream() { Close(); }
	void Reset();                                   // close (if open) and set every field
	bool Open(const char *path);                    // parses the header; does not start
	void Close();
	bool IsOpen() const { return m_file != nullptr; }
	bool Seek(uint32_t ms);                         // also refills the ring
	void Service();                                 // top up the ring from the file (game loop)
	int Starved() const { return m_starved; }       // mixes that found the ring empty
	void Play(bool on) { m_playing = on && m_file; }
	bool Playing() const { return m_playing; }
	bool Finished() const { return m_file && m_pos >= m_numSamples; }
	void SetVolume(int volume) { m_volume = volume < 0 ? 0 : volume > 127 ? 127 : volume; }
	// effect streams (mission audio) follow the sfx master volume, not the music one
	void SetEffect(bool effect) { m_effect = effect; }
	bool Effect() const { return m_effect; }
	uint32_t PositionMs() const;
	uint32_t LengthMs() const;
	void Mix(int32_t *acc, int n, int master, uint32_t outRate);

private:
	bool Fill();                                    // decode the next block from the ring
	// ring size, and the most Service()/Seek() read at once: a frame that reads
	// a lot blocks the active scheduler (audio refills) for that long
	enum { kRingBytes = 8192, kReadPerCall = 2048 };
	FILE *m_file = nullptr;
	long m_data = 0;                                // file offset of the data chunk
	uint32_t m_dataBytes = 0, m_rate = 8000, m_numSamples = 0;
	int m_blockBytes = kMixBlockBytes;
	uint32_t m_pos = 0;                             // next sample to output
	uint32_t m_frac = 0;
	int m_volume = 127;
	bool m_playing = false;
	bool m_effect = false;
	int16_t m_buf[1 + 2 * (2048 - 4)];             // decoded block, up to 2048-byte blocks
	uint32_t m_bufFirst = 0, m_bufCount = 0;       // samples [first, first+count) in m_buf
	uint8_t m_ring[kRingBytes];                     // compressed blocks
	int m_ringCap = 0;                              // blocks that fit
	int m_ringHead = 0, m_ringCount = 0;            // oldest slot, blocks held
	uint32_t m_ringFirstBlock = 0;                  // file block index in the head slot
	uint32_t m_totalBlocks = 0;
	long m_filePos = -1;                            // current file offset (avoid seeks)
	int m_starved = 0;
};

class Mixer
{
public:
	enum { kMaxVoices = 48, kMaxStreams = 2 };
	explicit Mixer(uint32_t outRate = 8000) { Reset(outRate); }
	// Stops everything and sets every field. Call it at startup as well: on the
	// device a global Mixer must not depend on its constructor having run
	// (first bench/shelltest run: silent output, master volumes read as 0).
	void Reset(uint32_t outRate);
	uint32_t Rate() const { return m_outRate; }
	int SfxMaster() const { return m_sfxMaster; }
	int MusicMaster() const { return m_musicMaster; }
	Voice &GetVoice(int i) { m_voices[i].m_outRate = m_outRate; return m_voices[i]; }
	Stream &GetStream(int i) { return m_streams[i]; }
	void SetMasterVolume(int sfx, int music) { m_sfxMaster = sfx; m_musicMaster = music; }   // 0..127
	// Mixes n output samples (any n; internally in chunks). Audio callback.
	void Mix(int16_t *out, int n);
	// Reads ahead for the streams. Call from the game loop (every frame).
	void Service();

private:
	uint32_t m_outRate;
	int m_sfxMaster = 127, m_musicMaster = 127;
	Voice m_voices[kMaxVoices];
	Stream m_streams[kMaxStreams];
};

} // namespace ng
