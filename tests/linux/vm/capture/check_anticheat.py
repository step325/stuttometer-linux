"""Games with an anti-cheat: no probe, or none any more. Argument: report directory."""
import sys
from pathlib import Path

from capture_checks import Checks, load_events, load_truth, windows_words

BREAKPOINT = "cc"
REFUSED, UNDETERMINED, USAGE = "4", "5", "2"

out = Path(sys.argv[1])
checks = Checks()


def note(name):
    return (out / f"{name}.txt").read_text().strip()


def frames_seen(name):
    return [e for e in load_events(out / name) if e["cat"] == "DXGI"]


for name, code, texts in (
        ("signature", REFUSED, ("BattlEye (in the game folder: BattlEye",)),
        ("steam_id", REFUSED, ("VAC (known for Steam AppID 730)",)),
        ("unclear", UNDETERMINED, ("could not be checked", "folder of the game was not found"))):
    folder = out / name
    log = (folder / "capture.log").read_text()
    checks.that(f"{name}: exit code", note(f"{name}/rc") == code, note(f"{name}/rc"))
    checks.that(f"{name}: says why and what to do",
                all(t in log for t in (*texts, "It has no probe now", "--frame-source mangohud", "DISCLAIMER")), log[-600:])
    before = (folder / "before.code").read_bytes()
    during = [path.read_bytes() for path in folder.glob("during_*.code")]
    checks.that(f"{name}: graphics code read", len(before) >= 4096 and len(during) >= 2, f"{len(before)} bytes, {len(during)} times")
    checks.that(f"{name}: not one byte of it changed",
                all(code == before for code in (*during, (folder / "after.code").read_bytes())))
    checks.that(f"{name}: no probe placed", "Watching the frames" not in log)
    checks.that(f"{name}: no frame seen", not frames_seen(name), len(frames_seen(name)))
    checks.that(f"{name}: the game is unharmed", note(f"{name}/game_rc") == "0" and len(load_truth(folder)["frames"]) >= 55)

truth = load_truth(out / "late")
seen = frames_seen("late")
bytes_seen = [note(f"late/{when}") for when in ("before", "during", "after")]
checks.that("late: probe in place, then the byte is back",
            bytes_seen[0] == bytes_seen[2] != BREAKPOINT and bytes_seen[1] == BREAKPOINT, bytes_seen)
checks.that("late: exit code", note("late/rc") == REFUSED, note("late/rc"))
log = (out / "late" / "capture.log").read_text()
checks.that("late: names the module", "Easy Anti-Cheat (loaded in the game: easyanticheat_x64.so)" in log, log[-600:])
last_ms = (seen[-1]["ts_qpc"] - truth["start_ns"]) / 1e6 if seen else 0
checks.that("late: frames until the library came, at most 0.6 s longer", 1900 < last_ms < 2600, f"last frame at {last_ms:.0f} ms")
checks.that("late: the game plays on", note("late/game_rc") == "0" and len(truth["frames"]) > 280, len(truth["frames"]))

checks.that("no target: refused", note("no_target") == USAGE and "Name the game to watch" in (out / "no_target.log").read_text(),
            note("no_target"))
checks.that("no Windows terms in what the user reads", not (found := windows_words(out)), found[:5])
checks.finish(out)
