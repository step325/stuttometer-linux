"""Direct compaction and reclaim against the kernel's own counters. Argument: report directory."""
import sys
from pathlib import Path

from capture_checks import Checks, load_events, load_reports, load_truth

COMPACTION, RECLAIM = 11, 10


def counters(path):
    return {k: int(v) for k, v in (line.split() for line in path.read_text().splitlines())}


out = Path(sys.argv[1])
checks = Checks()
truth = load_truth(out / "compaction")
before, after = counters(out / "before.txt"), counters(out / "after.txt")
events = [e for e in load_events(out / "compaction") if e["cat"] == "MEM_PHYSICAL_ALLOC"]
stalls = after["compact_stall"] - before["compact_stall"]
reclaims = sum(after[k] - before[k] for k in after if k.startswith("allocstall"))
compactions = [e for e in events if e["id"] == COMPACTION]
print(f"kernel: {stalls} compaction stalls, {reclaims} direct reclaims; "
      f"events: {len(compactions)} compactions, {len(events) - len(compactions)} reclaims")
checks.that("the test provoked compaction", stalls > 0, stalls)
# The kernel counts every process and only attempts that ran; events cover the game, 20 us or more.
checks.that("compaction seen", len(compactions) > 0, len(compactions))
checks.that("only the game's", {e["pid"] for e in events} <= {truth["pid"]}, {e["pid"] for e in events})
stall = truth["stalls"][0]
inside = [e for e in events if stall["start_ns"] <= e["ts_qpc"] <= stall["end_ns"]]
spent = sum(e["dur_us"] for e in inside) / 1000
checks.that("inside the allocation", len(inside) == len(events), f"{len(inside)} of {len(events)}")
checks.that("time is plausible", 0 < spent <= stall["duration_ms"], f"{spent:.1f} of {stall['duration_ms']:.1f} ms")
for report in load_reports(out / "compaction"):
    print("     causes:", [(d["hypothesis"], round(d["confidence"], 2)) for d in report["diagnoses"]])
checks.finish(out)
