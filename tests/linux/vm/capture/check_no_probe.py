"""Capture without probes: frames from the MangoHud log, causes from the kernel. Argument: report directory."""
import sys
from collections import Counter
from pathlib import Path

from capture_checks import (EXPECTED, Checks, excuse, load_events, load_reports, load_steal, load_truth, own_report,
                            rank, stolen_ms, windows_words)

# Frames before the first one seen: MangoHud starts after 1 s, the log is looked for every 0.25 s, and the clock
# needs 64 rows. Together 2.4 s at 60 FPS, plus what a busy host adds. Later no frame may be missing.
LATE_START = 200
UNSEEN = "Shader compilation is not observed"

out = Path(sys.argv[1])
steal = load_steal(out)
checks = Checks()
checks.that("the driver helper never ran", not (out / "helper_ran").exists())
for name in ("clean", "sleep", "cpu", "disk_quick", "major_fault", "alloc", "graphics_pipeline"):
    folder = out / name
    truth, reports, events = load_truth(folder), load_reports(folder), load_events(folder)
    log = (folder / "capture.log").read_text()
    checks.that(f"{name}: source and disclaimer named", "MangoHud log, no probe" in log and "DISCLAIMER" in log)
    before, during = ((folder / f"{when}.code").read_bytes() for when in ("before", "during"))
    checks.that(f"{name}: not one byte of the graphics code changed", len(before) >= 4096 and before == during, len(before))

    seen = [e for e in events if e["cat"] == "DXGI"]
    missed = len(truth["frames"]) - len(seen)
    checks.that(f"{name}: frames", 0 <= missed <= LATE_START, f"{len(seen)} of {len(truth['frames'])}")
    late = truth["frames"][max(missed, 0):]
    outside = [i for i, (e, f) in enumerate(zip(seen, late)) if not f["t_before_ns"] <= e["ts_qpc"] <= f["t_after_ns"]]
    errors = sorted((e["ts_qpc"] - f["t_before_ns"]) / 1e3 for e, f in zip(seen, late))
    checks.that(f"{name}: each frame at its time", not outside,
                f"outside {outside[:5]}, after the present began: median {errors[len(errors) // 2]:.0f}, max {errors[-1]:.0f} us")
    checks.that(f"{name}: no pipeline event", not any(e["cat"] == "D3D12_PSO_CREATE" for e in events))
    checks.dropped(folder)

    for stall in truth["stalls"]:
        report, stolen = own_report(truth, stall, reports), stolen_ms(steal, stall)
        causes = [(d["hypothesis"], round(d["confidence"], 2)) for d in report["diagnoses"]] if report else []
        reason = "reported" if report else excuse(truth, stall, reports)
        checks.that(f"{name}: reported or excused", reason, f"{stall['duration_ms']:.0f} ms, {reason or 'MISSED'}")
        if not report:
            continue
        checks.that(f"{name}: the report names its source", report["environment"]["frame_source"] == "mangohud_log"
                    and not report["configuration"]["active_providers"]["user_d3d12"])
        if name == "graphics_pipeline":  # cannot be seen: the honest answer is the exclusion, with the reason
            checks.that(f"{name}: says what it cannot see", causes[0][0] == "gpu_pipeline_stall"
                        and UNSEEN in report["diagnoses"][0]["summary"], f"{causes}")
        else:
            place = rank(name, report, stolen)
            checks.that(f"{name}: injected cause", place != "wrong", f"{place}: {causes}, stolen {stolen} ms")
    if truth["stalls"]:
        checks.that(f"{name}: at least one stall reported", any(own_report(truth, s, reports) for s in truth["stalls"]))
    print(f"      reports by source: {dict(Counter(r['trigger']['source'] for r in reports))}")

log = (out / "no_log" / "capture.log").read_text()
checks.that("no log: says how to start the game", "MANGOHUD_CONFIG=autostart_log=1" in log and log.count("writes no MangoHud log") == 1)
checks.that("no Windows terms in what the user reads", not (found := windows_words(out)), found[:5])
checks.finish(out)
