#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
NDK_BIN="${ANDROID_NDK_BIN:-/opt/android-sdk/ndk/28.2.13676358/toolchains/llvm/prebuilt/linux-x86_64/bin}"
STOCK_RECOVERY="${1:-${OPWRP_STOCK_RECOVERY:-/home/zek/opw3_edl_backup/recovery.img}}"
BCB_OFFSET="${OPWRP_BCB_OFFSET:-0}"
OUT_DIR="$ROOT/build"

if [[ ! -x "$NDK_BIN/armv7a-linux-androideabi21-clang" ]]; then
    echo "Android NDK compiler not found: $NDK_BIN" >&2
    exit 1
fi
if [[ ! -f "$STOCK_RECOVERY" ]]; then
    echo "Stock recovery image not found: $STOCK_RECOVERY" >&2
    exit 1
fi

mkdir -p "$OUT_DIR"
"$NDK_BIN/armv7a-linux-androideabi21-clang" \
    -static -Os -Wall -Wextra -Werror -D_FILE_OFFSET_BITS=64 \
    -o "$OUT_DIR/opwrp-menu" "$ROOT/src/opwrp-menu.c" -lm
"$NDK_BIN/llvm-strip" --strip-all "$OUT_DIR/opwrp-menu"

python3 "$ROOT/tools/pack_recovery.py" \
    "$STOCK_RECOVERY" "$OUT_DIR/opwrp-menu" "$OUT_DIR/opwrp-recovery-experimental.img" \
    --bcb-offset "$BCB_OFFSET"
python3 "$ROOT/tools/verify_recovery.py" \
    "$STOCK_RECOVERY" "$OUT_DIR/opwrp-recovery-experimental.img"
python3 "$ROOT/tools/simulate.py"

sha256sum "$OUT_DIR/opwrp-menu" "$OUT_DIR/opwrp-recovery-experimental.img" \
    > "$OUT_DIR/SHA256SUMS"
echo "Build complete. Image is offline/experimental and must not be flashed."
