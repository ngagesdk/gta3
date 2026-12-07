#!/usr/bin/env python3
"""Compare test_core output of the fixed-point and float builds."""
import sys
def load(p):
    d = {}
    for line in open(p):
        parts = line.split()
        if not parts: continue
        if parts[0] == "TRAP":
            d.setdefault("TRAP", []).append(line.strip()); continue
        d[" ".join(parts[:-1])] = parts[-1]
    return d
fx, fl, smoothed = (load(path) for path in sys.argv[1:4])
fails = 0
def check(name, err, tol):
    global fails
    ok = err <= tol
    fails += not ok
    print(f"{name:<56} {err:10.3g}  tol {tol:<8g} {'ok' if ok else 'FAIL'}")
groups = {}
smoothed_groups = {"tms", "tmsnc", "tstep", "tstepnc", "tstepms"}
missing_reference = []
for k, v in fl.items():
    if k == "TRAP" or k not in fx: continue
    g = k.split()[0]
    if g in smoothed_groups:
        if k not in smoothed:
            missing_reference.append(k)
            continue
        v = smoothed[k]
    a, b = float(fx[k]), float(v)
    err = abs(a - b)
    if g == "culld":
        err = err / max(abs(b), 1.0)   # relative
    groups.setdefault(g, []).append(err)
tol = {"tms": 1, "tmsnc": 1, "tstep": 2e-4, "tstepnc": 2e-4, "tlogical": 1, "tpause": 0, "tstepms": 1,
       "cutclock": 2, "spline": 0.003, "culld": 1e-5}
names = {"tms": "timer: game ms (0.333f slow-mo literal: 1 ms)", "tmsnc": "timer: game ms non-clipped", "tstep": "timer: time step", "tstepnc": "timer: time step non-clipped",
         "tlogical": "timer: logical 30 fps frames (float lags 1: 1000/30 in double)", "tpause": "timer: pause-mode ms (exact)",
         "tstepms": "timer: GetTimeStepInMilliseconds", "cutclock": "cutscene clock over 3 min (ms)",
         "spline": "FindSplinePathPositionFloat, 0-99 s", "culld": "CalcDistToCullZoneSquared (units^2)"}
for g, errs in groups.items():
    check(f"{names.get(g, g)}: {len(errs)}", max(errs), tol.get(g, 1e-3))
missing = [k for k in fl if k != "TRAP" and k not in fx]
check("cases missing in fixed build", len(missing), 0)
check("cases missing in smoothed reference", len(missing_reference), 0)
check("overflow traps (fixed build)", len(fx.get("TRAP", [])), 0)
print("FAILED %d" % fails if fails else "ALL PASS")
sys.exit(1 if fails else 0)
