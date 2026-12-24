"""The capture and the game survive each other. Argument: report directory."""
import json
import sys
from pathlib import Path

from capture_checks import Checks, load_events, load_reports, load_truth

BREAKPOINT = "cc"

out = Path(sys.argv[1])
checks = Checks()


def note(name):
    return (out / f"{name}.txt").read_text().strip()


for signal in ("INT", "TERM"):
    folder = out / signal
    byte = [note(f"{signal}/{when}") for when in ("before", "during", "after")]
    checks.that(f"{signal}: the probe is a breakpoint, then the byte is back",
                len(byte[0]) == 2 and byte[0] != BREAKPOINT and byte[1] == BREAKPOINT and byte[2] == byte[0], byte)
    checks.that(f"{signal}: clean exit", note(f"{signal}/rc") == "0", note(f"{signal}/rc"))
    checks.that(f"{signal}: the game goes on to its end", note(f"{signal}/game_rc") == "0"
                and load_truth(folder)["frames"][-1]["t_after_ns"] - load_truth(folder)["start_ns"] > 4.5e9)
    checks.that(f"{signal}: event file is whole", len(load_events(folder)) > 100, len(load_events(folder)))
    checks.that(f"{signal}: report", len(load_reports(folder)) >= 1, len(load_reports(folder)))
    lines = [json.loads(line)["type"] for line in (folder / "session.jsonl").read_text().splitlines()]
    checks.that(f"{signal}: session file is closed", lines[0] == "header" and lines[-1] == "summary", lines)

codes = [note(f"dying/{i}") for i in range(12)]
checks.that("game killed while attaching: always a clean exit", set(codes) == {"0"}, codes)
attached = sum("Watching the frames" in (out / "dying" / f"{i}.log").read_text() for i in range(12))
checks.that("game killed before and after the probes", 0 < attached < 12, f"{attached} of 12 after")

runs = [json.loads((out / "restart" / f"{run}.json").read_text()) for run in ("first", "second")]
events = [e for e in load_events(out / "restart") if e["cat"] == "DXGI"]
seen = [sum(e["pid"] == run["pid"] for e in events) for run in runs]
checks.that("restart: another PID", runs[0]["pid"] != runs[1]["pid"], [run["pid"] for run in runs])
checks.that("restart: every frame of both runs", seen == [len(run["frames"]) for run in runs],
            f"{seen}, truth {[len(run['frames']) for run in runs]}")
reported = {r["trigger"]["target_pid"] for r in load_reports(out / "restart")}
checks.that("restart: a report from both runs", reported == {run["pid"] for run in runs}, reported)

checks.that("replaced driver: code untouched", note("stale/before") == note("stale/during") != BREAKPOINT,
            (note("stale/before"), note("stale/during")))
checks.that("replaced driver: the game is fine", note("stale/game_rc") == "0")
log = (out / "stale" / "capture.log").read_text()
checks.that("replaced driver: said once", log.count("replaced on disk") == 1 and "Watching the frames" not in log)
checks.finish(out)
