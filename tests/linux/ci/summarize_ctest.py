"""Says what a ctest run proved: ctest counts skipped tests in "100% tests passed".
usage: summarize_ctest.py JUNIT_XML    (from "ctest --output-junit")
Exit code 1 when a test failed or when none passed, as in a run where all were skipped.
"""
import os
import sys
import xml.etree.ElementTree as ET


def outcome(case):
    if case.find("failure") is not None or case.get("status") == "fail":
        return "failed"
    return "skipped" if case.find("skipped") is not None or case.get("status") != "run" else "passed"


def main():
    results = {"passed": [], "failed": [], "skipped": []}
    for case in ET.parse(sys.argv[1]).getroot().iter("testcase"):
        results[outcome(case)].append((case.get("name"), float(case.get("time") or 0)))
    counts = "ctest: " + ", ".join(f"{len(cases)} {name}" for name, cases in results.items())
    print(counts)
    for name, _ in results["failed"]:
        print(f"::error::{name} failed")
    for name, _ in results["skipped"]:
        print(f"::warning::{name} was skipped: it is neither a pass nor a failure")
    if not results["passed"]:
        print("::error::No test passed: this run proves nothing")

    if summary := os.environ.get("GITHUB_STEP_SUMMARY"):
        with open(summary, "a", encoding="utf-8") as out:
            out.write(f"### {counts}\n\n| Test | Result | Seconds |\n|---|---|---|\n")
            for result in ("failed", "skipped", "passed"):
                out.writelines(f"| {name} | {result} | {seconds:.1f} |\n" for name, seconds in results[result])
    return 1 if results["failed"] or not results["passed"] else 0


if __name__ == "__main__":
    sys.exit(main())
