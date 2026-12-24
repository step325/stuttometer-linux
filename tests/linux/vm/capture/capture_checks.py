"""Shared by the check_*.py scripts of the live capture tests."""
import json
import re
import sys
from pathlib import Path


def load_truth(directory):
    return json.loads((directory / "truth.json").read_text())


def load_events(directory):
    lines = (directory / "events.ndjson").read_text().splitlines()
    return sorted((r for r in map(json.loads, lines) if "cat" in r), key=lambda r: r["ts_qpc"])


def load_reports(directory):
    """Reports in order; "written_ns" is the time in the file name, when the report was made."""
    paths = sorted(directory.glob("stutto_report_*.json"), key=lambda p: int(p.name.split("_")[2]))
    return [json.loads(p.read_text()) | {"written_ns": int(p.stem.split("_")[3])} for p in paths if p.stat().st_size]


# After a report the engine is silent for a second, whatever caused it. The second starts when the report is
# done: 30 ms after the trigger, or 350 ms for a long frame (PROBE_WINDOW_MS upstream), plus REPORT_MS to correlate.
COOLDOWN_MS = 1000
REPORT_MS = 50
# A shorter stall is absorbed by the frame period or too close to the 2x spike rule.
VISIBLE_MS = 2.5 * 1000 / 60
PAUSE_MS = 1900  # a gap above 2 s, stall and frame together, is a pause and not a stutter (upstream rule)
MAX_STOLEN = 0.10  # measured: 4 to 5% on a quiet host, 21% and more with the VM confined to one core
INVALID = 77       # SKIP_RETURN_CODE in ctest


def own_report(truth, stall, reports):
    """The report triggered by the frame that contained the stall: its present returned at the trigger time.
    A judder report covers many frames and does not count."""
    frame = truth["frames"][stall["frame"]]
    for report in reports:
        trigger = report["trigger"]
        if (trigger["source"] != "FRAME_PACING_JUDDER"
                and frame["t_before_ns"] <= trigger["trigger_timestamp_qpc"] <= frame["t_after_ns"]):
            return report
    return None


def excuse(truth, stall, reports):
    """Why a stall may stay without a report of its own, or an empty string."""
    if stall["duration_ms"] > PAUSE_MS:
        return "a pause"
    if stall["duration_ms"] < VISIBLE_MS:
        return "too short"
    end = truth["frames"][stall["frame"]]["t_after_ns"]
    silent = any(r["trigger"]["trigger_timestamp_qpc"] < end < r["written_ns"] + (COOLDOWN_MS + REPORT_MS) * 1e6
                 for r in reports)
    return "cooldown" if silent else ""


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


def load_steal(out):
    """(uptime in ms, stolen ms so far, CPUs) samples; /proc/stat counts ticks of 10 ms."""
    rows = [line.split() for line in (out / "steal.txt").read_text().splitlines()]
    return [(float(up) * 1000, int(ticks) * 10, int(cpus)) for up, ticks, cpus in rows]


def stolen_share(samples):
    """Part of the VM's CPU time that the host gave to others, over the whole run."""
    (begin, before, cpus), (end, after, _) = samples[0], samples[-1]
    return (after - before) / ((end - begin) * cpus)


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


WORDS = (Path(__file__).resolve().parents[2] / "windows_words.txt").read_text().splitlines()
IDENTIFIER = re.compile(r"\b[A-Za-z0-9]+(?:_[A-Za-z0-9]+)+\b")


CODES = {"hypothesis", "event_type", "source", "reason", "classification", "type"}  # same values as on Windows


def strings(value):
    """Every readable string in a JSON value: no keys, no enumerated codes."""
    if isinstance(value, dict):
        for key, item in value.items():
            if key not in CODES:
                yield from strings(item)
    elif isinstance(value, list):
        for item in value:
            yield from strings(item)
    elif isinstance(value, str):
        yield value


def written_texts(directory):
    """(file, text) of all that a capture wrote for people to read. Event streams hold only codes."""
    for path in sorted(p for p in directory.rglob("*") if p.is_file()):
        if path.suffix == ".json" and path.name != "truth.json" and path.stat().st_size:
            yield from ((path.name, text) for text in strings(json.loads(path.read_text())))
        elif path.suffix == ".jsonl":
            for line in path.read_text().splitlines():
                yield from ((path.name, text) for text in strings(json.loads(line)))
        elif path.suffix == ".log":
            yield path.name, path.read_text()


def windows_words(directory):
    """Windows terms in readable text. Identifiers such as DXGI_PRESENT_STUTTER are allowed."""
    found = []
    for name, text in written_texts(directory):
        readable = IDENTIFIER.sub("", text)
        found += [(name, word, text[:120]) for word in WORDS if word in readable]
    return found


class Checks:
    def __init__(self):
        self.failures = []

    def that(self, name, condition, detail=""):
        print(f"{'ok  ' if condition else 'FAIL'} {name}: {detail}")
        if not condition:
            self.failures.append(name)

    def dropped(self, directory):
        log = (directory / "capture.log").read_text()
        match = re.search(r"NDJSON writer: (\d+) written, (\d+) dropped", log)
        self.that(f"{directory.name}: event stream complete", bool(match) and match[2] == "0",
                  match[0] if match else "no summary line")

    def privileges(self, status_path):
        """The state of the running capture, as seen from outside."""
        status = dict(line.split(":", 1) for line in status_path.read_text().splitlines())
        caps = {k: status[k].strip() for k in ("CapInh", "CapPrm", "CapEff", "CapBnd", "CapAmb")}
        self.that("capabilities all zero", set(caps.values()) == {"0" * 16}, caps)
        self.that("uid and gid", status["Uid"].split() == status["Gid"].split() == ["1000"] * 4, status["Uid"].split())
        self.that("no_new_privs", status["NoNewPrivs"].strip() == "1")

    def finish(self, out, strict=False):
        """An overloaded host suspends the VM at random: what fails then proves nothing, and with strict
        neither does what passes. Such a run is INVALID, which is neither a pass nor a failure."""
        share = stolen_share(load_steal(out))
        print(f"host took {share:.1%} of the VM's CPU time, limit {MAX_STOLEN:.0%}")
        if share > MAX_STOLEN and (self.failures or strict):
            print(f"INVALID: host overloaded, run it again. Failed meanwhile: {self.failures or 'nothing'}")
            sys.exit(INVALID)
        sys.exit(1 if self.failures else 0)
