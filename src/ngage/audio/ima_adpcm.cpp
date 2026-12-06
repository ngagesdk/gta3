// ima_adpcm.cpp - IMA ADPCM decoder/encoder (see ima_adpcm.h).
#include "ima_adpcm.h"

namespace ng {

static const int16_t kStep[89] = {
	7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45,
	50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209, 230,
	253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963,
	1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327,
	3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442,
	11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794,
	32767 };
static const int8_t kIndex[16] = { -1, -1, -1, -1, 2, 4, 6, 8, -1, -1, -1, -1, 2, 4, 6, 8 };

static inline int16_t Step(ImaState &s, int code)
{
	// exact form ((2*delta+1)*step)>>3, as ffmpeg's encoder/decoder use it (the
	// classic shift-add approximation drifts from what the encoder tracked)
	int diff = ((2 * (code & 7) + 1) * kStep[s.index]) >> 3;
	s.predictor += (code & 8) ? -diff : diff;
	if(s.predictor > 32767) s.predictor = 32767;
	else if(s.predictor < -32768) s.predictor = -32768;
	s.index += kIndex[code];
	if(s.index < 0) s.index = 0;
	else if(s.index > 88) s.index = 88;
	return (int16_t)s.predictor;
}

static bool Header(const uint8_t *b, int bytes, ImaState &s)
{
	if(bytes < 4 || b[2] > 88) return false;
	s.predictor = (int16_t)(b[0] | b[1] << 8);
	s.index = b[2];
	return true;
}

int ImaDecodeBlock(const uint8_t *b, int bytes, int16_t *out)
{
	ImaState s;
	if(!Header(b, bytes, s)) return 0;
	int n = 0;
	out[n++] = (int16_t)s.predictor;
	for(int i = 4; i < bytes; i++) {
		out[n++] = Step(s, b[i] & 15);
		out[n++] = Step(s, b[i] >> 4);
	}
	return n;
}

int ImaDecodeBlockRange(const uint8_t *b, int bytes, int first, int count, int16_t *out)
{
	ImaState s;
	if(!Header(b, bytes, s) || count <= 0) return 0;
	int total = ImaBlockSamples(bytes);
	if(first < 0) first = 0;
	if(first >= total) return 0;
	if(first + count > total) count = total - first;
	int n = 0, k = 0;
	if(first == 0) out[n++] = (int16_t)s.predictor;
	k = 1;
	for(int i = 4; i < bytes && n < count; i++)
		for(int h = 0; h < 2 && n < count; h++, k++) {
			int16_t v = Step(s, h ? b[i] >> 4 : b[i] & 15);
			if(k >= first) out[n++] = v;
		}
	return n;
}

int ImaEncodeBlock(const int16_t *in, int n, int bytes, uint8_t *b)
{
	int cap = ImaBlockSamples(bytes);
	if(n > cap) n = cap;
	if(n <= 0 || bytes < 4) return 0;
	ImaState s = { in[0], 0 };
	// start with a step index that suits the first difference
	if(n > 1) {
		int d = in[1] - in[0]; if(d < 0) d = -d;
		while(s.index < 88 && kStep[s.index] < d / 2) s.index++;
	}
	b[0] = (uint8_t)(in[0] & 0xFF); b[1] = (uint8_t)((uint16_t)in[0] >> 8); b[2] = (uint8_t)s.index; b[3] = 0;
	int used = 4;
	for(int k = 1; k < cap; k += 2) {
		uint8_t byte = 0;
		for(int h = 0; h < 2; h++) {
			int target = k + h < n ? in[k + h] : s.predictor;   // pad: hold the last value
			int diff = target - s.predictor, step = kStep[s.index], code = 0;
			if(diff < 0) { code = 8; diff = -diff; }
			// delta = round(diff*4/step - 0.5) clamped to 0..7: best match for ((2d+1)*step)>>3
			int d = (diff * 4) / step;
			code |= d > 7 ? 7 : d;
			Step(s, code);
			byte |= (uint8_t)(code << (4 * h));
		}
		b[4 + (k - 1) / 2] = byte;
		if(k < n) used = 4 + (k - 1) / 2 + 1;
	}
	return used;
}

} // namespace ng
