# Linux Systems Toolkit

A portfolio-focused C++20 monorepo containing two independent Linux systems
programs: a process supervisor and a durable key-value store. Together they
demonstrate process control, signals, pipes, file descriptors, persistence,
checksums, crash recovery, locking, resource limits, and automated testing.

## Projects

### Mini Linux Job Runner

Launches and supervises another command, captures its output, enforces timeouts
and resource limits, forwards signals, retries failures, and writes structured
execution summaries.

```bash
./build/job-runner/job_runner --timeout 10 --log run.log \
  --json-summary run.json -- python3 script.py
```

See [`job-runner/README.md`](job-runner/README.md) for the complete command
reference and implementation details.

### File-Backed Key-Value Store

Stores key-value data in an append-only, checksummed log with durable writes,
restart recovery, process-safe access, and atomic compaction.

```bash
./build/file-backed-kv-store/kvstore put username ryan
./build/file-backed-kv-store/kvstore get username
```

See [`file-backed-kv-store/README.md`](file-backed-kv-store/README.md) for the
storage format and complete command reference.

## Build everything

Requires CMake 3.20 or newer, a C++20 compiler, and Linux or macOS.

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

Build both programs with AddressSanitizer and UndefinedBehaviorSanitizer:

```bash
cmake -S . -B build-sanitize \
  -DCMAKE_BUILD_TYPE=Debug \
  -DLINUX_SYSTEMS_TOOLKIT_ENABLE_SANITIZERS=ON
cmake --build build-sanitize --parallel
ctest --test-dir build-sanitize --output-on-failure
```

Each project remains independently buildable by using its directory as the
CMake source directory.

## Repository layout

```text
linux-systems-toolkit/
├── job-runner/                 Process supervision and resource control
├── file-backed-kv-store/       Durable append-only storage
├── CMakeLists.txt              Combined build entry point
└── .github/workflows/linux.yml Combined Linux CI
```

The two codebases retain their original Git histories. Their standalone
repositories remain available at
[`RyGuy108/linux-job-runner`](https://github.com/RyGuy108/linux-job-runner) and
[`RyGuy108/file-backed-kv-store`](https://github.com/RyGuy108/file-backed-kv-store).

## Future integration

A natural next milestone is to let the job runner persist execution history in
the key-value store. Run IDs could map to exit status, timing, resource usage,
and log paths while both tools continue to work independently.
