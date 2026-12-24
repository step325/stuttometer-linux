"""The launcher window from the disclaimer to the reports. Argument: report directory."""
import re
import sys
from pathlib import Path

from capture_checks import Checks

PATHS = {
    "captures_with_the_probe": "no anti-cheat: probe, stutters shown, stopped by the button",
    "an_anticheat_blocks_the_probe_and_mangohud_works": "anti-cheat: probe refused twice, then MangoHud",
    "an_anticheat_that_comes_later_stops_the_capture": "anti-cheat during the capture: stopped, blocked from then on",
    "a_closed_password_window_starts_nothing": "password window closed: command to copy, no process",
    "closing_the_window_stops_the_capture": "window closed during a capture: no process left",
}

out = Path(sys.argv[1])
checks = Checks()


def note(name):
    path = out / f"{name}.txt"
    return path.read_text().strip() if path.exists() else "missing"


results = (out / "results.txt").read_text()
for function, meaning in PATHS.items():
    failures = re.findall(rf"^(?:FAIL!|XPASS|SKIP)\s+: \w+::{function}\(\) (.*(?:\n   .*)*)", results, re.M)
    passed = re.search(rf"^PASS\s+: \w+::{function}\(\)$", results, re.M) is not None
    checks.that(meaning, passed and not failures, "; ".join(failures) or f"passed: {passed}")
checks.that("nothing else failed", note("results_rc") == "0", note("results_rc"))
print("     ", ", ".join(re.findall(r"stopped after \d+ ms", results)))
for name in ("probe", "mangohud", "late", "closing"):
    path = out / "launcher" / f"{name}_truth.json"
    checks.that(f"{name}: the game played to its end", path.exists() and '"frames"' in path.read_text(), path.name)

checks.that("the program opens, and ends at SIGTERM", note("program_alive") == "yes" and note("program_rc") == "0", note("program_rc"))
checks.that("the program refuses root", note("root_rc") == "1" and "does not run as root" in (out / "root.log").read_text(),
            note("root_rc"))
checks.finish(out)
