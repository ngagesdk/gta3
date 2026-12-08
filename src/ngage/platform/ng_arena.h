// ng_arena.h - a fixed-size allocator inside one block taken once from the heap.
//
// For caches that allocate and free all the time (collision triangles and
// planes): kept out of the game heap, they can neither fragment it nor make
// the heap's out-of-memory path evict streamed models to make room for them.
// When the arena is full, the cache evicts its own least recently used entries
// and tries again.
//
// Blocks carry an 8-byte header (size with a used bit, and the previous
// block's size), so a freed block merges with free neighbours on both sides.
// Free blocks are on a list in address order; allocation takes the first one
// that fits (an arena holds tens to a few hundred blocks). Payloads are 8-byte
// aligned. No locking, no growth.
#pragma once
#include <stddef.h>
#include <stdint.h>

class NgArena
{
public:
	// memory: at least 32 bytes, 8-byte aligned; bytes are rounded down to 8
	void Init(void *memory, size_t bytes)
	{
		m_base = (uint8_t *)memory;
		m_size = (uint32_t)(bytes & ~(size_t)7);
		m_used = 0;
		m_allocs = 0;
		Hdr *h = At(0);
		h->size = m_size;
		h->prev = 0;
		m_free = 0;
		Link(h)->next = kNone;
		Link(h)->prevFree = kNone;
	}
	bool Ready() const { return m_base != nullptr; }

	// nullptr when no free block is large enough
	void *Alloc(size_t bytes)
	{
		if(!m_base || bytes > m_size) return nullptr;
		uint32_t need = (uint32_t)((bytes + sizeof(Hdr) + 7) & ~(size_t)7);
		if(need < kMinBlock) need = kMinBlock;
		for(uint32_t off = m_free; off != kNone; off = Link(At(off))->next){
			Hdr *h = At(off);
			uint32_t size = h->size;
			if(size < need) continue;
			Unlink(off);
			if(size - need >= kMinBlock){
				// split: the tail stays free
				uint32_t restOff = off + need;
				Hdr *rest = At(restOff);
				rest->size = size - need;
				rest->prev = need;
				if(restOff + rest->size < m_size) At(restOff + rest->size)->prev = rest->size;
				InsertFree(restOff);
				size = need;
			}
			h->size = size | kUsed;
			m_used += size;
			m_allocs++;
			return (uint8_t *)h + sizeof(Hdr);
		}
		return nullptr;
	}

	void Free(void *p)
	{
		if(!p) return;
		uint32_t off = (uint32_t)((uint8_t *)p - m_base) - (uint32_t)sizeof(Hdr);
		Hdr *h = At(off);
		uint32_t size = h->size & ~kUsed;
		m_used -= size;
		m_allocs--;
		// merge with the next block
		uint32_t nextOff = off + size;
		if(nextOff < m_size && !(At(nextOff)->size & kUsed)){
			Unlink(nextOff);
			size += At(nextOff)->size;
		}
		// merge with the previous block
		if(off != 0){
			uint32_t prevOff = off - h->prev;
			Hdr *ph = At(prevOff);
			if(!(ph->size & kUsed)){
				Unlink(prevOff);
				size += ph->size;
				off = prevOff;
				h = ph;
			}
		}
		h->size = size;
		if(off + size < m_size) At(off + size)->prev = size;
		InsertFree(off);
	}

	bool Owns(const void *p) const { return m_base && (const uint8_t *)p >= m_base && (const uint8_t *)p < m_base + m_size; }
	uint32_t Size() const { return m_size; }
	uint32_t Used() const { return m_used; }        // bytes in used blocks, headers included
	uint32_t Allocations() const { return m_allocs; }
	uint32_t LargestFree() const                    // largest payload Alloc can return now
	{
		uint32_t best = 0;
		for(uint32_t off = m_free; off != kNone; off = Link(At(off))->next)
			if(At(off)->size > best) best = At(off)->size;
		return best > sizeof(Hdr) ? best - (uint32_t)sizeof(Hdr) : 0;
	}
	// walks every block: sizes add up, neighbours agree, free blocks are on the list
	bool Check() const
	{
		uint32_t off = 0, prevSize = 0, freeBlocks = 0, used = 0;
		while(off < m_size){
			const Hdr *h = At(off);
			uint32_t size = h->size & ~kUsed;
			if(size < kMinBlock || (size & 7) || off + size > m_size || h->prev != prevSize) return false;
			if(h->size & kUsed) used += size; else freeBlocks++;
			prevSize = size;
			off += size;
		}
		uint32_t listed = 0;
		for(uint32_t f = m_free, prev = kNone; f != kNone; prev = f, f = Link(At(f))->next){
			if((At(f)->size & kUsed) || Link(At(f))->prevFree != prev || ++listed > freeBlocks) return false;
		}
		return off == m_size && listed == freeBlocks && used == m_used;
	}

private:
	struct Hdr { uint32_t size, prev; };            // size of this block (| kUsed), size of the one before
	struct FreeLink { uint32_t next, prevFree; };   // in a free block's payload
	enum : uint32_t { kUsed = 1, kNone = 0xFFFFFFFFu, kMinBlock = 16 };

	Hdr *At(uint32_t off) const { return (Hdr *)(m_base + off); }
	static FreeLink *Link(Hdr *h) { return (FreeLink *)(h + 1); }

	void Unlink(uint32_t off)
	{
		FreeLink *l = Link(At(off));
		if(l->prevFree == kNone) m_free = l->next; else Link(At(l->prevFree))->next = l->next;
		if(l->next != kNone) Link(At(l->next))->prevFree = l->prevFree;
	}
	// in address order: low blocks are reused first, which keeps the top of the arena free in one piece
	void InsertFree(uint32_t off)
	{
		uint32_t prev = kNone, cur = m_free;
		while(cur != kNone && cur < off){ prev = cur; cur = Link(At(cur))->next; }
		FreeLink *l = Link(At(off));
		l->next = cur;
		l->prevFree = prev;
		if(prev == kNone) m_free = off; else Link(At(prev))->next = off;
		if(cur != kNone) Link(At(cur))->prevFree = off;
	}

	uint8_t *m_base = nullptr;
	uint32_t m_size = 0, m_used = 0, m_allocs = 0;
	uint32_t m_free = kNone;
};
