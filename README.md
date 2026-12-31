# Stuttometer for Linux

Finds out why a game stutters. It watches the frames of a running game and the kernel events around them with
eBPF, keeps the last moments in memory, and when a frame comes late it writes a report with the ranked causes:
shader compilation, disk, page faults, CPU contention, interrupts, memory pressure, or the GPU by exclusion.

This repository is a fork of [Stuttometer](https://github.com/xdr0p/stuttometer) by xdr0p, a Windows tool, and holds
its Linux version: the command line program with a Linux capture backend. The detection and diagnosis code is the
same as on Windows. There is also a small graphical [launcher](#launcher). The README of the Windows original is kept
in [docs/README.windows.md](docs/README.windows.md); what is done and what comes next is in the [roadmap](#roadmap).

> **Anti-cheat: read this first.** To see frames, the capture normally writes one breakpoint byte into the graphics
> driver code mapped in the game, and removes it at the end. It injects no library and changes no game data, but an
> anti-cheat that checks code in memory could notice. How EAC, BattlEye, VAC and others react is **not known**.
> The program therefore **refuses** games in which it recognizes an anti-cheat, and no option changes that. The recognition is
> incomplete: "none recognized" does not mean "none present". For those games there are two
> [ways without probes](#games-with-anti-cheat). The program hides nothing.
>
> **Disclaimer.** Stuttometer is provided as is, without warranty of any kind. You are responsible for how you use it, with
> your own games and accounts. The authors are not liable for bans, suspended accounts, lost data or any other damage.
> The same text is printed at every start and by `--disclaimer`.

## Roadmap

Kept up to date with every push to this repository.

Done:

- [x] Detection and diagnosis engine, with its tests, builds and runs on Linux
- [x] eBPF capture backend: frames (Vulkan, DXVK, VKD3D-Proton, EGL, GLX), scheduler, interrupts, disk, memory, audio
- [x] Privileges: root only to load the eBPF programs, then the program runs as you without capabilities
- [x] Test bench with root inside a virtual machine only, sanitizers, fuzzing of every parser
- [x] Generic x86-64 release build in a rootless container
- [x] First capture of a real game (Unity on Proton)
- [x] Protection for games with anti-cheat: recognition, probe refused, no option to override
- [x] Capture without a probe: frame times from the MangoHud log
- [x] The `main` branch of this fork is the Linux version; work in progress is on `linux-port`
- [x] Graphical launcher (Qt 6): list of games, anti-cheat verdict, disclaimer, start and stop of a capture, tried end
  to end in the virtual machine with the real capture program
- [x] Build and tests run automatically on GitHub with every push and pull request: release build, sanitizers, live tests in a
  virtual machine
- [x] Version numbers of this fork (`0.16.2-linux.N`), one command to make a release, an installer for the home folder
- [x] First release published on GitHub: `0.16.2-linux.1`, built by the release workflow and tried in a virtual machine on a
  CPU without AVX
- [x] An icon of its own, installed with the menu entry of the launcher
- [x] Launcher as a ready-made program in the release archive, installed with a menu entry where the system has Qt 6.8 or newer
- [x] The Windows build and its tests still pass with the port (the workflow of the original, on this fork)
- [x] Live tests on the oldest supported kernel series, 6.6, and on 6.12; on GitHub 6.6 is tried with every push (all cases but `causes`)
- [x] Frames from the kernel, without touching the game (`--frame-source kernel`, NVIDIA only): on a real game 8563 frames of the 8563
  that MangoHud counted in one minute; in the launcher and in the live tests too
- [x] `0.16.2-linux.4` published: archive tried in a virtual machine on Linux 6.6 and 7.4, and on a CPU without AVX
- [x] Disk requests of other programs are no longer named first when no thread of the game waited for the disk
- [x] What the game itself read or waited for outside the slow frame is no longer named first either
- [x] Launcher tried on a desktop session with the real password prompt and a real game
- [x] Capture without a probe tried on a real game, with the MangoHud log
- [x] Launcher: a capture from the kernel tried on a desktop session with a real game, 47 reports in three minutes and no event lost
- [x] Frame counts compared with MangoHud on a real game (Unity on Proton, NVIDIA, one minute each): 8150 of 8150 with the
  probe, 8548 of 8548 with the log

Next:

- [ ] Frames from the kernel on AMD and Intel cards
- [ ] Waits for the file system itself, such as a btrfs commit, recognized as the disk
- [ ] Frame generation, 32-bit games, Steam as Flatpak
- [ ] Pressure on GPU memory with the NVIDIA driver
- [ ] Audio dropouts inside the PipeWire graph
- [ ] Ask the author of the original whether the port can become part of it

## Requirements

- x86-64, Linux 6.6 or newer with BTF (`/sys/kernel/btf/vmlinux`), but not 6.6.0 to 6.6.34 nor 6.7.0 to 6.9.4, see
  [Known limits](#known-limits). Tested on 6.6.166, 6.12, 6.18, 7.3 and 7.4.
- Root at the start only, see [Privileges](#privileges).
- A game that draws with Vulkan (native, DXVK, VKD3D-Proton), EGL or GLX.
- `stuttometer-vkprobe` in the same directory as `stuttometer`. It finds the driver functions.

## Install

Download the archive of the newest version and `SHA256SUMS` from the
[releases page](https://github.com/step325/stuttometer-linux/releases), then:

```bash
sha256sum -c SHA256SUMS                         # the download is complete
tar -xf stuttometer-0.16.2-linux.6-x86_64.tar.gz
cd stuttometer-0.16.2-linux.6-x86_64
./install.sh                                    # copies the programs to ~/.local/bin, without root
```

The graphical [launcher](#launcher) is in the archive too. It uses the Qt of your system, **6.8 or newer**, so the script starts it
once without a window: where that fails it leaves the launcher out, says which library is missing or too old, and installs the rest.
After installing Qt run `./install.sh` again.

| Distribution | Launcher of the archive |
|---|---|
| Debian 13, Ubuntu 26.04 | runs, tried with their Qt 6.8.2 and 6.10.2 (package `libqt6widgets6`) |
| Arch and those based on it | runs, tried on CachyOS with Qt 6.12.1 (package `qt6-base`) |
| Fedora 42 and newer, openSUSE Tumbleweed | not tried; their Qt is new enough (on Fedora the package is `qt6-qtbase-gui`) |
| Debian 12, Ubuntu 24.04 and those based on them | left out, tried: their Qt 6.4 is too old, also to build the launcher |

The command line programs do not need Qt and run on all of these.

`./install.sh --uninstall` removes what was installed. The script never replaces or removes a file that it did not install itself. The programs
also run from the unpacked folder, without installing. The checksums show a damaged download; they do not prove who built the file.

## Use

```bash
sudo ./stuttometer --self-check                       # what works on this system
sudo ./stuttometer -t Game.exe --output-dir reports   # wait for a game by name, one report per stutter
sudo ./stuttometer --target-pid 12345                 # a game that is already running
sudo ./stuttometer -t Game.exe --session-file s.jsonl # one file for the whole session
sudo ./stuttometer -t Game.exe --output-dir reports --redact --redact-addresses   # reports to share
```

Stop with Ctrl+C. Start it **before** the game when you can: the probes are then in place from the first frame.

- The game must be named, with `-t` or `--target-pid`. Watching every program at once, as on Windows, would put probes into
  games that were not checked for an anti-cheat.
- From a root shell add `--run-as USER`. The program never captures as root.
- `--refresh-hz` sets the refresh rate of the display the game is on. Without it the fastest active display is
  assumed, and the choice is printed at the start.
- `--tier` is `full` by default. `standard` leaves out context switches, `minimal` records frames only.
- Reports are readable only by you: files are created with mode 600 and directories with 700. They hold process
  names, and with `--redact` neither they nor the messages on the terminal hold paths, user names or real process ids.
- **`--dump-events` is never redacted**, with `--redact` too: it is the raw event stream, with real process and thread ids. The
  program warns when you use both.
- `--help` lists everything. Options that mean nothing on Linux are marked "No effect".

Reports have the same schema as on Windows, so existing tools can read them. Names such as `dpc_isr_spike`,
`DXGI_PRESENT_STUTTER` or `d3d12_shader_pso_compilation_stall` are identifiers and stay; the readable texts use Linux
terms. `environment.capture_platform` is `linux`.

| Exit code | Meaning |
|---|---|
| 0 | ended normally |
| 1 | could not start, or an error while running |
| 2 | mistake in the options |
| 3 | `--self-check` found a problem |
| 4 | an anti-cheat was recognized: no probe was placed, or all were removed |
| 5 | the game could not be checked for an anti-cheat, which counts as 4 |

## Games with anti-cheat

Two sources of frame times place no probe. The causes come from the kernel with both, but **shader compilation is not seen**: a report
that blames the GPU by exclusion says so, and lists `user_d3d12` as inactive.

| | `--frame-source kernel` | `--frame-source mangohud` |
|---|---|---|
| Graphics card | NVIDIA only | any |
| In the game | nothing | the MangoHud library |
| Preparation | none | launch options in Steam |
| `environment.frame_source` | `kernel` | `mangohud_log` |

### From the kernel

```bash
sudo ./stuttometer -t Game.exe --frame-source kernel --output-dir reports
```

For each frame NVIDIA's driver asks its kernel module when the image will be ready, and that request is what stuttometer sees. Nothing is
placed in the game and nothing is read from its memory. **That is no guarantee either**: an anti-cheat may notice that
stuttometer is running, and no vendor has said anything about it.

- It is new. Tried with driver 620.85 on one game (Unity, Direct3D 11 through DXVK) and on `vkcube`. If another version of the driver asks in
  another way, no frame is seen and a message says so.
- OpenGL is only partly covered: `glxgears` gives about one request per frame, native EGL on Wayland none.
- A game with two windows gives one series of frames, with the times of both mixed.

### From the log of MangoHud

`--frame-source mangohud` takes the frame times from the log of [MangoHud](https://github.com/flightlessmango/MangoHud)
and never touches the game: no probe, no write, no helper program. The causes still come from the kernel. Tested with MangoHud 0.8.4.

1. Once: `mkdir -p ~/stuttometer-logs`. MangoHud does not create the folder.
2. In Steam, Properties, Launch Options of the game:

   ```
   MANGOHUD_CONFIG=autostart_log=1,output_folder=~/stuttometer-logs mangohud %command%
   ```
3. Start stuttometer, then the game:

   ```bash
   sudo ./stuttometer -t Game.exe --frame-source mangohud --output-dir reports
   ```

MangoHud is itself a library that is loaded into the game. It is in common use, but **not even for MangoHud is there a
guarantee**: whether a game accepts it is the decision of its anti-cheat.

- The log does not name the thread that draws. A busy CPU is blamed on any thread of the game, with less confidence.
- The first 2 to 3 seconds of frames are missing: MangoHud starts its log after one second, and the clock is then calibrated.
- `autostart_log=1` is needed. Do not add `no_display`, with which MangoHud never starts the log, nor `log_interval`, with
  which it does not write every frame. The settings above replace those of your `MangoHud.conf`.
- MangoHud writes each row before it passes the frame on. While the disk is very busy that may hold up the game itself: in a test in which
  other programs were writing much, pauses of 0.4, 0.5 and 3 s fell between the row and the frame. Remove the launch options when you are done.
- The log grows by about 0.1 KB per frame, 20 MB per hour at 60 FPS, and stuttometer does not delete it.

### The check

**What it looks at**: names of files in the folder of the game, files loaded in its process, and a list of about 670 Steam
games. The list is the only way to see VAC. It is repeated every 0.25 s while the probes are in place. The check needs no
root and no network, and can be used alone. It prints JSON and ends with exit code 0, 4 or 5:

```bash
./stuttometer --check-game ~/.local/share/Steam/steamapps/common/Game
./stuttometer --check-pid 12345
```

## Launcher

`stuttometer-launcher` is a window that starts a capture without a terminal: it lists the games installed with Steam, says for each
one whether an anti-cheat was recognized, starts and stops the capture, and draws the stutters over time, one line for each cause.
The release archive has it ready for systems with Qt 6.8 or newer, see [Install](#install): it is then in the menu as "Stuttometer". With
Qt 6.5 or newer installed (Widgets and Test) the normal [build](#build) makes it too:

```bash
ninja -C build-linux stuttometer-launcher
./build-linux/stuttometer-launcher
```

To install one that you built, put it in the same folder as `stuttometer` and `stuttometer-vkprobe`; `packaging/linux/stuttometer-launcher.desktop`
is its menu entry, which finds it in `PATH`, and
`packaging/linux/stuttometer.svg` its icon, for `~/.local/share/icons/hicolor/scalable/apps`. `install.sh` does not replace a launcher that you put there: move it away first. It needs `pkexec` (polkit) to start a capture. Without it, or without the permission, it shows the command for a terminal.

It captures in the same three ways as the command line: with the probe, from the kernel (offered with the NVIDIA driver only) or with
MangoHud, for which it shows the line to paste in Steam.

**What it blocks**

- Nothing starts before you accept the disclaimer. If its text changes, it is asked again.
- With an anti-cheat, with a game that could not be checked, and until the answer has arrived, the probe cannot be chosen and no command
  with a probe can be built. No option, variable or file changes that. The answer is that of `--check-game` and `--check-pid`:
  the launcher recognizes nothing itself, and the capture program checks again on its own.
- It does not run as root, never sees your password, uses no shell and no network.
- It starts only the `stuttometer` beside it, never one from `PATH`, since that program starts as root. The file, its folder and
  every folder above must belong to you or to root and must not be writable by the group or by others; above its own folder one with the
  sticky bit, like `/tmp`, is accepted. This is checked again before each start. If your umask is 002: `chmod go-w` each of them.

**What it does not guarantee**

- "No anti-cheat recognized" does not mean that there is none, and nobody guarantees that an anti-cheat accepts MangoHud or a capture from the kernel.
- The name of the game's program is a guess from its files. Correct it when the capture keeps waiting for the game.
- If the launcher is killed, a running capture goes on: stop it with `pkill -INT -x stuttometer`.
- `stuttometer` keeps the newest 100 reports in a folder and deletes older ones.

## Privileges

Loading eBPF programs needs root. Everything else runs as you, without any capability:

1. Refuse to run setuid, setgid or with file capabilities. Close inherited files, clear the environment.
2. Find who called: `SUDO_UID`, `PKEXEC_UID` or `--run-as`. Without a valid user, stop.
3. Load the eBPF programs stored inside the binary. No path, option or file of yours has been opened yet.
4. Become that user: bounding set, groups, gid, uid, all capability sets, `no_new_privs`, not dumpable. Then check
   `/proc/self/status` and that root cannot be regained. Any doubt ends the program.
5. Only now read the other options, the config file, the game's files, and create reports.

With `--frame-source mangohud` or `kernel` the probes of the game are loaded but never attached.

The eBPF programs only observe. A test fails if one starts to use a helper that writes to a process, changes a return
value or sends a signal. Processes of other users are refused, by the program and again inside the kernel for frame
probes, memory events and process events. No network access, no telemetry.

Never install the binary setuid or with `setcap`: every local user could then observe the others.

## Compared with Windows

| Cause or signal | Linux source | State |
|---|---|---|
| Frame times | uprobes on the driver's present, EGL, GLX; or requests to the NVIDIA kernel driver; or the MangoHud log | covered |
| Shader compilation | driver's Vulkan pipeline creation, which DXVK and VKD3D-Proton use | replaces D3D12 PSO; seen by the probes only |
| Interrupts (DPC, ISR) | softirq and hardware interrupt handlers | replaces DPC, covers ISR |
| Disk | block layer, plus the time a game thread waits for storage | covered |
| CPU contention | scheduler switches and wakeups | covered |
| Page faults | major faults of the game | covered |
| Memory allocation | first use of new memory | replaces VirtualAlloc |
| Working set trim | game memory moved to swap | replaces trim events |
| Physical memory | direct reclaim and compaction | replaces MDL events |
| Audio dropouts | ALSA underruns | partial: not those inside the PipeWire graph |
| Thermal throttling | Intel throttle counters | partial: absent on AMD CPUs |
| GPU memory eviction | none | absent |
| Kernel flips, compositor glitches | none | absent |
| Antivirus scans | none | absent |
| Graphical interface | [launcher](#launcher): starts captures, lists reports | partial |
| On-screen display, benchmark window | none | absent |

A signal that is absent is listed as inactive in every report, and is never named as a cause.

## Known limits

- **Anti-cheats** are recognized by known names. A new, renamed or server-side one is not. A game that loads its anti-cheat
  while it runs has a probe until the next check, at most 0.25 s later plus the time to remove it.
- **32-bit games that are already running** are not seen. Start stuttometer first, then the game.
- **Frame generation**: frames made inside the driver may not pass through the probed function. Not tested.
- **Linux 6.6.0 to 6.6.34 and 6.7.0 to 6.9.4** let a probe see only the main thread of a game, so often no frame at all. Fixed in 6.6.35 and
  6.9.5; a distribution may have the fix under an older number. `--self-check` warns about these versions.
- **Flatpak** games may bring their own driver: start stuttometer first. Not tested.
- **Driver updated while the game runs**: the old driver code gets no probe and a message asks to restart the game.
- **GPU memory** eviction is not observed. On NVIDIA the driver offers no event for it.
- **Two displays**: the display of the game is not detected. Use `--refresh-hz` when they differ.
- **Encrypted disks and delayed writes**: requests may be charged to a kernel thread, not to the game. Requests of others are named as the
  first cause only when a thread of the game waited for the disk during the slow frame; otherwise they come last, with a remark. The same holds
  for what the game itself did with the disk outside the slow frame. Any thread of the game counts, also one that loads files while the others
  draw. A thread held up by the file system itself, for example by a btrfs commit, does not count as waiting for the disk, and the GPU may be blamed.
- **A game that is suspended** (`SIGSTOP`, a debugger) looks like a stall of the GPU: its threads just sleep.
- **With `--target-pid`** the capture does not end with the game. It says that the game has closed and goes on until you stop it.
- **Inside a virtual machine** the host can suspend an interrupt half way, which then looks milliseconds long and may
  be ranked first. In a VM on a loaded PC, 207 of 220 softirqs of 1 ms or more were short once the stolen time was taken out.
- **A slow read can be named twice.** A major page fault is a wait for the disk. When its disk request alone is slow
  enough, `disk_io_stall` may be ranked before `page_fault_stall`, with nearly the same confidence. Read them as one cause when
  both are listed.
- After a report the engine is silent for about 1.4 s, as on Windows. Stutters closer than that share one report.
- Live tests use a fake game and a fake driver in a VM. On real games there are few captures so far, and one game measured against MangoHud, see `DESIGN.md`.

Cost, measured in a VM on a busy PC: about 7 us per frame, that is 0.04% of one core at 60 FPS.

## Build

Needs CMake 3.25 or newer, Ninja, a C++20 compiler, clang and `llvm-strip`, `bpftool`, libbpf 1.3 or newer, and libdrm
for the refresh rate. The kernel you build on must have BTF.

```bash
cmake -S . -B build-linux -G Ninja -DCMAKE_BUILD_TYPE=Release
ninja -C build-linux
```

Release binaries are built with `packaging/linux/build_release.sh` (rootless podman); the result, with an archive and
checksums, is in `dist/linux-x86_64`. They need glibc 2.35 or newer. The launcher is built apart, on Debian 13, and is the only one
linked to libraries of the system other than glibc: Qt 6.8 and the C++ library of GCC 14, or newer.

Do not ship a build made with the toolchain of a distribution optimized for x86-64-v3 or v4 (such as CachyOS): its start
files mark the program as requiring that CPU level, and it will not start on older processors. Check with
`readelf -n stuttometer | grep "ISA needed"`.

Who redistributes the binaries must offer the corresponding source, including that of the statically linked libraries.
`BUILD-INFO.txt` in the archive gives their versions and origin.

## Tests

```bash
ctest --test-dir build-linux -LE vm   # no root needed
ctest --test-dir build-linux -L vm    # live, in a virtual machine: needs qemu and access to /dev/kvm
ctest --test-dir build-linux -L launcher   # the graphical launcher, when it was built; no display needed
```

A live test that ctest lists as **Skipped** proves nothing: the host took more than 10% of the VM's CPU time and the run must
be repeated on a quieter PC. It is neither a pass nor a failure. The output says `INVALID: host overloaded`.

GitHub runs all of this with every push and pull request, and again with the sanitizers: [linux.yml](.github/workflows/linux.yml).
Here it is the same two commands, and `-DSTUTTO_SANITIZE=address,undefined` or `thread` in a build of its own.

The live tests boot the running kernel in a small VM, start a fake game with injected stalls and compare the reports with
what the game measured itself. Nothing is loaded into the kernel of the host.

| Case | Checks |
|---|---|
| `self_check` | start sequence, refusals, what is left of root |
| `frames` | every frame, through each way a game can reach the driver |
| `causes` | injected stall against reported cause |
| `audio`, `compaction` | the two signals that need special conditions |
| `exports` | all output formats, rotation, `--redact` |
| `isolation` | other users: not observed, and unable to cause losses |
| `lifecycle` | signals, a game that dies or restarts, a replaced driver |
| `anticheat` | a game with an anti-cheat: not one byte of its graphics code changes; one that is loaded later: probes removed |
| `no_probe` | frames from a MangoHud log, causes from the kernel, code of the game unchanged |
| `kernel_frames` | frames from the kernel, each inside its request; targets that are missing or close; no source of frames |
| `faults` | missing kernel function, full ring buffer, full disk |
| `soak` | memory and descriptors; `CAPTURE_REPEAT=10 VM_LIMIT=800 tests/linux/vm/capture/run_capture_test.sh build-linux soak` runs 10 minutes |

`run_capture_test.sh build-linux cost` prints a cost table and judges nothing.

## Releases

A version is that of the original plus a count of this fork: `0.16.2-linux.1`, `0.16.2-linux.2`, and `-linux.1` again after
the next version of the original. The changes are in [CHANGELOG.linux.md](CHANGELOG.linux.md). To make one: write its entry
there, push `main`, then run

```bash
packaging/linux/release.sh 0.16.2-linux.1    # --dry-run first: only the checks
```

It commits the number, creates the tag and prints the two commands that push them. The tag starts
[linux-release.yml](.github/workflows/linux-release.yml): tests, archive and a draft release, to be read and published by hand.

More: [DESIGN.md](docs/linux-port/DESIGN.md) for how it works and why, [upstream-notes.md](docs/linux-port/upstream-notes.md) for findings about the shared code,
[THIRD-PARTY-DATA.md](docs/linux-port/THIRD-PARTY-DATA.md) for the origin and licences of the anti-cheat lists.
