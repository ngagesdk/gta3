# Float audit of src/liberty

Float uses left in the game code, counted by tools/ngage/float_audit.py.
Most of what is left belongs to the other platforms (their maths, audio
backends and extras) or to code paths the N-Gage build leaves out.
Regenerate with:

    python tools/ngage/float_audit.py report > docs/ngage-float-audit.md

float/double tokens 836, float literals 22246, libm calls 77, files with floats 64

By directory (float/double tokens):

- math: 301
- audio: 186
- extras: 155
- core: 140
- skel: 33
- rw: 10
- save: 3
- animation: 2
- control: 2
- renderer: 2
- fakerw: 1
- modelinfo: 1
- buildings: 0
- collision: 0
- entities: 0
- objects: 0
- peds: 0
- text: 0
- vehicles: 0
- weapons: 0

By file (tokens, literals, libm):

- src/liberty/math/Matrix.cpp: 64, 79, 0
- src/liberty/math/maths.h: 57, 8, 14
- src/liberty/math/Quaternion.cpp: 38, 37, 0
- src/liberty/core/Frontend_PS2.cpp: 36, 659, 0
- src/liberty/audio/eax/eax.h: 32, 72, 0
- src/liberty/math/Matrix.h: 32, 4, 0
- src/liberty/extras/screendroplets.cpp: 31, 78, 2
- src/liberty/core/common.h: 28, 25, 0
- src/liberty/math/Vector2D.h: 26, 4, 0
- src/liberty/audio/eax/eax-util.cpp: 25, 9, 31
- src/liberty/math/Quaternion.h: 24, 0, 0
- src/liberty/audio/sampman_dc.cpp: 23, 6, 1
- src/liberty/core/Timer.cpp: 22, 37, 0
- src/liberty/audio/oal/oal_utils.cpp: 22, 15, 3
- src/liberty/math/Vector.h: 22, 6, 0
- src/liberty/extras/debugmenu.cpp: 21, 8, 0
- src/liberty/math/Rect.h: 20, 0, 0
- src/liberty/audio/sampman_oal.cpp: 17, 91, 0
- src/liberty/audio/sampman_miles.cpp: 17, 78, 0
- src/liberty/extras/debugmenu.h: 17, 0, 0
- src/liberty/extras/custompipes.h: 16, 0, 0
- src/liberty/audio/oal/stream.cpp: 15, 30, 0
- src/liberty/extras/custompipes_d3d9.cpp: 15, 8, 0
- src/liberty/core/timebars.cpp: 15, 5, 0
- src/liberty/extras/custompipes.cpp: 14, 60, 0
