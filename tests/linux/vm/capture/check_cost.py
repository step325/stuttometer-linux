"""Table of the cost of the capture. Argument: report directory. Judges nothing: read the spread."""
import json
import sys
from pathlib import Path
from statistics import median

out = Path(sys.argv[1])


def number(folder, name):
    return float((folder / f"{name}.txt").read_text())


rows = {}
for kind in ("off", "on"):
    for folder in sorted(out.glob(f"{kind}_*")):
        frames = json.loads((folder / "truth.json").read_text())["frames"]
        times = sorted(f["t_after_ns"] - f["t_before_ns"] for f in frames)
        rows.setdefault(kind, []).append((times[len(times) // 2], times[len(times) * 99 // 100], number(folder, "round_ns"),
                                          number(folder, "game_cpu_ns") / 1e6,
                                          number(folder, "capture_cpu_ns") / 1e6 if kind == "on" else 0))
print(f"{'':<8}{'present p50 ns':>16}{'p99 ns':>10}{'switch pair ns':>16}{'game CPU ms':>13}{'capture CPU ms':>16}")
for kind, values in rows.items():
    for row in values:
        print(f"{kind:<8}{row[0]:>16.0f}{row[1]:>10.0f}{row[2]:>16.0f}{row[3]:>13.1f}{row[4]:>16.1f}")
for column, name in enumerate(("present p50 ns", "present p99 ns", "switch pair ns", "game CPU ms")):
    off, on = (median(row[column] for row in rows[kind]) for kind in ("off", "on"))
    spread = max(row[column] for row in rows["off"]) - min(row[column] for row in rows["off"])
    print(f"{name:<16} median off {off:.0f}, on {on:.0f}, difference {on - off:+.0f} (runs without capture spread over {spread:.0f})")
