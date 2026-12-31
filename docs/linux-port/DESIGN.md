# Stuttometer Linux: capture backend design

Status, 2026-12-24: stages 1 to 6 of section 7.3 are implemented and tested in a VM. Stage 7, the real PC, is open.
Added later: the anti-cheat check (2.7) and frames without probes (2.8).
Section 10 lists where the code differs from the first version of this design; the sections below are updated.
Statements marked **[V]** were verified (evidence in sections 9 and 10), **[N]** were not.

Reference system: kernel 7.3.10-1-cachyos x86_64, libbpf 1.8, clang 23.1.7, NVIDIA open module 620.85.02,
Ryzen 7800X3D, Wayland desktop, Steam with pressure-vessel.

## 0. Summary and corrections to the starting decisions

The engine (`TriggerEngine`, `FlightRecorder`, correlator, reporters) keeps its logic. A Linux
`EtwSessionManager` with the same public surface feeds it `EtwEventRecord`s built from small BPF programs.

Three points of the starting decisions change, with evidence:

| # | Starting decision | Finding | Consequence |
|---|---|---|---|
| 2 | Uprobe the exported `vkQueuePresentKHR` of the mapped libvulkan | **Wrong for most games.** `vkGetDeviceProcAddr` returns the driver's internal function and skips the loader export. `vkcube`, 60 frames: 0 hits on the export, 60 in the driver **[V]**. DXVK and Proton's `win32u.so` use `vkGetDeviceProcAddr` too **[V]** | Probe the function inside the driver (section 2.3); keep the export as one more probe point |
| 4 | Keep the capabilities needed for later attaches | **None are needed.** With uid 1000, empty capability sets and `no_new_privs`, tracepoints, fentry and uprobes still attach through the program descriptors **[V]** | Privileges go to zero before any untrusted input is read |
| 4 | (implied) the kernel protects other users' processes | `uprobe_multi` does **not** check who owns the target PID **[V]** | We must refuse targets that belong to another user |

## 1. Event mapping

### 1.1 Rules

- `qpc_timestamp` = completion time, `CLOCK_MONOTONIC` ns (`bpf_ktime_get_ns`), frequency 1e9.
- `duration_us` = kernel nanoseconds / 1000, saturated at the existing caps (10 s, disk 3 s).
- `cpu_index` = CPU, saturated at 255. `opcode` and `event_id` keep the Windows values, so NDJSON replay
  tools keep working.
- **No kernel address ever leaves the BPF side.** Windows puts driver addresses in `routine_addr`, and the
  report prints them. Here that would leak KASLR into a file users share. We use tokens (1.3).

### 1.2 Table

| Category | Windows source | Linux source | Record fields | State |
|---|---|---|---|---|
| `DXGI` (1) | DXGI 42/43, 55/56 | uprobe + uretprobe on the driver's present, loader export, `eglSwapBuffers`, `glXSwapBuffers` | id 43, op 2; `duration_us` = return-to-return interval from `calculate_effective_present_duration`; `aux` 0; `dxgi_present` = sentinel `{0xFFFFFFFF, 0xFFFFFFFF}`; lane USER; then `on_dxgi_present` | Covered. Without probes: requests to the NVIDIA kernel driver (2.9), or rows of the MangoHud log (2.8), same record with tid 0 and CPU 255 |
| `AUDIO` (2) | Audio GlitchDetection | `fexit/snd_pcm:snd_pcm_update_hw_ptr0`, return `-EPIPE` and state XRUN, playback only | id and `aux` 48 ("Device Starved"), flag `AUDIO_BUFFER_UNDERRUN`, `glitch_count` 1, pid = PCM owner (normally the sound server); then `on_audio_glitch` | Covered at ALSA level. Underruns inside the PipeWire graph are not visible |
| `DPC` (3) | PerfInfo DPC | `tp_btf/softirq_entry`, `softirq_exit` | op 68; `routine_addr` = `aux` = token(softirq, vector) | Substituted |
| `ISR` (4) | PerfInfo ISR | `tp_btf/irq_handler_entry`, `irq_handler_exit` | op 67; token(irq, number), name from `irqaction->name` | Covered. Local APIC timer and IPIs do not pass here |
| `DISK` (5) | DiskIo init/complete | `tp_btf/block_io_start` (submitter), `block_rq_issue` (fallback), `block_rq_complete` | op 10/11; `file_key` = token(dev, sector); `aux` = bytes; pid/tid of the submitter; `DISK_IS_WRITE` | Covered. Through dm-crypt or writeback the submitter is a kworker |
| `CSWITCH` (6) | Thread CSwitch | `tp_btf/sched_switch`, `sched_wakeup` | op 36; see 1.4 | Covered, with more detail than the original |
| `PROFILE` (7) | sampled profile | none | none | Absent (off by default upstream too) |
| `DXGKRNL_MMIOFLIP` (8), `VSYNCDPC` (9), `PRESENT` (21) | DxgKrnl | none usable: flips belong to the compositor, not to the game | none | Absent: `user_dxgkrnl_active = false`; no `KERNEL_FRAME_STALL` trigger |
| `DWM_GLITCH` (10) | DWM schedule glitch | no compositor event known to be equivalent | none | Absent: `user_dwm_active = false` |
| `PAGE_FAULT` (11) | hard fault | `fentry` + `fexit` on `handle_mm_fault`, `VM_FAULT_MAJOR` | op 32; `file_key` = token(dev, inode); `aux` = 4096 (minimum known size) | Covered, target only |
| `THERMAL_THROTTLE` (12) | Processor-Power 37 | Intel: delta of `thermal_throttle/*_throttle_total_time_ms`, sampled each second. Generic: `tp_btf/thermal_zone_trip` | id 37; `aux` = seconds, rounded up; `cpu_index` | Partial. **Absent on this PC**: no `thermal_throttle`, no thermal zone **[V]**. Active only if a source exists |
| `ANTIMALWARE_SCAN` (13) | Defender | no comparable resident scanner by default | none | Absent: `user_antimalware_active = false`. Path resolver returns false |
| `D3D12_PSO_CREATE` (14) | D3D12 PSO | uprobes on the driver's `vkCreateGraphicsPipelines` and `vkCreateComputePipelines` | id 64 or 158; `D3D12_GRAPHICS_PSO` or `D3D12_COMPUTE_PSO`; `aux` 0 | Substituted: covers DXVK, VKD3D-Proton and native Vulkan. **Absent without probes** (2.8) |
| `DXGKRNL_VRAM_PAGING` (15) | VidMm demotion | amdgpu: `tp_btf/amdgpu_bo_move`, VRAM to GTT. NVIDIA: nothing | `aux` = bytes, `VRAM_DEMOTED_COMMITMENT` | AMD: later stage. **NVIDIA: absent.** The module's tracepoints are errors, notices and telemetry **[V]**; NVML gives usage, not eviction |
| `MEM_VIRTUAL_ALLOC` (16) | VirtualAlloc | bursts of anonymous fault-in, see 1.5 | op 98; `aux` = bytes; `duration_us` = time in faults; `routine_addr` 0; `MEM_ALLOC_COMMIT` | Substituted |
| `MEM_WORKING_SET_TRIM` (17) | working set out-swap | growth of `VmSwap` in `/proc/<pid>/status`, sampled every 100 ms | id 5; `aux` = bytes; `duration_us` 0; `MEM_WS_TRIM_OUTSWAP` | Substituted |
| `MEM_PHYSICAL_ALLOC` (18) | MDL / contiguous | direct reclaim (`mm_vmscan_direct_reclaim_begin/end`), direct compaction (`try_to_compact_pages`) | id 10 or 11; `aux` = bytes reclaimed or requested; `MEM_PHYSICAL_CONTIGUOUS` | Substituted, target only |
| `PROCESS` (19) | Kernel-Process | `tp_btf/sched_process_exec`, `task_rename`, `sched_process_exit` | id 1/2; NDJSON only; calls `on_process_launched`, `on_process_terminated` | Covered |
| SMI | inference by exclusion | same inference; `hwlat`/`osnoise` are intrusive tracers and are not used | none | Unchanged |

Not used on purpose: **PSI** (a system-wide average with no thread or cause; the BPF events are more precise)
and **`cpu_frequency`** (with `amd-pstate-epp` the hardware chooses frequencies by itself).

### 1.3 Routine tokens

`token = 0x5354 << 48 | kind << 40 | id`. A registry maps a token to a printable name: `softirq/NET_RX`,
`irq/129 nvidia`. IRQ names come from the kernel, are cut at 15 bytes and stripped of control characters.
`load_kernel_modules()` (core agent) appends the registry to its table, each name followed by an empty gap entry.
After the privilege drop, `/proc/kallsyms` hides its addresses, so that table would otherwise be empty.

### 1.4 Context switches

One kernel event per resumption that lasted at least `min_sched_ns`, carrying off-CPU time and runqueue wait.
The translator emits up to two records (and one `DISK` record when the thread slept in I/O, see 1.8):

1. Sleep part, `CSWITCH_VOLUNTARY`, timestamp = wakeup. Feeds the "voluntary wait" signal (S3).
2. Runqueue part, no voluntary flag, timestamp = resumption, when it is at least 200 us.

The original cannot separate them: a thread that sleeps, wakes and then waits 20 ms for a busy CPU looks
voluntary there. Here the wait becomes `context_switch_interference`, which is the right cause.

`prev_pid`/`prev_tid` name the thread that ran just before; if that was idle, the one that displaced ours.
`CSWITCH_OUT_VOLUNTARY` stays truthful. When a record says that another target thread was preempted, the BPF
side always reports that thread's own resumption: otherwise the correlator would read a missing record as
"preempted and never resumed" and invent a cause.

### 1.5 Allocation bursts

On Windows a large `VirtualAlloc(MEM_COMMIT)` is itself the signal, and the correlator scores it **by size
only**. A large `mmap` on Linux costs almost nothing until it is touched: reporting it would produce false causes.
We measure RSS growth across the target's page faults. BPF emits 4 MiB chunks; the translator merges chunks
of one thread less than 10 ms apart and emits a record only if the time spent in faults is at least 1 ms.
Prototype: 64 MiB written, 64 MiB measured **[V]**. The resident size is taken at the entry of every fault, so a
burst that follows a large `munmap` is not hidden by the older, higher value.

### 1.6 `ProviderContext` and its side effect

`make_etw_config` gets one guarded line that switches off what the platform lacks; otherwise `main.cpp`
prints "failed to enable" for providers that cannot exist.

`software_coverage()` averaged five providers, two of which (DWM, VRAM) are absent here. Coverage would be at
most 0.6, so GPU-stall confidence would always be multiplied by 0.8, and state transitions could fall below the
0.60 policy gate and be reported as stutters. `ProviderContext` therefore has two more fields,
`user_dwm_supported` and `user_vram_paging_supported`, true by default: only Linux sets them to false, and only
then are the two providers left out of the average. Windows results do not change.

A third field, `user_d3d12_supported`, is false when the frames come from the MangoHud log or from the kernel. Pipelines were never part of the
average, so it changes no confidence: it makes `localize_report()` add a sentence to the two causes that are named by
exclusion, and sets `environment.frame_source` in the JSON.

### 1.7 Windows wording in reports

The correlator writes `ntoskrnl.exe`, `storport.sys`, `audiodg.exe`, "DXGI Present", and `pid = 4` for the
system. To keep upstream code and tests unchanged, `localize_report(DiagnosticReport&)` runs after
`correlate()` and rewrites `driver_module`, fixed phrases and `attribution_pid` (4 becomes 0) from one table.
Hypothesis names, event types and all other codes are schema and never change.

The reporter itself prints the same text on every platform. `print_report_summary()` runs it into a buffer and
translates labels and codes line by line. Messages of `main.cpp` and `cli_parser.cpp` go through `platform_text()`, where the
Windows sentence is the key: a sentence that upstream changes shows up untranslated, never wrong. The only addition to the
JSON is `environment.capture_platform`. `test_report_text` runs the real correlator over every hypothesis, and the
live cases search all files they produce for the words in `tests/linux/windows_words.txt`.

### 1.8 Episodes

A cause often reaches us in pieces that are each too short to be judged. The Linux scheduler splits a busy CPU into
slices of roughly 2.4 to 4.8 ms, below the 5 ms that the correlator wants for one record; a stream of short reads or
major faults behaves the same way. The system translator adds up events of one thread that are close together and
emits one record per episode. Tables are fixed (64 entries per kind), and `flush_episodes()` runs at every drain.

| Kind | Longest gap inside an episode |
|---|---|
| anonymous memory growth | 10 ms |
| major faults | 2 ms |
| I/O sleep of the thread (`prev->in_iowait`), as `DISK`, id 1, op 10, `aux` 0 | 6 ms: the thread may queue for a CPU between two reads |
| preemption | 6 ms |

An episode never spans more than 100 ms. An I/O sleep inside a major fault belongs to the
fault and is taken out of the I/O episode, otherwise one wait would be reported as two causes. The thread-level `DISK` record sees reads that the block layer completes
too quickly, or on behalf of a kworker, to be blamed on the game. Its size is unknown, and the report says so.

Kernel-side thresholds: softirq, hardirq, faults and memory stalls 20 us; I/O sleep 50 us; pipelines 100 us;
scheduling and block I/O 1 ms.

### 1.9 Which disk activity may be the cause

The correlator scores a slow request without asking whose it is. On Linux the page cache is written back by kernel workers, with
requests that last 100 to 1000 ms by design while nobody waits: on a real game they were the first cause of 13 reports of 78, at 0.80 to 0.85.
So on Linux a request of another process may be the cause only if the I/O sleeps (`DISK`, id 1) of one thread of the target add up,
inside the slow frame, to at least half of it or to the threshold of a slow request (20 ms). The sum matters: asking for a single long sleep made
`disk_busy` fail on GitHub, since a read from a busy disk is many sleeps of 10 to 15 ms with waits for a CPU between them. Otherwise requests of others are left out when the game has its
own; when it has none, the hypothesis comes last, at 0.30 at most, with a sentence that says why. Without the scheduler events nothing is known
about waits, and the old rule holds. Replayed on the same capture, 6 of the 13 remain, all with such a wait.

Requests and waits of the target itself are held to the same measure: one thread's waits, or a single request, must cover half of the slow frame
or 20 ms of it. In another capture (47 reports) they were the first cause although they had ended up to 230 ms before the frame, had begun
after it, or covered 4 ms of 21. Such a hypothesis comes last too, at 0.30 at most, with its own sentence. Records that do not touch the frame are
left out of the evidence when others do. When the disk covers half of the frame, the GPU is not named: it is a cause by exclusion. Judder
episodes and triggers without a duration keep the old rule for the target's own records, because there is no single slow frame.

Not covered: a sleep that the kernel does not mark as I/O (`in_iowait`), such as a wait for a btrfs transaction.

## 2. Architecture

```
 root phase                          user phase (uid = invoking user, no capabilities)
 ----------                          -------------------------------------------------
 load BPF objects  --- fds --->      supervisor thread: maps -> ELF -> uprobe links (TargetBinder)
 create 3 rings                      frames consumer:  stt_frames -> translate -> TriggerEngine
 drop everything                     system consumer:  stt_system -> translate -> FlightRecorder
                                     same supervisor thread, every 100 ms: VmSwap, thermal, notices
                                     main loop: main.cpp, shared with Windows
```

### 2.1 BPF objects (`bpf/`)

| File | Programs | Ring |
|---|---|---|
| `frames.bpf.c` | present, pipeline, `vkGetDeviceProcAddr`: enter + leave | frames |
| `process.bpf.c` | exec, rename, exit | process |
| `audio.bpf.c` | PCM underrun (module BTF, optional) | frames |
| `sched.bpf.c` | switch, wakeup, thread exit | system |
| `irq.bpf.c` | softirq and hardirq | system |
| `block.bpf.c` | start, issue, merge, complete | system |
| `memory.bpf.c` | faults, bursts, reclaim, compaction | system |

They are separate objects so that one subsystem can fail to load and the rest still work. `stt_cfg`,
`stt_counters` and the rings are created once and shared with `bpf_map__reuse_fd`. All programs use BTF
tracepoints, fentry/fexit or `uprobe.multi`: none needs tracefs (root only). Minimum kernel: 6.6, for
`uprobe.multi`. Tested on 6.6.166, 6.12.123, 6.18 and 7.3 **[V]**. From 6.6.0 to 6.6.34 its filter by process lets only the main
thread through: no frame of the fake game was seen on 6.6.0, 6.6.10 and 6.6.30, all of them on 6.6.35 **[V]**. By the versions of the
fix (46ba0e49b642) 6.7.0 to 6.9.4 are affected too **[N]**. Attaching without the filter would put the probe into other processes, so the
program only warns.

Three rings: frames 1 MiB, system 8 MiB, process 64 KiB, so that a storm of one kind cannot drop the others. Any local
user can rename a process millions of times per second: when process events shared the frames ring, such a storm hid all 1854 frames of a
capture **[V]**. They now have their own ring, are filtered in the kernel by owner and by the start of the wanted name,
and are limited to 256 per 100 ms; the exit of the target always passes.

`stt_owner_uid` is a constant of the frames, memory and process objects, set before loading and read-only afterwards. Its default
matches nobody. Tables that only the programs use are created with `BPF_F_WRONLY`, set by the loader (`bpf_tables.cpp`):
user space cannot read them, which matters for `requests`, whose entries are found by kernel address. `--self-check`
tries to read each one and fails if it can. The regression tests of single objects load them without the flag, to look inside.

### 2.2 Event format

`struct stt_event` in `bpf/stt_abi.h`, 72 bytes, fixed: timestamp, duration, two 64-bit and two 32-bit
fields, pid, tid, cpu, kind, flags, 16-byte name. The consumer accepts only events of exactly this size
and known kind. A `static_assert` pins size and offsets on the C++ side.

### 2.3 Finding the present function

Probe points, all active together:

1. **Driver function (main).** `stuttometer-vkprobe`, a separate program running as the user, creates a
   Vulkan device on each GPU, asks `vkGetDeviceProcAddr` for present and pipeline creation, and prints
   file and offset. Works on games that are already running. The offset was identical in 12 combinations of
   API version, extensions and application name **[V]**.
   NVIDIA has two answers: `libnvidia-glcore.so` when the process can reach an X server (Proton games), otherwise
   `libnvidia-eglcore.so` **[V]**. The helper therefore runs twice, without and with the display variables, and
   the results are merged.
2. **Discovery from the game.** Probes on the loader's `vkGetDeviceProcAddr` report the address the game
   receives; `/proc/<pid>/maps` turns it into file and offset. Needs us attached before device creation.
   Covers layers, unusual drivers and 32-bit games.
3. **Exports.** `vkQueuePresentKHR`, `eglSwapBuffers`, `glXSwapBuffers` from `.dynsym`. Expected to be enough for
   OpenGL, where glvnd exports the functions applications call; tried with the fake game only **[V]**. Libraries
   are recognised by SONAME, not by file name.
4. **Wine fallback.** `win32u_vkQueuePresentKHR` in Proton's `win32u.so`, from `.symtab`; present in the
   three Proton builds installed here **[V]**.

**No double counting.** One present can cross several points on the same thread. The BPF side reports only
the outermost call, recognised by its stack pointer. Prototype: 100 presents, half through the export and
half direct, 100 events **[V]**.

**One API per process.** With Zink or similar layers GL and Vulkan presents may happen on different threads. The
translator lets one API feed the engine (Vulkan wins over EGL and GLX); the other goes to NDJSON only.

**Safety of offsets.** A probe in the middle of an instruction could crash the game. An offset is used only if it
comes from the same file: opened through `/proc/<pid>/root/<path>`, `fstat` device and inode equal to those
seen by the helper, inode equal to the one in `maps`, offset inside an executable `PT_LOAD`. Offsets are
never stored on disk or shipped in a table. Two traps:

- On btrfs the device number in `maps` differs from `st_dev` (`00:23`, that is 35, against 39 here **[V]**):
  compare `fstat` with `fstat`, never with the `maps` device.
- After a driver update a running game maps a "(deleted)" file: refuse, and ask to restart the game.

The file is attached by descriptor (`/proc/self/fd/N`), so it cannot be swapped after the checks.

In pressure-vessel the overrides are symlinks to `/run/host/usr/lib/...` **[V]**, that is the host's own driver
files, so the helper's result should hold inside the container. A target in another user and mount namespace
was traced correctly in the VM **[V]**. A real Steam game was tried once **[V]**: a Unity game on Proton with DXVK,
NVIDIA 620 driver, inside pressure-vessel; 3 probes, 90 reports in 171 s, no event lost. Its frame count was not compared
with another tool **[N]**. The first try found nothing: Unity names its main thread, which replaces the process name
(`Unity Main Thre`), and the search used that name. For a Windows program the name is now the one in `argv[0]`.

### 2.4 Binding to a target

`set_target_pid()` is called by the main loop on every turn; it only stores the PID and wakes the binder when it changes.

- Bind: open a pidfd, check the owner, check for an anti-cheat (2.7), write `target_tgid`, scan `maps` every 250 ms until a
  graphics library appears, then every 2 s for libraries loaded later.
- Unbind on exit event, pidfd, or new PID. Attaching to a killed process not yet reaped succeeds without error
  **[V]**, so liveness comes from the pidfd and never from the attach result.
- Waiting for a name: `ProcessWatcher` (`/proc`) decides. Wine sets the process name after exec, hence
  `task_rename`. While waiting nothing is observed: the filter names a PID that cannot exist, and it is written
  before the first program is attached. An empty filter would mean "every process".
- The supervisor prints which process it watches and with how many probes. After 10 s without a frame it says so
  once, with the likely causes: no graphics library, driver updated under the game, 32-bit game already running,
  paused, Flatpak driver.
- No target (monitor-all) does not exist on Linux: `main.cpp` ends with exit code 2. A uprobe for every process would reach games
  that nobody checked, some of them started after the probe. The binder has no code for it, and `attach_call()` refuses
  a pid that is not positive. The compositor is treated as DWM: `refresh_dwm_pid()` looks for `kwin_wayland`, `gnome-shell`, `sway`, `Hyprland`, `gamescope`.

### 2.5 Consumers, flush, loss

BPF submits without wakeups; each consumer drains its ring every 5 ms or when its eventfd fires.

- Watermark: take the time, drain the ring until empty, then publish that time minus 1 ms.
  `last_processed_qpc()` is the lower of the two rings. `flush_buffers()` fires the eventfds, so a snapshot
  should wait a few milliseconds and not the whole 30 ms budget.
- `events_lost()` = per-CPU counters of failed reservations. Overflow test: 86,893 of 100,000 events
  counted as lost, no crash **[V]**. `buffers_lost()` = 0.
- `unpaired_evictions()` and `insertion_failures()` = BPF table counters plus the translator's caches.
- `is_user_session_active()` = frames ring; `is_kernel_session_active()` = system ring. The existing
  degraded modes keep their meaning.

The hot path in the consumers follows `AGENTS.md`: no allocation, no locks, `noexcept`.

### 2.6 Cost

Measured in the VM, which is not a clean benchmark **[V]**. First the programs alone, host load average 40 to 67:

| Path | Cost |
|---|---|
| `sched_switch` program | about 290 ns |
| `sched_wakeup` | about 340 ns |
| softirq entry + exit | about 400 ns |
| `handle_mm_fault` enter + leave | about 180 ns |
| Load of the objects | 150 to 290 ms, once |

Then the same game with and without the whole capture, five runs each in turn, 500 FPS, a present that does nothing, host
load average 20 to 25 (`run_capture_test.sh BUILD cost`). Medians:

| | Without | With | Spread without |
|---|---|---|---|
| present, median | 160 ns | 6,730 ns | 11 ns |
| present, 99th percentile | 310 ns | 12,940 ns | 140 ns |
| two context switches (pipe ping-pong on one CPU) | 6,155 ns | 6,039 ns | 887 ns |
| CPU of the game, about 5 s | 20 ms | 40 ms | 1 ms |

So a frame costs about 7 us: 0.04% of one core at 60 FPS, 0.35% at 500. The cost on a context switch is below the noise of this
measurement, which therefore only says that it is under about 1 us for two. Not measured on real hardware **[N]**.

### 2.7 The anti-cheat guard

Rule: **no probe is ever placed in a process that was not cleared first, and nothing can switch that off.** It is enforced in
`TargetBinder`, the only caller of the attach function: a binder without a guard can follow a process but not probe it.

`inspect_game_process()` (`src/linux/anticheat/`) runs without privileges and collects evidence of three kinds:

| Evidence | From | Finds |
|---|---|---|
| file | names in the folder of the game, whole tree, symbolic links not followed | most anti-cheats that ship with a game |
| module | every file in `/proc/<pid>/maps`, data mappings too, since Wine maps parts of a DLL as data | what is loaded, wherever it is |
| Steam AppID | `SteamAppId` and similar in the environment, `steam_appid.txt`, the `appmanifest` files of the library | VAC, which has no file; games in the list |

- **Where the game is**: `STEAM_COMPAT_INSTALL_PATH`; the working folder and the program below `steamapps/common`; the program
  folder of a native game; for Wine the path in `argv[0]` and mapped `.exe` files. Paths are opened below `/proc/<pid>/root`
  first. Outside Steam the four folders above are read too, names only: what lies deeper may be other games.
- **Three answers**: `anti_cheat`, `none_recognized`, `undetermined`. The last one forbids probes as well: a folder that cannot be found or
  read to the end (500,000 entries), a Wine program whose folder is unknown. While it lasts there is no probe, and
  after 5 s it is final, because a process that starts or ends cannot be read for a moment.
- **Repeated** every 250 ms with the modules only. 1 to 3 ms for 4,000 to 5,600 mappings, on the supervisor thread **[V]**. When the
  program file or `argv[0]` changes, the process has become another program: the probes go first, then the whole check runs again.
- The driver helper, which can take seconds, runs before the first probe, so that it does not delay a check.
- On a refusal the links are destroyed, the filter is closed, and the main loop ends with exit code 4 or 5.

Data: file names from the SteamDB rule set and AppIDs from "Are We Anti-Cheat Yet?", both MIT (`THIRD-PARTY-DATA.md`), plus names
seen in installed games. One of these was in neither list (`NCGuard`, AION 2). **The recognition is incomplete by nature**, and every
message says so. Remaining window: an anti-cheat that is loaded with the probes in place shares the process with them for up
to 250 ms.

`--check-game` and `--check-pid` print the same answer as JSON (`check_command.cpp`), for people and for a launcher.

### 2.8 Frames without probes

`--frame-source mangohud` reads the CSV log that MangoHud writes when the player starts it with the game. No uprobe, no
`stuttometer-vkprobe`; `frames.bpf.c` is loaded, since loading comes before the options are read, but has no link. What is
read about the game is in `/proc`: owner, `VmSwap` and the list of open files. The other programs stay attached.

**The log**, checked on MangoHud 0.8.4 with `vkcube` and in its source **[V]**:

- One row per present, before the present is passed on, flushed each time: a reader sees it 0.1 ms later (median).
- `elapsed`, the last column, is the time since the log was started, in ns of `CLOCK_MONOTONIC`. The start itself is not written.
- With `log_interval` other than 0 there is a sample per interval. Such a log is recognized, because the time between rows is not the
  frame time they state, and refused with a message.
- `autostart_log=1` starts it after a second. `no_display` prevents that. A folder that does not exist is not created.
- MangoHud keeps all rows in the memory of the game until the log stops, 72 bytes each: 16 MB per hour at 60 FPS.

**Finding it**: the supervisor lists `/proc/<pid>/fd` and takes the CSV file with the right columns. That is exact, where a
name and a date would be a guess. The descriptor goes to the frames consumer, which reads what was appended every 5 ms, before it
publishes its watermark. One thread therefore feeds the translator, as with probes. Rows older than the reader are skipped.

**Clock**: a row is always read after it was written, so `read at - elapsed` is never earlier than the start of the log, and its
minimum is the estimate (`frame_clock.hpp`). Both sides use the same clock, so there is no drift. 64 rows are used before the first
frame is passed on. Expected error at a 5 ms poll: 0.05 ms median, 0.3 ms at worst, always late, and shrinking. Measured:

| | Error of the time of a frame |
|---|---|
| `vkcube` with MangoHud, 770 frames, against the time of the `write` call | 0.007 to 0.025 ms |
| the same, interval against the `frametime` column | at most 0.09 ms |
| fake game in the VM, 7 scenarios, against its own clock | at most 0.14 ms |

**Differences for a report**: the time is that of the start of a present and not of its return, so a wait inside the present
belongs to the next frame. Thread and CPU are unknown: the correlator then accepts a preemption of any thread of the game, with
less confidence (0.77 against 0.84), and has no "voluntary wait" signal. Pipelines are not seen (1.6). With two swapchains the rows
mix and the log is refused as "not one line for each frame".

Not chosen, from the MangoHud sources and not tried **[N]**: the control socket has commands but no frame times. A game inside
gamescope needs no library at all, since gamescope sends pid and frame time to its `mangoapp` over a message queue, but each message
has one reader and few games run that way; worth a look for a later stage. A kernel hook on the `write` of the log would give the
thread and an exact time, and adds a hook on every write of the system.

### 2.9 Frames from the kernel

`--frame-source kernel` attaches `fentry/drm_ioctl` (`present.bpf.c`) and compares the whole request number with `0x4018645d`,
`DRM_NVIDIA_SEMSURF_EXPORT_TO_SYNCOBJ_POINT` with its size and direction. For explicit sync the user part of the driver makes it once per
present. The argument is a pointer into the game and is not followed. Owner and target are checked as for the probes. If the
program cannot attach, the capture ends with an error, since it has no other source.

| Measured **[V]**, driver 620.85.02 | Requests |
|---|---|
| `vkcube`, Wayland and X11, FIFO and IMMEDIATE | 60 of 60, 180 of 180 |
| `glxgears` | about one per frame |
| `eglgears_wayland` | none |
| Moon Sweepers (Unity, DXVK), against the MangoHud log and the probe | 10.3, 2026-12-30 |
| a game made of this request alone, on `vgem` in the VM | `kernel_frames` |

Unlike a row of MangoHud it names the thread, and unlike the probe it has no duration of the present itself. On DXVK the thread is `dxvk-submit`, the same that
the probe sees. Limits: one series for all the windows of a process; no pipelines (1.6); a number that belongs to one driver. Not done: the
same for amdgpu, i915 and xe, whose present passes no request of its own that has been identified **[N]**.

## 3. Reuse of the ETW handler logic

| Piece | Where today | Plan |
|---|---|---|
| `calculate_effective_present_duration`, `make_swapchain_key`, `make_thread_key`, `clamped_qpc_delta_us`, `LastPresentEntry`, `EtwSessionConfig`, `ProviderStatus`, `SessionStartResult` | `etw_session.hpp` | **Not moved.** Four `_WIN32` guards around the Windows includes, the GUIDs, `activity_id_to_key` and the class make the rest visible on Linux |
| Present stop logic (baseline, out of order, pause ceiling, compositor filter) | `handle_dxgi_event` | Rewritten in `present_translator.cpp`, about 80 lines, on the same helpers and cache. In-flight pairing and duplicate paths disappear: BPF already pairs and collapses |
| Failed present | `HRESULT != 0` | Vulkan: negative is failure, positive (`VK_SUBOPTIMAL_KHR`) is success. EGL: 0 is failure. GLX: no result |
| CSwitch, disk, fault, DPC pairing | `etw_handlers_kernel_mof.cpp` | In BPF. The translator only fills fields |
| Class surface | `EtwSessionManager` | On Linux `using EtwSessionManager = linux_port::CaptureSession`, same method names. It derives from `AntimalwarePathResolver` and always answers false |

## 4. Privileges and attack surface

### 4.1 Start sequence

`main()` calls `linux_port::bootstrap_privileges()` first, before CLI parsing: today `main.cpp` creates
directories and opens output files long before the session starts.

As root, single thread, with no input except argv flags and the invoking identity:

1. If real and effective uid differ, exit: the program must never be setuid.
2. Find the user: `SUDO_UID`, `PKEXEC_UID` or `--run-as USER`, decimal, not 0, present in passwd. Group and
   home come from passwd, not from the environment. With no user, exit with an explanation.
   Before that, inherited descriptors above 2 are closed and the environment is reduced to an allowlist, because the
   passwd lookup may load NSS modules. `--help`, `--version` and `--dump-effective-config` need no user: from a plain
   root shell they continue as uid 65534.
3. Set umask 077, set `HOME`, `USER`, `LOGNAME` from passwd.
4. Unless the command is one of those three, or `--check-game`, `--check-pid` or `--disclaimer`: load the BPF objects embedded in the binary. Nothing is attached. As root
   the process reads the passwd database, `/proc/self`, and what libbpf wants: kernel and module BTF and a few files of the
   kernel below `/proc` and `/sys`. No path comes from the user.
5. Drop: bounding set, `initgroups`, `setresgid`, `setresuid`, all capability sets, `no_new_privs`,
   `PR_SET_DUMPABLE` 0.
   Also refused: `AT_SECURE` or a different effective gid. Descriptors 0 to 2 are guaranteed to be open.
6. Verify from `/proc/self/status` that uids match, the five capability sets are zero and `NoNewPrivs` is 1,
   and that `setuid(0)` fails. Any mismatch is fatal.

Everything else runs after this point: CLI, config file, output files, ELF parsing, attaching.
`is_running_as_admin()` answers true when the BPF objects are loaded.

### 4.2 What remains

**No capability remains** **[V]**. A new map can no longer be created **[V]**, and a plain user cannot load
programs **[V]**; the process holds only descriptors of its own programs, which can be attached and detached.
Another process of the same user cannot ptrace it, list its descriptors or steal them **[V]**.

Residual risk, stated openly: whoever takes over the process can still use those programs to observe timing
metadata of any process (scheduling, disk, interrupts). Present and pipeline calls, process names and memory events
(faults, growth, reclaim, compaction) are different: the kernel side compares real, effective and saved uid with `stt_owner_uid`, which cannot be changed
after loading, so those stay limited to the user's own processes. A live case checks it with a game of another user: 0 of its
frames are seen, all of the user's own are **[V]** (measured when a capture could still watch every process). The programs have no means to change anything, and no new code can be
loaded. `--target-pid` refuses processes of another user, and the search by name does not even consider them.
The memory programs got the same check after a review of the first commit: a pid can pass to another process and a
target can start a setuid program, and they exported a fault address with every growth record, which no reader used. The
address is gone. The check in the memory programs is covered by the object test and by the live fault cases, not by a
live case with a foreign target: user space refuses such a target before the kernel side is reached.

Loading works with only CAP_BPF and CAP_PERFMON, except the audio object, which failed without the other
capabilities **[V]** (expected reason: module BTF needs CAP_SYS_ADMIN).
A `setcap` install would let every local user observe the others, so it is **not** offered.

### 4.3 Untrusted input, all handled after the drop

| Input | Treatment |
|---|---|
| `/proc/<pid>/maps` | bounded line length and count; paths may hold any byte; no shell; opened below `/proc/<pid>/root` |
| ELF of the target | own small parser, `pread` with checked ranges, one symbol table of each kind up to 16 MiB, regular files only; fuzzed |
| `environ`, `cmdline`, `maps` for the anti-cheat check | bounded; only names are compared; a process that exceeds a limit is `undetermined`; fuzzed |
| Folder of the game, Steam manifests | links not followed, number and depth of entries limited, manifests up to 256 KiB; fuzzed |
| MangoHud log | regular file with the right columns; fixed buffer, lines up to 1 KiB, numbers checked whole, no time later than now; no allocation; fuzzed |
| `comm`, `cmdline`, IRQ names | invalid UTF-8 replaced, control characters removed before terminal or JSON |
| Output of `stuttometer-vkprobe` | separate process, bounded output, strict grammar; every line re-checked as in 2.3. 5 s for output and exit together: a driver may hang while it unloads |
| Output paths, symlinks | opened as the user: a link can only lead where the user could already write |
| Environment | `LD_*`, `VK_*` and the rest removed; allowlist passed to the helper, plus `VK_LOADER_LAYERS_DISABLE=~all~` |
| Ring events | size (`dispatch_event`) and kind checked; from our own programs |
| `--config` file | regular files only, opened without blocking, at most 1 MiB, every JSON error is a usage error |
| `/proc/modules`, `/proc/kallsyms` | read as the user: addresses are hidden by the kernel and only names are used |
| `/dev/dri` nodes | opened as the user, only mode queries through libdrm |
| Terminal output | control characters in anything printed become `?` (`terminal_filter.cpp`), so no file or process can send escape sequences. With `--redact`, error messages also lose paths and user names, line by line, from the first option parsed; process ids are left out where the message is made |

The helper loads the GPU driver, a large body of third-party code: this is why it is a separate process, runs
after the drop and inherits no BPF descriptor (all are close-on-exec).

Later hardening: a seccomp filter without `execve`, `ptrace` and sockets once the helper has finished.

### 4.4 What the BPF programs do not do

No `bpf_probe_write_user`, `bpf_override_return`, `bpf_send_signal`, LSM or network hooks. A
test (`test_bpf_objects`) lists the helpers called by the compiled objects and fails on anything outside an
allowlist of 16; kernel functions (kfuncs) and program types that can change behaviour are refused too.

### 4.5 Licence

BPF sources and `stt_abi.h` are new code: SPDX `GPL-2.0-or-later`, kernel string `"GPL"`. That is compatible both
with the kernel's GPL-only helpers and with this project's GPL-3.0. `vmlinux.h` is generated at build time and
not committed.

### 4.6 Uprobes and anti-cheat

There is no code injection, but a uprobe replaces one byte of the probed function with a breakpoint in the
target's memory. Checked on copies of the real NVIDIA and RADV files: the byte becomes `cc` and returns to the
original after detach **[V]**. An anti-cheat that checksums library code could notice. Whether EAC, BattlEye or
VAC react is **unknown [N]**. So the program does not try: a game with a recognized anti-cheat gets no probe (2.7), and has a mode without them
(2.8). A notice and a disclaimer are printed at every start (`notices.cpp`). No attempt will be made to hide the probe.

## 5. Redaction on Linux

`redaction_utils.hpp` recognises Windows paths and the user name. The Linux part is called from one guarded line
there. `src/linux/redaction_linux.cpp` holds what is personal (names, roots, markers) and
`src/linux/redaction_paths_linux.cpp` finds where a path starts and ends. A path to redact gets a `C:` prefix, so
that the upstream drive-path rule consumes it with its own quoting and delimiter rules.

**Default: redact.** An absolute path starts with a `/` at the start of the text or after something that does not
continue a word, and has at least two components. It becomes `[PATH_REDACTED]` whatever its root is. So do
`~/x`, `~name/x`, `./x`, `../x`, the shortened form `.../x`, and `scheme://` paths other than `http`, `https` and
`steam`. `/home`, `/root`, `/run`, `/mnt`, `/media`, `/tmp`, `/var`, `/opt`, `/usr`, `/data` and `/srv` are
redacted with one component too.

**System roots that stay readable** (closed list, whole components, case sensitive): `/sys`, `/proc`, `/dev`,
`/usr/{lib,lib32,lib64,libexec,bin,share}`, `/lib`, `/lib32`, `/lib64`, `/bin`, `/boot`, `/etc`. Their file names
(libraries, modules, sysfs and driver configuration files) help a diagnosis and are the same on every machine.
`/etc` is in the list because a path such as `/etc/modprobe.d/nvidia.conf` tells which setting is active, and a
name such as `/etc/hostname` does not give its content away. A path below these roots is redacted anyway when a
component is:

- the user name, `steamapps`, `compatdata` or `SteamLibrary`;
- `..`, because the path leaves the root, or a 32 digit machine id;
- `root` or `cwd` in `/proc`; `shm`, `mapper`, `disk` or `by-id` in `/dev` (labels and serial numbers);
  `NetworkManager`, `wireguard` or `openvpn` in `/etc` (network names).

**Text that is not a path**: `DPC/ISR`, `I/O`, `softirq/NET_RX`, `1/2`, `23/12/2026`, `50%/60%`, `-j/4`, web URLs.

**Where an unquoted path ends**: at the upstream delimiters, or where the next path starts after a space or a
colon (`/games/a.pak /usr/lib/b.so`, `PATH` lists), because what follows is classified again on its own. No other
space is a safe end. `/mnt/SSD/x.pak and module nvidia.ko` has the same shape as `/home/a/invoice.pdf Anna Rossi.pdf`,
and an extension followed by a space does not tell them apart, so the rest of the line is lost.

**Names**: the user name comes from passwd for the invoking uid, never "root". Names under 4 characters are skipped
in prose, as upstream does, but always redacted as a path component. The host name is redacted from 4 characters
up, unless it is `localhost`, it is inside the running kernel release (`uname -r`), or it equals `ID` or a word of
`ID_LIKE` in os-release: a machine named after its distribution would otherwise lose the kernel variant.

**Known limits**: bare relative paths (`Projects/x/y.rlib`) have the shape of `softirq/NET_RX` and stay readable,
except for the user name in them. A path glued to a word (`-I/games/x`) is not recognised, nor is an unknown root
after three slashes (`///games/x`), which upstream keeps by contract.

## 6. Test plan

New Linux tests live in `tests/linux/`. For each: the nearest existing test and why it cannot simply be extended.

### 6.1 Without root

| Test | Checks | Nearest test |
|---|---|---|
| `test_present_translator` | first frame, regular pacing, pause over 2 s, out of order, failed present per API, API election, two swapchains | `test_etw_session.cpp` present cases: they feed `EVENT_RECORD`; same scenarios ported |
| `test_system_translator` | every kind to record; cswitch split; burst merge; caps; **and the hypothesis produced by the real correlator** | `test_correlator.cpp` builds records by hand and must stay platform neutral |
| `test_probe_resolver` | 32 and 64-bit ELF, truncated and hostile files, maps with odd bytes and "(deleted)", inode mismatch | none |
| `test_vkprobe_parser` | malformed, oversized, wrong offsets | none |
| `test_privileges_unit` | parsing of `SUDO_UID`, passwd lookup, environment allowlist, `/proc/self/status` check | `test_platform_linux.cpp` (core): extend it if the owner agrees |
| `test_redaction_linux` | section 5, including text that must not change | `test_report_serialization_consistency.cpp`: check first whether it can take these cases |
| `test_anticheat` | file names, manifests, folders, live processes with their environment, loaded modules, limits | `test_process_names_linux`: reads names below a fake `/proc`, without folders or real processes |
| `test_mangohud_log` | lines, clock, a file that grows, backlog, wrong files, a stall that becomes a trigger, finding the log. The clock is that of the test | `test_present_translator`: starts from events, here they are made from a file |
| `test_bpf_objects` | each object opens; ABI size; helper allowlist | none |
| Fuzz | ELF, maps, vkprobe, MangoHud log and anti-cheat inputs, 60 s each under ASan | none |

Upstream tests: `test_kernel_present_tracking.cpp` and `test_cli_args.cpp` now build on Linux with platform guards only,
no expected value changed. Left out here: the 12 cases that feed `EVENT_RECORD` or drive the ETW class (same
scenarios in `test_present_translator`), the two-`cmd.exe` part of the preferred-PID case (ranking covered by
`test_process_names_linux`) and C4-10, whose counterpart is `test_unprivileged_cli`.

### 6.2 Live in the VM

Harness: `tests/linux/vm/run_in_vm.sh` with `fixtures/fake_game`.

| Injected | Expected top hypothesis | Tier |
|---|---|---|
| none, 60 s at 60 FPS | no report | full |
| sleep 100 ms | `gpu_pipeline_stall` (no kernel cause: the honest answer) | full |
| CPU contention, pinned | `context_switch_interference` | full |
| slow disk read | `disk_io_stall` | standard |
| major faults | `page_fault_stall` | standard |
| large allocation | `virtual_memory_allocation_stall` | standard |
| slow pipeline creation | `d3d12_shader_pso_compilation_stall` | standard |
| ALSA underrun (`snd-dummy`) | AUDIO trigger | standard |

The scripts are in `tests/linux/vm/capture/` and run with `ctest -L vm`; section 10 has the results. Tolerances: no
frame may be missing when the probes are in place before the game draws. Without the helper 12 of 121 may be missing, and
30 when the game is found by name after it started (0.5 s of polling); in both cases only at the start.
A report that matches no injected stall, in the clean scenario too, is accepted only if the game itself measured that
late frame. Each stall is injected twice, not 10 times; `CAPTURE_REPEAT=N` multiplies that. The longest run so far had 6, 12 for the busy disk.

The fake game reaches present in three ways: the exported symbol, a pointer to a function hidden in a second library
(as real drivers do), and both mixed. **Export alone would pass while real games are not seen.**

### 6.3 Negative

All live, in the VM:

| Case | Situations |
|---|---|
| `self_check` | no privileges: exit 1, clear text, no file created. Target of another user. What is left after the drop, seen from outside; owner and mode of the output |
| `lifecycle` | SIGINT and SIGTERM in mid-capture: the probed byte goes `55`, `cc`, `55`, files are complete, the game ends well. Game killed at 12 moments around the attach. Game that restarts with another PID while waiting by name. Driver replaced on disk: refused with a message, code untouched |
| `faults` | One BPF object that cannot load, and all of them. Frames ring full. Disk full. Directory without write permission |
| `anticheat` | File beside the game, AppID, folder unknown: all graphics code read every 50 ms, not one byte changes, exit codes 4 and 5. Module loaded after 2 s: `55`, `cc`, `55` and exit code 4. No target: exit code 2. With the guard taken out of the program the case fails **[V]** |
| `no_probe` | Seven scenarios with a log in MangoHud's format: each frame inside its present, injected cause first, graphics code unchanged, helper never started. A game without a log |
| `kernel_frames` | The request of 2.9 on a `vgem` device, by name and by PID: each frame inside its request, the next request number ignored, one report of the late frame. PID that does not exist, game that closes, program that cannot attach. With `drm` inside the kernel (7.4) and as a module (6.6.166) **[V]**. Skipped where the kernel has no `vgem` |
| `isolation` | game of another user, storm of renames |
| `exports` | every output format, rotation, `--redact`, a directory name that is not UTF-8 |
| `soak` | one minute in `ctest`, ten by hand |

### 6.4 Builds

ASan with UBSan for all unit tests, TSan for the consumers and the binder, `-Werror`, `clang-tidy` on the new files.

### 6.5 On the real PC, run by the user with sudo

`sudo ./stuttometer --self-check`, then a game without anti-cheat, for 10 minutes at each tier: frames against
MangoHud's count (within 1%), CPU use of stuttometer, frame time with and without it, and at least one provoked
stutter.

## 7. Files and order of work

### 7.1 New files

| Place | Content |
|---|---|
| `bpf/` | the seven programs, the shared ABI |
| `include/stuttometer/linux/` | `capture_session.hpp` (the class seen by upstream code), `console_ctrl.hpp` |
| `src/linux/privileges.*`, `privilege_drop.cpp`, `self_check.cpp` | section 4.1, `--self-check` |
| `src/linux/capture/bpf_programs.*`, `bpf_tables.cpp`, `ring_consumer.*`, `wake_event.hpp`, `unique_fd.hpp` | loading, attaching, reading |
| `src/linux/capture/present_translator.*`, `system_translator.*`, `routine_names.*`, `event_sink.hpp` | events to records |
| `src/linux/capture/target_binder.*`, `process_maps.*`, `elf_symbols.*`, `vk_offsets.*`, `vk_probe_process.cpp`, `address_queue.hpp` | finding the functions to probe |
| `src/linux/capture/supervisor.*`, `event_filter.*`, `sampler.*`, `compositor.hpp`, `session_impl.hpp`, `session_state.cpp`, `capture_session.cpp` | life of a session |
| `src/linux/capture/supervisor_notices.cpp`, `src/linux/notices.*` | messages about the target; disclaimer, exit codes |
| `src/linux/anticheat/` | recognition, `--check-game`, `--check-pid` |
| `src/linux/mangohud/`, `include/stuttometer/linux/frame_source.hpp` | frames from the MangoHud log |
| `src/linux/vkprobe/` | the `stuttometer-vkprobe` helper |
| `src/linux/report_text.*`, `platform_text_linux.cpp`, `cli_options.*`, `terminal_filter.*`, `config_file.*` | Linux wording, options, safe input and output |
| `cmake/StuttometerLinuxCapture.cmake`, `StuttometerLinuxCaptureTests.cmake` | build and tests |
| `tests/linux/`, `tests/linux/vm/capture/`, `tests/linux/fixtures/pressure/` | unit and live tests |

### 7.2 Changes to upstream files

| File | Change |
|---|---|
| `include/stuttometer/etw_session.hpp` | guards, include of the Linux class at the end |
| `include/stuttometer/internal/session_helpers.hpp` | absent providers switched off, one path conversion |
| `include/stuttometer/correlator.hpp`, `src/correlator.cpp` | the three fields of 1.6 |
| `include/stuttometer/cli_parser.hpp`, `src/cli_parser.cpp` | default tier as a constant: `full` on Linux, `standard` on Windows |
| `src/main.cpp` | bootstrap and check commands in the non-Windows `main`, a target is required, end on a refusal, texts through `platform_text`, native paths |
| `src/json_reporter.cpp` | `environment.capture_platform` and `frame_source`, Linux only |
| `src/session_bundle.cpp` | a failed write leaves no half line (upstream-notes.md) |
| `CMakeLists.txt` | CLI target and the two test targets on Linux, include of the capture files |
| `tests/test_cli_args.cpp`, `tests/test_kernel_present_tracking.cpp` | platform guards |

### 7.3 Stages, each verifiable

1. **Privileges, loader, `--self-check`.** Done. VM: zero capabilities, clear failures without root.
2. **Frames.** Done. Binder, resolver, helper, present translator. VM: frame count equal to the truth file through both
   paths; first JSON report.
3. **System events.** Done. cswitch, irq, disk. VM: CPU and disk scenarios.
4. **Memory, pipelines, audio, process.** Done. Remaining scenarios.
5. **Reports.** Done. Wording, redaction, NDJSON, CSV, bundle. The session benchmark belongs to the GUI: the CLI has no path to it.
6. **Hardening.** Done. Negative tests, fuzz, sanitizers, cost measurement, README.
7. **Real PC**, with the user. Self-check, three sources, launcher: done on 2026-12-30 (10.3). Cost and longer runs: open.

## 8. Risks and open questions

Risks:

1. **Anti-cheat** (4.6): unknown reaction, account at stake. The guard (2.7) knows names only: an anti-cheat it does not know is probed.
   How anti-cheats react to MangoHud is not known either **[N]**.
2. **Driver updates** may change how pointers are obtained. Mitigation: offsets computed at every start,
   discovery as second source, and an explicit "no frames seen in 10 s" message.
3. **32-bit games already running**: only discovery or a 32-bit helper covers them. Start stuttometer first.
4. **Probes that attach and never fire.** It happened with `__snd_pcm_xrun`, inlined by the compiler **[V]**. A
   successful attach is not proof: each probe needs a live test.
5. **Frame generation**: frames created inside the driver may not pass through `vkQueuePresentKHR` **[N]**.
6. **Flatpak Steam** may use its own Mesa: the helper's offsets would not apply, discovery should **[N]**.
7. **Function names in fentry** (`handle_mm_fault`, `try_to_compact_pages`, `snd_pcm_update_hw_ptr0`) are not
   stable between kernels. A missing one disables its object only. The arguments of a tracepoint are not stable either: `group_dead`
   of `sched_process_exit` exists in 6.16 but not in 6.15 **[V]**, and until `0.16.2-linux.2` `process.bpf.c` named it, so that
   object was refused by every older kernel. Try the oldest kernel, not only the newest.
   **Bit fields** need `BPF_CORE_READ_BITFIELD`: in a plain read the loader corrects the byte and not the bit. `in_iowait` is bit 3 of its
   byte on 6.6.166 and 7.3, bit 4 on 6.12.123 and 6.18 **[V]**; read plainly, with a build made on 7.3, `causes` blamed the GPU for
   `disk_quick` on the latter two. Tests on the kernel of the build cannot see this.
8. Upstream merges: the guards in `etw_session.hpp` are the most exposed point.

Decisions taken on the four open questions: a warning at every start was enough for anti-cheat at first, now such games are refused
(2.7), and nothing hides the probe; `full` is the default tier on Linux; absent providers leave the average (1.6); the 32-bit helper is postponed, and
the "no frames" notice names the case. The game for the final test is Moon Sweepers (Unity, no network).

## 9. Evidence

Prototypes: `/tmp/claude-1000/s/878526426704/scratchpad/arch/` (`vkprobe/`, `proto/`, `build.sh`), not in the repo
and lost on reboot. VM runs used `tests/linux/vm/run_in_vm.sh`, same kernel as the host.

| Claim | How | Result |
|---|---|---|
| `vkGetDeviceProcAddr` leaves the loader | `gdpa.c`, `dladdr` on the three ways | export and instance pointer: `libvulkan.so.1+0x5bc10`; device pointer: `libnvidia-glcore.so.620.85.02+0xd2b7f0` and `libvulkan_radeon.so+0x1e78c0`, no symbol |
| Real program | `vkcube --c 60` under gdb, Wayland and XCB | `{'loader_export': 0, 'icd': 60}` both times |
| Stable offset | `var.c`: 2 API versions, 3 extension sets, 2 app names | 12 of 12 equal on each GPU |
| DXVK and Wine | `strings d3d11.dll`; `objdump win32u.so` | `vkGetDeviceProcAddr`; calls through `p_vkGetDeviceProcAddr` |
| pressure-vessel | `ls -l` of `var/tmp-*/usr/lib/pressure-vessel/overrides` | links to `/run/host/usr/lib/...`, loader included |
| Programs accepted | `vlog`, `load` in the VM | all 7 objects load; audio needs the `snd_pcm` module |
| Zero capabilities | `load 0` | all five sets 0; all attach; map creation denied; 100 presents of 100 |
| 32-bit, other namespaces | `G32=1`, `NS=1` | 100 of 100 in both |
| CAP_BPF + CAP_PERFMON only | `PRECAPS=1` | all load except audio |
| Foreign PID | `neg.c` | `/proc/<pid>/root` and `maps` denied, uprobe attach accepted |
| Tracer protected | `neg.c` | ptrace and `pidfd_getfd`: not permitted; fd list: denied |
| Plain user | `neg user` | load refused, `EPERM` |
| Real drivers can be probed | `rl.c` on copies of both files | 6 of 6 attached, byte restored after detach |
| Audio | `snd-dummy`, 2 underruns | `__snd_pcm_xrun`: 0 hits; `snd_pcm_update_hw_ptr0`: 2 events |
| Memory and disk events fire | `go5.sh`, 1000 MB VM | 200 major faults, kernel `pgmajfault` 200; 1 direct reclaim, `allocstall` 1; 8 direct reads of 1 MiB seen with the game's pid and tid |
| Refresh rate without root | `crtc.c`, libdrm | 60.000 and 143.996 Hz on nvidia-drm |

**Not verified:**

- A real game (none was started), and uprobes on the live host (needs root).
- Any other kernel; amdgpu events; PipeWire end to end; anti-cheat behaviour.
- Tracepoint formats in tracefs (root only): BTF types were used instead.
- Thermal sources: no such source exists on this PC or in the VM, so the sampler is tested on fake files only.

## 10. Implementation notes

### 10.1 Differences from the first version

| Topic | First version | Now | Why |
|---|---|---|---|
| Threads | binder thread plus sampler | one supervisor thread, 100 ms step | both only wait; one thread is easier to stop |
| Causes in pieces | bursts for memory only | episodes for memory, faults, I/O waits, preemption (1.8) | live tests: CPU contention and short reads were not attributed |
| Waiting for a name | exec and rename events wake the watcher | polling only, and nothing observed meanwhile | the empty filter meant "every process" for some milliseconds |
| NVIDIA offsets | one helper run | two, merged (2.3) | two driver libraries, chosen by the presence of an X server |
| Library detection | by name | by SONAME | versioned and renamed files |
| Process search | list of names built at every poll | fixed buffers, no heap allocation | upstream test `test_process_watcher_zero_allocation` |

### 10.2 Live results

VM with 4 virtual CPUs on a desktop in use. Frames, 2 s at 60 FPS: export, driver pointer, mixed,
EGL and GLX saw every frame once; discovery and capture by name missed 1 or 2 of 121, at the start.

Causes, three valid runs with `CAPTURE_REPEAT=3` added up; the host took 9.0, 3.7 and 8.2% of the VM's CPU time. A fourth
run, at 18%, was INVALID and is not counted.

| Injected | Stalls | Reported | Injected cause first | Second, behind `dpc_isr_spike` | Same wait | Unreported: too short | Unreported: cooldown | False secondary causes |
|---|---|---|---|---|---|---|---|---|
| sleep 100 ms (`gpu_pipeline_stall`, 0.81) | 18 | 17 | 17 | 0 | 0 | 0 | 1 | 1 |
| CPU contention (`context_switch_interference`, 0.84 to 0.85) | 18 | 18 | 18 | 0 | 0 | 0 | 0 | 0 |
| read on a busy disk (`disk_io_stall`, 0.86 to 0.95) | 36 | 30 | 29 | 1 | 0 | 0 | 6 | 25 |
| fast reads (`disk_io_stall`, 0.95) | 18 | 18 | 18 | 0 | 0 | 0 | 0 | 0 |
| major faults (`page_fault_stall`, 0.90) | 18 | 18 | 18 | 0 | 0 | 0 | 0 | 1 |
| minor faults (`virtual_memory_allocation_stall`, 0.89 to 0.95) | 18 | 18 | 18 | 0 | 0 | 0 | 0 | 1 |
| allocation (`virtual_memory_allocation_stall`, 0.95) | 18 | 12 | 12 | 0 | 0 | 6 | 0 | 0 |
| graphics pipeline (`d3d12_shader_pso_compilation_stall`, 0.95) | 18 | 18 | 18 | 0 | 0 | 0 | 0 | 0 |
| compute pipeline (the same, 0.95) | 18 | 17 | 17 | 0 | 0 | 0 | 1 | 1 |
| **all** | **180** | **166** | **165** | **1** | **0** | **6** | **8** | **29** |

No stall was missed without one of the two reasons. A false secondary cause has 0.30 or more, was not injected and is not first: 27 of
the 29 are `dpc_isr_spike` and 2 are `context_switch_interference`; 25 were on the busy disk.

What the test does not require, and why:

- A stall under 2.5 frame periods (42 ms) may go unreported: part of it disappears in the normal wait.
- After a report upstream is silent for 1 s, counted from the moment the report is written. For a long frame that is
  350 ms after the trigger (`PROBE_WINDOW_MS`), so stalls up to about 1.4 s later are not reported.
- When the host is overloaded it suspends the VM, and an interrupt suspended half way looks milliseconds long. The
  test samples stolen time and accepts an interrupt in first place only if the VM lost at least that much CPU time around the stall
  and the injected cause is listed too. These cases are counted in a column of their own.
- A major fault waits for a disk request. When that single request is slow enough, `disk_io_stall` may come first with the same
  confidence, if `page_fault_stall` is listed. Counted in a column of its own.

**Which report belongs to a stall.** The truth file names the frame that contained the stall, and the report must carry a trigger time
inside the present of that frame. Before, up to 25 ms were allowed after the stall. On a quiet host the frame ends 2 to
5 ms after the stall; with the VM confined to one core the delay reached 24.8 ms and in one run a stall of 168 ms, reported as a frame of 222 ms,
was counted as missed.

**Overloaded host.** Every case samples the CPU time that the host takes from the VM. Measured over a whole `causes` run: 4 to 7% with
other work on the PC, 21% with the VM confined to one core (`taskset`), where runs failed that otherwise pass. Above 10% a
failure proves nothing and the case ends as INVALID (exit 77, "Skipped" in ctest); `causes` does so even when nothing failed, because its
tolerances use stolen time. ctest counts a skipped case in "100% tests passed": look for the word Skipped.

**Known limit of `causes` on a loaded host.** The whole-run share hides where the time is taken: in four kept runs at host load 19 to 28
`disk_busy` lost 26 to 32% of its CPU time and every other scenario 0.2 to 5.8%, for 6.0 to 8.1% overall. The busy disk then makes late
frames of its own, which are reported with `disk_io_stall` and put the injected stalls in their cooldown. In one run of seven with the sanitizers (9.1%
overall, so below the limit) all four injected stalls were hidden this way and the case failed with `disk_busy: 0 matched`; repeated,
it passed. A per-scenario limit of 10% would reject every run, so the rule is unchanged: repeat a `causes` failure on a quieter host.

**`disk_busy` on 6.6.166 is not reliable.** It failed in 5 of 6 runs on a quiet host, while 6.12, 6.18 and 7.3 passed. The injected 24 MiB
take 15 to 46 ms there, of which the thread waits for the disk 10 to 15 ms in most stalls and for a CPU in much of the rest, so the
disk is not named, or not first. With 96 MiB in a copy of the test 10 of 11 reported stalls had the disk first; the other was close (0.62 against
0.65 for the CPU) **[V]**. The test is unchanged; on GitHub `causes` runs on the kernel of
Ubuntu only, and `no_probe` checks the disk on 6.6.

**One wait in pieces.** On a busy disk the reading thread, once woken, may queue for a CPU for more than 2 ms. That was the longest
gap inside an I/O episode, so a wait of 80 ms became 2 to 9 records. Below 40 ms each they do not exclude `gpu_pipeline_stall` in the correlator, which came
first once in 12 stalls, 0.81 against 0.80. The gap is now 6 ms, as for preemption (1.8).

**Are the long softirqs real?** A diagnostic program (not in the repository) read the kernel's `kvm_steal_time` at entry and
exit of every softirq, during 30 s of sleep and 30 s of disk scenario, host load average about 40 **[V]**:

| Softirq at least | Seen | Still that long without the stolen time |
|---|---|---|
| 0.2 ms | 312 | 26 |
| 1 ms, the threshold for `dpc_isr_spike` | 220 | 13 |
| 2 ms, `MAX_SOFTIRQ_TIME` of the kernel | 124 | 5 |

So 94% of the false interrupts are the host's doing. The other 13 may be time taken in ways the counter does not show, or real work: this cannot
be told apart in a VM. A higher threshold would not separate them, since 124 also pass 2 ms, so the thresholds stay
as upstream has them (1000 and 500 us). To be measured on the real PC: how many softirqs of 1 ms or more a game sees in 10 minutes.

### 10.3 Other live checks

- Underruns: 3 injected, 3 events, owner is the player process. The report names no cause (0.25).
- Direct compaction: 1 stall in the kernel's counter, seen, 1.7 ms. The doubt of the prototype is closed.
- "No frames in 10 s": seen for a program without graphics library and for a paused game.
- Frames repeated in the VM with ASan/UBSan and with TSan builds: same counts, no report.
- `vm_regress_disk` failed once on a loaded host with "1 requests under the threshold reported, 1 of the idle task". Not stolen time: the
  threshold there is 60 s. The test rewrote an entry with the current time between the moment the program read the clock and
  the moment it read the entry, so the request seemed to start after its end. With more writers: 11 such events in 8 rounds, all with
  duration 0; none in 8 rounds with a start time 10 s in the past, which the test now writes **[V]**. Real entries are written before the
  request is sent, so the program is unchanged.

**A real game, 2026-12-30** **[V]**: Moon Sweepers (Unity, Direct3D 11 through DXVK) at 144 Hz, Linux 7.4.0, RTX 4070, driver 620.85.02, with MangoHud's log
running all the time. One minute for each source, then probe and kernel together. No event lost.

| Source | Frames | Rows of MangoHud in the same time | Intervals above 20 ms, both |
|---|---|---|---|
| probe | 8150 | 8150 | 107 |
| kernel | 8563 | 8563 | 7 |
| MangoHud log | 8548 | 8548 | 2 |
| probe and kernel together | 7602 each | 7602 | 14 against 13 |

Between probe and kernel the time of a frame differs by 0.06 ms (median), 1.8 ms at most. The game was stopped for 120 ms once in each phase
(`SIGSTOP`): seen 5 times of 5, as 127 to 131 ms, but blamed on the GPU 4 times and on the disk once: a stopped thread looks like one that sleeps. Low frame rates were there
with and without a capture. Cost was not measured.

**A pause of 3.07 s** in the last phase, looked into because two captures were running. MangoHud wrote its row 6.95 ms after the previous frame; the
driver got the present 3069.8 ms after it, and `dxvk-submit` slept in between, not marked as I/O. Pauses of 406 and 493 ms have the same
shape. Other programs were writing to the same btrfs disk, with requests of up to 1.02 s. MangoHud writes its row inside the present, so the likely
cause is that write, held up by the file system **[N]**.

### 10.4 Known gaps

- The live tests use a fake game and a fake driver. The real helper was run on the real NVIDIA and AMD drivers, but
  no probe was placed on the real PC (needs root).
- The fake game passes a null `VkPresentInfoKHR`: reading a real swapchain handle is not tested live.
