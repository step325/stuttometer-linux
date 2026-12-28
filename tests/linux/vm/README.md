# Linux VM test bench

Runs commands as root inside a throwaway QEMU/KVM guest booted with the host kernel, so
that the eBPF capture (tracepoints, uprobes) can be tested without root on the host.

```sh
tests/linux/vm/run_in_vm.sh --payload <dir> [--out <dir>] -- <command> [args...]
tests/linux/vm/smoke/run_smoke.sh            # end to end: fake game plus libbpf probe (~15 s)
tests/linux/vm/test_run_in_vm.sh             # harness tests (exit codes, panic, parallel)
make -C tests/linux/fixtures/fake_game test  # fake game unit tests, no VM, no root
```

## Requirements

`qemu-system-x86_64`, a writable `/dev/kvm`, a readable kernel image (default
`/usr/lib/modules/$(uname -r)/vmlinuz`; for another kernel set `VM_KERNEL`, and `VM_MODULES` to its
modules directory; `tests/linux/ci/fetch_kernel.sh DIR oldest` unpacks a 6.6 and prints both, on a system with `dpkg-deb`), `cpio`, `mke2fs`, `setpriv`, `ldd`. The kernel needs ext4, tmpfs, devtmpfs, virtio PCI/block/console and the
8250 serial console built in (no modules are loaded in the guest). The smoke test also
needs `clang`, `bpftool`, libbpf, kernel BTF and `python3`.

## How it works

- Root filesystem: an uncompressed initramfs built for each run from host binaries (bash,
  coreutils, a few tools) and the libraries `ldd` reports. No images are kept.
- Payload: copied into the initramfs, then onto a tmpfs mounted at `/payload` (uprobes
  attach to inodes there). It is the working directory of the command. Libraries needed by
  any ELF file in the payload are copied from the host automatically; directories of the
  payload that hold `*.so*` files are put in `LD_LIBRARY_PATH`. To use a host tool that is
  not in the guest (for example `bpftool`), copy it into the payload.
- `/scratch`: an empty 1 GiB ext4 virtio disk (`VM_SCRATCH`), for real block I/O.
- Output: stdout and stderr come back through two virtio serial ports, printed when the
  guest ends (not streamed). Files written to `/out` (`VM_OUT`, tmpfs, 256 MiB) are packed
  as a tar on a raw virtio disk and unpacked into `--out`. Only regular files and
  directories are sent back.
- Mounted: `/proc`, `/sys`, `/dev`, tracefs, debugfs, bpffs, cgroup2, `/tmp`.
- Options: `--mem` (MB, default 1536), `--cpus` (default 4), `--timeout` (seconds,
  default 60, boot included), `--cpu` (QEMU CPU model, default `host`; `Nehalem` has no AVX),
  `--rootfs-from DIR` (take tools, C library and loader from an unpacked distribution, for
  example `podman export`, instead of the host). A host whose packages are built for x86-64-v3
  or v4 needs `--rootfs-from` with an older `--cpu`: its own tools cannot run there.
- Exit code: that of the command; 124 on timeout; 125 on a harness failure, guest panic or
  hang (the last console lines are printed to stderr); 2 on wrong usage.

## Fake game

`make -C tests/linux/fixtures/fake_game OUT=<dir>` builds `fake_game` and three fake
libraries with the SONAMEs `libvulkan.so.1`, `libEGL.so.1`, `libGL.so.1`, plus the fake driver
`libfake_icd.so` and the tool `fake_vkprobe`.

```sh
./fake_game --api vulkan|egl|glx --fps 60 --duration-s 3 --present-us 2000 --threads \
    --stall TYPE@AT_MS:VALUE[:name=N] --scenario FILE --disk-dir DIR --wait-stop --out t.json \
    --present-via export|procaddr|mixed
```

| Stall | VALUE | Extra options |
| --- | --- | --- |
| `stall-sleep` | ms asleep | none |
| `stall-cpu` | ms of contention | `threads=N`, `cpu=N` (pin), `rt=1` (SCHED_FIFO hogs, root) |
| `stall-disk` | MB written and read (`O_DIRECT` if possible) | none |
| `stall-pagefault` | MB touched | `major=1` (file backed, evicted first) |
| `stall-alloc` | MB mapped and filled | none |
| `stall-pipeline` | ms of CPU in pipeline creation (Vulkan) | `compute=1`, `worker=1` (render thread waits), `export=1` (call the export) |

A stall runs at the start of a frame, before the present: one shorter than the frame period
is absorbed by the pacing. `--wait-stop` raises `SIGSTOP` before the first frame, so that a
tracer can attach and send `SIGCONT`. The truth JSON holds `CLOCK_MONOTONIC` timestamps
around every present and the measured interval, CPU time and faults of every stall.

## Fake Vulkan driver

Real games do not cross the loader export: `vkGetDeviceProcAddr` hands them a driver function
with no symbol. `libfake_icd.so` holds such functions (hidden and stripped) for present and
pipeline creation. The fake `libvulkan.so.1` returns them from `vkGetDeviceProcAddr` and also
exports trampolines into them, so a call through an export crosses two probe points on one
thread. The present trampoline is a tail jump (same stack pointer in the driver), the
pipeline ones are real calls (lower stack pointer).

- `--present-via`: `export` (default), `procaddr` (driver pointer), `mixed` (even frames
  export, odd frames pointer). Each frame of the truth JSON has a `via` field.
- `stall-pipeline` uses the driver pointer unless `export=1`.
- `vkGetDeviceProcAddr` is called after `--wait-stop` resumes, so an attached tracer sees it.
- `./fake_vkprobe` prints `<name> 0x<file offset> <path>` for the three driver functions.

```sh
./fake_game --present-via mixed --stall stall-pipeline@500:50:worker=1 --out t.json
./fake_vkprobe    # vkQueuePresentKHR 0x1180 /payload/libfake_icd.so (offsets vary by build)
```

## Smoke test

One VM, five traced games: `export` (stall, faults, sched_switch), `procaddr` (probe at the
driver offset), `mixed` (export and driver probes together), `egl`, `glx`. The outermost
call of a thread is recognised by the stack pointer (`smoke/smoke.bpf.c`).
`SMOKE_BREAK=procaddr|mixed|egl|glx` breaks that probe and must make the run fail;
`SMOKE_INJECT_MS=40` breaks the stall check.

## Regression tests of the BPF programs

`regress/run_regress_test.sh BUILD_DIR threads|disk` loads one compiled object without the rest of the
program and looks inside its tables: entries left by ended threads or merged requests, reused ids, losses
counted. The disk case runs with the schedulers `none`, `mq-deadline` and `bfq`. In CTest: `vm_regress_*`.

## Launcher

`capture/run_capture_test.sh BUILD_DIR launcher` (in CTest: `vm_launcher`, only when Qt 6 was found) runs the real window
as a normal user, with the `offscreen` platform of Qt, on a Steam library with three fake games. QtTest clicks in it
(`launcher/e2e_launcher.cpp`); the window starts the real `stuttometer`, which becomes root and then the user again. A
setuid stand-in (`launcher/pkexec.c`) takes the place of `/usr/bin/pkexec`: the question for the password is not tested.
`CAPTURE_OUT=DIR` keeps images of the window and the messages of every capture in `DIR/launcher`.

## Known limits (the guest is not the real PC)

- No GPU, no display, no audio, no network: no DRM, vblank or driver events.
- Virtual CPUs share the host: durations and scheduling jitter depend on host load. Stalls
  that reach the disk (`stall-disk`, `major=1`) can vary widely.
- Disks are virtio devices backed by files with `cache=unsafe`: not NVMe latencies.
- No kernel modules, no systemd, no desktop session, root only (permission failures of an
  unprivileged user are not exercised).
- Major page faults need `--disk-dir "$VM_SCRATCH"`: on tmpfs pages cannot be evicted.
- `run_in_vm.sh` killed with `SIGKILL` takes its qemu with it but leaves its temporary
  directory in `$TMPDIR`.
- `ldd` runs on the payload binaries on the host: only use payloads you built.
