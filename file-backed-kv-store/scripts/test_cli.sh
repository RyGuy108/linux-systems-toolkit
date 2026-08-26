#!/usr/bin/env bash
set -euo pipefail

if [[ $# -ne 2 ]]; then
  echo "usage: test_cli.sh KVSTORE_BINARY OUTPUT_DIRECTORY" >&2
  exit 2
fi

kvstore_binary=$1
output_directory=$2
database="$output_directory/cli-test.db"
concurrent_database="$output_directory/concurrent-test.db"

mkdir -p "$output_directory"
rm -f "$database" "$database.lock" \
  "$concurrent_database" "$concurrent_database.lock"

[[ $("$kvstore_binary" --version) == "kvstore 1.0.0" ]]

"$kvstore_binary" --db "$database" put username ryan >/dev/null
"$kvstore_binary" --db "$database" put language cpp >/dev/null
"$kvstore_binary" --db "$database" put greeting "hello systems world" >/dev/null

[[ $("$kvstore_binary" --db "$database" get username) == "ryan" ]]
[[ $("$kvstore_binary" --db "$database" get greeting) == "hello systems world" ]]
[[ $("$kvstore_binary" --db "$database" list lang) == $'language\tcpp' ]]

"$kvstore_binary" --db "$database" put username ryan_shankar >/dev/null
[[ $("$kvstore_binary" --db "$database" get username) == "ryan_shankar" ]]
"$kvstore_binary" --db "$database" delete username >/dev/null

set +e
"$kvstore_binary" --db "$database" get username >/dev/null 2>&1
missing_status=$?
set -e
[[ $missing_status -eq 3 ]]

stats=$("$kvstore_binary" --db "$database" stats)
grep -q '^entries: 2$' <<<"$stats"
grep -q '^records: 5$' <<<"$stats"

"$kvstore_binary" --db "$database" compact >/dev/null
compacted_stats=$("$kvstore_binary" --db "$database" stats)
grep -q '^entries: 2$' <<<"$compacted_stats"
grep -q '^records: 2$' <<<"$compacted_stats"

for index in $(seq 1 24); do
  "$kvstore_binary" --db "$concurrent_database" put \
    "key-$index" "value-$index" >/dev/null &
done
wait

[[ $("$kvstore_binary" --db "$concurrent_database" list | wc -l | tr -d ' ') == 24 ]]
for index in 1 7 24; do
  [[ $("$kvstore_binary" --db "$concurrent_database" get "key-$index") == "value-$index" ]]
done

echo "CLI integration tests passed"
