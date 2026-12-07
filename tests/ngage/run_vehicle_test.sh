#!/bin/bash
# Builds tests/ngage/test_vehicle.cpp twice (fixed point and float) against
# CVehicle, the gearbox, handling conversion and CPhysical and compares the results.
# Host Linux + g++; run from anywhere. Unresolved engine symbols are ignored
# at link time: the primitives under test do not reach them.
set -e
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
OUT=${OUT:-/tmp/gta3_vehtest}
mkdir -p $OUT
cd $ROOT/liberty
INC=$(sed -n '/^INCLUDE = /,/^-Igit-version/p' common.mk | grep -o -- '-I[^ ]*' | tr '\n' ' ')
COMMON="-std=gnu++20 -O1 -w -fpermissive -DLIBRW -I.. -I../vendor/librw/src -no-pie"
SRCS="../src/liberty/vehicles/Vehicle.cpp ../src/liberty/vehicles/HandlingMgr.cpp ../src/liberty/vehicles/Transmission.cpp ../src/liberty/entities/Physical.cpp ../src/liberty/collision/Collision.cpp ../src/liberty/collision/ColTriangle.cpp ../src/liberty/collision/ColSphere.cpp ../src/liberty/collision/ColBox.cpp ../src/liberty/collision/ColLine.cpp ../tests/ngage/test_vehicle.cpp"
FXSRCS="../src/ngage/fx/fx_math.cpp ../src/ngage/fx/fx_scan.cpp ../src/ngage/fx/fx_luts.cpp ../src/ngage/math/Vector.cpp ../src/ngage/math/Matrix.cpp ../src/ngage/math/Quaternion.cpp"
g++ $COMMON -DGTA_NGAGE -DNGAGE -DRW_NGAGE -DNGAGE_FX_CHECK -I../src/ngage/math -I../src/ngage/fx -I../src/ngage/platform $INC $SRCS $FXSRCS \
    -Wl,--unresolved-symbols=ignore-all -o $OUT/veh_fixed
g++ $COMMON -DRW_DC -DDC_SIM -DMACOS64 -U_WIN32 -I../vendor/koshle -I../vendor/emu $INC $SRCS \
    ../src/liberty/math/Vector.cpp ../src/liberty/math/Matrix.cpp \
    -Wl,--unresolved-symbols=ignore-all -o $OUT/veh_float
$OUT/veh_fixed > $OUT/fixed.txt
$OUT/veh_float > $OUT/float.txt
python3 $ROOT/tests/ngage/compare_vehicle.py $OUT/fixed.txt $OUT/float.txt
