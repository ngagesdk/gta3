// ima_adpcm.h - IMA ADPCM, mono WAV block layout (WAVE_FORMAT_IMA_ADPCM 0x11).
//
// One block = 4-byte header (int16 first sample, uint8 step index, uint8 0)
// followed by 4-bit codes, low nibble first; a block of B bytes holds
// 1 + 2*(B-4) samples (256-byte blocks: 505 samples). The last block of a
// sound may be short. This is what `ffmpeg -c:a adpcm_ima_wav -block_size B`
// writes, and what tools/ngage/bake/bake_audio.py stores for sfx and streams.
// Integer only; used by the N-Gage sound backend and the PC one.
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace ng {

struct ImaState { int32_t predictor; int32_t index; };

inline int ImaBlockSamples(int blockBytes) { return blockBytes > 4 ? 1 + 2 * (blockBytes - 4) : (blockBytes == 4 ? 1 : 0); }

// Decodes one block into out[0 .. ImaBlockSamples(blockBytes)). Returns the
// sample count, or 0 for a malformed header.
int ImaDecodeBlock(const uint8_t *block, int blockBytes, int16_t *out);

// Decodes `count` samples starting at sample `first` of the block (seeking
// into a block decodes the samples before `first` without storing them).
int ImaDecodeBlockRange(const uint8_t *block, int blockBytes, int first, int count, int16_t *out);

// Encodes up to ImaBlockSamples(blockBytes) samples into one block (the
// rest of the block is padded with silence codes). Returns bytes written:
// 4 + ceil((n-1)/2), i.e. a short block for a short tail. For tests/tools.
int ImaEncodeBlock(const int16_t *in, int n, int blockBytes, uint8_t *block);

} // namespace ng
