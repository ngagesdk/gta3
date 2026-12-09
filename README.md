[![Nokia N-Gage](https://github.com/ngagesdk/dca3/actions/workflows/nokia-ngage.yml/badge.svg)](https://github.com/ngagesdk/dca3/actions/workflows/nokia-ngage.yml)

# GTA III for Nokia N-Gage

This project aims to create a Nokia N-Gage port of [re3](https://github.com/halpz/re3),
the open reverse-engineered source of Grand Theft Auto III. The implementation is based
on [dca3](https://github.com/skmp/dca3), The Gang's re3-based Dreamcast port of Grand
Theft Auto III and Grand Theft Auto: Vice City.

## Why dca3?

[dca3](https://github.com/skmp/dca3) is a re3-based port for the Sega Dreamcast. It was
selected as the base for this repository because the Dreamcast and N-Gage both have strict,
low-memory environments. The Dreamcast provides 16 MB of main RAM plus separate graphics
and audio memory, while the N-Gage provides 16 MB in total for the system, framebuffer,
game code, and assets. dca3 therefore offers a useful starting point for the simulation
and asset-streaming work, while this project replaces the renderer, platform layer, audio,
and memory management for the N-Gage.

The game now runs on the N-Gage, but it is very slow and barely playable. Performance
is the main open problem. The N-Gage CI build produces the fixed-point core, converted
engine targets, device self-test, and rendering benchmarks.

## Credits

- This project was started by [Stefanos Kornilios Mitsis Poiitidis](https://x.com/poiitidis).
- The Dreamcast base is dca3, made by The Gang, and uses [re3](https://github.com/halpz/re3)
  as its engine source.
- dca3 was built with [KallistiOS](https://kos-docs.dreamcast.wiki/).

## Current status

The Nokia N-Gage workflow uses the N-Gage SDK to build the fixed-point core, converted
engine targets, device self-test, and NRenderer benchmark. The `gta3-ngage-tools`
artifact contains the device self-test and benchmark; it does not include GTA III
assets. The game runs on hardware, but at very low frame rates and is barely playable
at this stage.

See [the port plan](docs/NGAGE_PORT.md) for implementation details and current progress.

## Rendering performance experiments

The `ngage` preset is an effects-off profiling baseline. Its `GTA3_RENDER_*`
options are independent and default to `ON` outside that preset. To measure a
single effect, change one option to `ON` in the preset (or override it on the
configure command line), rebuild, and repeat the same on-device scene:

```powershell
cmake --preset ngage -DGTA3_RENDER_PARTICLES=ON
cmake --build out\build\ngage --target gta3
```

A subsequent plain `cmake --preset ngage` restores the preset's `OFF` values.
The switches control these passes:

| Option suffix | Disabled rendering |
| --- | --- |
| `CLOUDS` | Clouds; the sky background and horizon remain. |
| `REFLECTIONS` | Corona reflections on wet roads. Already disabled on N-Gage. |
| `RAIN` | Rain streaks and, where compiled, screen droplets. |
| `GLASS` | Glass highlights, reflections and shattered panes. |
| `PARTICLES` | Particle sprites, including smoke and fire. |
| `CORONAS` | Corona sprites, including lights and sun glare. |
| `SKIDMARKS` | Skidmarks. |
| `AMBIENT` | Rubbish, antennas and moving signs/clocks. |
| `SPECIAL_FX` | Streaks, bullet traces, bright lights and shiny text. |
| `FOG` | Point-light fog sprites, not distance fog. |
| `MOTION_BLUR` | Camera motion blur. Already a no-op on N-Gage. |
| `WATER_CANNONS` | Water-cannon visuals. |

World geometry, water, HUD, mission markers, pickups and targeting cues remain
visible. Static and stored shadows are already disabled on N-Gage; enabling a
switch does not override existing platform restrictions. These are primarily
draw switches: effect updates and registration generally still run, and some
render functions also update visual state. Thus this is not a measurement of
the entire simulation cost of each effect. Hiding particles or lights can also
make gameplay cues harder to see; use this baseline for profiling, not release.

With `GTA3_PERF=ON`, compare FPS and worst frame time on screen and the averaged
`perf` records in `E:\gta3\trace.txt`. Compare milliseconds per frame, especially
`CGame::Process`, `CnstrRenderList`, `PreRender`, `RenderScene`, `RenderEffects`,
`raster`, `bind`, triangle counts and streaming loads/drops. Section timings can
nest or overlap; do not add them together. The device clock has approximately
15.6 ms resolution, so compare repeated windows over the same location, camera,
weather, time of day and traffic, after streaming has settled. Re-enable one
option at a time and compare against the same effects-off baseline; test combinations
separately because costs can interact.

If effects are not the main cost, prioritize the measured bottleneck: reduce draw
distance and visible meshes/triangles or improve culling and LOD for high render-list
and atomic costs; reduce overdraw and expensive blended pixels for high raster time;
batch texture use for high bind time; investigate collision, AI and animation when
`CGame::Process` dominates; and reduce streaming churn if loads/drops correlate with
spikes. Compare `GTA3_OPT_HOT=ON` against the preset's `OFF` on hardware, including
code-size and memory impact. `GTA3_OPT_RENDER` (default `ON`, independent of
`GTA3_OPT_HOT`) builds only the fixed-point maths, geometry front end and librw
backend with `-O2`. The perf trace adds a `stream churn:` line naming the last
models loaded and dropped, and the render fields `verts` (vertices transformed),
`skin` (CPU skinning, ms), `texel` (tinted/additive texel copies, ms), `draws`
(NRenderer calls) and `tints` (tint cache misses) per frame. The `Horizon`
(clear and sky) and `Present` (blit to the window) sections cover the frame
time outside the game's own markers. A second line, `perf render:`, splits the
triangles drawn by kind (roads, world, cars, peds, other), counts the
triangles dropped as off screen or back facing and those clipped, the meshes
skipped by their own bounding sphere (`meshes culled`), and gives
the sound mixing time (`mix`) and the time spent between frame callbacks
(`outside`: other active objects and processes). Inside `Streaming`, the
`CardRead` and `StreamBuild` sections split card reads from building the
models and texture dictionaries. Inside `World`, `W:Anim` (ped animation), `W:Control`
(AI, driving and physics forces), `W:Collide` (the first collision pass),
`W:Retry` (more passes for entities not yet in a safe position) and
`W:Shift` (pushing them out). These are hypotheses, not measured gains. Keep
`GTA3_LOGIC_HZ` unchanged during effect comparisons; changing it also changes how
often simulation runs.

## License

The code should only be used for educational, documentation and modding purposes.  
We do not encourage piracy or commercial use.  
Please keep derivate work open source and give proper credit.
