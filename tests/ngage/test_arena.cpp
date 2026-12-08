// test_arena.cpp - NgArena (src/ngage/platform/ng_arena.h) against a model of
// its blocks: random allocations and frees, contents never overlap, the
// structure stays consistent, and freeing everything leaves one free block.
#include "ng_arena.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

static void Check(bool condition, const char *what)
{
	if(!condition) { std::fprintf(stderr, "FAIL: %s\n", what); std::exit(1); }
}

static unsigned gSeed = 4711;
static unsigned Rand() { gSeed = gSeed * 1103515245u + 12345u; return gSeed >> 8; }

struct Block { unsigned char *p; size_t n; unsigned char tag; };

int main()
{
	alignas(8) static unsigned char memory[64 * 1024 + 8];
	NgArena a;
	a.Init(memory, 64 * 1024);
	Check(a.Check() && a.Used() == 0 && a.LargestFree() == 64 * 1024 - 8, "empty arena");
	Check(a.Alloc(64 * 1024) == nullptr, "too large");
	void *all = a.Alloc(64 * 1024 - 8);
	Check(all && a.Check() && a.LargestFree() == 0, "whole arena in one block");
	Check(a.Alloc(1) == nullptr, "full");
	a.Free(all);
	Check(a.Check() && a.Used() == 0, "freed again");

	std::vector<Block> live;
	int fails = 0, allocs = 0;
	for(int i = 0; i < 200000; i++){
		bool alloc = live.empty() || Rand() % 100 < 55;
		if(alloc){
			size_t n = Rand() % 8 == 0 ? Rand() % 12000 + 1 : Rand() % 600 + 1;
			unsigned char *p = (unsigned char *)a.Alloc(n);
			if(!p){ fails++; alloc = false; }
			else{
				allocs++;
				Check(((size_t)p & 7) == 0 && a.Owns(p) && a.Owns(p + n - 1), "aligned and inside");
				unsigned char tag = (unsigned char)Rand();
				std::memset(p, tag, n);
				live.push_back({p, n, tag});
			}
		}
		if(!alloc && !live.empty()){
			size_t k = Rand() % live.size();
			Block b = live[k];
			for(size_t j = 0; j < b.n; j++) if(b.p[j] != b.tag) Check(false, "block contents overwritten");
			a.Free(b.p);
			live[k] = live.back();
			live.pop_back();
		}
		if(i % 997 == 0) Check(a.Check(), "consistent");
	}
	for(Block &b : live){
		for(size_t j = 0; j < b.n; j++) if(b.p[j] != b.tag) Check(false, "block contents overwritten at the end");
		a.Free(b.p);
	}
	Check(a.Check() && a.Used() == 0 && a.Allocations() == 0, "all freed");
	Check(a.LargestFree() == 64 * 1024 - 8, "merged back into one block");
	std::printf("test_arena: ok (%d allocations, %d did not fit)\n", allocs, fails);
	return 0;
}
