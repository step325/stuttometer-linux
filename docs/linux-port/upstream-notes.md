# Notes for upstream

Ready to paste. Filed so far: the first note as issue #13 and the second as #14 of the original.

---

## `test_fixed_table_concurrent_lookup_seqlock` can fail although the table is correct

`tests/test_flight_recorder.cpp` starts 4 writers and then 4 readers. Readers loop on
`while (!stop_flag.load())`, and `stop_flag` is set as soon as the writers are joined. If no
reader gets scheduled before that point, every reader exits without a single pass, and
`STUTTO_ASSERT(successful_lookups.load() > 0)` fails.

The same scheduling problem makes a passing run weaker than it looks: often no reader pass
overlaps any writer, so the torn-read assertion checks nothing concurrent.

### Measurement

An instrumented copy of the test function (16 hardware threads, loaded machine, g++ 16 -O3,
Linux), 1000 processes per mode:

| | pinned to one core | not pinned |
|---|---|---|
| failed runs | 103 | 7 |
| failed runs where readers made 0 passes and all 4 started after the writers ended | 103 | 7 |
| passing runs with no reader pass while a writer was alive | 662 | 36 |
| torn reads | 0 | 0 |

After the writers finish the table still holds 52 or 53 of the 64 keys, so a single reader
pass would have succeeded. The table behaves correctly; only the test timing is wrong.
Not measured on Windows or MSVC.

### Reproduction

Linux: run the test binary repeatedly with `taskset -c 0 ./test_flight_recorder`.
Windows (untested): `start /b /wait /affinity 1 test_flight_recorder.exe` in a loop.

### Proposed fix

Keep the writers running until the readers have verified a minimum number of lookups, so
that overlap is guaranteed instead of left to the scheduler:

```cpp
constexpr uint64_t MIN_HITS = 1000;

threads.emplace_back([&table, &stop_flag, &successful_lookups, t]() {
    for (int i = 0; (i < OPS || successful_lookups.load(std::memory_order_relaxed) < MIN_HITS) &&
                    !stop_flag.load(std::memory_order_relaxed); ++i) {
        // body unchanged
    }
});
```

With this change the instrumented copy gave 0 failures and 0 runs without overlap in 1000
pinned and 1000 unpinned runs. If `lookup()` never succeeded the writers would loop until the
CTest timeout, which still reports a failure.

This fork applies the fix to its copy of the test: on the runners of GitHub the unmodified test
failed in 13 of 402 runs with AddressSanitizer, which stopped about one run of the automatic
tests in 30. After the fix: 0 failures in 400 runs pinned to one core, where 2 in 100 failed before.

---

## `--config` with a number out of range ends the program with an exception

`{"window_pre_ms": 1e999}` parses as a file but not as a number: nlohmann/json throws `out_of_range`, while
`src/cli_parser.cpp` catches only `parse_error`. The exception leaves `parse_cli_arguments` and the process ends with
`terminate`. Found by fuzzing. Fixed here by catching `nlohmann::json::exception`, so the answer is the usual usage
error (exit 2). The fix is platform neutral.

Test: `test_hostile_config_files` in `tests/linux/test_unprivileged_cli.cpp`.

## A session bundle can keep half a line after a failed write

`SessionBundleWriter` appends one JSON object per line. When the disk is full, part of a line may reach the file, and the
next successful write continues on the same line: two reports are lost for a JSONL reader instead of one. Fixed
here in `src/session_bundle.cpp`: after a failed write the file is cut back to its size before that line. The
fix is platform neutral.

Test: `tests/linux/test_session_bundle_linux.cpp`, with a file size limit. The live case `faults` does it with a full disk.

## JSON and CSV reports are not written atomically (not fixed)

`JsonReporter::save_to_file` and `csv::export_to_file` open the final path and truncate it. With `--output FILE`
the previous report is gone before the new one is complete, and a reader can see an empty or partial file. With a full
disk the files stay with 0 bytes (seen in the live case `faults`); the error is printed. A temporary file in the same
directory followed by a rename would solve both.

## Rotation can delete the open file of another session (not fixed)

Rotation in an output directory removes the oldest files that match the name pattern, whoever wrote them. Two sessions
with the same `--output-dir` share the limit of 100 files, so a long session can lose its own bundle to a newer one. On Linux the
deleted file keeps growing without a name; on Windows the deletion fails while the file is open, depending
on the sharing mode (not tested). A lock file, or skipping files modified in the last minutes, would avoid it.

## `test_frame_pacing` can fail under ThreadSanitizer

3 of 40 runs on a loaded machine. `upsert` on the shared table gives up after 8 attempts when another thread keeps
changing the slot, and the test ignores its return value. The slowdown of the sanitizer makes that likely. No data race
was reported. This fork makes the test repeat an `upsert` that gave up: it stopped the automatic tests on GitHub once,
and failed here in 1 of 60 runs on two cores; after the change, 0 of 300.

## Warnings of GCC 12 (not fixed)

- `src/ndjson_writer.cpp:224`: `-Wrestrict`, in a string concatenation. Probably the known false positive of GCC 12, not checked.
- `include/stuttometer/fixed_table.hpp:86`: `-Wclass-memaccess`, `memset` on a type with a constructor.
