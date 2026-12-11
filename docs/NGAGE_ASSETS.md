# N-Gage asset pipeline and storage budget

Source: the PC release in `gamefiles/liberty` (934 MB). Target: everything on a
512 MB MMC card, ideally 256 MB. Assets are baked on the PC by
`tools/ngage/bake/` into N-Gage native formats (`src/ngage/assets/ngasset.h`):
integer data only, RenderWare chunk containers kept so the engine's loaders
(TXD store, streaming, IMG/DIR) work unchanged. The RW_NGAGE librw backend
only *reads* these formats; no IEEE floats reach the device.

Install `gta3.sis` (built in `out/build/<preset>/launcher/`, launcher and
`gta3.exe`) to the memory card, then copy the contents of the baked data
output (for example `out/ngage-data`) to `E:\System\Apps\GTA3\`, next to
`gta3.exe` (`E:\System\Apps\GTA3\models\gta3.dir` and so on). The game uses
the folder it was started from, so an installation on `C:` works the same.
Settings (`gta3.set`) and save games (`GTA3sf1.b` ... `GTA3sf8.b`) are kept on
the phone in `C:\System\Apps\GTA3\`, created on the first start; the trace
(`trace.txt`, `assert.txt`) goes to the game folder. The game checks the directory and
`models\gta3.dir` at startup. If either cannot be opened, it shows the
operation, data directory and C library `errno` in a system dialog; a file
open failure can also indicate an access or storage error, not just a missing
file. The same startup error is sent to `RDebug::Print` before the dialog,
so it can be captured by a configured Symbian debug-output viewer. Dismiss
the dialog to exit. On Symbian, game file operations resolve relative paths
against ESTLIB's current directory before opening them.

If collision-plane allocation fails, the game logs memory pressure and evicts
least-recently-used collision planes before retrying. Train track-node and
native texture-buffer allocations also reclaim cached planes on failure. If
these allocations still fail with the cache cleared, the game logs an
out-of-memory error and terminates. This recovery does not guarantee enough
memory for subsequent game initialization. Memory-backed native texture streams
are decoded without a temporary input copy. Symbian animation-node arrays use
natural alignment rather than reserving 64-byte alignment padding per array.
The cutscene directory is allocated on first use instead of at startup; this
preserves cutscenes and saves its 16 KiB reservation until one is requested.
Large, aligned memory-backed native geometries are copied into separate attribute
streams rather than one contiguous payload, reducing the largest allocation while
keeping the data independent of the temporary streaming buffer. File-backed and
unaligned input still uses a single allocation. Geometry allocation retries after
evicting cached collision planes, and logs and terminates if it still cannot allocate.

For a lower-memory train texture dictionary, bake into a new output directory
with `python tools\ngage\bake\bake_all.py gamefiles\liberty <output-directory> --train-texture-cap 32`,
then deploy that data. This reduces train texture detail; the default remains 64.
The current train dictionary has fifteen 64x64 textures: capping them at 32x32
reduces their expanded texels from 120 KiB to 30 KiB. Other assets are unchanged
by this option. This saving alone does not guarantee that startup will succeed.

`--texture-cap N` (8, 16, 32, 64 or 128) caps every texture at N pixels on its
longer side, on top of the per-kind caps (world 32, actors 64, HUD 64, fonts and
menus 128, loading screens 128). On the device a texture costs width x height x 2
bytes because palettes are expanded to 16 bit, so halving the cap quarters it:
`--texture-cap 16` cuts the world texture dictionaries (e.g. `indust1` 365 KB,
`comlod2` 283 KB in RAM) to a quarter, and also makes fonts, HUD and menus 16 px.

## Budget (measured 2026-12-01/06; "est." = not baked yet)

| asset | PC | N-Gage | method |
|---|---:|---:|---|
| world/vehicle/ped textures (`gta3.img` TXDs, 7,823) | 98.4 MB | **8.6 MB** (baked) | 32 px cap (64 for vehicles/peds/weapons), 12-bit colour, PAL4/PAL8 |
| models (`gta3.img` DFFs, 3,138) | 72.5 MB | **32.0 MB** (baked) | int16 positions/UVs, 8-bit light, int8 normals for unlit geometry; 25 MB native data |
| collision (`models/Coll`) | 3.6 MB | ~3 MB est. | dca3's compressed format |
| animations (`ped.ifp`, `cuts.img`) | 45.6 MB | ~15–20 MB est. | int16 keyframes |
| radio, police, chat (4.4 h) | 522 MB | **63 MB** | 8 kHz mono 4-bit IMA ADPCM (stereo 32 kHz ADPCM in the PC data) |
| sound effects (`sfx.RAW`, 3,032 samples, mostly 12 kHz) | 81 MB | ~14 MB | 8 kHz (samples below 8 kHz kept), 4-bit IMA ADPCM |
| mission dialogue + cutscene audio (55 min WAV/MP3) | 58 MB | ~13 MB | 8 kHz mono ADPCM (no MP3 decoding on a 104 MHz ARM) |
| HUD, fonts, frontend, loading screens (other TXDs) | ~45 MB | ~3 MB est. | as textures; console-button TXDs dropped |
| data, text | ~11 MB | ~11 MB | as is |
| movies | 38 MB | 0 | dropped |
| **total** | **934 MB** | **~165 MB** | |

**Audio decision (user, 2026-12-01): 8 kHz mono is enough.** That puts the whole
game at about 165 MB, so it fits a 256 MB card with room to spare. 8 kHz mono
16-bit PCM is also the native `CMdaAudioOutputStream` mode used by Nokia's
low-latency sample (`AudioLatency`: write only up to a latency target, about
100 ms on the device, measured with `Position()`; retry on a timer at 1/8 of
the target), which the sound backend follows; ADPCM is decoded and mixed on
the CPU into that stream.

## Textures (done: `bake_textures.py`)

* Size cap 32 px for world textures and 64 for vehicle/ped/weapon TXDs (from
  `default.ide`); non-power-of-two sizes are resampled. Downscaling is a box
  filter on premultiplied alpha (transparent texels don't bleed).
* Colour: 12-bit `0x0RGB` (CNRenderer's EColor4K). Stored as PAL4 (≤16
  colours: 3,325 textures), PAL8 (≤256, median-cut above that: 4,498), never
  RAW16. On the device the indices expand to 16-bit texels at load (CLUT
  textures do not work on the device, see below).
* Alpha: binary alpha (fences, foliage) -> colour key below 50%. Partial alpha
  (glass, smoke; 769 textures) -> only near-zero alpha is keyed, the rest keeps
  its colour and the texture is flagged `NG_TEXF_TRANSLUCENT` for a fixed 50%
  blend (CNRenderer only has constant blend factors, no per-texel alpha).
* One stray PS2-format TXD in the PC data (`ISLANDLODCOMINDNT.TXD`) gets grey
  8×8 placeholders with the original names.
* RAM: 2 bytes per texel; the 1.3 MB texture budget holds ~650 k texels
  (~630 textures at 32×32). All baked textures together are 9.4 M texels.
* `ngview.py` decodes the baked format (reference for the device reader) and
  draws original-vs-baked contact sheets.

## NRenderer reference findings

The supplied WINS debug archive is an x86 emulator library (SHA-256
`ceba52790dc8cd9997724854ff6d7d1593e29140418dc3dc98c0983afe290112`),
not the ARM device binary. The supplied ARMI release archive is ARMv4T
(SHA-256 `0e528df49b8631f2e9470cca1b848c1e4dcca74f21265404dde3db6a3ca78fca`).
These are local SDK artifacts and are not distributed with this project.

Inspection of the nearest-neighbour keyed texture span in both binaries shows:

* A full 16-bit texel equal to zero is transparent; a nonzero texel is written
  unchanged. This supports the asset format's `NG_COLORKEY = 0x0000` for this
  path. It does not establish the behavior of every filtered or mixed path.
* In the greater-or-equal depth-tested keyed span, rejected depth or zero texels
  leave both buffers unchanged. The depth candidate is taken from a shifted
  internal accumulator; the conversion from the public vertex field to that
  accumulator still needs to be traced before assigning a public depth format.
* Scanline endpoints are 16.16 values, converted by arithmetic shift; the
  horizontal span excludes the right endpoint and is clipped to 176 pixels.
  This is not sufficient to infer the complete triangle edge rule.
* ARM and WINS `Clear` clear color and depth only when their respective
  color-write and depth-write state bits are enabled. Each 8-bit channel of the
  32-bit color argument is reduced to its upper four bits, including the high
  byte. The host prototype implements these clear rules; ARM `SetCurrentColor`
  instead ignores the high byte.
* The ARM depth-enabled textured triangle-list entry advances through six
  32-bit words per vertex, three vertices per triangle; its count parameter is
  a triangle count.

For reproducibility, the relevant ARM `.text` offsets in this exact archive are
`0x190` (`Clear`), `0x8f34` (depth-enabled textured triangle list), `0x22ba0`
(keyed span) and `0x25648` (keyed greater-or-equal depth span).
The matching WINS debug `.text` offsets are `0x7175` and `0xc20b`;
`Clear` starts at `0x2c4`. Offsets are specific to these builds. Inspection of
individual paths is not a substitute for a differential test against the original
renderer; the host implementation is not yet a full Symbian or NRenderer emulator.

## Device answers (bench `gta3nrbench`, "texture features")

Answered by the device run of 2026-12-01:

* `SetTextureCLUT` does **not** turn 8-bit index textures into palette lookups
  (the raw 16-bit word was drawn): textures expand to 16-bit texels in RAM.
* Only texel 0x0000 is keyed (0x0F0F, 0x0FFF, 0xF000 are drawn): the key
  compares all 16 bits, matching `NG_COLORKEY`.
* Constant 50/50 blending works (red over blue = 0x0808), and blending with the
  colour key works (keyed texels leave the background): the translucent path
  is usable.

## Models (done: `bake_models.py`, verified by `ngdff.py`)

* Geometry becomes native data (`ngasset.h`, NATIVE DATA chunk 0x510): int16
  positions with a per-geometry power-of-two scale (finest step 1/16384 unit,
  coarsest 1/16 unit on the island LODs), int16 UVs with their own shift
  (NaN/garbage UVs in 16 geometries are zeroed), one light byte (luminance of
  the prelit colour, 2,978 geometries) or int8 normals (unlit geometry), bone
  indices + 8-bit weights for the 18 skinned cutscene heads. One mesh per
  material, split at 1,024 vertices (contiguous vertex ranges, mesh-local
  uint16 triangle lists); splitting adds 0.06% vertices.
* Everything else keeps its RenderWare layout with each IEEE float rewritten
  in place as Q16.16 (frame matrices, surface properties, bounding spheres,
  skin matrices with their int pad words zeroed): librw's raw 32-bit reads get
  correct Reals. The bin mesh becomes header-only (librw accepts that for
  native geometry); material effects (env maps) are dropped.
* The cutscene heads use the old skin layout (0xDEADDEAD before each matrix)
  even though their header's second byte is non-zero: the layout is chosen by
  chunk size.
* RW 3.2 library ids (0x0800FFFF = 3.2.0) need decoding before version tests:
  the geometry struct has 12 bytes of surface properties below 3.4.
* Verified: for all 6,793 geometries the baked triangles per material are
  exactly the source's non-degenerate triangles in the same winding (vertex
  keys = quantised position + UV), position error at most half a step, no mesh
  above 1,024 vertices, skin weights summing to 255.
* Device/PC reader: `src/ngage/assets/ngasset_read.{h,cpp}` (`gta3_assets`;
  bounds-checked, zero-copy geometry views, palette expansion);
  `GeometryPipeline::DrawMesh(MeshQ)` draws the int16 data directly and gives
  bit-identical output to the Real path (`tests/ngage/test_assets.cpp`).
* `gta3_asset_preview` (host, `src/host/asset_preview.cpp`) renders a baked
  DFF + TXD through `gta3_render` and the host NRenderer: taxi, police car,
  player and the industrial police station render correctly
  (`out/ngage-bake-preview/models_preview.png`).
* RAM reductions (2026-12-07, `dff.py`): normals are no longer baked
  (`KEEP_NORMALS`; the renderer never lights with them), and each car's
  damaged panels share the undamaged panel's geometry (`SHARE_DAMAGE_GEOMETRY`:
  the `*_dam` atomic points at its `*_ok` twin's geometry, unused geometries are
  dropped and the atomics renumbered; 458 geometries in gta3.img). Panels still
  swing and fall off, they just do not show dents. Cars shrink ~43% (taxi
  81.7 -> 46.5 KB), peds ~12%. World/actor texture caps in the bake now match
  the game's load-time caps (16/32 px), so streaming no longer reads and
  downsamples larger textures.

## Next

1. IMG writer: rebuild `gta3.img`/`gta3.dir` from baked entries (`rwfile.write_img`).
2. RW_NGAGE librw backend: native texture/geometry/skin readers on top of
   `gta3_assets`, render callbacks on `gta3_render`.
3. Audio baker (ffmpeg -> 8 kHz mono IMA ADPCM) and the sound backend
   (`sampman.h` on `CMdaAudioOutputStream` with the low-latency scheme, plus
   an SDL3 version in `src/host`).
4. Animations, collision, HUD/front-end TXDs.
