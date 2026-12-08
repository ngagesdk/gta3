# N-Gage memory: measured state and how to reduce heap use

Analysis of the first full start on the device build (EKA2L1, 2026-12-06,
`ngshell_heap_debug` traces in `EKA2L1.log`) against the plan in
`NGAGE_PORT.md` ("Memory model") and the asset budget in `NGAGE_ASSETS.md`.
All sizes are 32-bit (ARM) sizes: slot sizes from the log, structure sizes from
`VALIDATE_SIZE`, static data from the symbol table of `gta3.exe.elf`. Savings
marked "est." are estimates to confirm with the heap trace after each change.

## 1. What the log shows

| stage (`NGAGE_HEAP_TRACE`) | allocated | step |
|---|---|---|
| before pools | 1.42 MB | |
| after pools | 3.54 MB | +2.12 MB |
| after level data | 7.55 MB | +4.01 MB |
| after paths | 6.27 MB | -1.28 MB (temporary path data freed) |
| after streaming init | 6.46 MB | +0.18 MB (streaming buffer) |
| after initial streaming | 8.45 MB | +1.99 MB |
| after animation keyframes / files | 9.21 MB | +0.76 MB |
| after trains | 9.34 MB | heap size 9.44 MB, largest free cell 4 KB |

The start ends with "out of memory allocating collision triangle planes after
clearing cache". Allocations had been failing since level load (collision
planes, train tracks, textures, geometry), each one rescued by evicting cached
planes. The crash when the first cutscene loads (write to address 4, `lr` 0)
fits the same cause: on Symbian `new` returns null instead of throwing, and the
first member write lands at a small address.

**Conclusion: the game runs out of heap.** The rest of this document is about
where the heap goes and what can be cut.

## 2. The real budget

The executable is loaded from the memory card into RAM, so code and static data
come before the heap:

| part of `gta3.exe` | size |
|---|---|
| code (`.text`) | 1.97 MB |
| initialised data (`.data`) | 0.05 MB |
| zeroed data (`.bss`) | 2.52 MB |
| **total before the heap** | **4.54 MB** |

The heap limit is `HEAP 0x10000 0x900000` (9.4 MB) in `CMakeLists.txt`.
EKA2L1 grants it; the device will not. About 10 MB is free on the device
(`NGAGE_PORT.md`), and that has to hold the program image, the stack, the heap,
and the window server's and NRenderer's buffers. So the realistic heap budget
is **about 5 MB peak, fragmentation included**. Today's peak is above 9.4 MB:
**roughly 4.5–5 MB has to go**, from the heap or from the image.

**First step: lower the heap limit to the device budget** (e.g. `HEAP 0x10000
0x500000`, or a separate emulator build flag), so the emulator fails where the
device would and every saving below shows up as progress in the log.

## 3. Where it goes

### 3.1 Collision: about 4.0 MB, resident for the whole game

All `.col` files are read at level load and never released (the PC design).
Measured from the baked files: 5,543 collision models, 246,756 triangles,
182,322 vertices, 8,353 boxes, 2,506 spheres.

| part | calculation | size |
|---|---|---|
| triangles | 246,756 × 8 B | 1.93 MB |
| vertices (int16 ×3) | 182,322 × 6 B | 1.07 MB |
| boxes | 8,353 × 28 B | 0.23 MB |
| spheres | 2,506 × 20 B | 0.05 MB |
| `CColModel` headers | 5,543 × ~88 B | 0.47 MB |
| heap cell headers | up to 5 allocations per model | 0.15–0.2 MB |

That accounts for the 4.0 MB "level data" step. The triangle-plane cache comes
on top of it, so plane allocation fails first.

### 3.2 Pools: about 1.9 MB, sized for the PC

| pool | slots × size | size | in use after trains |
|---|---|---|---|
| buildings | 5,500 × 100 B | 537 KB | not logged |
| ptr nodes | 30,000 × 12 B | 352 KB | 25,299 |
| dummies | 2,802 × 104 B | 285 KB | not logged |
| objects | 450 × 408 B | 179 KB | 3 |
| treadables | 1,214 × 148 B | 175 KB | not logged |
| peds | 110 × 1,568 B | 168 KB | 0 |
| vehicles | 90 × 1,456 B | 128 KB | 13 (trains) |
| entry infos | 5,400 × 20 B | 105 KB | 2,734 |

`NGAGE_PORT.md` plans peds ~20, cars ~12, objects ~150.

### 3.3 Streaming: a 4 MB budget

`STREAMING_MEM_SIZE` is 4 MB (`Streaming.cpp`), the PC value, and
`MAXVEHICLESLOADED` is 35. Streaming is allowed to fill 4 MB with models and
textures. It had used 2 MB right after the start, before any driving. The plan
budgets 2.6 MB for world plus streaming, with about 4 ped and 4 car models at
once.

### 3.4 Other heap users

| item | size | note |
|---|---|---|
| animations (`ped.ifp`, ANPQ) | 0.6 MB keyframes + 0.15 MB | all ped animations resident |
| sound effect cache | 512 KB | `NGAGE_SFX_POOL_BYTES` |
| text (`american.gxt`) | ~220 KB | whole file in RAM |
| frontend / menu textures | 255 KB + 372 KB on disk, more in RAM | baked at 64 px (`--menu-texture-cap`, was 128 px: opening the menu overflowed the heap); texels are expanded to 16 bit (no CLUT), resident while a menu is open, the pause menu included |
| heap cell headers | ~16,000 cells | at least 8 B each, plus fragmentation |

Fragmentation is visible in the log: after trains there were 28 KB free in
total but the largest free cell was 4 KB. That's why a 2,012-vertex train
geometry needed several eviction retries.

### 3.5 Static data (`.bss`, 2.5 MB) — same RAM, not on the heap

Largest symbols:

| symbol | size | note |
|---|---|---|
| `CWorld::ms_aSectors` | 400 KB | 100 × 100 sectors × 40 B |
| `ThePaths` | 302 KB | path nodes, links, map objects |
| `CModelInfo::ms_simpleModelStore` | 222 KB | 2,916 × 76 B |
| `CTheScripts::ScriptSpace` | 164 KB | main.scm + mission space |
| `CStreaming::ms_aInfoForModel` | 130 KB | |
| `CCullZones` (indices, zones, big-building pointers) | ~150 KB | |
| `CModelInfo::ms_2dEffectStore` | 104 KB | `TWODFXSIZE` 2000 (PS2: 1210) |
| `gParticleArray` | 104 KB | |
| `gMixer` | 84 KB | |
| `SampleManager` | 73 KB | includes the Dreamcast sample table `m_aSamples`, unused by `sampman_ngage` |
| `TheCamera` + `CCamera::Init()::DummyCamera` | 2 × 60 KB | a whole second camera used only to reset fields |
| `work_buff` | 55 KB | |
| `CTheScripts::aStoredLines`, `CDebug::ms_aScreenStrs`, `CDebug::ms_aLines` | 32 + 26 + 3 KB | debug output |
| `CShadows::aPolyBunches` | 32 KB | |

### 3.6 Code: 1.97 MB

The toolchain already compiles with `-ffunction-sections -fdata-sections` and
links with `--gc-sections`, so unused functions are already gone. The engine is
compiled for ARM state throughout (`-marm`, needed for the long multiplies in
fixed-point code); the toolchain also supports Thumb per file.

## 4. Opportunities, ranked by saving per effort

| # | change | saves | effort | risk |
|---|---|---|---|---|
| 1 | **Streaming budget for the N-Gage**: `STREAMING_MEM_SIZE` 4 MB → ~1.25 MB, `MAXVEHICLESLOADED` 35 → ~6, `desiredNumVehiclesLoaded` 12 → 4, cap ped models to ~4–6 | 1–2.5 MB at peak (est.) | small | fewer car/ped models on screen at once; streaming must evict reliably (it already does on PC) |
| 2 | **Pools to N-Gage sizes**: peds 110 → 24, vehicles 90 → 16, objects 450 → 150, entry infos 5,400 → 3,200, ptr nodes 30,000 → 26,500; buildings, treadables and dummies to the counts actually used after level load plus ~5% (log `GetNoOfUsedSpaces()` once to get them) | 0.6–0.8 MB (est.) | small | crowd/traffic density; the population code reads the pool sizes |
| 3 | **Done (section 8):** **Collision: one allocation per model** (header + spheres + lines + boxes + vertices + triangles in one block) | ~0.15–0.2 MB in headers, plus much less fragmentation | small–medium | loader and `CColModel` destructor/copy only |
| 4 | **Collision: drop what is never collided at bake time.** `LOD*` models and other far-only models, degenerate triangles, duplicate vertices | 0.3–0.8 MB (est., measure the LOD share first) | small | a model wrongly classified as never collided loses its collision |
| 5 | **Collision: stream triangle and vertex data on demand.** Keep `CColModel` with its bounds resident, and load triangles and vertices per model into an LRU arena (~400–600 KB), the same way models stream, from a baked collision image. The plane cache already does this for planes | **~2.3 MB** (est.) | medium–large | every place that reads `triangles`/`vertices` must make sure they're loaded; a read stalls for the MMC on a cache miss |
| 6 | **Static data trims**: no `DummyCamera` (reset the fields directly), no debug text buffers on the N-Gage, `m_aSamples` only for the Dreamcast backend, particles to ¼, `TWODFXSIZE` 2000 → 1,250, shadow poly bunches to ¼ | ~0.35 MB of RAM (est.) | small each | particle density |
| 7 | **Done:** **Frontend and menu textures at 64 px** instead of 128 (`bake_all.py --menu-texture-cap`, default 64; fonts.txd too). The screen is 176 px wide | ~0.4–0.5 MB while a menu is open (est.) | small | menu art less sharp |
| 8 | **Sound effect cache** 512 KB → 256 KB | 256 KB | small | more reloads from the card; ped speech is the largest user |
| 9 | **Animations**: drop keyframes at bake where the error stays below a threshold (the ANPQ stream is delta-coded, so fewer frames = fewer bytes); later, load ped animation groups on demand | ~0.2–0.3 MB (est.) | small (bake) / large (on demand) | animation smoothness |
| 10 | **Thumb for cold code**: frontend, script VM commands, loaders, save, text, zones, garages; fixed-point hot paths stay ARM | 0.25–0.4 MB of RAM (est.; Thumb is ~30% smaller) | medium | needs Thumb relocations through `elf2e32`; slower in the converted files |
| 11 | **Less fragmentation**: allocate the big long-lived blocks first; give streamed models and textures their own fixed arena (a separate `RHeap`/`RChunk`) so world data and transient allocations don't interleave. **Done for collision** (section 7); **streamed models and textures are grouped per object** (section 8) | makes the remaining free memory usable | medium | the arena size becomes a tuning parameter |

Items 1, 2, 6, 7 and 8 together are configuration and small code changes:
roughly 2.5–4 MB (est.). Items 3–5 address the largest single block,
collision. Item 5 is the one that makes the 5 MB budget realistic.

## 5. Recommended order

1. Lower the emulator heap limit to the device budget (section 2).
2. Configuration: streaming budget, vehicle and ped model caps, pools (items 1
   and 2). Log the used pool counts once after level load to size buildings,
   treadables and dummies.
3. Small static and asset trims (items 6, 7, 8).
4. Collision: one allocation per model, then drop never-collided collision at
   bake time (items 3 and 4), with a byte counter in the heap trace.
5. Collision streaming (item 5).
6. Thumb for cold code and the streaming arena (items 10 and 11), if still
   needed.

After each step, compare the "after level data", "after initial streaming"
and peak lines of the heap trace. Adding streaming memory used
(`CStreaming::ms_memoryUsed`) and total collision bytes to the trace output would
make the attribution exact.

## 6. One island's buildings in memory (`NgIsland.cpp`)

The PC game creates every IPL instance at level load. Measured on the host
build: 1,017 LOD and generic buildings, and 1,458 (Portland), 1,630 (Staunton)
and 966 (Shoreside) detailed buildings. The N-Gage creates only the detailed
buildings of the island whose collision is loaded. On an island change
(`CCollision::LoadCollisionWhenINeedIt`, behind its loading screen) the other
islands' detailed buildings are deleted and the new island's are read again
from the IPL files that contain them. The game already showed only LODs for
the other islands, so the picture is the same.

Resident as before: LOD buildings, treadables (the path data points at them),
dummies, generic-level instances, and the models other systems find once at
start (phone booths, the lift bridge, cranes). Buildings a script has swapped
or hidden are kept. Buildings within 250 m of the player are deleted later,
by a sweep every 2 s.

Every building and treadable keeps its index in the PC load order, so
`CULLZONE.DAT` and save games still find it. This also fixes cull zones on the
N-Gage: the instances the port does not place (shadows, cutscene props) had
shifted every later pool slot, so the cull zone code hid the wrong buildings and could write through nil
pointers.

| | before | after |
|---|---|---|
| building pool | 5,500 slots (537 KB) | 3,100 slots (303 KB); in use 2,032–2,682 |
| ptr nodes in use | 23,649 | 13,100–14,700 |
| ptr node pool | 27,000 (316 KB) | 18,500 (217 KB) |
| index tables | | ~25 KB |

About 300 KB less heap. Save games made before this change refer to pool
slots and restore phones, cranes and building swaps wrongly.

### 6.1 LOD buildings streamed (2026-12-07)

The first device run with section 6 crashed after two island changes the intro script
makes (`LOAD_COLLISION` to Staunton and back): streaming stood at 2.28 MB
against a 1.88 MB budget and the heap ran out. Every island change requested
all of the island's LOD buildings with `STREAMFLAGS_DONT_REMOVE`, so streaming
could not give that memory back, and loading them all stalled the change.

On the N-Gage `CStreaming::RequestBigBuildings` and `HaveAllBigBuildingsLoaded`
do nothing. `CRenderer::SetupBigBuildingVisibility` requests a LOD's model
when the LOD is on screen (bounding sphere against the frustum, far plane
included) and within its draw distance. LODs are then evicted like any other
model. Host build, same intro frame: streaming 2.97 MB before, 2.06 MB after
(file-size accounting). LODs can appear a few frames late, mostly while the
game fades in.

The trace now gives `island N: ... created in X ms` and
`island change to N: X ms` so the cost of an island change can be read.

## 7. Collision cache in its own arena (2026-12-08)

Streamed collision triangles and all triangle planes (`Collision.cpp`,
`NGAGE_COL_CACHE_BYTES`, 256 KB) used to be ordinary heap blocks, allocated
and freed whenever a collision test touched a model that was not cached. That
churn fragmented the heap. Worse, when the heap was full, `NgMalloc`'s reclaim
order (streamed models first, collision planes second) unloaded models that
were on screen, and they streamed in again, to make room for collision data.

Now the cache lives in one 256 KB block taken in `CCollision::Init`, before the
level loads (`ng_arena.h`: first fit in address order, blocks merge with free
neighbours, 8 bytes per block). A full arena evicts the cache's own least
recently used models until the new block fits. Only a block larger than the
whole arena goes to the heap. `ngage_reclaim_collision_plane` now frees only
such heap blocks, since evicting arena blocks gives no heap back. The cost: the
256 KB are reserved from the start instead of growing with use, and the heap's
out-of-memory path can no longer take them back for models.

The perf line now reports `col reads N (K), planes N` per 2 s window: triangle
blocks read back from the card, their size, and plane sets built. If these
stay high while the player stands still, the cache is smaller than the
working set, so raise `NGAGE_COL_CACHE_BYTES` or bake less collision (items
4 and 5). Host test: `tests/ngage/test_arena.cpp`.

## 8. Fewer, larger heap cells (2026-12-08)

**Streamed objects in regions.** A streamed model or texture dictionary used
to be dozens of heap cells (frames, atomics, geometry, materials, textures,
plugin data), and unloading it left dozens of small holes between long-lived
blocks. Now everything allocated while `CStreaming` converts one object comes
from a region (`ng_region.h`, opened and closed in `ConvertBufferToObject`
and `FinishLoadingLargeFile`). A region is one heap cell, filled block after
block. It goes back to the heap whole when its last block is freed, which is
when the object is unloaded. So a loaded object is one cell, and unloading it
leaves one hole that fits the next object of the same size.

- **Sizing:** `ngRegionHint` keeps, per stream id, what the object's region
  needed (512-byte units, at most 127.5 KB). The next load of it takes exactly
  one cell. A first load starts with the file size and chains chunks of half
  of it.
- **Temporaries** freed last-first cost no space. Other blocks freed while
  their object stays leave a gap until it goes.
- **Lookup:** frees and reallocs find a block's region by address (binary
  search in a table of up to 1,536 regions). Anything else is ordinary heap.
- **Unchanged:** the budget accounting (`NGAGE_STREAM_RAM` measures the heap)
  and the reclaim path. Unlike a fixed arena, nothing is reserved up front.
- **Perf line:** `regions N (K)` should follow `stream`. Bytes growing beyond
  it would mean a block allocated during a load outlives its object and pins
  the region.

**Collision volumes in one block.** `CFileLoader::LoadCollisionModel` counts
the arrays first and makes one allocation for spheres, lines and boxes, plus
vertices and triangles for resident models (`CColModel::ngOneBlock`). That's
one cell per model instead of up to five, for about 5,500 models.
`CColModel::operator=` releases the block before it copies array by array.

Host tests: `tests/ngage/test_regions.cpp` (sessions, frees in any order,
in-place resizes, everything back to the heap).
