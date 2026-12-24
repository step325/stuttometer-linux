"""Checks the truth files written by test_fake_game.sh. Argument: their directory."""
import json
import sys
from pathlib import Path

work = Path(sys.argv[1])
build = Path(sys.argv[2])


def require(condition, message):
    if not condition:
        sys.exit(f"FAIL: {message}")


def load(name):
    return json.loads((work / f"{name}.json").read_text())


for api in ("vulkan", "egl", "glx"):
    truth = load(api)
    require(truth["api"] == api, f"{api}: wrong api {truth['api']}")
    require(truth["present_tid"] == truth["pid"], f"{api}: present not on main thread")
    require(25 <= len(truth["frames"]) <= 31, f"{api}: {len(truth['frames'])} frames")
    for frame in truth["frames"]:
        require(frame["t_after_ns"] - frame["t_before_ns"] >= 1_000_000, f"{api}: short present")

truth = load("scenario")
require(truth["present_tid"] != truth["pid"], "--threads: present on the main thread")
stalls = truth["stalls"]
kinds = [stall["type"] for stall in stalls]
require(kinds == ["stall-sleep", "stall-cpu", "stall-disk", "stall-pagefault",
                  "stall-pagefault", "stall-alloc"], f"stalls run: {kinds}")
for stall in stalls:
    require(stall["end_ns"] > stall["start_ns"], f"{stall['type']}: empty interval")
require(80 <= stalls[0]["duration_ms"] < 130, f"sleep lasted {stalls[0]['duration_ms']}")
require(60 <= stalls[1]["duration_ms"] < 200, f"cpu lasted {stalls[1]['duration_ms']}")
require(stalls[1]["cpu_ms"] < stalls[1]["duration_ms"] * 0.7, "cpu stall: not preempted")
require(stalls[3]["minflt"] >= 4000, f"pagefault: {stalls[3]['minflt']} minor faults")
# Major faults depend on the filesystem of --disk-dir (none on tmpfs): the VM smoke test
# checks them on ext4. Here only require that the file mapping was touched.
require(stalls[4]["minflt"] + stalls[4]["majflt"] >= 32, "file pagefault: not touched")

frames = truth["frames"]
gaps = [b["t_before_ns"] - a["t_before_ns"] for a, b in zip(frames, frames[1:])]
require(max(gaps) >= 80_000_000, f"sleep stall not visible between presents: {max(gaps)}")

for via in ("export", "procaddr", "mixed"):
    used = [frame["via"] for frame in load(f"via_{via}")["frames"]]
    wanted = [("export", "procaddr")[i % 2] if via == "mixed" else via
              for i in range(len(used))]
    require(len(used) >= 25 and used == wanted, f"--present-via {via}: {used[:6]}")
require(all(f["via"] == "export" for f in load("egl")["frames"]), "egl: wrong via")

truth = load("pipeline")
pipes = truth["stalls"]
require([p["type"] for p in pipes] == ["stall-pipeline"] * 3, "pipeline stalls missing")
require([(p["compute"], p["worker"], p["export"]) for p in pipes]
        == [(0, 0, 0), (1, 1, 0), (0, 0, 1)], "pipeline options")
for pipe in pipes:
    require(pipe["compile_cpu_ms"] >= 40, f"compile used {pipe['compile_cpu_ms']} ms of CPU")
    require(pipe["duration_ms"] >= 40, "compile shorter than its CPU time")
    on_render = pipe["compile_tid"] == truth["present_tid"]
    require(on_render != bool(pipe["worker"]), "compiled on the wrong thread")
require(pipes[1]["cpu_ms"] < 10, "worker: the render thread should only wait")

offsets = {}
for line in (work / "offsets.txt").read_text().split("\n"):
    if line:
        name, offset, path = line.split()
        offsets[name] = int(offset, 16)
        require(Path(path).resolve() == (build / "libfake_icd.so").resolve(), f"{name}: {path}")
require(sorted(offsets) == ["vkCreateComputePipelines", "vkCreateGraphicsPipelines",
                            "vkQueuePresentKHR"], f"offsets for {sorted(offsets)}")
size = (build / "libfake_icd.so").stat().st_size
require(len(set(offsets.values())) == 3 and all(0 < o < size for o in offsets.values()),
        f"implausible offsets {offsets}")
