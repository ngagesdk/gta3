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

## Installing and release builds

`cmake --build out\build\ngage` also builds the launcher `gta3.app` (the menu
entry) and, where the SDK's `makesis` is available, `launcher\gta3.sis`, which
installs the launcher and `gta3.exe` to `\System\Apps\GTA3\`. Copy the baked
game data into the same folder (see [the asset notes](docs/NGAGE_ASSETS.md)).
Settings and save games are kept in `C:\System\Apps\GTA3\`.

For a build without debugging overhead use the `ngage-release` preset, or set
the options yourself:

| Option | Default | Off |
| --- | --- | --- |
| `GTA3_TRACE` | `ON` | no `trace.txt`/`assert.txt`, RDebug lines or heap walks |
| `GTA3_OSD` | `ON` | no debug text or build tag on screen |
| `GTA3_PERF` | `OFF` (`ON` in `ngage`) | no frame time breakdown in `trace.txt` |

## Rendering performance experiments

Effects, 3D resolution, traffic density and the car camera are settings in
game, under Options > Performance; they are saved in `gta3.set` and take effect
at once, so one build can compare them on the device. Options > Performance >
FPS shows frames per second and the slowest frame of the last half second.

Effects has three levels:

| Level | Effects drawn |
| --- | --- |
| `OFF` (default) | none |
| `LOW` | particles (smoke, fire, explosions), special FX (streaks, bullet traces, bright lights, shiny text), coronas (lights, sun glare) |
| `HIGH` | also skidmarks, rain streaks, glass, rubbish/antennas/moving signs, point-light fog, water cannons, clouds, corona reflections, motion blur |

World geometry, water, HUD, mission markers, pickups and targeting cues are
always drawn. Static and stored shadows stay disabled on N-Gage. The levels only
switch drawing: effect updates and registration still run, so this is not a
measurement of the entire simulation cost of each effect.

With `GTA3_PERF=ON`, compare FPS and worst frame time on screen (Options >
Performance > FPS) and the averaged
`perf` records in `E:\System\Apps\GTA3\trace.txt` (the game folder). Compare milliseconds per frame, especially
`CGame::Process`, `CnstrRenderList`, `PreRender`, `RenderScene`, `RenderEffects`,
`raster`, `bind`, triangle counts and streaming loads/drops. Section timings can
nest or overlap; do not add them together. The device clock has approximately
15.6 ms resolution, so compare repeated windows over the same location, camera,
weather, time of day and traffic, after streaming has settled. Compare each
setting against the same baseline (Effects `OFF`, 3D resolution `HALF`, Traffic
`NORMAL`, 104 MHz or 147 MHz); test combinations separately because costs can interact.

If effects are not the main cost, prioritize the measured bottleneck: reduce draw
distance and visible meshes/triangles or improve culling and LOD for high render-list
and atomic costs; reduce overdraw and expensive blended pixels for high raster time;
batch texture use for high bind time; investigate collision, AI and animation when
`CGame::Process` dominates; and reduce streaming churn if loads/drops correlate with
spikes. Compare `GTA3_OPT_HOT=ON` against the preset's `OFF` on hardware, including
code-size and memory impact. `GTA3_OPT_RENDER` (default `ON`, independent of
`GTA3_OPT_HOT`) builds only the fixed-point maths, geometry front end and librw
backend with `-O2`. The perf trace adds a `stream churn:` line naming the last
models loaded and dropped, and the render fields `texel` (tinted/additive texel
copies, ms), `draws` (NRenderer calls) and `tints` (tint cache misses) per frame. These are hypotheses, not measured gains. Keep
`GTA3_LOGIC_HZ` unchanged during effect comparisons; changing it also changes how
often simulation runs.

## License

The code should only be used for educational, documentation and modding purposes.  
We do not encourage piracy or commercial use.  
Please keep derivate work open source and give proper credit.
