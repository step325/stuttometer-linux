"""Table of injected stall against reported cause. Argument: report directory."""
import sys
from collections import Counter
from pathlib import Path

from capture_checks import (Checks, excuse, load_events, load_reports, load_steal, load_truth, own_report,
                            windows_words)

EXPECTED = {
    "sleep": {"gpu_pipeline_stall"},  # no kernel cause exists: "waiting for something" is the honest answer
    "cpu": {"context_switch_interference"},
    "disk_busy": {"disk_io_stall"},
    "disk_quick": {"disk_io_stall"},
    "major_fault": {"page_fault_stall"},
    "minor_fault": {"virtual_memory_allocation_stall"},
    "alloc": {"virtual_memory_allocation_stall"},
    "graphics_pipeline": {"d3d12_shader_pso_compilation_stall"},
    "compute_pipeline": {"d3d12_shader_pso_compilation_stall"},
}
# A major fault waits for a disk request. When that request alone is slow enough, both names are right.
SAME_WAIT = {"major_fault": ("disk_io_stall", "page_fault_stall")}
FALSE_CAUSE_CONFIDENCE = 0.30
COLUMNS = ("injected", "reported", "cause first", "behind interrupt", "same wait", "too short", "cooldown", "a pause",
           "false secondary")


def stolen_ms(samples, stall):
    """CPU time the host took from the VM around a stall, on all its CPUs."""
    before = [ms for up, ms, _ in samples if up <= stall["start_ns"] / 1e6 - 20]
    after = [ms for up, ms, _ in samples if up >= stall["end_ns"] / 1e6 + 20]
    return after[0] - before[-1] if before and after else 0


def rank(name, report, stolen):
    """Where the injected cause stands. Two places after the first are accepted, and counted apart:
    "behind interrupt": the host suspended the VM for at least as long as the interrupt that comes first lasted;
    "same wait": the disk request of a major fault comes before the fault."""
    causes = [d["hypothesis"] for d in report["diagnoses"]]
    if causes[0] in EXPECTED[name]:
        return "cause first"
    if (causes[0] == "dpc_isr_spike" and EXPECTED[name] & set(causes)
            and stolen >= report["diagnoses"][0]["evidence"][0]["duration_us"] / 1000):
        return "behind interrupt"
    request, fault = SAME_WAIT.get(name, (None, None))
    return "same wait" if causes[0] == request and fault in causes else "wrong"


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
