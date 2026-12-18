#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
SRC="$ROOT/tools/magisk/opwrp-disable-recovery-restore"
OUT="$ROOT/build/opwrp-disable-recovery-restore.zip"

chmod 0755 \
    "$SRC/post-fs-data.sh" \
    "$SRC/system/vendor/bin/install-recovery.sh"

mkdir -p "$ROOT/build"
rm -f "$OUT"
(
    cd "$SRC"
    zip -q -r -X "$OUT" \
        module.prop \
        post-fs-data.sh \
        system/vendor/bin/install-recovery.sh
)

echo "Built Magisk module: $OUT"
unzip -l "$OUT"
