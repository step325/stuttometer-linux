"""Table of injected stall against reported cause. Argument: report directory."""
import sys
from collections import Counter
from pathlib import Path

from capture_checks import (EXPECTED, Checks, excuse, load_events, load_reports, load_steal, load_truth, own_report,
                            rank, stolen_ms, windows_words)

FALSE_CAUSE_CONFIDENCE = 0.30
COLUMNS = ("injected", "reported", "cause first", "behind interrupt", "same wait", "too short", "cooldown", "a pause",
           "false secondary")


def is_real(report, frames):
    """The game itself measured a late frame where the report puts one. A judder report lasts as long as
    its episode, so only its last frame can be compared."""
    trigger = report["trigger"]
    for before, frame in zip(frames, frames[1:]):
        if frame["t_before_ns"] <= trigger["trigger_timestamp_qpc"] <= frame["t_after_ns"]:
            interval = (frame["t_after_ns"] - before["t_after_ns"]) / 1e6
            return trigger["source"] == "FRAME_PACING_JUDDER" or interval >= 0.9 * trigger["duration_ms"]
    return False


out = Path(sys.argv[1])
steal = load_steal(out)
checks = Checks()
rows, table = [], {}
for name in ("clean", *EXPECTED):
    truth, reports = load_truth(out / name), load_reports(out / name)
    presents = [e for e in load_events(out / name) if e["cat"] == "DXGI"]
    checks.that(f"{name}: frame count", len(presents) == len(truth["frames"]),
                f"seen {len(presents)}, truth {len(truth['frames'])}")
    count, matched = Counter(), []
    for stall in truth["stalls"]:
        report = own_report(truth, stall, reports)
        causes = [(d["hypothesis"], round(d["confidence"], 2)) for d in report["diagnoses"]] if report else []
        stolen = stolen_ms(steal, stall)
        reason = "reported" if report else excuse(truth, stall, reports) or "MISSED"
        count.update(["injected", reason])
        rows.append((name, stall["duration_ms"], stolen, reason, causes))
        checks.that(f"{name}: reported or excused", reason != "MISSED", f"{stall['duration_ms']:.0f} ms, {reason}")
        if report:
            matched.append(report)
            place = rank(name, report, stolen)
            count[place] += 1
            count["false secondary"] += sum(1 for c, v in causes[1:]
                                            if c not in EXPECTED[name] and v >= FALSE_CAUSE_CONFIDENCE)
            checks.that(f"{name}: injected cause", place != "wrong", f"{place}: {causes}, stolen {stolen} ms")
    table[name] = count
    # Excuses must not add up to a scenario that proves nothing.
    if name in EXPECTED:
        checks.that(f"{name}: at least one stall reported", matched, f"{len(matched)} matched")
    # Extra reports are fine if the game saw the late frame too.
    for report in (r for r in reports if r not in matched):
        duration = report["trigger"]["duration_ms"]
        checks.that(f"{name}: extra report is a real late frame", is_real(report, truth["frames"]), f"{duration:.1f} ms")
        rows.append((name, duration, 0, "not injected",
                     [(d["hypothesis"], round(d["confidence"], 2)) for d in report["diagnoses"]]))

print(f"\n{'scenario':<18}{'ms':>7}{'stolen':>8}  {'detected':<13}causes (confidence)")
for name, duration, stolen, detected, causes in rows:
    print(f"{name:<18}{duration:>7.1f}{stolen:>8}  {detected:<13}" + ", ".join(f"{c} {v}" for c, v in causes))
print("\n| scenario | " + " | ".join(COLUMNS) + " |")
for name in EXPECTED:
    print(f"| {name} | " + " | ".join(str(table[name][column]) for column in COLUMNS) + " |")
print("tolerances used: " + ", ".join(f"{column} {sum(c[column] for c in table.values())}"
                                      for column in ("behind interrupt", "same wait")) + "\n")
checks.that("no Windows terms in what the user reads", not (found := windows_words(out)), found[:5])
checks.finish(out, strict=True)
