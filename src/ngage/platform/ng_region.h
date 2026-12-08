// ng_region.h - groups the allocations of one streamed object into few heap cells.
//
// While a session is open (CStreaming converts a model or texture dictionary),
// allocations are carved one after the other out of a region: one heap cell,
// sized by a hint (what the same object took last time) or chained in chunks.
// A region goes back to the heap as a whole when its last block is freed,
// which is when the object is unloaded. So a loaded model is one heap cell
// instead of dozens, and unloading it leaves one hole that the next model of
// the same size fits, instead of dozens of small holes scattered between
// long-lived blocks.
//
// Blocks freed while their region still lives leave a gap, except the last
// one, which is taken back (temporaries freed in reverse order cost nothing).
// Free and realloc find a block's region by address (binary search in a
// sorted table); pointers of no region belong to the heap.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

class NgRegions
{
public:
	typedef void *(*BackAlloc)(size_t);
	typedef void (*BackFree)(void *);

	void Init(void **table, int capacity, BackAlloc alloc, BackFree free)
	{
		m_table = (Region **)table; m_cap = capacity; m_count = 0;
		m_alloc = alloc; m_free = free;
		m_open = nullptr; m_active = false; m_bytes = 0;
	}

	// firstBytes: size of the first region (0: chunkBytes); later ones chunkBytes
	void Begin(uint32_t firstBytes, uint32_t chunkBytes)
	{
		m_active = true;
		m_first = firstBytes ? firstBytes : chunkBytes;
		m_chunk = chunkBytes < 256 ? 256 : chunkBytes;
		m_session = 0;
		m_open = nullptr;
	}
	// Ends the session; bytes the session's regions needed (headers
	// included): the size one region would need next time
	uint32_t End()
	{
		if(m_active) Close();
		m_active = false;
		return m_session;
	}
	bool Active() const { return m_active; }

	// nullptr when no session is open or no memory: the caller uses the heap
	void *Alloc(size_t n)
	{
		if(!m_active || n > 0x7FFFFFF0u) return nullptr;
		uint32_t need = (uint32_t)((n + 7) & ~(size_t)7) + kBlockHdr;
		if(!m_open || m_open->size - m_open->used < need){
			uint32_t size = m_open ? m_chunk : m_first;
			if(size < need + kRegionHdr) size = need + kRegionHdr;
			size = (size + 7) & ~7u;
			if(m_count == m_cap) return nullptr;
			Region *r = (Region *)m_alloc(size);
			if(!r) return nullptr;
			if(m_open) Close();
			r->size = size; r->used = kRegionHdr; r->live = 0; r->pad = 0;
			Insert(r);
			m_bytes += size;
			m_open = r;
		}
		uint8_t *b = (uint8_t *)m_open + m_open->used;
		((uint32_t *)b)[0] = need - kBlockHdr;
		((uint32_t *)b)[1] = kMagic;
		m_open->used += need;
		m_open->live++;
		return b + kBlockHdr;
	}

	// false: p is not in a region (heap memory)
	bool Free(void *p)
	{
		Region *r = Find(p);
		if(!r) return false;
		uint8_t *b = (uint8_t *)p - kBlockHdr;
		uint32_t size = ((uint32_t *)b)[0];
		((uint32_t *)b)[1] = 0;
		if(b + kBlockHdr + size == (uint8_t *)r + r->used)
			r->used -= size + kBlockHdr;	// the last block: take its space back
		if(--r->live == 0){
			if(r == m_open) r->used = kRegionHdr;
			else Release(r);
		}
		return true;
	}

	// payload size of a region block; false when p is not in a region
	bool BlockSize(const void *p, size_t &n) const
	{
		if(!Find(p)) return false;
		n = ((const uint32_t *)((const uint8_t *)p - kBlockHdr))[0];
		return true;
	}

	// resize in place when p is the last block of the open region and it fits
	bool TryResize(void *p, size_t n)
	{
		Region *r = Find(p);
		if(!r || r != m_open || n > 0x7FFFFFF0u) return false;
		uint8_t *b = (uint8_t *)p - kBlockHdr;
		uint32_t size = ((uint32_t *)b)[0];
		if(b + kBlockHdr + size != (uint8_t *)r + r->used) return false;
		uint32_t want = (uint32_t)((n + 7) & ~(size_t)7);
		uint32_t used = r->used - size + want;
		if(used > r->size) return false;
		((uint32_t *)b)[0] = want;
		r->used = used;
		return true;
	}

	int Count() const { return m_count; }
	uint32_t Bytes() const { return m_bytes; }	// heap held by regions
	// structure check for tests: table sorted, regions do not overlap, live counts match
	bool Check() const
	{
		for(int i = 0; i < m_count; i++){
			const Region *r = m_table[i];
			if(i && (const uint8_t *)m_table[i - 1] + m_table[i - 1]->size > (const uint8_t *)r) return false;
			if(r->used > r->size || r->used < kRegionHdr) return false;
			uint32_t off = kRegionHdr, live = 0;
			while(off < r->used){
				const uint32_t *h = (const uint32_t *)((const uint8_t *)r + off);
				if(h[1] == kMagic) live++;
				off += kBlockHdr + h[0];
			}
			if(off != r->used || live != r->live) return false;
			if(r->live == 0 && r != m_open) return false;
		}
		return true;
	}

private:
	struct Region { uint32_t size, used, live, pad; };
	enum : uint32_t { kRegionHdr = sizeof(Region), kBlockHdr = 8, kMagic = 0x4E475247u };

	void Close()
	{
		Region *r = m_open;
		m_open = nullptr;
		if(!r) return;
		m_session += r->used;
		if(r->live == 0) Release(r);
	}
	void Release(Region *r)
	{
		Remove(r);
		m_bytes -= r->size;
		m_free(r);
	}
	// the region holding p, or nullptr
	Region *Find(const void *p) const
	{
		int lo = 0, hi = m_count;	// first entry above p
		while(lo < hi){
			int mid = (lo + hi) >> 1;
			if((const uint8_t *)m_table[mid] <= (const uint8_t *)p) lo = mid + 1; else hi = mid;
		}
		if(lo == 0) return nullptr;
		Region *r = m_table[lo - 1];
		const uint8_t *q = (const uint8_t *)p;
		if(q < (const uint8_t *)r + kRegionHdr + kBlockHdr || q >= (const uint8_t *)r + r->used) return nullptr;
		return r;
	}
	void Insert(Region *r)
	{
		int i = m_count;
		while(i > 0 && (uint8_t *)m_table[i - 1] > (uint8_t *)r){ m_table[i] = m_table[i - 1]; i--; }
		m_table[i] = r;
		m_count++;
	}
	void Remove(Region *r)
	{
		int i = 0;
		{
			int lo = 0, hi = m_count;
			while(lo < hi){
				int mid = (lo + hi) >> 1;
				if((uint8_t *)m_table[mid] < (uint8_t *)r) lo = mid + 1; else hi = mid;
			}
			i = lo;
		}
		if(i < m_count && m_table[i] == r){
			memmove(&m_table[i], &m_table[i + 1], (m_count - i - 1) * sizeof(Region *));
			m_count--;
		}
	}

	Region **m_table = nullptr;
	int m_cap = 0, m_count = 0;
	BackAlloc m_alloc = nullptr;
	BackFree m_free = nullptr;
	Region *m_open = nullptr;
	bool m_active = false;
	uint32_t m_first = 0, m_chunk = 0, m_session = 0, m_bytes = 0;
};
