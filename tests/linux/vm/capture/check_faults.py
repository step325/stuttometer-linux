"""A failing part is named and the rest goes on. Argument: report directory."""
import json
import sys
from pathlib import Path

from capture_checks import Checks, load_events, load_reports, load_truth, windows_words

out = Path(sys.argv[1])
checks = Checks()


def log(name):
    return (out / name / "capture.log").read_text()


def rc(name):
    return (out / name / "rc.txt").read_text().strip()


def frames(name):
    return sum(e["cat"] == "DXGI" for e in load_events(out / name)), len(load_truth(out / name)["frames"])


seen, truth = frames("no_memory")
reports = load_reports(out / "no_memory")
active = [r["configuration"]["active_providers"] for r in reports]
checks.that("one subsystem missing: said at the start, with the reason",
            "No memory events in this capture" in log("no_memory") and "try_to_compact_pageX" in log("no_memory"))
checks.that("one subsystem missing: every frame seen", seen == truth, f"{seen}, truth {truth}")
checks.that("one subsystem missing: declared in the reports", len(reports) >= 1 and all(
    not a["kernel_memory"] and not a["kernel_pagefault"] and a["kernel_disk"] and a["kernel_cswitch"] and a["user_dxgi"]
    for a in active), active[:1])
checks.that("one subsystem missing: never blamed", all(
    d["hypothesis"] not in ("virtual_memory_allocation_stall", "page_fault_stall") for r in reports for d in r["diagnoses"]))
checks.that("one subsystem missing: self-check names it",
            "try_to_compact_pageX" in (out / "no_memory" / "self_check.log").read_text())
checks.that("one subsystem missing: clean exit", rc("no_memory") == "0")

checks.that("no subsystem accepted: refused with the reason",
            rc("refused") == "1" and "accepted none of the BPF programs" in log("refused"), log("refused")[:300])

seen, truth = frames("overflow")
last = load_reports(out / "overflow")[-1]["statistics"]
checks.that("full ring: frames were lost", seen < truth, f"{seen} of {truth}")
checks.that("full ring: the report counts all of them", last["etw_events_lost_upstream"] >= truth - seen,
            f"{last['etw_events_lost_upstream']} declared, {truth - seen} missing")
checks.that("full ring: capture goes on and ends well", rc("overflow") == "0" and "Total reports" in log("overflow"))
checks.that("full ring: losses on the console", f"Lost before capture: {last['etw_events_lost_upstream']}" in log("overflow"))

text = log("disk_full")
checks.that("full disk: every failure is said", all(message in text for message in (
    "No space left on device", "Failed to export CSV", "Failed to append report", "Failed to write report")))
checks.that("full disk: clean exit", rc("disk_full") == "0" and "Total reports generated" in text, rc("disk_full"))
lines = (out / "disk_full" / "session.jsonl").read_text().splitlines(keepends=True)
checks.that("full disk: no half line in the session file",
            all(line.endswith("\n") and json.loads(line) for line in lines), len(lines))
checks.that("full disk: the event writer counts its losses", "I/O error(s)" in text)

checks.that("read-only directory: said", "Failed to write report to '/etc/" in log("read_only"))
checks.that("read-only directory: clean exit", rc("read_only") == "0")
never = (out / "read_only" / "never.log").read_text()
checks.that("directory that cannot be made: refused", "Permission denied" in never
            and (out / "read_only" / "never_rc.txt").read_text().strip() == "1", never.strip())
checks.that("no Windows terms", not (found := [w for name in ("no_memory", "overflow", "read_only", "refused")
                                               for w in windows_words(out / name)]), found[:5])
checks.finish(out)
