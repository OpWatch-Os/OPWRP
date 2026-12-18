#!/usr/bin/env python3
"""Build an offline OPWRP experiment from the exact stock recovery partition.

The output preserves the complete original partition tail, including its now-
stale AVB footer. It is an analysis artifact and is not flash-ready.
"""

import argparse
import gzip
import os
import re
import struct
import subprocess
import sys

FOOTER_MARGIN = 65536
STOCK_SERVICE = b"service recovery /system/bin/recovery\n"
MENU_SERVICE = b"service recovery /system/bin/opwrp-menu\n"
DEADMAN_RC = b"""

# A.165 live telemetry: ro.boot.usbcontroller is absent in Android, while the
# UDC is 4e00000.dwc3. Set it explicitly so configfs can bind the gadget.
on post-fs
    setprop sys.usb.controller 4e00000.dwc3
    write /sys/class/udc/4e00000.dwc3/device/../mode peripheral
    setprop sys.usb.config adb

# The stock sideload composition assumes recovery starts minadbd itself. OPWRP
# hands off to `/system/bin/recovery --sideload` for the actual adb sideload
# session; no adbd is started here on the sideload property.
#
# Keep a watchdog process alive while the menu runs. Its BCB write is limited
# to the configured 32-byte bootloader_message.command field.
service opwrp-watchdog /system/bin/opwrp-menu --deadman
    user root
    group root
    seclabel u:r:recovery:s0
    disabled
    oneshot

on init
    setprop opwrp.watchdog_armed 0
    start opwrp-watchdog
    setprop opwrp.watchdog_armed 1

on property:init.svc.opwrp-watchdog=stopped && property:opwrp.watchdog_armed=1
    setprop sys.powerctl reboot
""".lstrip()


PERMISSIVE_RC = b"""

# Test-only diagnostic build: recovery sepolicy lacks the adbd -> shell
# transition, so adbd's shell subprocess fails selinux_android_setcon().
# Switch the recovery policy to permissive before adbd starts. This does not
# fix the policy and must never be used in a release build.
on early-init
    write /sys/fs/selinux/enforce 0
""".lstrip()


def align(value, boundary):
    return (value + boundary - 1) & ~(boundary - 1)


def parse_cpio(data):
    entries = []
    offset = 0
    while True:
        if data[offset : offset + 6] != b"070701":
            raise ValueError(f"invalid newc CPIO magic at {offset}")
        fields = [
            int(data[offset + 6 + i * 8 : offset + 14 + i * 8], 16) for i in range(13)
        ]
        name_size, file_size = fields[11], fields[6]
        name_start = offset + 110
        name_end = name_start + name_size
        name = data[name_start : name_end - 1].decode("utf-8")
        file_start = align(name_end, 4)
        file_end = file_start + file_size
        entries.append(
            {"fields": fields, "name": name, "data": data[file_start:file_end]}
        )
        offset = align(file_end, 4)
        if name == "TRAILER!!!":
            return entries


def build_cpio(entries):
    output = bytearray()
    for entry in entries:
        fields = list(entry["fields"])
        name = entry["name"].encode("utf-8") + b"\0"
        content = entry["data"]
        fields[6] = len(content)
        fields[11] = len(name)
        output.extend(b"070701")
        output.extend(b"".join(f"{field:08X}".encode("ascii") for field in fields))
        output.extend(name)
        output.extend(b"\0" * (-len(output) % 4))
        output.extend(content)
        output.extend(b"\0" * (-len(output) % 4))
    output.extend(b"\0" * (-len(output) % 512))
    return bytes(output)


def avb_footer_offset(source_path):
    result = subprocess.run(
        ["avbtool", "info_image", "--image", source_path],
        check=True,
        capture_output=True,
        text=True,
    )
    match = re.search(r"^VBMeta offset:\s+(\d+)$", result.stdout, re.MULTILINE)
    if not match:
        raise ValueError("avbtool did not report a VBMeta offset")
    return int(match.group(1))


def add_entry(entries, path, payload, template, inode):
    if any(entry["name"] == path for entry in entries):
        raise ValueError(f"refusing to replace existing CPIO entry: {path}")
    fields = list(template["fields"])
    fields[0] = inode
    fields[6] = len(payload)
    fields[11] = len(path) + 1
    return {"fields": fields, "name": path, "data": payload}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("stock_recovery")
    parser.add_argument("menu_binary")
    parser.add_argument("output_image")
    parser.add_argument("--bcb-offset", type=lambda value: int(value, 0), default=0)
    parser.add_argument(
        "--permissive-selinux",
        action="store_true",
        help="test-only: switch recovery SELinux to permissive for adbd shell diagnostics",
    )
    args = parser.parse_args()

    source = open(args.stock_recovery, "rb").read()
    if source[:8] != b"ANDROID!":
        raise ValueError("source is not an Android boot image")
    kernel_size, ramdisk_size = struct.unpack_from("<II", source, 8)
    header_version = struct.unpack_from("<I", source, 40)[0]
    header_size = struct.unpack_from("<I", source, 20)[0]
    page_size = 4096
    if (header_version, kernel_size, header_size) != (4, 0, 1584):
        raise ValueError(
            "expected an Android boot v4 recovery with no kernel and 4096-byte pages"
        )
    if source[4096:4098] != b"\x1f\x8b":
        raise ValueError("recovery ramdisk is not gzip-compressed")

    footer_offset = avb_footer_offset(args.stock_recovery)
    if footer_offset >= len(source):
        raise ValueError("AVB footer offset is outside the source partition")

    ramdisk = gzip.decompress(source[4096 : 4096 + ramdisk_size])
    entries = parse_cpio(ramdisk)
    original = {entry["name"]: entry["data"] for entry in entries}
    names = [entry["name"] for entry in entries]
    animation_pattern = re.compile(r"^res/images/loop(\d{5})\.png$")
    dropped_animations = []
    retained_entries = []
    for entry in entries:
        match = animation_pattern.match(entry["name"])
        if match and int(match.group(1)) >= 3:
            if entry["fields"][4] != 1:
                raise ValueError(f"refusing to remove hard-linked file {entry['name']}")
            dropped_animations.append(entry["name"])
        else:
            retained_entries.append(entry)
    entries = retained_entries
    for required in (
        "system/bin/recovery",
        "system/etc/init/hw/init.rc",
        "init.recovery.qcom.rc",
    ):
        if names.count(required) != 1:
            raise ValueError(f"expected exactly one CPIO entry named {required}")

    menu = open(args.menu_binary, "rb").read()
    if not menu.startswith(b"\x7fELF") or menu[4] != 1 or menu[5] != 1:
        raise ValueError("menu must be a little-endian ELF32 binary")
    if args.bcb_offset < 0 or args.bcb_offset > 0x10000:
        raise ValueError("BCB command offset must be between 0 and 65536")

    recovery_index = next(
        i for i, entry in enumerate(entries) if entry["name"] == "system/bin/recovery"
    )
    recovery_template = entries[recovery_index]
    next_inode = max(entry["fields"][0] for entry in entries) + 1
    menu_entry = add_entry(
        entries, "system/bin/opwrp-menu", menu, recovery_template, next_inode
    )
    entries.insert(recovery_index + 1, menu_entry)

    config = (
        "# OPWRP experimental configuration for OPWWE251.\n"
        "# A.165 telemetry: crown click KEY_VOLUMEDOWN; bottom button KEY_POWER.\n"
        "# Crown wheel + means down; invert if a later device reports opposite polarity.\n"
        "# Display values follow stock A.127 recovery; verify on the A.165 panel.\n"
        "nav_key=114\n"
        "select_key=116\n"
        "wheel_step=30\n"
        "wheel_invert=0\n"
        "wheel_recoil_max=1\n"
        "wheel_idle_ms=120\n"
        "wheel_recoil_window_ms=350\n"
        f"bcb_command_offset={args.bcb_offset}\n"
        "drm_device=/dev/dri/card0\n"
        "drm_fourcc=0x34324258\n"
        "pixel_swap_rb=1\n"
        "display_attempts=3\n"
    ).encode()
    etc_index = next(
        i for i, entry in enumerate(entries) if entry["name"] == "system/etc"
    )
    config_template = next(
        entry for entry in entries if entry["name"] == "system/etc/init/hw/init.rc"
    )
    entries.insert(
        etc_index + 1,
        add_entry(
            entries, "system/etc/opwrp.conf", config, config_template, next_inode + 1
        ),
    )

    init_rc = next(
        entry for entry in entries if entry["name"] == "system/etc/init/hw/init.rc"
    )
    if init_rc["data"].count(STOCK_SERVICE) != 1:
        raise ValueError("stock recovery init service line did not match exactly once")
    init_rc["data"] = init_rc["data"].replace(
        STOCK_SERVICE, MENU_SERVICE + b"    oneshot\n", 1
    )

    qcom_rc = next(
        entry for entry in entries if entry["name"] == "init.recovery.qcom.rc"
    )
    qcom_rc["data"] = qcom_rc["data"].rstrip(b"\n") + b"\n\n"
    if args.permissive_selinux:
        qcom_rc["data"] += PERMISSIVE_RC + b"\n"
    qcom_rc["data"] += DEADMAN_RC

    # Ensure files follow their directory entries; initramfs extraction relies
    # on this ordering on the target kernel.
    seen = set()
    for entry in entries:
        parent = entry["name"].rsplit("/", 1)[0] if "/" in entry["name"] else ""
        if parent and parent not in seen:
            raise ValueError(
                f"{entry['name']} appears before its parent directory {parent}"
            )
        seen.add(entry["name"])

    allowed_changes = {"system/etc/init/hw/init.rc", "init.recovery.qcom.rc"}
    changed = sorted(
        name
        for name in original
        if any(e["name"] == name and e["data"] != original[name] for e in entries)
    )
    added = sorted({entry["name"] for entry in entries} - set(original))
    expected_dropped = {f"res/images/loop{index:05d}.png" for index in range(3, 91)}
    dropped = sorted(set(original) - {entry["name"] for entry in entries})
    if (
        set(changed) != allowed_changes
        or set(added) != {"system/bin/opwrp-menu", "system/etc/opwrp.conf"}
        or set(dropped) != expected_dropped
    ):
        raise ValueError(
            f"unexpected ramdisk modifications: changed={changed}, added={added}, "
            f"dropped={len(dropped)}"
        )

    packed_cpio = build_cpio(entries)
    compressed = gzip.compress(packed_cpio, compresslevel=9, mtime=0)
    header = bytearray(source[:4096])
    struct.pack_into("<I", header, 12, len(compressed))
    body = bytes(header) + compressed
    body += b"\0" * (-len(body) % page_size)
    if len(body) > footer_offset - FOOTER_MARGIN:
        raise ValueError(
            f"new image body is {len(body)} bytes; exceeds measured AVB-footer budget "
            f"{footer_offset - FOOTER_MARGIN}"
        )

    output = bytearray(source)
    output[:footer_offset] = b"\0" * footer_offset
    output[: len(body)] = body
    with open(args.output_image, "wb") as image_file:
        image_file.write(output)

    print(f"source partition: {len(source)} bytes")
    print(
        f"AVB footer begins: {footer_offset} bytes (preserved, digest stale after ramdisk edit)"
    )
    print(
        f"new boot body: {len(body)} bytes; footer headroom {footer_offset - len(body)} bytes"
    )
    print(f"changed CPIO entries: {', '.join(changed)}")
    print(f"added CPIO entries: system/bin/opwrp-menu, system/etc/opwrp.conf")
    print("dropped cosmetic animation frames: 88 (res/images/loop00003.png-00090.png)")
    if args.permissive_selinux:
        print("SELinux: TEST-ONLY permissive switch added for adbd shell diagnostics")
    print(f"wrote experimental offline image: {os.path.abspath(args.output_image)}")
    print("DO NOT FLASH: AVB signature/digest is not regenerated or authorized.")


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        print(f"pack failed: {error}", file=sys.stderr)
        sys.exit(1)
