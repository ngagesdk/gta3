// test_regions.cpp - NgRegions (src/ngage/platform/ng_region.h): sessions of
// allocations like streamed models, frees in any order, resizes; contents
// never overlap, the structure stays consistent, every region goes back to
// the heap once its blocks are freed, and a size hint gives one region.
#include "ng_region.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

static void Check(bool condition, const char *what)
{
	if(!condition) { std::fprintf(stderr, "FAIL: %s\n", what); std::exit(1); }
}

static unsigned gSeed = 99;
static unsigned Rand() { gSeed = gSeed * 1103515245u + 12345u; return gSeed >> 8; }

static int gHeapCells;
static void *BackAlloc(size_t n) { gHeapCells++; return std::malloc(n); }
static void BackFree(void *p) { gHeapCells--; std::free(p); }

struct Block { unsigned char *p; size_t n; unsigned char tag; bool region; };

static void Verify(const Block &b)
{
	for(size_t j = 0; j < b.n; j++) if(b.p[j] != b.tag) Check(false, "block contents overwritten");
}

// what the game's free does: region or heap
static void FreeAny(NgRegions &r, Block &b)
{
	Verify(b);
	bool region = r.Free(b.p);
	Check(region == b.region, "free finds the right owner");
	if(!region) std::free(b.p);
}

int main()
{
	static void *table[256];
	NgRegions r;
	r.Init(table, 256, BackAlloc, BackFree);

	// no session: nothing from regions
	Check(r.Alloc(16) == nullptr, "no session, no region");

	// one object: a hint that fits gives one region; freeing it all gives it back
	r.Begin(4096, 1024);
	std::vector<Block> obj;
	for(int i = 0; i < 20; i++){
		size_t n = 10 + i * 7;
		unsigned char *p = (unsigned char *)r.Alloc(n);
		Check(p && ((size_t)p & 7) == 0, "aligned block");
		std::memset(p, i, n);
		obj.push_back({p, n, (unsigned char)i, true});
	}
	uint32_t used = r.End();
	Check(r.Count() == 1 && r.Check(), "one region for a hinted object");
	// temporaries freed last-first take their space back
	r.Begin(0, 1024);
	void *t1 = r.Alloc(500), *t2 = r.Alloc(300);
	Check(r.Free(t2) && r.Free(t1), "temporaries freed");
	Check(r.End() == 0 || r.Count() == 1, "a session of temporaries leaves nothing");
	Check(r.Count() == 1 && r.Check(), "temporary-only region released");
	for(Block &b : obj) FreeAny(r, b);
	Check(r.Count() == 0 && r.Bytes() == 0 && gHeapCells == 0, "object unloaded: region back to the heap");

	// the hint from End fits the same object in one region next time
	r.Begin(used, 256);
	obj.clear();
	for(int i = 0; i < 20; i++){
		size_t n = 10 + i * 7;
		unsigned char *p = (unsigned char *)r.Alloc(n);
		std::memset(p, i, n);
		obj.push_back({p, n, (unsigned char)i, true});
	}
	r.End();
	Check(r.Count() == 1, "hint from End: one region");
	for(Block &b : obj) FreeAny(r, b);
	Check(r.Count() == 0, "released again");

	// random: sessions with chained chunks, heap blocks in between, frees in any
	// order (also of blocks of the open session), in-place resizes
	std::vector<Block> live;
	int sessions = 0, resized = 0;
	for(int i = 0; i < 100000; i++){
		unsigned op = Rand() % 100;
		if(op < 3 && !r.Active()){ r.Begin(Rand() % 3 ? 0 : Rand() % 20000, 512 + Rand() % 4096); sessions++; }
		else if(op < 6 && r.Active()) r.End();
		else if(op < 55){
			size_t n = Rand() % 8 == 0 ? Rand() % 9000 + 1 : Rand() % 200 + 1;
			unsigned char *p = (unsigned char *)r.Alloc(n);
			bool region = p != nullptr;
			if(!p) p = (unsigned char *)std::malloc(n);
			Check(((size_t)p & 7) == 0, "aligned");
			unsigned char tag = (unsigned char)Rand();
			std::memset(p, tag, n);
			live.push_back({p, n, tag, region});
		}else if(op < 60 && !live.empty()){
			Block &b = live.back();
			size_t n = Rand() % 400 + 1;
			if(b.region && r.TryResize(b.p, n)){
				Verify(b);	// the first min(old, new) bytes stay
				std::memset(b.p, b.tag, n);
				b.n = n;
				resized++;
			}
		}else if(!live.empty()){
			size_t k = Rand() % live.size();
			FreeAny(r, live[k]);
			live[k] = live.back();
			live.pop_back();
		}
		if(i % 499 == 0) Check(r.Check(), "consistent");
	}
	if(r.Active()) r.End();
	for(Block &b : live) FreeAny(r, b);
	Check(r.Check() && r.Count() == 0 && r.Bytes() == 0 && gHeapCells == 0, "everything back to the heap");
	std::printf("test_regions: ok (%d sessions, %d in-place resizes)\n", sessions, resized);
	return 0;
}
