"""Compares what the probe saw with the fake game's truth. Argument: report directory.

Each case has one truth.json and one events.json. An event is an outermost call, decided
in the BPF program by the stack pointer (see smoke.bpf.c); "hits" counts every entry of
every probe, nested ones included. Counts have no tolerance: the probes are attached
while the game is stopped before its first frame.
"""
import json
import statistics
import sys
from pathlib import Path

EXPECTED_STALL_MS = 100
STALL_RANGE_MS = (95.0, 160.0)
PIPELINE_MS = 50
PRESENT, PIPELINE = 0, 1

reports = Path(sys.argv[1])
failures = []


def check(name, condition, detail):
    print(f"{'ok  ' if condition else 'FAIL'} {name}: {detail}")
    if not condition:
        failures.append(name)


def load(case):
    truth = json.loads((reports / case / "truth.json").read_text())
    seen = json.loads((reports / case / "events.json").read_text())
    return truth, seen


def check_presents(case, truth, seen):
    frames = truth["frames"]
    events = [e for e in seen["events"] if e["slot"] == PRESENT]
    check(f"{case}: ring buffer drops", seen["dropped"] == 0, seen["dropped"])
    check(f"{case}: present count", len(events) == len(frames) and len(frames) > 0,
          f"probe {len(events)}, truth {len(frames)}")
    check(f"{case}: process and thread ids",
          {(e["pid"], e["tid"]) for e in events} == {(truth["pid"], truth["present_tid"])},
          f"pid {truth['pid']}, present tid {truth['present_tid']}")
    pairs = list(zip(events, frames))
    outside = [i for i, (e, f) in enumerate(pairs)
               if not (f["t_before_ns"] <= e["ts_ns"]
                       and e["ts_ns"] + e["dur_ns"] <= f["t_after_ns"])]
    check(f"{case}: calls inside the truth interval", bool(pairs) and not outside,
          f"outside: {outside[:5]}")
    shortest = min((e["dur_ns"] for e in events), default=0) / 1e6
    check(f"{case}: call duration floor", shortest >= truth["present_us"] / 1e3,
          f"shortest {shortest:.3f} ms")
    overhead = statistics.median(
        [f["t_after_ns"] - f["t_before_ns"] - e["dur_ns"] for e, f in pairs] or [1e9]) / 1e6
    check(f"{case}: duration matches truth", overhead < 0.5,
          f"median difference {overhead:.3f} ms")
    return events


def check_pipeline(case, truth, seen):
    events = [e for e in seen["events"] if e["slot"] == PIPELINE]
    stalls = [s for s in truth["stalls"] if s["type"] == "stall-pipeline"]
    check(f"{case}: pipeline count", len(events) == len(stalls) == 1,
          f"probe {len(events)}, truth {len(stalls)}")
    inside = [s["start_ns"] <= e["ts_ns"] and e["ts_ns"] + e["dur_ns"] <= s["end_ns"]
              and e["dur_ns"] >= PIPELINE_MS * 1e6 and e["tid"] == s["compile_tid"]
              for e, s in zip(events, stalls)]
    check(f"{case}: pipeline time and thread", inside == [True],
          [f"{e['dur_ns'] / 1e6:.1f} ms" for e in events])


def check_hits(case, seen, expected):
    check(f"{case}: entries per probe", seen["hits"] == expected,
          f"{seen['hits']}, expected {expected}")


def check_export():
    truth, seen = load("export")
    events = check_presents("export", truth, seen)
    check("export: sched_switch events", seen["sched_switch"] > 0, seen["sched_switch"])
    # Only the interval around the injected sleep: disk backed stalls can also make long
    # gaps, whose length depends on host load. The containment check covers those.
    sleeps = [s for s in truth["stalls"] if s["type"] == "stall-sleep"]
    around = [(b["ts_ns"] - a["ts_ns"]) / 1e6 for a, b in zip(events, events[1:])
              if sleeps and a["ts_ns"] <= sleeps[0]["start_ns"] < b["ts_ns"]]
    check(f"export: {EXPECTED_STALL_MS} ms stall seen between presents",
          len(around) == 1 and STALL_RANGE_MS[0] <= around[0] <= STALL_RANGE_MS[1],
          f"injected sleeps: {len(sleeps)}, probe interval: {[round(g, 2) for g in around]} ms")
    majflt = sum(s["majflt"] for s in truth["stalls"] if s["type"] == "stall-pagefault")
    check("export: major page faults on the scratch disk", majflt > 0, majflt)


def check_vulkan_pointers():
    truth, seen = load("procaddr")
    check_presents("procaddr", truth, seen)
    check_pipeline("procaddr", truth, seen)
    check_hits("procaddr", seen, [len(truth["frames"]), 1])

    truth, seen = load("mixed")
    check_presents("mixed", truth, seen)
    check_pipeline("mixed", truth, seen)
    exported = sum(f["via"] == "export" for f in truth["frames"])
    check("mixed: both ways used", 0 < exported < len(truth["frames"]),
          f"{exported} of {len(truth['frames'])} presents through the export")
    # Export presents and the export pipeline call cross both probes, counted once above.
    check_hits("mixed", seen, [exported, len(truth["frames"]), 1, 1])


for run in (check_export, check_vulkan_pointers,
            lambda: check_presents("egl", *load("egl")),
            lambda: check_presents("glx", *load("glx"))):
    try:
        run()
    except (OSError, ValueError, KeyError) as error:
        check("report readable", False, error)

sys.exit(1 if failures else 0)
