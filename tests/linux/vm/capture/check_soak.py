"""Memory and descriptors stay flat over a long capture and no frame is missing. Argument: report directory."""
import json
import sys
from pathlib import Path

from capture_checks import VISIBLE_MS, Checks, excuse, load_events, load_reports, load_truth, own_report

WARM_UP_S = 25        # the recorder fills its window and the first report allocates its buffers
MAX_GROWTH_KIB = 4096  # allocator noise: one report of a 600 ms window is about 1 MiB of JSON and events


out = Path(sys.argv[1]) / "soak"
checks = Checks()
truth = load_truth(out)
samples = [tuple(map(float, line.split())) for line in (out / "samples.txt").read_text().splitlines()]
steady = [s for s in samples if s[0] - samples[0][0] >= WARM_UP_S]
half = len(steady) // 2


def peak(rows, column):
    return max(int(row[column]) for row in rows)


print(f"{len(samples)} samples over {samples[-1][0] - samples[0][0]:.0f} s: RSS KiB first {samples[0][1]:.0f}, "
      f"after warm-up {steady[0][1]:.0f}, last {steady[-1][1]:.0f}, peak {peak(samples, 1)}; "
      f"descriptors {samples[0][2]:.0f} to {peak(samples, 2)}; threads {samples[0][3]:.0f} to {peak(samples, 3)}")
growth = peak(steady[half:], 1) - peak(steady[:half], 1)
checks.that("memory: second half as the first", growth <= MAX_GROWTH_KIB, f"{growth:+d} KiB")
# A report being written holds one file open for a moment, hence the minimum.
low = [min(int(row[2]) for row in rows) for rows in (steady[:half], steady[half:])]
checks.that("descriptors: none left open", low[0] == low[1] and peak(steady, 2) <= low[0] + 2, f"{low}, peak {peak(steady, 2)}")
checks.that("threads: constant", peak(steady, 3) == steady[0][3], peak(steady, 3))

events = load_events(out)
frames = sum(e["cat"] == "DXGI" for e in events)
checks.that("frame count", frames == len(truth["frames"]), f"{frames}, truth {len(truth['frames'])}")
checks.dropped(out)
log = (out / "capture.log").read_text()
checks.that("nothing lost", "Lost before capture: 0)" in log and log.count("Lost before capture: 0)")
            == log.count("Lost before capture:"))

session = [json.loads(line)["type"] for line in (out / "session.jsonl").read_text().splitlines()]
reports = load_reports(out / "reports")
checks.that("the session file holds every report", session.count("report") == len(reports), len(reports))
missed = [s for s in truth["stalls"] if not own_report(truth, s, reports) and not excuse(truth, s, reports)]
visible = sum(s["duration_ms"] >= VISIBLE_MS for s in truth["stalls"])
checks.that("every stall reported or excused", visible and not missed,
            f"{len(truth['stalls'])} stalls, {visible} long enough to be seen, {len(reports)} reports, missed {missed[:3]}")
checks.finish(out.parent)
