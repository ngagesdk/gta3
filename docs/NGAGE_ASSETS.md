# Game data for the N-Gage

The game data is not included. It is converted ("baked") on a PC from your
own copy of GTA III (the PC version, 934 MB) into formats the N-Gage can use
directly. The result is about 165 MB and fits a 256 MB memory card.

## Baking

    python tools/ngage/bake/bake_all.py <PC game folder> <output folder>

Audio is baked separately with tools/ngage/bake/bake_audio.py.

Options of bake_all.py:

- --texture-cap N: limit every texture to N pixels (8 to 128).
- --menu-texture-cap N: limit the menu textures and loading screens
  (default 64).
- --train-texture-cap N: limit the train textures (default 64).
- --screens DIR: use 176 x 208 PNG images for the loading screens, splash
  screens and menu backgrounds (see Full-screen images).

## Installing the data

Copy the contents of the output folder to the game folder on the memory card,
E:\System\Apps\GTA3, next to gta3.exe. The game also works from C:.

Settings (gta3.set) and save games are kept in C:\System\Apps\GTA3 on the
phone. The trace files (trace.txt, assert.txt) are written to the game
folder.

If the game data cannot be opened at start, the game shows a message with the
file and the error, and exits.

## What the baker does

Textures:

- Resized to at most 16 pixels for the world and 32 pixels for cars, peds and
  weapons. The game loads them at these sizes anyway.
- 12-bit colour, stored with a 16 or 256 colour palette. On the device the
  palette is expanded to 16 bits per texel, because NRenderer cannot draw
  palette textures.
- Mostly transparent texels become a colour key (texel value 0). Partly
  transparent textures such as glass are drawn with a fixed 50 percent blend.

Models:

- Vertex positions and texture coordinates become 16-bit integers with a
  scale per model. Lighting is one byte per vertex.
- Normals are left out, because the renderer does not light with them.
- Damaged car panels share the geometry of the undamaged ones. Panels still
  come off, but show no dents.
- Large meshes are split at 1024 vertices.
- All other RenderWare data keeps its layout, with every float replaced by a
  16.16 fixed-point value.

Collision: vertices as 16-bit integers, all other values as fixed point
(format COLQ).

Animations: keyframes the game recreates from their neighbours (within 1
degree and 1 cm) are dropped, the rest is delta-compressed with fixed-point
values (format ANPQ).

Sound: all sound is 8 kHz mono 4-bit IMA ADPCM. Radio and speech stream from
the card, sound effects are cached in memory. Movies are dropped.

## Full-screen images

The boot screen, loading screens, island splash screens and menu
backgrounds can be replaced by images made for the 176 x 208 screen. Put PNG
files with the original names (boot.png, loadsc0.png, splash1.png,
mainmenu24.png and so on) in a folder and bake with --screens. Each image
becomes a file in screens/ with up to 256 colours. An image smaller than the
screen, such as the menu logo, is drawn at its own size, and pixels with low
alpha are transparent.

tools/ngage/extract_screens.py exports the original images as a starting
point.

## Size on the card

- Textures: under 9 MB
- Models: under 32 MB
- Radio, police radio and ped speech: 63 MB
- Sound effects: about 14 MB
- Mission speech and cutscene audio: about 13 MB
- Animations, collision, HUD, text and data: the rest
- Total: about 165 MB
