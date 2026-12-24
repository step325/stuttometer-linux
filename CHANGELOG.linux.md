# Changes of the Linux version

One entry for every release of this fork, newest first. The first part of a version is that of the
[original](https://github.com/xdr0p/stuttometer), the number after `-linux.` counts the releases of the fork.
`packaging/linux/release.sh` refuses a version without an entry here, and the entry becomes the text of the release.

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
