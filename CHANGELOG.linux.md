# Changes of the Linux version

One entry for every release of this fork, newest first. The first part of a version is that of the
[original](https://github.com/xdr0p/stuttometer), the number after `-linux.` counts the releases of the fork.
`packaging/linux/release.sh` refuses a version without an entry here, and the entry becomes the text of the release.

## 0.16.2-linux.7

- **Disk**: what the game itself read or waited for is named first only when it fell into the slow frame, and for a good part of it. Before, waits that
  had ended up to 230 ms earlier, or began when the frame was over, could be named as the cause. They are still listed, at the end, with a remark.
- **GPU**: it is no longer named beside a wait for the disk that covers half of the slow frame.

## 0.16.2-linux.6

- **An icon** of its own for the launcher, in the menu and in its window: frames on time, and one that comes late.
- `0.16.2-linux.5` was not published: its window showed no icon until the next login.

## 0.16.2-linux.4

Frames without touching the game, for NVIDIA cards, and causes that blame the disk less often without a reason. The three ways to see frames
were compared with MangoHud on a real game, one minute each: 8150, 8563 and 8548 frames, the same numbers as MangoHud's.

- **`--frame-source kernel`**: frame times from the requests that NVIDIA's driver makes to the kernel. No probe, no library, nothing to prepare in
  Steam. Shader compilation is not seen. It is new, and works with NVIDIA only. No vendor guarantees that an anti-cheat accepts it.
- **Launcher**: the same choice of three. It also says when the game was never seen or its frames were missing, instead of "No stutters",
  says when the game has closed, repeats a failed check, and remembers the choices for each game. The disclaimer has a new text and is asked again.
- **Disk**: slow requests of other programs are named first only when a thread of the game waited for the disk. Before, writes in the background were
  often blamed for a stutter that they had nothing to do with.
- **Anti-cheat check**: a game looked at in the instant of its start could pass, when only its Steam number tells that it has VAC. Seen on Linux 7.4.
  A Steam game moved elsewhere with a symbolic link passed too, and `--check-game` now looks beside the folder, as `--check-pid` did.
- **Causes**: one that still goes on when the report is made is no longer lost. Short waits before the slow frame, and 1 ms of thermal throttling,
  no longer exclude the GPU. With MangoHud, 5 to 10 ms without a CPU are no longer blamed on the GPU.
- **Messages**: `--target-pid` of a process that is not there, or that ends, is said. A capture without any source of frames ends with an error. `-r` hides
  names in messages about wrong options, as `--redact` does. A session file started with `--redact` refuses reports that are not redacted.
- **`install.sh`** leaves no half file when it is interrupted.

## 0.16.2-linux.3

Corrections for kernels other than the one the release was built on. Updating is recommended to everybody.

- **Waits for the disk are recognized on every kernel.** The capture looked for one bit of the kernel's data where the kernel of the build
  has it. Where that bit is elsewhere, stutters made of many quick disk requests could be blamed on the GPU. Seen on 6.12 and 6.18
  with a program built on 7.3.
- **Process events work before Linux 6.16.** The program that observes the start and the end of processes was refused by those kernels:
  `--self-check` ended with "capture is not possible or incomplete", and a capture went on without these events.
- **Linux 6.6.0 to 6.6.34 and 6.7.0 to 6.9.4** let a probe see only the main thread of a game, so often no frame at all. The fault is in the
  kernel, fixed in 6.6.35 and 6.9.5. `--self-check` and the "No frames seen" message now say so.
- **Tested** on 6.6.166 and 6.12.123 too, besides 6.18 and 7.3. On 6.6 a short stutter on a disk that is already busy may be blamed on
  the CPU or on interrupts.

## 0.16.2-linux.2

The graphical launcher is now in the archive. The capture is the same as in `0.16.2-linux.1`.

- **Launcher**: `install.sh` installs it with an entry in the menu, which also works when `~/.local/bin` is not in `PATH`. It uses the
  Qt of your system, 6.8 or newer: tried on Debian 13, Ubuntu 26.04 and CachyOS (Arch). Where it does not start, as on Debian 12 and
  Ubuntu 24.04, whose Qt is too old, the script leaves it out, says why, and installs the rest.
- **A launcher that you built and copied** to `~/.local/bin` is not replaced: move it away first, then run `install.sh`.
- **`install.sh`** creates its folders so that only you can change them, and names those that others can change: the launcher refuses
  to start a capture from there.
- **`stuttometer-launcher --version`** prints the version.

## 0.16.2-linux.1

First release for Linux: the command line program of Stuttometer 0.16.2 with a capture backend made with eBPF. Detection
and diagnosis are the same code as on Windows.

- **Frames** from the present function of the graphics driver: Vulkan, DXVK, VKD3D-Proton, EGL and GLX.
- **Causes**: shader compilation, disk, page faults and memory allocation, CPU contention, interrupts, memory pressure, ALSA
  underruns; the GPU by exclusion. A signal that Linux does not offer is listed as inactive in every report.
- **Anti-cheat**: a game in which one is recognized, or that cannot be checked, gets no probe, and no option changes that. The
  check is repeated while the capture runs. `--check-game` and `--check-pid` print the verdict without root. The
  recognition is incomplete: read the notice at the start of the README.
- **No probe at all** with `--frame-source mangohud`: frame times from the log of MangoHud, causes from the kernel. Shader
  compilation is not seen in this mode.
- **Privileges**: root only to load the eBPF programs, then the program runs as you without any capability.
- **Windows games** are found by the name of their `.exe`, also when they rename their main thread.
- **Reports** have the schema of the Windows version. `--redact` hides Linux paths, user names and process ids.
- **Archive** for any x86-64 processor with glibc 2.35 or newer. `install.sh` installs it in `~/.local` without root.
- **Launcher**: a window that lists the Steam games, shows the anti-cheat verdict and starts a capture. It uses the Qt of your
  system, so it is built from the sources and is not in this archive.

Needs Linux 6.6 or newer with BTF. Known limits are listed in the README.
