#!/usr/bin/env bash
# Local PC test helper for OPWRP. Does not flash or touch a device.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"

usage() {
    cat <<'EOF'
Usage:
  ./tools/test_on_pc.sh [sim]             Run the full offline simulation, checks and screenshots
  ./tools/test_on_pc.sh keys '<sequence>' Run the real host-compiled renderer with custom keys
  ./tools/test_on_pc.sh qemu              Run the ARM32 menu under qemu-arm (needs PID namespaces)
  ./tools/test_on_pc.sh image [stock.img] Rebuild and structurally verify the experimental image

Key sequence for "keys" (default blank means idle timeout):
  n / v  crown click                  KEY_VOLUMEDOWN = 114
  p      bottom button                KEY_POWER = 116
  +      crown burst                 +103 units, 3 menu steps
  -      crown burst                 -107 units, 3 menu steps
  d / u  small wheel step            +35 / -35 units, 1 menu step
  ~      trailing recoil              -1 unit, ignored inside the quiet window
  w      wait ~1 second

Examples:
  ./tools/test_on_pc.sh
  ./tools/test_on_pc.sh keys 'np'
  ./tools/test_on_pc.sh keys 'nnp'
  ./tools/test_on_pc.sh keys '+~-'
  OPWRP_STOCK_RECOVERY=/path/to/recovery.img ./tools/test_on_pc.sh image
EOF
}

require_host_deps() {
    command -v clang >/dev/null 2>&1 || {
        echo "Error: clang is required" >&2
        exit 1
    }
    command -v python3 >/dev/null 2>&1 || {
        echo "Error: python3 is required" >&2
        exit 1
    }
    python3 -c 'import PIL' >/dev/null 2>&1 || {
        echo "Error: Python Pillow is required (pip install pillow / python3-pil)" >&2
        exit 1
    }
}

write_host_config() {
    local dir="$1"
    python3 - "$dir" <<'PY'
from pathlib import Path
import sys
base = Path(sys.argv[1])
(base / "misc.bin").write_bytes(bytes(4096))
(base / "opwrp.conf").write_text(
    "# Host PC test configuration (local defaults)\n"
    "nav_key=114\n"
    "select_key=116\n"
    "wheel_step=30\n"
    "wheel_invert=0\n"
    "wheel_recoil_max=1\n"
    "wheel_idle_ms=120\n"
    "wheel_recoil_window_ms=350\n"
    "bcb_command_offset=0\n"
    "drm_device=/dev/dri/card0\n"
    "drm_fourcc=0x34324258\n"
    "pixel_swap_rb=1\n"
    "display_attempts=3\n"
)
PY
}

make_contact_png() {
    local frames="$1"
    local out="$2"
    python3 - "$frames" "$out" <<'PY'
from pathlib import Path
from PIL import Image
import sys
frames = sorted(Path(sys.argv[1]).glob("frame_*.ppm"))
if not frames:
    raise SystemExit("No frame_*.ppm files produced")
for i, frame in enumerate(frames):
    raw = frame.read_bytes()
    header = b"P6\n466 466\n255\n"
    if not raw.startswith(header):
        raise SystemExit(f"Bad PPM header: {frame}")
    image = Image.frombytes("RGB", (466, 466), raw[len(header):])
    image.save(frames[0].parent / f"frame_{i:03d}.png")
print(f"Frames: {len(frames)}; PNGs in {frames[0].parent}")
print(f"Last frame: {frames[0].parent / f'frame_{len(frames)-1:03d}.png'}")
PY
}

mode="${1:-sim}"

case "$mode" in
    -h|--help|help)
        usage
        ;;
    sim)
        require_host_deps
        exec python3 "$ROOT/tools/simulate.py"
        ;;
    keys)
        require_host_deps
        keys="${2:-}"
        out="$ROOT/build/pc-test/keys"
        rm -rf "$out"
        mkdir -p "$out/frames"
        clang -O2 -Wall -Wextra -D_FILE_OFFSET_BITS=64 \
            -I"$ROOT/tests/include" \
            -o "$out/opwrp-menu-host" "$ROOT/src/opwrp-menu.c" -lm
        write_host_config "$out"
        "$out/opwrp-menu-host" --sim --misc "$out/misc.bin" \
            --config "$out/opwrp.conf" --dump "$out/frames" \
            --keys "$keys" --idle "${OPWRP_IDLE:-3}" 2>"$out/menu.log"
        echo "Menu log: $out/menu.log"
        make_contact_png "$out/frames" "$out/frame"
        ;;
    qemu)
        require_host_deps
        command -v qemu-arm >/dev/null 2>&1 || {
            echo "Error: qemu-arm is required (package qemu-user)" >&2
            exit 1
        }
        [[ -x "$ROOT/build/opwrp-menu" ]] || {
            echo "Error: build/opwrp-menu is missing; run './tools/test_on_pc.sh image <stock.img>'" >&2
            exit 1
        }
        out="$ROOT/build/pc-test/qemu"
        rm -rf "$out"
        mkdir -p "$out/frames"
        write_host_config "$out"
        if ! unshare -pf --mount-proc true >/dev/null 2>&1; then
            echo "Error: PID namespaces are blocked here." >&2
            echo "Run this command on your PC with sudo or enable user namespaces:" >&2
            echo "  sudo unshare -pf --mount-proc qemu-arm $ROOT/build/opwrp-menu \\" >&2
            echo "    --sim --misc $out/misc.bin --config $out/opwrp.conf \\" >&2
            echo "    --dump $out/frames --keys '${OPWRP_KEYS:-w}' --idle 3" >&2
            exit 1
        fi
        unshare -pf --mount-proc qemu-arm "$ROOT/build/opwrp-menu" \
            --sim --misc "$out/misc.bin" --config "$out/opwrp.conf" \
            --dump "$out/frames" --keys "${OPWRP_KEYS:-w}" \
            --idle "${OPWRP_IDLE:-3}" 2>"$out/menu.log"
        echo "Menu log: $out/menu.log"
        make_contact_png "$out/frames" "$out/frame"
        ;;
    image|full)
        require_host_deps
        stock="${2:-${OPWRP_STOCK_RECOVERY:-/home/zek/opw3_edl_backup/recovery.img}}"
        exec "$ROOT/tools/build.sh" "$stock"
        ;;
    *)
        echo "Unknown mode: $mode" >&2
        usage >&2
        exit 2
        ;;
esac
