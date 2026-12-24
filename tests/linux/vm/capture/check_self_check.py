"""Start sequence, refusals and self-check. Argument: report directory."""
import json
import sys
from pathlib import Path

from capture_checks import Checks

out = Path(sys.argv[1])
checks = Checks()


def attempt(name, code, *texts):
    log = (out / f"{name}.log").read_text()
    rc = int((out / f"{name}.rc").read_text())
    missing = [t for t in texts if t not in log]
    checks.that(name, rc == code and not missing, f"exit {rc}, expected {code}, missing {missing}")
    if rc != code or missing:
        print(log)
    return log


ready = attempt("ready", 0, "all capability sets empty", "Result: ready to capture")
for name in ("frames", "process", "sched", "irq", "block", "memory"):
    checks.that(f"self-check: {name}", f"[ OK ] BPF {name}" in ready)
checks.that("self-check: tables of the programs unreadable", "[ OK ] BPF tables: closed" in ready)
checks.that("self-check: GPU name without its escape", "GPU: Fake ?31m GPU" in ready and "\u009b" not in ready)
attempt("invoking_user", 0, "running as player")
attempt("no_user", 1, "--run-as USER")
attempt("invoked_by_root", 1, "not a valid user id")
attempt("unknown_user", 1, "does not exist")
attempt("plain_check", 3, "root is needed", "To check this system")
attempt("plain_capture", 1, "Capture needs to be started with", "To capture a game")
attempt("version", 0, "Stuttometer v")
attempt("root_version", 0, "Stuttometer v")
attempt("root_help", 0, "--run-as USER")
attempt("root_config", 2)  # root's file: not read with root's rights
checks.that("nothing of root's file is shown", "root:" not in (out / "root_config.log").read_text())
attempt("setuid", 1, "Refusing to run setuid")
attempt("terminated", 0)
for name, text in (("quiet", "It has not loaded a graphics library"), ("paused", "32-bit game that was already running")):
    attempt(f"{name}_stop", 0)
    log = (out / f"{name}.log").read_text()
    checks.that(f"no frames: {name}", log.count("No frames seen") == 1 and text in log, log[-400:])
checks.that("no directory before the privilege check", not (out / "created_too_early").exists())

events = [json.loads(line) for line in (out / "foreign.ndjson").read_text().splitlines()]
private = [e for e in events if e.get("cat") in ("CSWITCH", "DXGI", "PAGE_FAULT", "MEM_VIRTUAL_ALLOC")]
checks.that("nothing recorded about a foreign process", not private, private[:3])
checks.that("output belongs to the user", (out / "owner.txt").read_text().split() == ["1000", "1000", "600"],
            (out / "owner.txt").read_text().strip())
descriptors = (out / "descriptors.txt").read_text()
checks.that("descriptors of the running capture listed", "foreign.log" in descriptors, descriptors[-400:])
checks.that("inherited descriptors closed", (out / "inherited.txt").read_text().strip() == "0",
            (out / "inherited.txt").read_text().strip())
checks.that("output directory is private", (out / "dir_mode.txt").read_text().strip() == "700")
checks.finish(out)
