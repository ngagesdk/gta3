// sfx_cache.cpp - see sfx_cache.h.
#include "sfx_cache.h"
#include <stdlib.h>
#include <string.h>
#ifdef __SYMBIAN32__
#include "../platform/ngshell.h"
#endif

namespace ng {

static uint32_t Align4(uint32_t x) { return (x + 3) & ~3u; }

bool SfxCache::Open(const char *sdtPath, const char *rawPath, uint8_t *pool, uint32_t poolBytes)
{
	Close();
	FILE *f = fopen(sdtPath, "rb");
	if(!f) return false;
	NgSfxHeader h;
	bool ok = fread(&h, sizeof(h), 1, f) == 1 && h.magic == NG_SFX_MAGIC && h.version == NG_SFX_VERSION &&
	          h.blockBytes == NG_SFX_BLOCK && h.count > 0 && h.count < 65536;
	if(ok) {
		m_count = (int)h.count;
		m_entries = (NgSfxEntry *)malloc(sizeof(NgSfxEntry) * (size_t)m_count);
		m_offset = (int32_t *)malloc(sizeof(int32_t) * (size_t)m_count);
		m_resident = (int *)malloc(sizeof(int) * (size_t)m_count);
		ok = m_entries && m_offset && m_resident &&
		     fread(m_entries, sizeof(NgSfxEntry), (size_t)m_count, f) == (size_t)m_count;
	}
	fclose(f);
#ifdef __SYMBIAN32__
	if(ok) m_rawFile = ngshell_file_open(rawPath);   // a full path (sampman_ngage.cpp)
	if(ok && !m_rawFile)
#else
	if(ok)
#endif
		ok = (m_raw = fopen(rawPath, "rb")) != nullptr;
	if(!ok) { Close(); return false; }
	for(int i = 0; i < m_count; i++) m_offset[i] = -1;
	m_pool = pool;
	m_poolBytes = poolBytes & ~3u;
	m_head = 0;
	m_numResident = 0;
	return true;
}

void SfxCache::Close()
{
	if(m_raw) fclose(m_raw);
#ifdef __SYMBIAN32__
	if(m_rawFile) ngshell_file_close(m_rawFile);
#endif
	m_rawFile = nullptr;
	free(m_entries); free(m_offset); free(m_resident);
	m_raw = nullptr; m_entries = nullptr; m_offset = nullptr; m_resident = nullptr;
	m_count = m_numResident = 0;
}

void SfxCache::Evict(int k)
{
	m_offset[m_resident[k]] = -1;
	m_resident[k] = m_resident[--m_numResident];
}

uint32_t SfxCache::ResidentBytes() const
{
	uint32_t n = 0;
	for(int k = 0; k < m_numResident; k++) n += Align4(m_entries[m_resident[k]].bytes);
	return n;
}

const uint8_t *SfxCache::Load(int i, InUseFn inUse, void *user)
{
	if(i < 0 || i >= m_count) return nullptr;
	if(m_offset[i] >= 0) return m_pool + m_offset[i];
	const NgSfxEntry &e = m_entries[i];
	uint32_t size = Align4(e.bytes);
	if(size == 0 || size > m_poolBytes) return nullptr;
	// ring allocation; skip past sounds that are playing (bounded tries)
	for(int tries = 0; tries < 2 * m_numResident + 2; tries++) {
		if(m_head + size > m_poolBytes) m_head = 0;
		uint32_t a = m_head, b = m_head + size;
		int blocker = -1;
		for(int k = 0; k < m_numResident; k++) {
			int s = m_resident[k];
			uint32_t o = (uint32_t)m_offset[s], p = o + Align4(m_entries[s].bytes);
			if(o < b && a < p && inUse && inUse(s, user)) { blocker = s; break; }
		}
		if(blocker >= 0) {
			m_head = (uint32_t)m_offset[blocker] + Align4(m_entries[blocker].bytes);
			continue;
		}
		for(int k = 0; k < m_numResident; ) {
			int s = m_resident[k];
			uint32_t o = (uint32_t)m_offset[s], p = o + Align4(m_entries[s].bytes);
			if(o < b && a < p) Evict(k); else k++;
		}
#ifdef __SYMBIAN32__
		if(m_rawFile) {
			if(ngshell_file_read_at(m_rawFile, e.offset, m_pool + a, (int)e.bytes) != (int)e.bytes)
				return nullptr;
		} else
#endif
		if(fseek(m_raw, (long)e.offset, SEEK_SET) != 0 || fread(m_pool + a, 1, e.bytes, m_raw) != e.bytes)
			return nullptr;
		m_offset[i] = (int32_t)a;
		m_resident[m_numResident++] = i;
		m_head = b;
		m_loads++;
		return m_pool + a;
	}
	return nullptr;
}

} // namespace ng
