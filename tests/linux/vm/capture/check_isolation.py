"""Other users: not observed, and unable to cause losses. Argument: report directory."""
import json
import re
import sys
from pathlib import Path

from capture_checks import Checks, load_events, load_truth


out = Path(sys.argv[1])
checks = Checks()

truth = load_truth(out / "foreign")
stranger = json.loads((out / "foreign" / "stranger.json").read_text())
frames = [e for e in load_events(out / "foreign") if e["cat"] == "DXGI"]
seen = {pid: sum(e["pid"] == pid for e in frames) for pid in (truth["pid"], stranger["pid"])}
checks.that("the stranger drew frames", len(stranger["frames"]) > 100, len(stranger["frames"]))
checks.that("own frames seen", seen[truth["pid"]] == len(truth["frames"]), f"{seen}, truth {len(truth['frames'])}")
checks.that("no frame of another user", seen[stranger["pid"]] == 0, seen)

truth = load_truth(out / "namesake")
frames = [e for e in load_events(out / "namesake") if e["cat"] == "DXGI"]
own = sum(e["pid"] == truth["pid"] for e in frames)
checks.that("by name: the user's own process", own == len(truth["frames"]) == len(frames), f"{own}, truth {len(truth['frames'])}")

stranger = json.loads((out / "namesake" / "stranger.json").read_text())["pid"]
log = (out / "namesake" / "capture.log").read_text()
checks.that("by name: the other one is never chosen", f"PID {stranger}" not in log and "another user" not in log, stranger)

truth = load_truth(out / "storm")
frames = [e for e in load_events(out / "storm") if e["cat"] == "DXGI" and e["pid"] == truth["pid"]]
lost = re.findall(r"Upstream Lost Events: (\d+)", (out / "storm" / "capture.log").read_text())
checks.that("loss counter was printed", bool(lost), len(lost))
checks.that("nothing lost during the storm", set(lost) == {"0"}, lost[-3:])
checks.that("every frame seen", len(frames) == len(truth["frames"]), f"seen {len(frames)}, truth {len(truth['frames'])}")
checks.dropped(out / "storm")
checks.finish(out)
