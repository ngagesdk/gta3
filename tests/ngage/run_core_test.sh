#!/bin/bash
# Builds tests/ngage/test_core.cpp twice (fixed point with the Dreamcast platform
# paths, and float) and compares the core conversions (timer, cutscene clock and
# splines, cull-zone distances). The float timer runs with raw and smoothed clocks.
set -e
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
OUT=${OUT:-/tmp/gta3_coretest}
mkdir -p $OUT
cd $ROOT/liberty
INC=$(sed -n '/^INCLUDE = /,/^-Igit-version/p' common.mk | grep -o -- '-I[^ ]*' | tr '\n' ' ')
COMMON="-std=gnu++20 -O1 -w -fpermissive -DLIBRW -I.. -I../vendor/librw/src -no-pie"
SRCS="../tests/ngage/test_core.cpp ../src/liberty/core/Timer.cpp ../src/liberty/core/Cam.cpp ../src/liberty/core/ZoneCull.cpp"
FXSRCS="../src/ngage/fx/fx_math.cpp ../src/ngage/fx/fx_scan.cpp ../src/ngage/fx/fx_luts.cpp ../src/ngage/math/Vector.cpp ../src/ngage/math/Matrix.cpp ../src/ngage/math/Quaternion.cpp"
g++ $COMMON -DGTA_NGAGE -DNGAGE -DRW_NGAGE -DNGAGE_FX_CHECK -DDC_SIM -DRW_DC -I../src/ngage/math -I../src/ngage/fx -I../vendor/koshle -I../vendor/emu $INC \
    $SRCS $FXSRCS -Wl,--unresolved-symbols=ignore-all -o $OUT/core_fixed
g++ $COMMON -DRW_DC -DDC_SIM -DMACOS64 -U_WIN32 -I../vendor/koshle -I../vendor/emu $INC $SRCS\
    -Wl,--unresolved-symbols=ignore-all -o $OUT/core_float
$OUT/core_fixed > $OUT/fixed.txt
$OUT/core_float > $OUT/float.txt
$OUT/core_float --smooth-clock > $OUT/float_smoothed.txt
python3 $ROOT/tests/ngage/compare_core.py $OUT/fixed.txt $OUT/float.txt $OUT/float_smoothed.txt
