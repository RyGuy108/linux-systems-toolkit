# Linux Systems Toolkit

Two standalone C++20 tools with a shared CMake build. The [job runner](job-runner/README.md) launches commands in their own process groups, polls nonblocking output pipes, and handles signals, timeouts, and retries. The [key-value store](file-backed-kv-store/README.md) replays a checksummed append-only log and compacts it with an atomic file replacement. Each tool also builds on its own.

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
