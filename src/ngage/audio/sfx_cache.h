// sfx_cache.h - the baked sound bank (audio/sfx.sdt + sfx.raw, ngasset.h)
// with samples loaded on demand into a fixed memory pool.
//
// GTA III on the PC keeps 459 sounds resident (1.45 MB as 8 kHz ADPCM) and
// streams ped comments into slots. Here every sound, ped comments included,
// is read from sfx.raw when first needed into a ring-allocated pool (default
// 512 KB); the oldest sounds that are not playing are evicted. Sounds are at
// most a few tens of KB, so a load is one short MMC read.
#pragma once
#include <stdint.h>
#include <stdio.h>
#include "ngasset.h"

namespace ng {

class SfxCache
{
public:
	// Returns true when the sound is playing (must not be evicted).
	typedef bool (*InUseFn)(int sfx, void *user);

	~SfxCache() { Close(); }
	bool Open(const char *sdtPath, const char *rawPath, uint8_t *pool, uint32_t poolBytes);
	void Close();
	int Count() const { return m_count; }
	const NgSfxEntry *Entry(int i) const { return i >= 0 && i < m_count ? &m_entries[i] : nullptr; }
	bool IsLoaded(int i) const { return i >= 0 && i < m_count && m_offset[i] >= 0; }
	// Loads sound i if needed; returns its ADPCM bytes or null (bad index,
	// read error, larger than the pool, or every candidate slot is playing).
	const uint8_t *Load(int i, InUseFn inUse, void *user);
	const uint8_t *Data(int i) const { return IsLoaded(i) ? m_pool + m_offset[i] : nullptr; }
	uint32_t ResidentBytes() const;
	int Loads() const { return m_loads; }

private:
	void Evict(int k);                 // k = index into m_resident
	FILE *m_raw = nullptr;
	// device: sfx.raw through the file server (ngshell_file_*): one request
	// straight into the pool. ESTLIB's fseek dropped its buffer and fread
	// came in buffer-sized requests (about 300 K/s; CdStreamNgage.cpp).
	void *m_rawFile = nullptr;
	NgSfxEntry *m_entries = nullptr;
	int32_t *m_offset = nullptr;       // pool offset per sound, -1 = not loaded
	int *m_resident = nullptr;         // loaded sound ids
	int m_numResident = 0;
	int m_count = 0;
	uint8_t *m_pool = nullptr;
	uint32_t m_poolBytes = 0, m_head = 0;
	int m_loads = 0;
};

} // namespace ng
