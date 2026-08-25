# File-Backed Key-Value Store

A small C++20 command-line database built around an append-only, checksummed
log. It supports durable writes, restart recovery, process-safe access, and
atomic compaction without external libraries.

```bash
./build/kvstore put username ryan
./build/kvstore get username
./build/kvstore list
./build/kvstore delete username
```

## What it demonstrates

- POSIX file descriptors with `open`, `pread`, `write`, `ftruncate`, and `fsync`
- Advisory reader/writer locking with `flock`
- A portable binary record format with CRC-32 checksums
- Recovery from an incomplete or damaged final write
- Atomic file replacement with a temporary file and `rename`
- Bounded allocations when loading untrusted on-disk lengths
- CMake, integration tests, sanitizers, and Ubuntu CI

## Build and test

Requires CMake 3.20 or newer, a C++20 compiler, and a POSIX environment such as
Linux or macOS.

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

For an AddressSanitizer and UndefinedBehaviorSanitizer build:

```bash
cmake -S . -B build-sanitize \
  -DCMAKE_BUILD_TYPE=Debug \
  -DKVSTORE_ENABLE_SANITIZERS=ON
cmake --build build-sanitize --parallel
ctest --test-dir build-sanitize --output-on-failure
```

## Usage

The default database is `kvstore.db`. Use `--db` to select another file.

```text
kvstore [--db PATH] put KEY VALUE
kvstore [--db PATH] get KEY
kvstore [--db PATH] delete KEY
kvstore [--db PATH] list [PREFIX]
kvstore [--db PATH] stats
kvstore [--db PATH] compact
```

Examples:

```bash
./build/kvstore --db data/users.db put username ryan_shankar
./build/kvstore --db data/users.db put language cpp
./build/kvstore --db data/users.db get username
./build/kvstore --db data/users.db list user
./build/kvstore --db data/users.db stats
./build/kvstore --db data/users.db compact
```

`list` prints one escaped `key<TAB>value` pair per line in key order. Backslash,
tab, carriage return, and newline are rendered as `\\`, `\t`, `\r`, and `\n`.
`get` writes the stored value followed by a terminal newline.

## Storage model

Each `put` or `delete` adds one binary record to the end of the database. On
startup, the store replays the records to reconstruct the live map. Updating a
key does not overwrite its earlier record, which keeps mutation logic simple
and makes writes recoverable.

Every record includes a CRC-32 over its metadata and payload. A partial final
record or a final record whose checksum does not match is treated as an
interrupted write: readers ignore it, and the next writer truncates it. Invalid
metadata or checksum damage before the final record is reported as corruption
instead of being silently discarded.

Successful mutations are flushed with `fdatasync` on Linux and `fsync` on other
POSIX platforms before the command prints `OK` or `DELETED`. See
[the on-disk format](docs/on-disk-format.md) for byte-level details.

## Concurrency and compaction

A persistent `DATABASE.lock` sidecar coordinates processes. Read-only commands
take a shared lock; mutations and compaction take an exclusive lock. The lock
is separate from the database inode so it remains correct when compaction
replaces the data file.

`compact` writes one `put` record for each live key to a temporary file in the
same directory, flushes it, atomically renames it over the database, and flushes
the parent directory where supported. A crash before the rename leaves the old
database intact. A crash after the rename exposes the complete compacted file.

## Exit codes

| Code | Meaning |
| ---: | --- |
| `0` | Command succeeded |
| `1` | Storage, I/O, or corruption error |
| `2` | Invalid command or argument |
| `3` | Requested key was not found |

## Benchmark

The included smoke benchmark measures durable writes and reads launched as
fresh processes. The optional second argument sets the operation count.

```bash
./scripts/benchmark.sh ./build/kvstore 1000
```

The implementation intentionally favors clarity and durability over database
scale. It rebuilds the in-memory index for every CLI invocation and keeps all
live keys and values in memory. Natural next steps are a persistent index,
memory-mapped reads, batched writes, and a TCP service layer.
