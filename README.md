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

This project is not yet a playable game build. The current N-Gage CI build produces the
fixed-point core, converted engine targets, device self-test, and rendering benchmarks.

### PC rasterizer prototype

A host-only `gta3_host_renderer` library accepts the fixed-point geometry front end's
screen-space triangles. Configure a native C++20 build with `cmake -S . -B build-host`,
then run `cmake --build build-host` and `ctest --test-dir build-host --output-on-failure`.
Host executables linking this library must provide `fx::OverflowTrap(const char *)`, as
the test harness does, to report fixed-point overflows. Texture storage must remain valid
until the last draw using it; `DrawTriangles` takes a triangle count, not a vertex count.
The native build also produces `gta3_host`, an SDL3 runner using the existing procedural
NRenderer benchmark city and the fixed-point geometry pipeline. CMake FetchContent fetches
SDL 3.2.28 on first configure; set `GTA3_HOST_SDL=OFF` to build the libraries and tests
without it. Run `gta3_host` and use the arrow keys to move or Escape to exit. Use
`gta3_host --frames 2` for a deterministic frame checksum, or `gta3_host --benchmark 300`
for frame rate including SDL presentation. These numbers measure the PC prototype, not
N-Gage performance. No game assets are required.

The prototype has an RGB444 176x208 framebuffer, affine power-of-two textures, basic
depth testing, culling, colour key and constant blending. Unsupported render states are
reported as errors. The zero colour key matches the inspected original nearest-neighbour
paths; the overall rasterizer and depth representation remain approximations, not verified
pixel-for-pixel against the device. Lighting, filtering, perspective mapping, game audio,
game input, files and the Symbian application shell are absent. See the NRenderer findings in
[the asset documentation](docs/NGAGE_ASSETS.md) for reference-build details.
It is not a native game executable: the fixed-point RenderWare backend and remaining
engine conversion must still be completed before the engine can run end-to-end.

## Credits

- This project was started by [Stefanos Kornilios Mitsis Poiitidis](https://x.com/poiitidis).
- The Dreamcast base is dca3, made by The Gang, and uses [re3](https://github.com/halpz/re3)
  as its engine source.
- dca3 was built with [KallistiOS](https://kos-docs.dreamcast.wiki/).

## Current status

The Nokia N-Gage workflow uses the N-Gage SDK to build the fixed-point core, converted
engine targets, device self-test, and NRenderer benchmark. The `gta3-ngage-tools`
artifact contains the device self-test and benchmark; it does not include GTA III
assets or constitute a playable game build.

See [the port plan](docs/NGAGE_PORT.md) for implementation details and current progress.

## License

The code should only be used for educational, documentation and modding purposes.  
We do not encourage piracy or commercial use.  
Please keep derivate work open source and give proper credit.
