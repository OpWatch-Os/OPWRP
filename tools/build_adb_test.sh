#!/usr/bin/env bash
# Build a standalone TEST-ONLY recovery image with SELinux permissive in recovery.
# This weakens recovery security and is never part of a release.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
NDK_BIN="${ANDROID_NDK_BIN:-/opt/android-sdk/ndk/28.2.13676358/toolchains/llvm/prebuilt/linux-x86_64/bin}"
STOCK_RECOVERY="${1:-${OPWRP_STOCK_RECOVERY:-/home/zek/opw3_edl_backup/recovery.img}}"
BCB_OFFSET="${OPWRP_BCB_OFFSET:-0}"
OUT_DIR="$ROOT/build/adb-permissive-test"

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
    "$STOCK_RECOVERY" "$OUT_DIR/opwrp-menu" \
    "$OUT_DIR/opwrp-recovery-adb-permissive.img" \
    --bcb-offset "$BCB_OFFSET" --permissive-selinux
python3 "$ROOT/tools/verify_recovery.py" \
    "$STOCK_RECOVERY" "$OUT_DIR/opwrp-recovery-adb-permissive.img" \
    --permissive-selinux

sha256sum "$OUT_DIR/opwrp-menu" "$OUT_DIR/opwrp-recovery-adb-permissive.img" \
    > "$OUT_DIR/SHA256SUMS"
cat > "$OUT_DIR/WARNING.txt" <<'EOF'
TEST-ONLY BUILD — DO NOT RELEASE OR USE ON A LOCKED DEVICE.

This image adds one line to init.recovery.qcom.rc:

    on early-init
        write /sys/fs/selinux/enforce 0

That puts the recovery SELinux policy into permissive mode so adbd can spawn
its shell subprocess despite the missing adbd -> shell transition. It does not
fix the underlying policy and weakens recovery security. Use only for an
unlocked test watch, and restore stock recovery afterwards.
EOF

echo "Test build complete: $OUT_DIR/opwrp-recovery-adb-permissive.img"
echo "WARNING: TEST-ONLY, SELinux permissive in recovery; do not release."
