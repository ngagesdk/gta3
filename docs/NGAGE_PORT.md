# GTA III -> Nokia N-Gage: port plan and status

## Target vs. what dca3 already fits into

| | Dreamcast (dca3 today) | N-Gage / N-Gage QD |
|---|---|---|
| CPU | SH-4 200 MHz, hardware FPU | ARM920T 104 MHz (ARMv4T), **no FPU, no divider, no CLZ** |
| Cache | 16 KB I / 16 KB D (+ store queues) | 16 KB I / 16 KB D |
| RAM | 16 MB main + 8 MB VRAM + 2 MB audio | 16 MB total; **about 10 MB free in practice** once the OS has taken its share (shared with the framebuffer) |
| GPU | PowerVR2, tile-based, HW T&L-ish | **none**: CNRenderer is a software rasteriser |
| Screen | 640x480 | 176x208, 12-bit colour |
| Storage | GD-ROM ~1 GB | MMC (up to 2 GB on QD), slow seeks |
| Audio | AICA, 2 MB, ADPCM in hardware | software mixing on the CPU (MP3 DSP on the original model only) |

About two-fifths of the memory dca3 has (~10 MB free vs. 26 MB), with almost none of it
dedicated to graphics or audio, about an eighth of its arithmetic throughput,
and no GPU. "Preserve as much gameplay as possible" therefore means **keeping the
simulation code (peds, cars, missions, script VM, physics) and rebuilding
everything around it**: renderer, streaming, assets, audio and the memory model.
Expect simplifications, listed below. Treat a full playable build as a
long-running project; nobody has shown this to be possible on the hardware yet.

## Architecture

```
src/ngage/fx/        Q16.16 core: Real, Wide, LUT trig/sqrt/rsqrt/recip/exp2/log2   [done]
src/ngage/math/      fixed-point CVector/CVector2D/CMatrix/CQuaternion/CRect,
                     RwV3d/RwMatrix layouts shared with the librw port             [done]
src/ngage/platform/  Symbian app shell, input, timer, file I/O, audio out           [fxcheck only]
src/ngage/render/    geometry front end for CNRenderer: cull/transform/clip/project [front end done]
                     librw backend on top of it                                      [todo]
tools/ngage/         LUT generator, float audit, (todo) asset baker
CMakeLists.txt       top-level N-Gage build: `cmake --preset ngage` then
                     `cmake --build out/build/ngage` (needs NGAGESDK). Builds
                     gta3_fx, gta3_render, gta3fxcheck (ngage/), gta3_engine
                     (converted engine files, list in ngage/engine_sources.cmake)
                     and the NRenderer benchmark. Without the toolchain: host tests
                     and the SDL benchmark prototype.
ngage/CMakeLists.txt fixed-point core, front end, self test (clang C++20, ARM state, -Os)
```

The `src/ngage/math` headers are placed **before** `src/liberty/math` on the
include path, so the engine compiles against the fixed-point types without
editing the Dreamcast sources. The Dreamcast build is unaffected.

### Fixed-point rules (enforced, not advisory)

* `fx::Real` = Q16.16 in int32. Only a **literal** can become a Real
  (`consteval` constructor): `Real k = 0.98f;` folds at compile time;
  `Real k = someFloat;` does not compile. `-Werror=double-promotion` catches the rest.
* `fx::Wide` = **Q32.32** in int64 (changed from Q16.16 on 2026-11-30).
  `MagnitudeSqr*()`, `DotProductWide`, `DistanceSqr`, `SqrWide` return Wide:
  squared world distances overflow Q16.16 (200^2 = 40000 > 32767), and small
  squares vanish in it ((0.003)^2 is below one Q16.16 step - the engine's
  "has it stopped moving" tests compare exactly such squares). A Real x Real
  product is exact in Q32.32. Mixed Wide/Real comparisons and literals
  resolve without casts, so `v.MagnitudeSqr() < SQR(50.0f)` ports unchanged.
* `Real x float literal` must use the literal: the `Real (op) int` shortcuts
  are templates restricted to integer types. (As plain `int` overloads they
  won `x * 0.5f` in overload resolution and silently computed `x * 0`.)
  Real x Real and the dot products round to nearest instead of flooring, so
  repeated damping (`v *= f` every frame) has no drift.
* `Magnitude()` and `Normalise()` use a 64-bit sum of raw squares, so tiny
  vectors (1e-4) and world-size vectors (2500) both stay exact.
* No libm: sin/cos (257-entry quarter wave + lerp), atan (257), 1/x and 1/sqrt(x)
  (LUT seed + 2 Newton steps), exp2/log2 (257). About 3.4 KB of tables in total.
  Division never calls the runtime's software divide. Division now also uses
  2 Newton steps (`FX_RECIP_NEWTON_STEPS`): with 1, the ~1e-5 relative error
  put a halved world coordinate 0.02 units off. `Pow(x, y)` for |x-1| <= 1/8
  (the per-frame damping factors) uses 32-bit-fraction ln/exp series.
* Measured accuracy (host test): sin/cos 2.6e-5, atan2 3.9e-5, sqrt 7.6e-6 rel,
  div 7.6e-6 rel, exp2 8e-6, log2 3.5e-5 - at or near the Q16.16 step (1.5e-5).
* `-DNGAGE_FX_CHECK` (host builds) traps every overflow. Running the converted
  engine on the PC with this on is how the remaining float sites get validated.

### Known overflow hazards for the conversion of the engine

* **Mass / turn mass - solved with a 16 kg mass unit** (decided 2026-11-30).
  Turn mass = (w^2+l^2)*m/12 reaches ~152,000 (Rhino), ~440,000 (train) kg*m^2.
  On the N-Gage every mass, turn mass, impulse, force, adhesive limit and
  buoyancy is in units of 16 kg (`common.h`: `KG(lit)`, `MassFromKg()`,
  `MassToKg()`, `MASS_UNIT_KG`; all x1 on Dreamcast). The 1e8 kg "immovable"
  mass of helis/planes/trains is `MASS_IMMOVABLE` (12,000 units = 192 t).
  Ratios (impulse/mass, turn impulse/turn mass) are unchanged; kg literals
  and kg-based formulas are not, so each needs `KG()` / `MASS_UNIT_KG`:
  done in `Physical`, ped/vehicle/object literal masses, air resistance
  (`area/kg`). Still to do (they compare impulses or masses with kg
  numbers or load kg values): `AudioCollision`, `DMAudio`, `Glass`,
  `Object` (`ObjectDamage`, uproot limits), `ObjectData` (load),
  `Boat`, `DamageManager` (receives kg already), `Ped`, `PedFight`,
  `PlayerPed`, `CivilianPed`, `World` (explosion forces), `WaterCannon`,
  `Pools`, `Pickups`, `BulletInfo`, `Weapon`. Literal forces passed to
  `ApplyMoveForce`/`ApplyTurnForce` (e.g. `ApplyMoveForce(0, 0, 50.0f)` in
  `Ped.cpp`) are kg*u/frame and need `KG()`.
* **Squared distances everywhere** (`CarCtrl`, `Population`, `World`, `Cam`):
  now return Wide; any assignment back to Real is trapped when it overflows.
* **Time in ms** (`CTimer::m_snTimeInMilliseconds`) is already integer; keep it so.
  Time step stays a Real (~1.0 at 50 fps).
* **Small damping constants** (`Pow(0.98f, step)`): `Pow` is now accurate to
  half a Q16.16 step near 1, but the factor itself is only known to that step,
  so 200 frames of `v *= f` differ ~0.3% from float. A turn speed below ~50
  steps (7.6e-4 rad/frame) stops shrinking under `*= 0.99` (rounding), well
  below the "static" threshold.
* **Multiplying by a reciprocal** (`v * (1.0f/m)`): 1/m of a 1,500-unit mass is
  a few dozen Q16.16 steps. Divide instead (`v / m`); `GetMass` was rewritten
  as `m / (1 + |rxd|^2*m/I)`.
* **Ternaries of float literals** (`c - 2.0f : 1.0f`) are runtime floats and
  do not compile into a Real; write `c - Real(2.0f) : Real(1.0f)`.
* **Casts from Real to small integers**: `(int16)x`, `(uint8)x`, `(int32)x` all
  work (one explicit template conversion, truncating like a float cast);
  plain assignment `int8 v = real;` still does not compile, so every
  narrowing is visible. `ABS()` works for int, Real and Wide.
* **`int x float literal`** (`lane + 0.5f`, `x * 0.7f`, `r / 255.0f`,
  `ms / 1000.0f`) is a runtime float: write `Real(lane) + 0.5f`,
  `Real(r) / 255`, or `RealFromRatio(ms, 1000)` when the int can exceed
  32,767. `RealFromRatio(n, 0)` returns the 32,000 cap (float gave inf).
* **Lifetime sums** (stats distances) are `RealAccum` (Wide on the N-Gage).
* **`Abs()` of an int** has integer overloads; before, it silently became
  `Abs(Real(int))` and wrapped above 32,767 (money differences).
* **Length x elapsed-ms / window** (plane/train paths): `RealMulFrac(r, n, d)`
  forms `r*n/d` in 64 bits. Path lengths are summed in a `RealAccum` and
  `debug()` reports a path beyond the Real range at load.
* **ms clocks with sub-ms fractions** (cutscene fly-by): `RealAccum` with
  `RealAccumToInt` / `RealAccumFromInt`. Seconds->ms via `RealMulToInt(t, 1000)`.
* **`sscanf("%f")` into a Real compiles** (varargs) and stores float bits:
  use `ScanReals`. Binary IEEE floats from files (`.col`) go through
  `RealFromFileFloat` (`FileReal`/`FileVector` in `FileLoader.cpp`).
* **Timer**: on the N-Gage `RsTimer()` returns uint32 ms; `CTimer::Update`
  keeps whole ms in uint32, the scaled sub-ms fraction in a Real and logical
  30 fps frames in thirds of a ms; gaps above 10 s are clamped. The ms
  getters use `step * 20` (exact) instead of `step / 50 * 1000`.
* **Audit for silent squared distances**: build with `-DFX_AUDIT_WIDE` and
  the Wide->Real conversion becomes explicit, so every place a squared
  distance lands in a Real is a compile error. Run it after each batch
  (all converted directories are clean as of 2026-11-30). Hand-written
  `x * x` / `sq(var)` squares are Real×Real and are not caught: grep them.
* **Audio frequencies** (22,050–44,100 Hz) never pass through a Real:
  `RealMulToInt(factor, base) + offset` instead of `base * factor + offset`.
  Squared listener distances (`GetDistanceSquared`, `cPedParams` /
  `cVehicleParams::m_fDistance`, collision queue) are Wide.
* **Script VM**: float slots hold the raw Q16.16 bits; `main.scm` float
  arguments are int16/16 and decode exactly (`raw = v << 12`). Script
  int->float conversion saturates (`ScriptIntToReal`). Script float
  arithmetic itself (`*=`, `/=`) is unchecked on the device: values beyond
  +/-32,767 wrap.

## Phases

1. **Foundation** - fixed-point core, math layer, host tests, float audit,
   on-device `gta3fxcheck` (writes `E:\gta3fx.txt`). *Done; device run pending.*
2. **librw -> fixed point.** 374 float tokens in `vendor/librw/src`. Adopt
   `rwfx_types.h` layouts and implement an N-Gage backend using `gta3_render`
   and CNRenderer. Vertex data is int16, pre-scaled per model. Keep the existing
   D3D/GL3/PS2 backends available for their respective platforms.
3. **Engine float conversion** - 8,570 tokens in 310 files at the start;
   5,592 left (`docs/ngage-float-audit.md`). Order: math -> collision -> physics
   (`Physical`, `Automobile`, `Ped`) -> world/streaming -> control/script -> camera -> HUD.

   **How (decided 2026-11-30): edit `src/liberty` in place, one codebase.**
   `float` becomes `Real`. `common.h` typedefs `Real`/`Wide` to `float` on
   Dreamcast/PC and to `fx::Real`/`fx::Wide` under `GTA_NGAGE`; librw's
   `float32` follows the same switch (`vendor/librw/src/rwbase.h`), so the
   Dreamcast build is unchanged in type. Rules for converted code:
   * int<->Real conversions are explicit both ways: `Real(i)`, `(int32)r`
     (Real->int is `explicit`, so a cast to `uint32` needs `(uint32)(int32)r`).
   * Squares go through `SqrWide(x)` / `MagnitudeSqr()` (Wide); ratios of
     squares through `Ratio(a, b)`; position dot products through
     `DotProductWide`; plane normals through `CrossProductUnit`.
   * Never test the sign of a product: `SignsDiffer(a, b)` / `SignsMatch(a, b)`
     instead of `a*b < 0` / `a*b > 0`.
   * Divide, don't multiply by a reciprocal: `v / len`, not `v * (1.0f/len)`
     (1/400 is 164 steps of Q16.16). `CVector`/`CVector2D`/`CQuaternion`
     division now uses `fx::Divisor` (one reciprocal, DivRaw precision).
   * Values above 32767 do not exist: `1.0e24f` sentinels become `REAL_HUGE`.
   * `CrossProduct2D` returns Wide on the N-Gage.
   * libm names (`sqrtf`, `sinf`, ...) have Real overloads (`src/ngage/fx/fx_libm.h`).
   librw has an `RW_NGAGE` device header (`vendor/librw/src/ngage/rwngage.h`,
   Im2D/Im3D vertex types only so far).

   **Checking a file** (host, from `liberty/`): fixed point = the flags in
   `common.mk` plus `-DGTA_NGAGE -DNGAGE -DLIBRW -DRW_NGAGE -I../src/ngage/math
   -I../src/ngage/fx` (ngage math first); Dreamcast = `-DRW_DC -DLIBRW -DDC_SIM
   -DMACOS64 -U_WIN32 -I../vendor/koshle -I../vendor/emu`. All 234 engine
   `.cpp` files still compile in Dreamcast mode (except 3 that need SDK
   headers absent on a PC: eax-util, sampman_dc, skel/dc/dc).

   **Vehicles: converted (2026-11-30).** `Vehicle.cpp`, `Automobile.cpp`,
   `HandlingMgr.cpp`, `Transmission.cpp`, `SurfaceTable.cpp` and the ~30
   headers they add compile in both modes.
   * Data files are read without floats: `ReadReal()` (common.h) is `strtod`
     on Dreamcast and `fx::ParseReal` (integer-only decimal parser) on the
     N-Gage; `RealFromFileFloat()` turns a 4-byte IEEE float from a binary
     file into a Real with integer operations (`fx::FromFloatBits`). The
     compressed animation decoder (`AnimBlendSequence.h`) uses both, and its
     spherical-angle quaternions use the binary-angle sine table.
   * `fEngineAcceleration` is stored x`ENGINE_ACCEL_SCALE` (64 on the N-Gage,
     1 on Dreamcast; `Transmission.h`): as units/frame^2 it was only 50-270
     Q16.16 steps and the top speed derived from it moved by >1%. The
     top-speed search uses `v*d/(d+1)` instead of `-v*(1/(d+1) - 1)`.
   * Surface adhesive limits stay in their own (kg-based) units and are
     divided by `MASS_UNIT_KG` where `CPhysical::ApplyFriction` compares them
     with impulses; the tyre model uses them as speeds, unchanged.
   * `VehicleDamage` converts the collision impulse to kg (capped at 8,000)
     before its kg thresholds; wheel rolling friction is per kg.
   * Integer-valued `x * 0.0001f` style constants are written as divisions
     (`/ 10000.0f`) where the literal would be only a few Q16.16 steps.
   * Fixed two preprocessor bugs that only show without `RW_DC`
     (`Weather.h`, `Rubbish.h`: `#elif` with no or an empty expression).
   Verified by `tests/ngage/run_vehicle_test.sh`: handling conversion of 7
   vehicles (0.8-25 t, R/F/4WD) matches the float build to 0.0125% (turn mass,
   engine acceleration, top/cruise speed) and gear tables to 7e-5 u/frame;
   full-throttle runs (2 time steps), coasting, braking and cornering agree
   within 5% / 3% / 3% / 0.0015 u/frame - the per-frame drive and grip
   increments are only 20-300 Q16.16 steps (fewest for heavy vehicles at
   50 fps), so long runs drift a few per cent; zero overflow traps.
   Coarse: `FlyingControl` (RC toys, Dodo, sea planes) is converted, but its
   tiny constants (e.g. 0.0002) are a few Q16.16 steps.

   **Objects, weapons, explosions, boats: converted (2026-11-30).** `objects/*`,
   `weapons/*`, `vehicles/Boat.cpp`, `core/World.cpp`, `core/Pools.cpp`,
   `control/Pickups.*`, `renderer/Glass.cpp`, `audio/AudioCollision.cpp`,
   `audio/DMAudio.cpp` compile in both modes, except the rendering calls in
   `Pickups.cpp` and `WeaponEffects.cpp` (CSprite/CCoronas/CFont: renderer/HUD
   phase). This finishes the mass-unit list.
   * **Millisecond timestamps kept in floats** (bullet `m_fTimer`, shot
     `m_timeout`, explosion `m_fStopTime`/`m_fStartTime`; the explosion pair had
     already been made `Real`, which overflows after 32.7 s of game time) are
     `MsTimeF`: `uint32` on the N-Gage, `float` on Dreamcast.
   * `object.dat` was read with `sscanf("%f")` straight into the struct; it now
     reads text fields through `ReadReal()`. Masses and turn masses go through
     `ReadMassFromKg()`, which caps entries too large for Real (the "immovable"
     99,999 kg ones) at `MASS_IMMOVABLE` before the 16 kg conversion. The
     immovable test is `>= KG(99998)`. The uproot limit is compared with
     explosion power, not a mass, so it stays as read; the object collision
     damage multiplier is only saved/loaded.
   * Explosion knock-back is formed as unit direction x (power*damage/1400*mass)
     (`power*mass` alone overflowed for heavy vehicles; `mass/1400 kg` is
     unit-independent). The player's upward clamp is `KG(1)`; the ped push is `KG(2)`.
   * Literal kg forces wrapped: weapon knock-back on peds (-5/3/5/-6/-2), shots
     on objects (-4/-5), `KG(BULLET_HIT_FORCE)`; the boat's steering-drift force
     (`50*speed`, no mass) goes through `MassFromKg()`.
   * Boat: the water "resistance" multiplied by the mass in kg; it now uses
     `MassToKg(m_fMass)`, ordered `vol*(kg/1000)*vol` to stay in range.
     `1000*x^2` of a turn rate is formed as `(1000*x)*x`; `|v|^2*delta*0.0004` as
     a Wide product `/2500`.
   * Collision sounds: `AudioCollision::ReportCollision` converts the impulse
     back to kg (capped at 32,000; sound saturates far earlier), because every
     audio threshold and ratio is kg-based.
   * `ParticleObject` saves the matrix as the 16 contiguous Reals from `rx`
     (no `f[4][4]` on the N-Gage).
   Verified by `tests/ngage/run_objects_test.sh` (fixed vs float): object
   masses incl. immovable entries exact; explosion knock-back over 3 powers x
   4 damage levels x 70 kg-25 t within 0.025%; boat resistance and its factor
   within 0.007%; boat turn factor within the half-step quantisation of the
   turn rate (1.4e-4); weapon knock-back within 7e-6 u/frame; sound power and
   its "too quiet" branch identical; zero overflow traps. Collision, physics,
   vehicle and peds tests re-run: still pass.

   **Peds: converted (2026-11-30).** All 12 `.cpp` files in `src/liberty/peds`
   plus `CopPed.h`, `Accident.{h,cpp}` and `IniFile.{h,cpp}` compile in both
   modes, except `PedDebug.cpp` in fixed mode: it draws debug text through
   `CFont`/`CSprite`, which belong to the HUD phase (it still compiles for
   Dreamcast).
   * New helpers in `common.h`: `RealMulToInt(r, k)` forms `r * k` as an int in
     64 bits (ms timers such as `280 * dist * interval`, up to ~90,000, and
     `1000 * animLength`); `RealFromRatio(n, d)` is an unsigned ratio capped at
     32,000. It is unsigned on purpose: a timer that has already passed wraps to a
     huge difference, as it did in float, so `(timer - now) / 600 <= 0` keeps
     its original meaning.
   * Literal impulses are kg: `KG(1)`, `KG(2)`, `KG(-4)` on peds, `KG(30)` and
     `KG(50)` pushes on vehicles, `KG(-100)` and `KG(-60)` car kicks,
     `KG(10)` on bonnets, `KG(3)`/`KG(0.05)` on the player. Without this a ped
     would be pushed 16x too hard. Punches use `MassFromKg(moveMult * 0.6f)`,
     because `KG(0.6)` alone rounds and the multiplier (up to 20) magnifies it.
     The 1,400 kg reference mass is `KG(1400)`, and the car-shake frequency
     `200000*speed/kg` is `speed * KG(200000) / mass`.
   * 21 squared distances are `Wide` (ped/driver/explosion/vehicle ranges
     overflow as Real beyond ~181 units). The boat-surface slide `-|w|^2*offset`
     is formed as `-|w|*(|w|*offset)`: `|w|^2` of a slowly turning boat is only
     a few Q16.16 steps.
   * The colliding-thing priority caps the unsigned ms difference at 16,000
     before converting (only values <= 1,875 ms matter, and a passed timer must
     stay "large", not become negative). `FindNearestAccident` returns
     `REAL_HUGE` instead of 999,999 when nothing is found (callers compare
     with 1-25).
   Verified by `tests/ngage/run_peds_test.sh`: the same expressions built fixed
   and float. Each converted impulse is applied to the bodies it really acts
   on (70 kg ped; 0.8-25 t cars; 5-50 kg objects) and the speed changes agree
   within 8e-6 u/frame. Shake frequency, mass ratio, both ms conversions and the
   timer ratio (including passed timers and its `<= 0` branch) all match, with
   zero overflow traps. The collision, physics and vehicle tests still pass.
   Not covered: ped behaviour over time (walking, fighting, AI) needs the
   animation and world systems, which are not converted yet.

   **Physics core: converted (2026-11-30).** `entities/Physical.cpp` plus the
   new headers it pulls in compile in both modes; 16 kg mass unit (above).
   Verified by `tests/ngage/run_physics_test.sh`: the same `CPhysical` code
   built fixed and float, 8,800 cases (vehicle/vehicle and ped/vehicle
   collisions across 1.2-25 t, single forces, effective mass, 50 frames of
   ground friction, 200 frames of air drag, 100 frames of springs, at time
   steps 1 and 2.5). Resulting speeds agree within 6e-5 u/frame for
   collisions and forces; zero overflow traps.

   **Collision: converted (2026-11-30).** All of `src/liberty/collision`
   plus the ~45 headers `Collision.cpp` includes compile in both modes.
   Rewritten for range: line/sphere (closest-point form instead of the
   quartic), `DistToLine` (closest point instead of `|p|^2 - dot^2/len^2`, which
   was ~1% off even in float), squared distances as Wide, plane normals from
   the 64-bit cross product. On the N-Gage the compressed triangle planes and
   vertices (as on Dreamcast) are decoded with shifts. Verified by
   `tests/ngage/run_collision_test.sh`: the same engine sources built fixed and
   float, 15,000 random cases vs each other and a double reference, zero
   overflow traps; fixed is never wrong where float is right.
   Known dca3 limit (both builds): `CColTrianglePlane` stores `dist*128` in an
   int16, so planes more than 256 units from the model origin wrap.
   Animation streams are baked as `ANPQ` with Q16.16 time and absolute
   translations; collision files use `COLQ` with Q16.16 bounds, spheres,
   lines, and boxes. The N-Gage loaders consume these values directly.
4. **Memory model** (the real blocker). About 10 MB is free in practice;
   plan for ~8.5 MB and keep the rest as headroom (Symbian heap
   fragmentation, renderer buffers, the OS reclaiming memory):
   code <=2.2 MB (`-Os`, ARM/Thumb interworking for cold code), world/streaming
   pool 2.6 MB, textures 1.3 MB, collision 0.7 MB, peds/vehicles/pools 0.9 MB,
   audio 0.4 MB, renderer (back buffer, z-buffer, vertex scratch) 0.4 MB. Requires: pool sizes cut (peds ~20, cars ~12, objects ~150),
   draw distance ~120 units, collision streamed per sector instead of resident,
   a ped/car model cap (~4 ped + 4 car models at once), path nodes streamed.
   Measured state (first device start, 2026-12-06) and a ranked list of heap
   reductions: [NGAGE_MEMORY.md](NGAGE_MEMORY.md).
5. **Asset baker** (`tools/ngage`, host side, reads the user's own GTA III files):
   textures -> 64x64 max, with frontend, menu, loading-screen, and font TXDs
   capped at 64 px by default; meshes -> int16 vertices, simplified LOD-only
   city geometry; animations and collision floats are baked to Q16.16 (`ANPQ`,
   `COLQ`). SFX -> 8 kHz IMA-ADPCM; radio -> mono low-bitrate streams from MMC;
   cutscenes -> dropped or replaced by text cards.
6. **Renderer** - 176x208 (or 88x104 doubled), no per-pixel lighting, vertex
   colours only, fog = far clip, no reflections/shadows/particles beyond the
   minimum, sky as a gradient. Budget target 15-20 fps.
   Rasteriser: Nokia's CNRenderer, in **affine textured** mode: perspective-correct
   texturing is 3-5x slower, and untextured triangles with the depth test on
   draw nothing (in every state combination tried), so untextured materials
   are drawn with a small solid-colour texture plus the vertex light. It takes screen-space triangles only, so `src/ngage/render`
   (`gta3_render`) does the rest in Q16.16: sphere culling per sector/object,
   one composite model*view matrix per mesh (64-bit accumulation), per-vertex
   outcodes, trivial reject, Sutherland-Hodgman clipping against the near
   plane and a guard band (default 512 px; only triangles that leave it are
   clipped), lazy projection (one reciprocal per used vertex), back-face cull
   in screen space, and batched 24-byte `ScreenVertex` output matching
   `nr_vertex`. Output winding is always **clockwise on screen** (y down,
   positive area): NRenderer's front-face order, measured on the device
   (counter-clockwise triangles draw nothing; its perspective mode culls
   them even with EDoubleSide). `GeometryPipeline::m_frontClockwise` says
   which input winding is "front" for culling (default counter-clockwise,
   the bench city's order; set it from the GTA models once known). Fog =
   far clip: triangles entirely beyond `farZ` are dropped. Meshes must have
   at most as many vertices as the scratch cache (the baker splits them).
   Host test: `tests/ngage/test_render.cpp` (coverage vs a double reference);
   on-device cost: the `geo` lines of `gta3fxcheck`.
   Open: CCamera's matrix has GetRight() pointing left (dca3 Camera.cpp);
   `Camera::SetupFromCamMatrix` uses only forward/up/position. Depth is plain
   1/z (550 at 120 units), so far-field depth resolution is coarse; revisit
   once NRenderer's depth-buffer format is known.
7. **Platform** - Symbian app shell (GCC2 for CBase-derived classes), keypad
   mapping (2/4/6/8 + 5, 1/3 shoulders, 7/9/0 actions), `RTimer` frame pacing,
   save games and settings in `C:\System\Apps\GTA3\`, suspend/resume on calls.
   `GTA3.app` (`launcher/`) is the menu entry: an Avkon application that starts
   `gta3.exe` from its own folder (`!:\System\Apps\GTA3\`, with the data),
   brings an already running game to the front, and shows a note when the
   program cannot be started; `gta3.sis` installs both.
   The options menu keeps what the phone supports: music and effects volume,
   radio station, brightness (applied to the 3D scene while it is doubled,
   `rwngage.cpp`), draw distance, subtitles and backlight (always on: the
   inactivity timer is reset every frame and loading screen, as SDL's N-Gage
   port does; or the phone's own timeout).
   Options > Performance (`NgPerf.h`; all saved in `gta3.set`, read every
   frame, so a change shows at once):
   * Effects OFF / LOW / HIGH (default OFF): LOW draws particles, special FX
     and coronas (fire, smoke, explosions, bullet traces, lights), HIGH also
     skidmarks, rain, glass, rubbish and antennas, fog, water cannons,
     clouds, reflections and motion blur.
   * 3D resolution HALF / FULL (default HALF): FULL draws
     sky and 3D at 176x208; brightness is then applied in place before the HUD.
   * Traffic LOW / NORMAL: LOW caps random peds and cars at 2 each (NORMAL:
     `NGAGE_MAX_PEDS` / `NGAGE_MAX_CARS`).
   * Car camera TOP-DOWN / BEHIND (default TOP-DOWN, the cheapest to draw
     while driving; the camera key (8) does nothing in a vehicle, and garages
     and tunnels for big vehicles keep their own cameras): BEHIND gives the
     camera key back while driving. In a vehicle the right soft key switches
     this setting (and saves it); on foot it is a camera key like 8.
   * FPS OFF / ON (default OFF): frames per second and the slowest frame of
     the last half second, bottom left, in game. `GTA3_PERF` only adds the
     frame time breakdown in the trace.
   * CPU clock: 104, 130 or 147 MHz
   (default 147), raised as the Pulse overclocking app does it: the ROM
   driver PLD01 gets a one-byte command through `RDevice::GetCaps` (`0x80 | n`
   on, `n` off, from a per-model table for the N-Gage and the QD;
   `ngshell_symbian.cpp`). Closing the game sets 104 MHz again, from the
   menu or from the phone's task list.
   The settings and save slot pages
   use 6 px margins and 11 px rows, a whole-pixel slider at the right edge,
   "RADIO" as the station row's label and a short save date (11 DEC 10:22).
   Radar (`NGAGE_BLIP_RADAR`, `Radar.cpp`): blips only, without the map
   tiles (`NO_HUD_RADAR`: never streamed), on a dark 44 px disc in the
   bottom-left corner at fixed pixel sizes (the 640x448 scaling made it
   36x38 px with 1 px blips). The nearest coloured mission blip beyond the
   radar's range also gets an arrow at the screen edge with its distance in
   metres. Subtitles start right of the disc.
   Release builds: `GTA3_TRACE=OFF` (no `trace.txt`/`assert.txt`, RDebug
   lines or heap walks) and `GTA3_OSD=OFF` (no debug text or build tag on
   screen); the `ngage-release` preset sets both, with `GTA3_PERF` and
   `GTA3_SKIP_INTRO` off. `GTA3_LOGIC_HZ` (default 17; 0
   disables it) runs game logic at a fixed rate while drawing between steps.
   Positive rates below 17 are rejected to keep logic steps within the engine's
   60 ms timestep limit; menus still update every frame. `GTA3_SKIP_INTRO`
   (default OFF) is a debug option that fails the intro mission and starts the player where its failure
   handler would. `GTA3_CAM_FOLLOW_BEHIND` (default ON): there is no right
   stick to turn the camera, so the original cameras are used (behind the car)
   and on foot the camera swings behind the player while they move, except while
   walking towards it (down), where camera-relative controls would spin them.
   `GTA3_LIGHTNING` (default OFF) brings back the lightning flashes in
   thunderstorms (white sky and full ambient light, switched on and off during a
   strike, which flickers at the N-Gage's frame rates); off, there is rain and
   thunder only. The effects, 3D resolution, traffic and car camera were build
   options (`GTA3_RENDER_*`, `GTA3_CAR_TOPDOWN`, `NGAGE_HALF_RES`); they are
   Options > Performance settings now.
8. **Audio** - software mixer, 8-11 kHz mono, 4 voices; radio streaming.
   The radio comes first (`sampman_ngage.cpp`): the output is topped up only
   between frames, so a sound read from the card inside a frame could run it
   dry, a gap in the radio. While the radio plays, at most one sound a frame
   is read (none above 16 KB; the others are not played) and the output keeps
   100 ms more buffered. Sounds come from `sfx.raw` through `RFile` on the
   device (one request into the pool), not ESTLIB's `fseek`/`fread`.

## Frame budget

Device traces put a busy street at 5-6 fps: raster ~55 ms, CGame::Process
30-40 ms, sound mixing 10-21 ms, ~23 ms outside any timed section. Every
part is over a 66 ms (15 fps) frame on its own, so the defaults cut the work
per frame instead of only speeding up code (all in `config.h`):

| Knob | Default | Effect |
|---|---|---|
| `NGAGE_MAX_PEDS` / `NGAGE_MAX_CARS` | 4 / 3 (was 6 / 4) | random peds; random, parked, police and emergency cars (mission ones are not capped) |
| Options > Performance > 3D resolution | HALF | sky and 3D at 88x104 in the back buffer's top-left quarter, doubled before the HUD (`rwngage.cpp`) |
| `NGAGE_TRI_BUDGET` | 1000 | triangles per frame; above it LOD distances shrink to at most 60%, and grow back under 80% of it (`Camera.cpp`) |
| `NGAGE_FAR_CLIP` | 200 (was 250) | draw distance and the streaming pin range |
| `NGAGE_MAX_SOUNDS` | 8 (was 27) | sounds mixed at once, by the game's priority order |

Top-down cameras (right softkey; also GTA classic) look straight down from 9
(on foot) to ~55 (in a car) units above the player:

* `Renderer.cpp` `ScanWorld`/request scan: the frustum is projected onto 20 units
  below the player instead of z = -100, which scanned a square several times wider
  than the screen.
* `Cam.cpp`: the far plane is the camera's height above the target plus 20 (was
  200); `main.cpp` keeps it when it resets the far clip for drawing.
* `main.cpp`: no sky gradient; the frame is cleared to the horizon colour.

## Full-screen images

The boot splash, loading screens (`loadsc0`-`25`, `mainsc1`/`2`), island
splashes (`splash1`-`3`) and menu backgrounds (`mainmenu24`, ...) can be
176x208 PNGs instead of the PC textures, which the menu cap shrinks to 64 px
and the renderer stretches. `bake_all.py --screens <dir>` (or
`bake/bake_screens.py <dir> <data>/screens`) turns each `<name>.png` into
`screens/<name>.ngs`: up to 256 12-bit colours, dithered, one byte per pixel
(~37 KB). `NgScreens.cpp` copies it into the back buffer when the sprite of
that name is drawn over the whole screen; a name without a file keeps its
TXD, and a loading screen with a file does not load the TXD at all. Images
smaller than the screen (the menu logo, `gtalogo128`; `gta3logo256` in
French, German or censored builds) are drawn at their own size, centred
where the game draws the sprite (about 88, 58), and pixels with alpha below
128 are see-through. At most three images are in memory (the menu
cross-fade and the logo); tints scale the palette, and fades are drawn as
off / half mixed / full. `screens/boot.ngs` is a new splash shown for 3 s
and at least 30 frames before the first loading screen; a key pressed while
it shows skips it, and the trace says how long it was shown.
`tools/ngage/extract_screens.py` exports the originals as a starting point,
`tools/ngage/make_test_screens.py` makes labelled test images.

## Status checklist

- [x] Q16.16 core with LUTs, no float, no libm, no runtime division
- [x] Fixed-point math layer, API-compatible with the engine
- [x] Host test suites (`tests/ngage`), all passing, zero overflow traps
- [x] Float audit tool, baseline report, strict mode = 0 for `src/ngage`
- [x] N-Gage CMake project + on-device self test
- [ ] Build `gta3fxcheck` with the toolchain on Windows and run on hardware
- [ ] librw fixed-point port + NRenderer backend
- [ ] Engine float conversion (2,491 tokens left after audio, 2026-11-30: renderer/HUD/frontend, platform sound backends, the Dreamcast float math, extras; gameplay, physics, AI, script, camera, timer and audio logic done)
- [ ] Memory model, asset baker, platform layer, audio
