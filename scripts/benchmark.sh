#!/usr/bin/env bash
set -euo pipefail

if [[ $# -lt 1 || $# -gt 2 ]]; then
  echo "usage: benchmark.sh KVSTORE_BINARY [OPERATION_COUNT]" >&2
  exit 2
fi

kvstore_binary=$1
operation_count=${2:-1000}
benchmark_directory=$(mktemp -d "${TMPDIR:-/tmp}/kvstore-benchmark.XXXXXX")
database="$benchmark_directory/benchmark.db"

cleanup() {
  rm -rf "$benchmark_directory"
}
trap cleanup EXIT

SECONDS=0
for index in $(seq 1 "$operation_count"); do
  "$kvstore_binary" --db "$database" put \
    "key-$index" "value-$index" >/dev/null
done
write_seconds=$SECONDS

SECONDS=0
for index in $(seq 1 "$operation_count"); do
  "$kvstore_binary" --db "$database" get "key-$index" >/dev/null
done
read_seconds=$SECONDS

echo "operations: $operation_count"
echo "durable_put_seconds: $write_seconds"
echo "fresh_process_get_seconds: $read_seconds"
"$kvstore_binary" --db "$database" stats
