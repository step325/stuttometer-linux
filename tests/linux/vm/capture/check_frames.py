"""Compares captured frames with the fake game's truth. Argument: report directory."""
import sys
from pathlib import Path

from capture_checks import Checks, load_events, load_truth

# The probes are in place before the first frame, so every frame must be seen exactly once.
EXACT = ("export", "procaddr", "mixed", "egl", "glx")
# The driver function is known only once the game asks for it: a few frames pass before the
# probe is placed (12 frames, 0.2 s). By name, the process must first be noticed: polls of
# 0.25 s for the name and again for its libraries, so 30 frames, 0.5 s at 60 FPS.
# The loss is allowed at the start only, never later.
LATE = {"discovery": 12, "by_name": 30}

out = Path(sys.argv[1])
checks = Checks()
for name in (*EXACT, *LATE):
    truth = load_truth(out / name)
    frames = truth["frames"]
    seen = [e for e in load_events(out / name) if e["cat"] == "DXGI"]
    checks.dropped(out / name)
    checks.that(f"{name}: process and thread", {(e["pid"], e["tid"]) for e in seen}
                == {(truth["pid"], truth["present_tid"])}, f"{len(seen)} events")
    missed = len(frames) - len(seen)
    allowed = LATE.get(name, 0)
    checks.that(f"{name}: frame count", 0 <= missed <= allowed,
                f"seen {len(seen)}, truth {len(frames)}, allowed late start {allowed}")
    late = frames[max(missed, 0):]
    outside = [i for i, (e, f) in enumerate(zip(seen, late))
               if not f["t_before_ns"] <= e["ts_qpc"] <= f["t_after_ns"]]
    checks.that(f"{name}: each event inside its frame", not outside, f"outside: {outside[:5]}")
checks.privileges(out / "export" / "status.txt")
checks.finish(out)
