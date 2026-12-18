#!/usr/bin/env python3
"""Exercise the real menu renderer/logic and export round-watch screenshots."""

import pathlib
import shutil
import subprocess
import tempfile

from PIL import Image, ImageDraw


ROOT = pathlib.Path(__file__).resolve().parents[1]
WIDTH = HEIGHT = 466
CENTER = (233, 233)
RADIUS = 233


def ppm_to_image(path):
    data = path.read_bytes()
    header = b"P6\n466 466\n255\n"
    if not data.startswith(header):
        raise RuntimeError(f"unexpected framebuffer capture header: {path}")
    pixels = data[len(header) :]
    if len(pixels) != WIDTH * HEIGHT * 3:
        raise RuntimeError(f"wrong framebuffer size in {path}: {len(pixels)}")
    return Image.frombytes("RGB", (WIDTH, HEIGHT), pixels)


def assert_round_clipped(image, state):
    pixels = image.load()
    for y in range(HEIGHT):
        dy = y - CENTER[1]
        for x in range(WIDTH):
            dx = x - CENTER[0]
            if dx * dx + dy * dy > RADIUS * RADIUS and pixels[x, y] != (0, 0, 0):
                raise RuntimeError(
                    f"{state}: non-black pixel outside the round panel at {(x, y)}"
                )


def export_state(output_dir, state, ppm_path):
    raw = ppm_to_image(ppm_path)
    assert_round_clipped(raw, state)
    raw_path = output_dir / f"{state}_raw.png"
    raw.save(raw_path)

    preview = raw.convert("RGBA")
    pixels = preview.load()
    for y in range(HEIGHT):
        dy = y - CENTER[1]
        for x in range(WIDTH):
            dx = x - CENTER[0]
            if dx * dx + dy * dy > RADIUS * RADIUS:
                pixels[x, y] = (0, 0, 0, 0)

    draw = ImageDraw.Draw(preview)
    inset = 232
    draw.ellipse(
        (CENTER[0] - inset, CENTER[1] - inset, CENTER[0] + inset, CENTER[1] + inset),
        outline=(116, 150, 157, 115),
        width=1,
    )
    preview_path = output_dir / f"{state}_round.png"
    preview.save(preview_path)
    return preview


def main():
    output_dir = ROOT / "build/screenshots"
    output_dir.mkdir(parents=True, exist_ok=True)
    for path in output_dir.glob("*.png"):
        path.unlink()

    compiler = shutil.which("clang")
    if not compiler:
        raise SystemExit(
            "clang is required for the host-compiled real renderer capture"
        )

    states = {
        "boot_adb": ("w", 0),
        "key_volumedown": ("n", 0),
        "crown_threshold_both": ("du", 0),
        "crown_direction_reset": ("d-", 0),
        "crown_positive": ("+", 0),
        "crown_negative": ("-", 0),
        "crown_recoil": ("+~-", 0),
        "crown_inverted": ("+", 1),
        "fastbootd_requested": ("nnnpw", 0),
        "sideload_requested": ("nnpw", 0),
        "info_status": ("nnnnnpw", 0),
        "bcb_error": ("p", 0),
    }

    with tempfile.TemporaryDirectory(prefix="opwrp-capture-") as temporary:
        temporary_path = pathlib.Path(temporary)
        binary = temporary_path / "opwrp-menu-host"
        subprocess.run(
            [
                compiler,
                "-O2",
                "-Wall",
                "-Wextra",
                "-D_FILE_OFFSET_BITS=64",
                f"-I{ROOT / 'tests/include'}",
                "-o",
                str(binary),
                str(ROOT / "src/opwrp-menu.c"),
                "-lm",
            ],
            check=True,
        )

        previews = []
        for state, (keys, invert) in states.items():
            run_dir = temporary_path / state
            run_dir.mkdir()
            frames_dir = run_dir / "frames"
            frames_dir.mkdir()
            misc_path = run_dir / "misc.bin"
            config_path = run_dir / "opwrp.conf"
            original_misc = bytes((index * 37 + 11) & 0xFF for index in range(4096))
            if state == "bcb_error":
                misc_path = run_dir / "missing" / "misc.bin"
                misc_path.parent.mkdir()
                misc_path.parent.rmdir()
            else:
                misc_path.write_bytes(original_misc)
            config_path.write_text(
                "nav_key=114\n"
                "select_key=116\n"
                "wheel_step=30\n"
                f"wheel_invert={invert}\n"
                "wheel_recoil_max=1\n"
                "wheel_idle_ms=120\n"
                "wheel_recoil_window_ms=350\n"
                "bcb_command_offset=64\n"
            )
            command = [
                str(binary),
                "--sim",
                "--misc",
                str(misc_path),
                "--config",
                str(config_path),
                "--dump",
                str(frames_dir),
                "--keys",
                keys,
                "--idle",
                "30" if state == "bcb_error" else "3",
            ]
            process = subprocess.Popen(
                command, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True
            )
            try:
                stdout, stderr = process.communicate(
                    timeout=2 if state == "bcb_error" else 15
                )
            except subprocess.TimeoutExpired:
                if state != "bcb_error":
                    process.kill()
                    stdout, stderr = process.communicate()
                    raise RuntimeError(
                        f"{state}: simulation timed out\n{stdout}{stderr}"
                    )
                process.terminate()
                stdout, stderr = process.communicate(timeout=3)
            output = stdout + stderr

            if (
                state == "crown_recoil"
                and "crown recoil ignored delta=-1" not in output
            ):
                raise RuntimeError("trailing REL_WHEEL=-1 recoil was not damped")
            if state == "crown_recoil" and (
                output.count("scroll down") != 3 or output.count("scroll up") != 3
            ):
                raise RuntimeError(
                    "crown burst/recoil produced an unexpected number of steps"
                )
            if state == "key_volumedown" and "key script code=114" not in output:
                raise RuntimeError("KEY_VOLUMEDOWN simulation did not use code 114")
            if state == "info_status" and "key script code=116" not in output:
                raise RuntimeError("KEY_POWER simulation did not use code 116")
            if state == "crown_threshold_both" and (
                "scroll down" not in output or "scroll up" not in output
            ):
                raise RuntimeError(
                    "35-unit positive/negative threshold was not exercised"
                )
            if state == "crown_inverted" and "scroll up" not in output:
                raise RuntimeError("wheel_invert did not reverse crown polarity")
            if state == "crown_direction_reset" and "direction changed" not in output:
                raise RuntimeError(
                    "partial accumulator did not reset on direction change"
                )
            if (
                state == "fastbootd_requested"
                and "SIM: sys.usb.config=fastboot" not in output
            ):
                raise RuntimeError("FASTBOOTD USB request was not exercised")
            if (
                state == "sideload_requested"
                and "SIM: exec /system/bin/recovery --sideload" not in output
            ):
                raise RuntimeError("stock recovery sideload handoff was not exercised")
            if state == "bcb_error" and "BCB command clear failed" not in output:
                raise RuntimeError("BCB failure notice was not reached")
            if state == "info_status" and "INFO screen opened" not in output:
                raise RuntimeError("INFO status screen was not reached")

            if state != "bcb_error":
                changed_misc = misc_path.read_bytes()
                expected_misc = bytearray(original_misc)
                expected_misc[64:96] = bytes(32)
                if changed_misc != expected_misc:
                    raise RuntimeError(
                        f"{state}: simulation wrote outside the 32-byte BCB field"
                    )

            frames = sorted(frames_dir.glob("frame_*.ppm"))
            if not frames:
                raise RuntimeError(f"{state}: renderer emitted no framebuffer")
            preview = export_state(output_dir, state, frames[-1])
            previews.append((state, preview))

    cell_width, cell_height = 490, 520
    columns = 4
    rows = (len(previews) + columns - 1) // columns
    sheet = Image.new("RGB", (columns * cell_width, rows * cell_height), (7, 12, 16))
    draw = ImageDraw.Draw(sheet)
    for index, (state, preview) in enumerate(previews):
        x = (index % columns) * cell_width + 12
        y = (index // columns) * cell_height + 10
        sheet.alpha_composite(preview, (x, y)) if sheet.mode == "RGBA" else sheet.paste(
            preview.convert("RGB"), (x, y)
        )
        draw.text(
            (x, y + HEIGHT + 6), state.replace("_", " ").upper(), fill=(175, 205, 210)
        )
    sheet.save(output_dir / "contact_sheet.png")

    print(f"Renderer: host-compiled src/opwrp-menu.c and src/ui.h (not QEMU)")
    print(f"Screenshots: {len(previews)} states, raw and round-masked PNGs, 466x466")
    print(f"Contact sheet: {output_dir / 'contact_sheet.png'}")
    print(
        "Input simulation: KEY_VOLUMEDOWN=114, KEY_POWER=116, signed REL_WHEEL bursts, delayed -1 recoil"
    )
    print("Round-screen clipping assertion: PASS")


if __name__ == "__main__":
    main()
