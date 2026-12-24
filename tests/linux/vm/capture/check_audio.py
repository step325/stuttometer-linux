"""ALSA underruns must become events and an audio report. Argument: report directory."""
import sys
from pathlib import Path

from capture_checks import Checks, load_events, load_reports, load_truth

out = Path(sys.argv[1])
checks = Checks()
truth = load_truth(out / "audio")
injected = int((out / "underruns.txt").read_text())
events = [e for e in load_events(out / "audio") if e["cat"] == "AUDIO"]
checks.that("underruns injected", injected == 3, injected)
checks.that("each underrun seen once", len(events) == injected, f"{len(events)} events, {injected} underruns")
checks.that("owner is the player, not the game", all(e["pid"] not in (0, truth["pid"]) for e in events),
            [e["pid"] for e in events])
reports = [r for r in load_reports(out / "audio") if r["trigger"]["source"] == "AUDIO_GLITCH"]
checks.that("audio report", len(reports) >= 1, [r["trigger"]["source"] for r in load_reports(out / "audio")])
for report in reports:
    print("     causes:", [(d["hypothesis"], round(d["confidence"], 2)) for d in report["diagnoses"]])
checks.finish(out)
