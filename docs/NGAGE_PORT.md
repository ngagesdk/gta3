# GTA III on the Nokia N-Gage

This document describes how the port works. For installing the game see the
README. Related documents: NGAGE_ASSETS.md (game data) and NGAGE_MEMORY.md
(memory use).

## The hardware

- CPU: ARM920T at 104 MHz. No floating point unit and no hardware divide.
  The game raises the clock to 147 MHz (see Settings).
- RAM: 16 MB in total, of which about 10 MB is free for the program, its data
  and the screen buffers.
- Graphics: no GPU. Nokia's NRenderer library draws textured triangles in
  software.
- Screen: 176 x 208 pixels, 12-bit colour.
- Storage: MMC card, slow to seek.
- Sound: mixed in software on the CPU.

The Dreamcast port dca3 is the starting point, because it already runs the
game in 16 MB. The simulation code (peds, cars, missions, script, physics)
is kept. The renderer, platform layer, audio, asset formats and memory
handling are new.

## Source layout

- src/liberty: the game (re3 / dca3), edited in place. One code base builds
  for the N-Gage and for the PC test build.
- src/ngage/fx: fixed-point maths (Real, Wide) with lookup tables.
- src/ngage/math: fixed-point vectors, matrices and quaternions.
- src/ngage/render: geometry pipeline (culling, transform, clipping,
  projection) in front of NRenderer.
- src/ngage/platform: Symbian application shell, input, timer, files.
- src/ngage/audio: software mixer and ADPCM decoder.
- src/host: the PC versions of the platform layer (SDL3), used by the PC
  build. Every N-Gage platform change needs its PC counterpart here, so both
  builds behave the same.
- vendor/librw/src/ngage: the RenderWare backend for NRenderer.
- launcher: the menu entry (gta3.app) and the optional CPU clock driver.
- tools/ngage: the asset baker and other host tools.
- tests/ngage: host tests comparing fixed-point results against float.

## Fixed point instead of float

The N-Gage has no FPU, so all game maths uses fixed point.

- Real is a 16.16 fixed-point number in 32 bits. Its range is about
  -32768 to 32767.
- Wide is a 32.32 number in 64 bits. Squared distances and other large
  intermediate values use Wide.
- Sine, cosine, arctangent, square root and reciprocals come from small
  lookup tables with Newton steps. There is no libm and no runtime divide.
- On the PC build and the Dreamcast build Real and Wide are plain floats.

Rules for code that runs on the N-Gage:

- Only a literal can become a Real implicitly. Conversions between int and
  Real are written out: Real(i) and (int32)r.
- Squares go through SqrWide or MagnitudeSqr, which return Wide.
- Divide instead of multiplying by a reciprocal (v / len, not v * (1 / len)).
- Masses are in units of 16 kg (the KG() macro), so turn masses of heavy
  vehicles fit in a Real.
- Millisecond timers stay integers. Use RealFromRatio or RealMulToInt where
  a value can exceed 32767.
- Binary floats in data files are converted at bake time, so the device
  never reads an IEEE float.

The host tests in tests/ngage build the same code with fixed point and with
float and compare the results. A build with -DNGAGE_FX_CHECK traps every
overflow. tools/ngage/float_audit.py lists the float uses that are left
(ngage-float-audit.md).

## Rendering

- NRenderer draws affine textured triangles. Untextured triangles are drawn
  with a small solid-colour texture.
- The 3D scene is drawn at 88 x 104 and doubled to the full screen, or at
  176 x 208 when 3D resolution is set to FULL.
- There is no fog: the far clip plane is the draw distance (200 units).
- The sky is one solid colour from the time cycle.
- Textures are 16-bit in memory. Only fully transparent texels are keyed, and
  translucent textures use a fixed 50 percent blend.
- When more than 1000 triangles would be drawn, the LOD distances shrink
  until the frame fits again.
- In a vehicle the default camera looks straight down at the car, which
  draws the least.
- Loading screens and menu backgrounds can be full-screen images made for
  176 x 208 (see NGAGE_ASSETS.md).

## Game changes

- Random peds are capped at 4 and random cars at 3. Mission characters and
  cars are not capped.
- At most 8 sounds are mixed at once.
- Only the current island's detailed buildings and collision are in memory.
  They are swapped when you change island.
- Cutscenes play, but the characters' faces are not animated.
- The recorded car chase in the intro is left out.
- Lightning flashes are off; storms have rain and thunder only.
- Game logic runs at a fixed 17 steps per second, and the screen is drawn
  between the steps.
- The radar shows blips on a small disc without the map. An arrow at the
  screen edge points to the nearest mission blip outside the radar.

## Controls

The keys follow the PlayStation 2 layout of the original game.

- Joystick: move or steer.
- 5: on foot attack (Circle), in a vehicle accelerate (Cross).
- Joystick press: on foot sprint (Cross), in a vehicle fire (Circle).
- 7: jump, or brake and reverse in a vehicle (Square).
- 4 or C: enter or leave a vehicle (Triangle).
- 6: target, or handbrake in a vehicle (R1).
- 1: action, or horn in a vehicle (L1).
- 3 or #, 9 or *: next and previous weapon, or look right and left in a
  vehicle (R2, L2).
- 8: change camera (Select).
- Right soft key: in a vehicle switch between the top-down and the behind
  camera (saved as a setting); on foot the same as 8.
- Left soft key: pause menu (Start).
- 2 and 0: right stick up and down.

## Settings

The pause menu has Options > Performance. All settings are saved in
gta3.set and take effect at once.

- Effects: OFF, LOW or HIGH. OFF is the default. LOW adds particles, special
  effects and coronas. HIGH adds skid marks, rain, glass, rubbish, clouds,
  reflections and motion blur.
- 3D resolution: HALF (default) or FULL.
- Traffic: NORMAL or LOW (2 peds and 2 cars).
- Car camera: TOP-DOWN (default) or BEHIND.
- FPS: shows the frame rate in the lower left corner.
- CPU clock: 104, 130 or 147 MHz (default 147). The game uses the Pulse
  clock driver for this, installed with the game, or the one already on the
  phone. When the game closes the clock goes back to 104 MHz.

The other options menu pages keep what the phone supports: volume, radio
station, brightness, draw distance, subtitles and the backlight.

## Building

- cmake --preset ngage, then cmake --build out/build/ngage. This needs the
  N-Gage SDK.
- The ngage-release preset builds without the trace file and the on-screen
  debug text.
- The PC build (SDL3) runs the same game code on Windows for testing.

Build options:

- GTA3_TRACE: writes trace.txt and assert.txt in the game folder (default on).
- GTA3_OSD: debug text and the build tag on screen (default on).
- GTA3_PERF: a frame time breakdown in trace.txt every 2 seconds.
- GTA3_AUTOSTART and GTA3_AUTOTEST: start a new game at once and drive a
  fixed tour of Portland, then write totals to the trace and quit. Used for
  profiling in the EKA2L1 emulator.
- GTA3_SKIP_INTRO: a new game skips the intro mission (debugging).
- GTA3_LIGHTNING: brings back the lightning flashes.

## Profiling

With GTA3_PERF the trace gets a line every 2 seconds with the time spent in
each part of the frame, the triangles drawn and the streaming loads. Compare
runs at the same place, time of day and settings. The device clock ticks
every 15.6 ms, so look at averages over several windows. Sections can nest,
so do not add them up.

At 147 MHz a typical street scene takes about 88 ms per frame. Rendering and
the game logic take about 40 ms each, streaming 5 to 10 ms.
