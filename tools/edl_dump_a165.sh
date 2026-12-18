#!/usr/bin/env bash
# Read-only EDL dump for OPWWE251 A.165. Uses only `edl r` (no write/erase).
set -euo pipefail

EDL="${EDL_BIN:-/home/zek/.local/share/edl-pr829/.venv/bin/edl}"
LOADER="${EDL_LOADER:-/home/zek/Pobrane/opluswatch2/OWWE251_extracted_SERVICE_contents/OWWE251_extracted/fh_mcu.elf}"
OUT="${1:-/home/zek/OPWRP/opwrp-edl-dump}"
FORCE="${EDL_FORCE:-0}"

[[ -x "$EDL" ]] || { echo "Missing edl: $EDL" >&2; exit 1; }
[[ -f "$LOADER" ]] || { echo "Missing loader: $LOADER" >&2; exit 1; }

parts=(misc recovery boot init_boot vendor_boot dtbo vbmeta vbmeta_system)
sizes=(1048576 71303168 100663296 8388608 100663296 10485760 65536 65536)
hashes=(
  ""
  "a0659108a5f96cb175dfac2e9287c7785015e3963f53de8523e075e7ea09ff4e"
  "4565f618d089109e5f504423d23adfd93d041714aff78d0c8fb39bcf49560ff4"
  "24c459a426eef30db7fc774bc89682f2c1d050d3746d9607d96fa1e4fb5232d0"
  "622b0669f4e5164ad95e5d077268775e06edc07c982d6e4c40856a71d6a6fe4c"
  "d44faa871802ec3a3491af8b95bec0d45d6efdcf5cc6295262b562c39acb53b0"
  "6d56631ba403d9be8e6d2ae22ff2550c20c5bd66e9b025728d5c9f6efeb78f69"
  "3cc8e9a4d9a8e0d412e355c5ee7ae569d134b2e1244d8128120583db57cce4e1"
)

if [[ -d "$OUT" && "$FORCE" != "1" ]] && find "$OUT" -maxdepth 1 -name '*.img' | grep -q .; then
  echo "Output already has .img files: $OUT" >&2
  echo "Move them or set EDL_FORCE=1 to overwrite dump files." >&2
  exit 2
fi
mkdir -p "$OUT"

part_csv=$(IFS=,; echo "${parts[*]}")
file_list=()
for p in "${parts[@]}"; do file_list+=("$OUT/$p.img"); done
file_csv=$(IFS=,; echo "${file_list[*]}")

extra=()
if [[ -n "${EDL_EXTRA_ARGS:-}" ]]; then
  read -r -a extra <<< "$EDL_EXTRA_ARGS"
fi

echo "EDL read-only dump: $part_csv"
echo "Loader: $LOADER"
echo "Output: $OUT"
echo "NOTE: only 'edl r' is invoked; no write, erase, reset, or format commands."
"$EDL" --loader="$LOADER" "${extra[@]}" r "$part_csv" "$file_csv" 2>&1 | tee "$OUT/edl_read.log"

rc=0
for i in "${!parts[@]}"; do
  p="${parts[$i]}"
  f="$OUT/$p.img"
  if [[ ! -f "$f" ]]; then
    echo "MISSING $p ($f)" >&2
    rc=1
    continue
  fi
  actual_size=$(stat -c %s "$f")
  actual_sha=$(sha256sum "$f" | awk '{print $1}')
  printf '%-14s %10s bytes  %s\n' "$p" "$actual_size" "$actual_sha"
  if [[ "$actual_size" != "${sizes[$i]}" ]]; then
    echo "  WARN: expected size ${sizes[$i]} for $p" >&2
    rc=1
  fi
  expected="${hashes[$i]}"
  if [[ -n "$expected" && "$actual_sha" != "$expected" ]]; then
    echo "  WARN: SHA-256 differs from expected for $p (expected $expected)" >&2
    rc=1
  fi
done

if [[ -f "$OUT/misc.img" ]]; then
  echo
  echo "=== misc first 2048 bytes ==="
  xxd -l 2048 "$OUT/misc.img"
  echo
  echo "=== misc BCB summary ==="
  python3 - "$OUT/misc.img" <<'PY'
from pathlib import Path
import sys
p = Path(sys.argv[1])
data = p.read_bytes()
print("misc size:", len(data))
print("command[0:32]:", repr(data[0:32].split(b"\0", 1)[0]))
print("status[32:64]:", repr(data[32:64].split(b"\0", 1)[0]))
print("recovery[64:832] head:", repr(data[64:128].split(b"\0", 1)[0]))
print("first 2048 nonzero bytes:", sum(1 for b in data[:2048] if b))
print("bytes after 2048 nonzero:", sum(1 for b in data[2048:] if b))
if len(data) > 2048:
    nz = next((i for i in range(2048, len(data)) if data[i]), None)
    if nz is not None:
        print("first nonzero byte after 2048:", hex(nz), hex(data[nz]))
PY
fi

exit "$rc"
