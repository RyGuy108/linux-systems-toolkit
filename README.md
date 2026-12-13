# Linux Systems Toolkit

Two standalone C++20 tools with a shared CMake build. The [job runner](job-runner/README.md) launches commands in their own process groups, polls nonblocking output pipes, and handles signals, timeouts, and retries. The [key-value store](file-backed-kv-store/README.md) replays a checksummed append-only log and compacts it with an atomic file replacement. Each tool also builds on its own.

## See it run

These are real runs of both tools from the shared build on Linux. The [job runner](job-runner/README.md) and [key-value store](file-backed-kv-store/README.md) READMEs describe each tool in more detail.

![job_runner killing a job that ignores SIGTERM, then retrying a failing job until it succeeds](docs/images/job-runner-timeout-restarts.png)

1. **Timeout escalation:** the job ignores SIGTERM, so after the 0.5 second grace period the runner sends SIGKILL to its process group.
2. **JSON summary:** the summary file records `timed_out`, the killing signal (9) and the runtime.
3. **Restarts:** with `--restarts 2`, a workload that fails twice (exit code 7) succeeds on the third attempt.

![kvstore detecting a torn final write, then compacting 300 overwrites down to one record](docs/images/kvstore-recovery-compaction.png)

1. **Torn tail:** after cutting 4 bytes off the last record, replay ignores it and reports 29 recoverable tail bytes.
2. **Compaction:** the writer drops the torn tail, then `compact` rewrites only live data and atomically replaces the file.
3. **Result:** the key keeps its last value, 300, in a 27-byte file.

To reproduce, build as shown below and run the commands at the top of each image from the repository root. The workload binary comes from `job-runner/examples/test_workload.cpp`.

## Build and run

Use CMake 3.20+, a C++20 compiler, and Linux or macOS.

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

```bash
./build/job-runner/job_runner --timeout 10 --log run.log --json-summary run.json -- sh -c 'echo hello'
./build/file-backed-kv-store/kvstore --db demo.db put language cpp
./build/file-backed-kv-store/kvstore --db demo.db get language
```

Configure with `-DLINUX_SYSTEMS_TOOLKIT_ENABLE_SANITIZERS=ON` in a separate build directory for ASan and UBSan.
