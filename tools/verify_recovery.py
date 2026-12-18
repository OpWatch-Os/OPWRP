#!/usr/bin/env python3
"""Verify OPWRP's offline image structure and preserved partition tail."""

import argparse
import gzip
import pathlib
import re
import struct
import subprocess
import sys
import tempfile


def align(value, boundary):
    return (value + boundary - 1) & ~(boundary - 1)


def parse_cpio(data):
    entries = {}
    order = []
    offset = 0
    while True:
        if data[offset : offset + 6] != b"070701":
            raise ValueError(f"invalid CPIO magic at {offset}")
        fields = [
            int(data[offset + 6 + i * 8 : offset + 14 + i * 8], 16) for i in range(13)
        ]
        name_size, file_size = fields[11], fields[6]
        name_start = offset + 110
        name_end = name_start + name_size
        name = data[name_start : name_end - 1].decode("utf-8")
        file_start = align(name_end, 4)
        file_end = file_start + file_size
        if name in entries:
            raise ValueError(f"duplicate CPIO path: {name}")
        entries[name] = (fields, data[file_start:file_end])
        order.append(name)
        offset = align(file_end, 4)
        if name == "TRAILER!!!":
            return entries, order


def footer_offset(path):
    result = subprocess.run(
        ["avbtool", "info_image", "--image", path],
        check=True,
        capture_output=True,
        text=True,
    )
    match = re.search(r"^VBMeta offset:\s+(\d+)$", result.stdout, re.MULTILINE)
    if not match:
        raise ValueError("avbtool did not report a VBMeta offset")
    return int(match.group(1)), result.stdout


def ramdisk(image):
    if image[:8] != b"ANDROID!":
        raise ValueError("not an Android boot image")
    kernel_size, compressed_size = struct.unpack_from("<II", image, 8)
    version = struct.unpack_from("<I", image, 40)[0]
    header_size = struct.unpack_from("<I", image, 20)[0]
    page_size = 4096
    if (kernel_size, version, header_size) != (0, 4, 1584):
        raise ValueError("not the expected v4 ramdisk-only image")
    return image[4096 : 4096 + compressed_size], gzip.decompress(
        image[4096 : 4096 + compressed_size]
    )


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("stock_recovery")
    parser.add_argument("experimental_recovery")
    parser.add_argument(
        "--permissive-selinux",
        action="store_true",
        help="require the test-only recovery permissive switch",
    )
    args = parser.parse_args()

    stock = open(args.stock_recovery, "rb").read()
    candidate = open(args.experimental_recovery, "rb").read()
    if len(candidate) != len(stock):
        raise ValueError(f"partition size changed: {len(candidate)} != {len(stock)}")
    stock_offset, stock_avb = footer_offset(args.stock_recovery)
    candidate_offset, candidate_avb = footer_offset(args.experimental_recovery)
    if stock_offset != candidate_offset:
        raise ValueError("AVB footer offset changed")
    if candidate[stock_offset:] != stock[stock_offset:]:
        raise ValueError("partition tail/footer is not byte-identical to the source")

    stock_gzip, stock_raw = ramdisk(stock)
    candidate_gzip, candidate_raw = ramdisk(candidate)
    old, _ = parse_cpio(stock_raw)
    new, order = parse_cpio(candidate_raw)
    added = sorted(set(new) - set(old))
    dropped = sorted(set(old) - set(new))
    changed = sorted(
        path for path in old.keys() & new.keys() if old[path][1] != new[path][1]
    )
    expected_added = ["system/bin/opwrp-menu", "system/etc/opwrp.conf"]
    expected_changed = ["init.recovery.qcom.rc", "system/etc/init/hw/init.rc"]
    expected_dropped = [f"res/images/loop{index:05d}.png" for index in range(3, 91)]
    if (
        added != expected_added
        or changed != expected_changed
        or dropped != expected_dropped
    ):
        raise ValueError(
            f"unexpected ramdisk changes: added={added}, changed={changed}, dropped={dropped}"
        )

    seen = set()
    for path in order:
        parent = path.rsplit("/", 1)[0] if "/" in path else ""
        if parent and parent not in seen:
            raise ValueError(f"{path} appears before parent {parent}")
        seen.add(path)

    menu = new["system/bin/opwrp-menu"][1]
    if not menu.startswith(b"\x7fELF") or menu[4] != 1 or menu[5] != 1:
        raise ValueError("menu ELF is not 32-bit little-endian")
    if not new["system/bin/opwrp-menu"][0][1] & 0o111:
        raise ValueError("menu CPIO mode is not executable")
    init_rc = new["system/etc/init/hw/init.rc"][1]
    qcom_rc = new["init.recovery.qcom.rc"][1]
    required_init = (
        b"service recovery /system/bin/opwrp-menu\n",
        b"on property:sys.usb.config=adb\n    start adbd",
        b"on property:sys.usb.config=fastboot\n    start fastbootd",
    )
    required_qcom = (
        b"setprop sys.usb.controller 4e00000.dwc3",
        b"write /sys/class/udc/4e00000.dwc3/device/../mode peripheral",
        b"setprop sys.usb.config adb",
        b"service opwrp-watchdog /system/bin/opwrp-menu --deadman",
        b"property:init.svc.opwrp-watchdog=stopped",
    )
    if any(token not in init_rc for token in required_init):
        raise ValueError("ADB/fastbootd init service wiring is incomplete")
    permissive_token = b"write /sys/fs/selinux/enforce 0"
    if args.permissive_selinux:
        if permissive_token not in qcom_rc:
            raise ValueError("test-only permissive SELinux switch is missing")
    elif permissive_token in qcom_rc:
        raise ValueError("test-only permissive SELinux switch in non-test build")
    if any(token not in qcom_rc for token in required_qcom):
        raise ValueError("USB bringup or watchdog init wiring is incomplete")
    if stock_gzip == candidate_gzip:
        raise ValueError("ramdisk unexpectedly unchanged")

    # Give avbtool the partition's expected basename so it checks the embedded
    # footer and recovery hash descriptor against this modified body.
    with tempfile.TemporaryDirectory(prefix="opwrp-avb-check-") as temporary:
        recovery_path = pathlib.Path(temporary) / "recovery.img"
        recovery_path.symlink_to(pathlib.Path(args.experimental_recovery).resolve())
        avb_check = subprocess.run(
            ["avbtool", "verify_image", "--image", str(recovery_path)],
            capture_output=True,
            text=True,
        )
        avb_output = avb_check.stdout + avb_check.stderr
        if (
            avb_check.returncode == 0
            or "does not match digest in descriptor" not in avb_output
        ):
            raise ValueError(
                "expected the preserved AVB footer to reject the modified recovery body"
            )

    print(f"partition bytes: {len(candidate)}")
    print(
        f"AVB footer offset: {candidate_offset}; source footer preserved byte-for-byte"
    )
    print(f"ramdisk gzip: {len(stock_gzip)} -> {len(candidate_gzip)} bytes")
    print(f"added: {', '.join(added)}")
    print(f"changed: {', '.join(changed)}")
    print(f"dropped cosmetic update animation frames: {len(dropped)}")
    print("OPWRP experimental image structure: PASS")
    print(
        "AVB footer signature: valid under embedded key; recovery digest check: EXPECTED FAIL"
    )
    print("Source AVB details:")
    print("\n".join(stock_avb.splitlines()[:14]))
    print("Candidate AVB details:")
    print("\n".join(candidate_avb.splitlines()[:14]))


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        print(f"verification failed: {error}", file=sys.stderr)
        sys.exit(1)
