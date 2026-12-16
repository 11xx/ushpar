"""Compare the projected fin mounts 200 ms apart without ambient motion."""
import math
import statistics
import sys

rows = [[float(x) for x in line.split()] for line in sys.stdin]
if len(rows) < 540 or not all(len(row) == 190 and all(map(math.isfinite, row)) for row in rows):
    raise SystemExit("Expected at least nine seconds of 60 Hz front-bank positions")
rows = rows[120:540]
delta = sorted(abs(x-y) for a, b in zip(rows, rows[12:]) for x, y in zip(a, b))
peak = max(abs(x-y) for a, b in zip(rows, rows[1:]) for x, y in zip(a, b))
mid = statistics.median(delta)
print(f"median={mid:.3f} p90={delta[int(len(delta)*.9)]:.3f} max={delta[-1]:.3f} frame_step={peak:.3f}")
if not (1 < mid < 5 and 7 < delta[-1] < 30 and peak < 3):
    raise SystemExit("Expected visible, bounded response to the measured spectrum")
