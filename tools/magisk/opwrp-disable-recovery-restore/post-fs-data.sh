#!/system/bin/sh
# Fallback for devices where Magisk does not magic-mount /vendor/bin.
MODDIR=${0%/*}
TARGET=/vendor/bin/install-recovery.sh
SRC="$MODDIR/system/vendor/bin/install-recovery.sh"

if [ -f "$SRC" ] && [ -f "$TARGET" ]; then
    if ! grep -q "OPWRP: disable vendor recovery restore" "$TARGET" 2>/dev/null; then
        mount --bind "$SRC" "$TARGET" 2>/dev/null || true
    fi
fi
