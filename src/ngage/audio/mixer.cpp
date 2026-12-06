// mixer.cpp - see mixer.h.
#include "mixer.h"
#include <string.h>

namespace ng {

static inline uint32_t StepFor(uint32_t freq, uint32_t outRate)
{
	// Q16 source samples per output sample; integer division once per change
	return outRate ? (uint32_t)(((uint64_t)freq << 16) / outRate) : 0;
}

// ---------------------------------------------------------------- Voice

void Voice::Start(const Sound &s, uint32_t freq, int volume, int32_t loopStart, int32_t loopEnd, int loopCount)
{
	m_sound = s;
	m_pos = m_frac = 0;
	m_block = -1;
	m_blockStart = kNoBlock;
	SetFrequency(freq ? freq : s.rate);
	SetVolume(volume);
	SetLoop(loopStart, loopEnd, loopCount);
	m_playing = s.adpcm && s.numSamples > 0;
}

void Voice::SetFrequency(uint32_t freq)
{
	m_step = StepFor(freq, m_outRate);
}

void Voice::SetLoop(int32_t loopStart, int32_t loopEnd, int loopCount)
{
	uint32_t n = m_sound.numSamples;
	m_loopStart = loopStart > 0 && (uint32_t)loopStart < n ? (uint32_t)loopStart : 0;
	m_loopEnd = loopEnd > 0 && (uint32_t)loopEnd <= n ? (uint32_t)loopEnd : n;
	if(m_loopEnd <= m_loopStart) { m_loopStart = 0; m_loopEnd = n; }
	m_loopsLeft = loopCount < 0 ? 1 : loopCount;
}

// At the end of the loop region: false = stopped. When the loops are used
// up, the rest of the sound after the region plays once (as on the PC).
bool Voice::EndOfRegion()
{
	if(m_loopsLeft == 1) {
		if(m_loopEnd < m_sound.numSamples) { m_loopEnd = m_sound.numSamples; return true; }
		m_playing = false;
		return false;
	}
	if(m_loopsLeft > 1) m_loopsLeft--;
	return true;
}

int16_t Voice::SampleSlow(uint32_t i)
{
	int b = (int)(i / kMixBlockSamples);
	uint32_t off = (uint32_t)b * kMixBlockBytes;
	int bytes = off < m_sound.bytes ? (int)(m_sound.bytes - off) : 0;
	if(bytes > kMixBlockBytes) bytes = kMixBlockBytes;
	if(bytes <= 0 || ImaDecodeBlock(m_sound.adpcm + off, bytes, m_buf) == 0) memset(m_buf, 0, sizeof(m_buf));
	m_block = b;
	m_blockStart = (uint32_t)b * kMixBlockSamples;
	return m_buf[i - m_blockStart];
}

void Voice::Mix(int32_t *acc, int n, int master)
{
	if(!m_playing) return;
	int gain = m_volume * master;                   // 0..16129, applied >> 14
	if(gain == 0) {
		// silent: still advance so timing matches
		uint64_t adv = (uint64_t)m_step * n + m_frac;
		m_pos += (uint32_t)(adv >> 16); m_frac = (uint32_t)adv & 0xFFFF;
		while(m_pos >= m_loopEnd) {
			if(!EndOfRegion()) return;
			uint32_t len = m_loopEnd - m_loopStart;
			if(m_pos >= m_loopEnd) m_pos = m_loopStart + (m_pos - m_loopEnd) % (len ? len : 1);
		}
		return;
	}
	for(int k = 0; k < n; k++) {
		if(m_pos >= m_loopEnd) {
			if(!EndOfRegion()) return;
			if(m_pos >= m_loopEnd) {
				m_pos = m_loopStart + (m_pos - m_loopEnd);
				if(m_pos >= m_loopEnd) m_pos = m_loopStart;
			}
		}
		int32_t a = Sample(m_pos);
		uint32_t next = m_pos + 1 < m_loopEnd ? m_pos + 1 :
		                m_loopsLeft != 1 ? m_loopStart : (m_pos + 1 < m_sound.numSamples ? m_pos + 1 : m_pos);
		int32_t b = Sample(next);
		int32_t s = a + (((b - a) * (int32_t)m_frac) >> 16);
		acc[k] += (s * gain) >> 14;
		m_frac += m_step;
		m_pos += m_frac >> 16;
		m_frac &= 0xFFFF;
	}
}

// ---------------------------------------------------------------- Stream

static uint32_t U32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static uint32_t U16(const uint8_t *p) { return p[0] | p[1] << 8; }

bool Stream::Open(const char *path)
{
	Close();
	FILE *f = fopen(path, "rb");
	if(!f) return false;
	uint8_t h[12];
	if(fread(h, 1, 12, f) != 12 || U32(h) != 0x46464952 || U32(h + 8) != 0x45564157) { fclose(f); return false; }
	bool fmt = false;
	for(;;) {
		uint8_t c[8];
		if(fread(c, 1, 8, f) != 8) break;
		uint32_t id = U32(c), len = U32(c + 4);
		if(id == 0x20746d66 && len >= 16) {                       // "fmt "
			uint8_t b[20] = {};
			if(fread(b, 1, len < 20 ? len : 20, f) != (len < 20 ? len : 20)) break;
			if(len > 20) fseek(f, (long)(len - 20), SEEK_CUR);
			if(U16(b) != 0x11 || U16(b + 2) != 1) break;          // mono IMA ADPCM only
			m_rate = U32(b + 4);
			m_blockBytes = (int)U16(b + 12);
			if(m_blockBytes <= 4 || m_blockBytes > 2048 || m_rate == 0) break;
			fmt = true;
		} else if(id == 0x61746164) {                              // "data"
			if(!fmt) break;
			m_data = ftell(f);
			m_dataBytes = len;
			uint32_t full = len / (uint32_t)m_blockBytes, rest = len % (uint32_t)m_blockBytes;
			m_numSamples = full * (uint32_t)ImaBlockSamples(m_blockBytes) + (uint32_t)ImaBlockSamples((int)rest);
			m_file = f;
			m_pos = m_frac = 0;
			m_bufFirst = m_bufCount = 0;
			return true;
		} else
			fseek(f, (long)(len + (len & 1)), SEEK_CUR);
	}
	fclose(f);
	return false;
}

void Stream::Reset()
{
	if(m_file) fclose(m_file);
	m_file = nullptr;
	m_data = 0;
	m_dataBytes = 0; m_rate = 8000; m_numSamples = 0;
	m_blockBytes = kMixBlockBytes;
	m_pos = m_frac = 0;
	m_volume = 127;
	m_playing = false;
	m_effect = false;
	m_bufFirst = m_bufCount = 0;
}

void Stream::Close()
{
	if(m_file) fclose(m_file);
	m_file = nullptr;
	m_playing = false;
}

uint32_t Stream::PositionMs() const { return (uint32_t)((uint64_t)m_pos * 1000 / m_rate); }
uint32_t Stream::LengthMs() const { return (uint32_t)((uint64_t)m_numSamples * 1000 / m_rate); }

bool Stream::Seek(uint32_t ms)
{
	if(!m_file) return false;
	uint64_t s = (uint64_t)ms * m_rate / 1000;
	m_pos = s < m_numSamples ? (uint32_t)s : m_numSamples;
	m_frac = 0;
	m_bufFirst = m_bufCount = 0;
	return true;
}

bool Stream::Fill()
{
	int spb = ImaBlockSamples(m_blockBytes);
	uint32_t block = m_pos / (uint32_t)spb;
	uint32_t off = block * (uint32_t)m_blockBytes;
	if(off >= m_dataBytes) return false;
	int bytes = m_dataBytes - off < (uint32_t)m_blockBytes ? (int)(m_dataBytes - off) : m_blockBytes;
	if(fseek(m_file, m_data + (long)off, SEEK_SET) != 0 || fread(m_raw, 1, (size_t)bytes, m_file) != (size_t)bytes) return false;
	int n = ImaDecodeBlock(m_raw, bytes, m_buf);
	if(n == 0) return false;
	m_bufFirst = block * (uint32_t)spb;
	m_bufCount = (uint32_t)n;
	return true;
}

void Stream::Mix(int32_t *acc, int n, int master, uint32_t outRate)
{
	if(!m_playing || !m_file) return;
	uint32_t step = StepFor(m_rate, outRate);
	int gain = m_volume * master;
	for(int k = 0; k < n; k++) {
		if(m_pos >= m_numSamples) { m_playing = false; return; }
		if(m_pos < m_bufFirst || m_pos >= m_bufFirst + m_bufCount)
			if(!Fill()) { m_playing = false; return; }
		int32_t s = m_buf[m_pos - m_bufFirst];
		acc[k] += (s * gain) >> 14;
		m_frac += step;
		m_pos += m_frac >> 16;
		m_frac &= 0xFFFF;
	}
}

// ---------------------------------------------------------------- Mixer

void Mixer::Reset(uint32_t outRate)
{
	m_outRate = outRate;
	m_sfxMaster = m_musicMaster = 127;
	for(int i = 0; i < kMaxVoices; i++) {
		Voice &v = m_voices[i];
		v.m_sound = Sound();
		v.m_outRate = outRate;
		v.m_step = v.m_pos = v.m_frac = v.m_loopStart = v.m_loopEnd = 0;
		v.m_loopsLeft = 1;
		v.m_volume = 0;
		v.m_playing = false;
		v.m_block = -1;
		v.m_blockStart = Voice::kNoBlock;
	}
	for(int i = 0; i < kMaxStreams; i++) m_streams[i].Reset();
}

void Mixer::Mix(int16_t *out, int n)
{
	int32_t acc[256];
	while(n > 0) {
		int c = n < 256 ? n : 256;
		memset(acc, 0, sizeof(int32_t) * (size_t)c);
		for(int i = 0; i < kMaxVoices; i++)
			if(m_voices[i].m_playing) m_voices[i].Mix(acc, c, m_sfxMaster);
		for(int i = 0; i < kMaxStreams; i++)
			m_streams[i].Mix(acc, c, m_streams[i].Effect() ? m_sfxMaster : m_musicMaster, m_outRate);
		for(int k = 0; k < c; k++) {
			int32_t s = acc[k];
			out[k] = (int16_t)(s > 32767 ? 32767 : s < -32768 ? -32768 : s);
		}
		out += c; n -= c;
	}
}

} // namespace ng
