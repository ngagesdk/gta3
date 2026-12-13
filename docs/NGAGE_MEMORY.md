# Memory use on the N-Gage

The N-Gage has 16 MB of RAM, and about 10 MB of it is free for the game. The
program itself takes about 4.5 MB of that (2 MB code, 2.5 MB static data),
because Symbian loads the executable into RAM. The rest is the heap.

The first full start in the emulator needed more than 9 MB of heap and ran
out. The game now starts with about 4.2 MB in use and stays below about
6.2 MB while playing (measured in the EKA2L1 emulator with the profiling
tour, December 2026).

## Where the memory went, and what was changed

World and collision:

- Only the current island's detailed buildings are created. On an island
  change the old ones are deleted and the new ones read from the map files.
  Buildings keep their original pool index, so save games and cull zones
  still work.
- Distant LOD buildings are streamed like other models when they are on
  screen, instead of being loaded for the whole island.
- Collision triangles and vertices are read from the card when needed and
  kept in a 256 KB cache.
- Collision models of other islands that nothing uses are freed on an island
  change and read back if something needs them.

Pools, sized to what the game actually uses:

- Buildings 3100, pointer nodes 18500, entry infos 3400, objects 200,
  dummies 2400.
- Random peds and cars are capped (4 and 3).

Streaming:

- The streaming budget is what is left below a heap ceiling of about 6.6 MB,
  so models and textures are dropped before the heap runs out.
- World textures are loaded at 16 pixels and car, ped and weapon textures at
  32 pixels. The particle and generic textures are loaded at 16 pixels, the
  HUD at 32.
- Vehicle models that would have no slot are not read at all.

Other:

- Sound effect cache: 256 KB.
- Animations: the per-bone data is 16 instead of 40 bytes, bone names are
  freed after start, and each animation's keyframes are one allocation.
- Menu and loading screen textures are baked at 64 pixels.
- Unused static data was removed: the Dreamcast sample table, oversized
  effect and zone tables, a second camera object used only for resets.
- The cutscene directory is only read when a cutscene starts.

## Out of memory

On Symbian new returns null instead of throwing. Allocations that can fail
during play (collision, geometry, textures) first free cached data and try
again. If that does not help, the trace says so and the game exits.

## Measuring

With GTA3_TRACE the trace shows the heap at each start-up stage and a
collision summary. With GTA3_PERF it also shows the streaming memory, the
lowest free streaming budget and the peak use of each pool. Use the
GTA3_AUTOTEST build in EKA2L1 to compare changes on the same route.
