"""Frames seen from the kernel alone, and what a capture says when it can see none. Argument: report directory."""
import sys
from pathlib import Path

from capture_checks import Checks, load_events, load_reports, windows_words

FRAMES, LATEST_START = 300, 150  # the capture by process id finds a game that already runs; the late frame is the 200th

SILENCE_NS = 1.5e9  # after a report the engine is silent: a hiccup of the host just before may hide the late frame

out = Path(sys.argv[1])
reported = 0
checks = Checks()
for name, may_miss in (("by_name", LATEST_START), ("by_pid", LATEST_START)):
    folder = out / name
    truth = [tuple(map(int, line.split())) for line in (folder / "truth.txt").read_text().splitlines()]
    pid = int((folder / "pid").read_text())
    log = (folder / "capture.log").read_text()
    seen = [e for e in load_events(folder) if e["cat"] == "DXGI"]
    missed = FRAMES - len(seen)
    checks.that(f"{name}: frames", len(truth) == FRAMES and 0 <= missed <= may_miss, f"{len(seen)} of {len(truth)}")
    pairs = list(zip(seen, truth[max(missed, 0):]))
    outside = [i for i, (e, (before, after)) in enumerate(pairs) if not before <= e["ts_qpc"] <= after]
    checks.that(f"{name}: each frame inside its request, no other request counted", not outside, outside[:5])
    checks.that(f"{name}: only the game", {e["pid"] for e in seen} == {pid})
    checks.that(f"{name}: no probe", "from the kernel, no probe" in log and "breakpoint" not in log)
    reports = load_reports(folder)
    late = [r for r in reports if r["trigger"]["duration_ms"] > 95]
    late_ns = max(seen, key=lambda e: e["dur_us"])["ts_qpc"]
    is_hidden = any(0 < late_ns - r["trigger"]["trigger_timestamp_qpc"] < SILENCE_NS for r in reports)
    checks.that(f"{name}: the late frame is reported once, or hidden by a report just before", len(late) == 1 or (not late and is_hidden),
                [r["trigger"]["duration_ms"] for r in reports])
    reported += len(late)
    checks.that(f"{name}: the report names its source", all(r["environment"]["frame_source"] == "kernel" for r in late))
    checks.that(f"{name}: clean exit", (folder / "rc").read_text().strip() == "0")

checks.that("at least one late frame reported", reported >= 1, reported)
checks.that("game closed: said once, the capture goes on", (out / "by_pid" / "still_running").exists()
            and (out / "by_pid" / "capture.log").read_text().count("target has ended") == 1)
missing = (out / "missing" / "capture.log").read_text()
checks.that("no such process: said", "999999" in missing and "warn" in missing, missing[-300:])
blind = out / "blind"
checks.that("no source of frames: ends with an error", (blind / "rc").read_text().strip() == "1"
            and not (blind / "still_running").exists(), (blind / "capture.log").read_text()[-300:])
checks.that("no Windows terms in what the user reads", not (found := windows_words(out)), found[:5])
checks.finish(out)
