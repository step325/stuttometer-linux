"""Every output file is valid, complete, readable and, with --redact, impersonal."""
import csv
import json
import re
import sys
from pathlib import Path

from capture_checks import (Checks, excuse, load_events, load_reports, load_truth, own_report, strings, windows_words,
                            written_texts)

PERSONAL = ("player", "/payload", "/tmp/", "/home/")
MAX_FILES = 100

out = Path(sys.argv[1])
checks = Checks()


def rows(path):
    with path.open(newline="") as file:
        return list(csv.reader(file))


for name in ("plain", "redacted"):
    folder = out / name
    truth = load_truth(folder)
    files = sorted(folder.glob("reports/stutto_report_*.json"), key=lambda p: int(p.stem.split("_")[3]))
    fresh = [p for p in files if p.stat().st_size]
    reports = load_reports(folder / "reports")
    for stall in truth["stalls"]:  # the case "causes" judges the causes
        reason = "reported" if own_report(truth, stall, reports) else excuse(truth, stall, reports)
        checks.that(f"{name}: {stall['type']}", reason, reason or "MISSED")
    checks.that(f"{name}: at least one report", len(reports) > 0)
    checks.that(f"{name}: platform", all(r["environment"]["capture_platform"] == "linux" for r in reports))
    checks.that(f"{name}: refresh rate", all(abs(r["configuration"]["hardware_vblank_ms"] - 1000 / 60) < 0.01 for r in reports))

    session = [json.loads(line) for line in (folder / "home/player/session.jsonl").read_text().splitlines()]
    kinds = [line["type"] for line in session]
    checks.that(f"{name}: session file", kinds == ["header"] + ["report"] * len(reports) + ["summary"], kinds)
    checks.that(f"{name}: session summary", session[-1]["reports_total"] == len(reports), session[-1])
    checks.that(f"{name}: same reports in both", [r["report"]["diagnoses"][0]["summary"] for r in session[1:-1]]
                == [r["diagnoses"][0]["summary"] for r in reports])
    checks.that(f"{name}: --output holds the last report",
                json.loads((folder / "last.json").read_text())["trigger"]["trigger_timestamp_qpc"]
                == reports[-1]["trigger"]["trigger_timestamp_qpc"])

    for path, report in [*zip(sorted(folder.glob("reports/*.csv"), key=lambda p: int(p.stem.split("_")[3])), reports),
                         (folder / "last.csv", reports[-1])]:
        table = rows(path)
        checks.that(f"{name}: {path.name}", {len(row) for row in table} == {8} and len(table) - 1
                    == len(report["frame_timeline"]) > 0, f"{len(table) - 1} rows")
        checks.that(f"{name}: {path.name} matches the report",
                    [int(row[2]) for row in table[1:]] == [p["qpc_timestamp"] for p in report["frame_timeline"]])

    events = load_events(folder)  # stdout: every line must parse
    frames = [e for e in events if e["cat"] == "DXGI"]
    checks.that(f"{name}: frames on stdout", len(frames) == len(truth["frames"]), f"{len(frames)} of {len(truth['frames'])}")
    checks.dropped(folder)
    log = (folder / "capture.log").read_text()
    checks.that(f"{name}: console total", f"Total reports generated: {len(reports)}" in log)
    checks.that(f"{name}: no Windows terms", not (found := windows_words(folder)), found[:5])
    checks.that(f"{name}: anti-cheat warning and disclaimer once, before the probes",
                log.count("writes one breakpoint byte") == log.count("DISCLAIMER: ") == 1 and "not liable for bans" in log
                and log.index("breakpoint byte") < log.index("DISCLAIMER: ") < log.index("Watching the frames"))

process = json.loads(max((out / "plain/reports").glob("*.json"), key=lambda p: p.stat().st_size).read_text())
checks.that("plain reports name the game", process["trigger"]["target_process"] == "player demo", process["trigger"])

personal = [(f, word, text[:160]) for f, text in written_texts(out / "redacted") if not f.endswith(".log")
            for word in PERSONAL if word in text]
checks.that("redacted files hold nothing personal", not personal, personal[:5])
log = (out / "redacted" / "capture.log").read_text()
checks.that("redacted console holds nothing personal", not any(word in log for word in PERSONAL)
            and not re.search(rf"\b{load_truth(out / 'redacted')['pid']}\b", log),
            [line for line in log.splitlines() if any(word in line for word in PERSONAL)][:5])
pid = str(load_truth(out / "redacted")["pid"])
texts = [text for path in (out / "redacted").rglob("*.json*") if path.stat().st_size and path.name != "truth.json"
         for line in ([path.read_text()] if path.suffix == ".json" else path.read_text().splitlines())
         for text in strings(json.loads(line)) if f"PID {pid}" in text or f"TID {pid}" in text]
checks.that("no real process ids in redacted texts", not texts, texts[:3])

checks.that("directory name that is not UTF-8", (out / "odd_reports.txt").read_text().strip() == "1")
log = (out / "odd.log").read_text()
pid = (out / "odd_pid.txt").read_text().strip()
checks.that("redacted error messages", "Failed to export CSV" in log and not any(word in log for word in PERSONAL)
            and "Watching the frames" in log and not re.search(rf"\b{pid}\b", log),
            [line for line in log.splitlines() if "CSV" in line or "Watching" in line])
checks.finish(out)
