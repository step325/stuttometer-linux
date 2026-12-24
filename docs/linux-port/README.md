# Stuttometer for Linux

Finds out why a game stutters. It watches the frames of a running game and the kernel events around them with
eBPF, keeps the last moments in memory, and when a frame comes late it writes a report with the ranked causes:
shader compilation, disk, page faults, CPU contention, interrupts, memory pressure, or the GPU by exclusion.

This is the command line program of [Stuttometer](https://github.com/xdr0p/stuttometer) with a Linux capture
backend. The detection and diagnosis code is the same as on Windows. There is no graphical interface.

> **Anti-cheat: read this first.** To see frames, the capture writes one breakpoint byte into the graphics driver
> code mapped in the game, and removes it at the end. It injects no library and changes no game data, but an
> anti-cheat that checks code in memory could notice. How EAC, BattlEye, VAC and others react is **not known**.
> Do not use it on games with anti-cheat unless you accept the risk for your account. The program hides nothing and
> prints this warning at every start.

## Requirements

- x86-64, Linux 6.6 or newer with BTF (`/sys/kernel/btf/vmlinux`). Tested on 6.18 and 7.3.
- Root at the start only, see [Privileges](#privileges).
- A game that draws with Vulkan (native, DXVK, VKD3D-Proton), EGL or GLX.
- `stuttometer-vkprobe` in the same directory as `stuttometer`. It finds the driver functions.

## Use

```bash
sudo ./stuttometer --self-check                       # what works on this system
sudo ./stuttometer -t Game.exe --output-dir reports   # wait for a game by name, one report per stutter
sudo ./stuttometer --target-pid 12345                 # a game that is already running
sudo ./stuttometer -t Game.exe --session-file s.jsonl # one file for the whole session
sudo ./stuttometer -t Game.exe --output-dir reports --redact --redact-addresses   # reports to share
```

Stop with Ctrl+C. Start it **before** the game when you can: the probes are then in place from the first frame.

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

## Privileges

Loading eBPF programs needs root. Everything else runs as you, without any capability:

1. Refuse to run setuid, setgid or with file capabilities. Close inherited files, clear the environment.
2. Find who called: `SUDO_UID`, `PKEXEC_UID` or `--run-as`. Without a valid user, stop.
3. Load the eBPF programs stored inside the binary. No path, option or file of yours has been opened yet.
4. Become that user: bounding set, groups, gid, uid, all capability sets, `no_new_privs`, not dumpable. Then check
   `/proc/self/status` and that root cannot be regained. Any doubt ends the program.
5. Only now read the other options, the config file, the game's files, and create reports.

The eBPF programs only observe. A test fails if one starts to use a helper that writes to a process, changes a return
value or sends a signal. Processes of other users are refused, by the program and again inside the kernel for frame
probes, memory events and process events. No network access, no telemetry.

Never install the binary setuid or with `setcap`: every local user could then observe the others.

## Compared with Windows

| Cause or signal | Linux source | State |
|---|---|---|
| Frame times | uprobes on the driver's present, EGL, GLX | covered |
| Shader compilation | driver's Vulkan pipeline creation, which DXVK and VKD3D-Proton use | replaces D3D12 PSO |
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
| Graphical interface, on-screen display, benchmark window | none | absent |

A signal that is absent is listed as inactive in every report, and is never named as a cause.

## Known limits

- **32-bit games that are already running** are not seen. Start stuttometer first, then the game.
- **Frame generation**: frames made inside the driver may not pass through the probed function. Not tested.
- **Flatpak** games may bring their own driver: start stuttometer first. Not tested.
- **Driver updated while the game runs**: the old driver code gets no probe and a message asks to restart the game.
- **GPU memory** eviction is not observed. On NVIDIA the driver offers no event for it.
- **Two displays**: the display of the game is not detected. Use `--refresh-hz` when they differ.
- **Encrypted disks and delayed writes**: requests may be charged to a kernel thread, not to the game.
- **Inside a virtual machine** the host can suspend an interrupt half way, which then looks milliseconds long and may
  be ranked first. In a VM on a loaded PC, 207 of 220 softirqs of 1 ms or more were short once the stolen time was taken out.
- **A slow read can be named twice.** A major page fault is a wait for the disk. When its disk request alone is slow
  enough, `disk_io_stall` may be ranked before `page_fault_stall`, with nearly the same confidence. Read them as one cause when
  both are listed.
- After a report the engine is silent for about 1.4 s, as on Windows. Stutters closer than that share one report.
- Live tests use a fake game and a fake driver in a VM. Real games are still to be measured, see `DESIGN.md`.

Cost, measured in a VM on a busy PC: about 7 us per frame, that is 0.04% of one core at 60 FPS.

## Build

Needs CMake 3.25 or newer, Ninja, a C++20 compiler, clang and `llvm-strip`, `bpftool`, libbpf 1.3 or newer, and libdrm
for the refresh rate. The kernel you build on must have BTF.

```bash
cmake -S . -B build-linux -G Ninja -DCMAKE_BUILD_TYPE=Release
ninja -C build-linux
```

Release binaries are built with `packaging/linux/build_release.sh` (rootless podman); the result, with an archive and
checksums, is in `dist/linux-x86_64`. They need glibc 2.35 or newer.

Do not ship a build made with the toolchain of a distribution optimized for x86-64-v3 or v4 (such as CachyOS): its start
files mark the program as requiring that CPU level, and it will not start on older processors. Check with
`readelf -n stuttometer | grep "ISA needed"`.

Who redistributes the binaries must offer the corresponding source, including that of the statically linked libraries.
`BUILD-INFO.txt` in the archive gives their versions and origin.

## Tests

```bash
ctest --test-dir build-linux -LE vm   # no root needed
ctest --test-dir build-linux -L vm    # live, in a virtual machine: needs qemu and access to /dev/kvm
```

A live test that ctest lists as **Skipped** proves nothing: the host took more than 10% of the VM's CPU time and the run must
be repeated on a quieter PC. It is neither a pass nor a failure. The output says `INVALID: host overloaded`.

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
| `faults` | missing kernel function, full ring buffer, full disk |
| `soak` | memory and descriptors; `CAPTURE_REPEAT=10 VM_LIMIT=800 tests/linux/vm/capture/run_capture_test.sh build-linux soak` runs 10 minutes |

`run_capture_test.sh build-linux cost` prints a cost table and judges nothing.

More: [DESIGN.md](DESIGN.md) for how it works and why, [upstream-notes.md](upstream-notes.md) for findings about the shared code.
