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

## License

The code should only be used for educational, documentation and modding purposes.  
We do not encourage piracy or commercial use.  
Please keep derivate work open source and give proper credit.
