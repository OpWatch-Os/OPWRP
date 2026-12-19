# Read-only A.165 telemetry and checks

## Captured build and lock state

The supplied read-only capture identifies:

- Fingerprint `OnePlus/OPWWE251/OPWWE251:14/AW2A.240903.001.A3.OPWWE251_11_A.165.260910/01:user/release-keys`
- Security patch `2026-08-01`
- `ro.boot.flash.locked=1`, `ro.boot.verifiedbootstate=green`
- `ro.oem_unlock_supported` empty and `sys.oem_unlock_allowed=0`
- `su` unavailable; unprivileged reads of `/proc/cmdline`, `/dev/dri`, and
  physical `/misc` are blocked

## Verified input map

| Device                  | Observed controls                                                                                                                                                                                                         | OPWRP behavior                                                                                                                           |
| ----------------------- | ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- | ---------------------------------------------------------------------------------------------------------------------------------------- |
| `event1`, `qpnp_pon`    | Crown click reports `KEY_VOLUMEDOWN` (114), ~126ms DOWN/UP. Bottom button reports `KEY_POWER` (116), clean ~101–102ms pairs.                                                                                              | Defaults are crown click to next and bottom button to select. Both keycodes are configurable.                                            |
| `event3`, `oplus_crown` | `EV_REL REL_WHEEL` (8), signed int32 at ~65Hz/15.4ms. Direction A: 35 events/~0.61s, +1..+11, sum+103; ~174ms later one -1 recoil. Direction B: 41 events/~0.69s, -12..-1, sum-107. Positive=down is supplied assumption. | Deltas accumulate in configurable 30-unit steps; inversion, direction reset, and a 120–350ms small-event recoil filter are configurable. |
| `event0`, `gpio-keys`   | Advertises F5/WAKEUP but produced no events for either physical button in the capture.                                                                                                                                    | Not used as a default navigation source.                                                                                                 |
| `event2`, `fts_ts`      | Touchscreen and KEY_F12/KEY_SLEEP; multi-touch coordinates 0..466.                                                                                                                                                        | Touch input is excluded from menu key scanning.                                                                                          |

The build defaults are `nav_key=114`, `select_key=116`, `wheel_step=30`,
`wheel_invert=0`, `wheel_recoil_max=1`, `wheel_idle_ms=120`, and
`wheel_recoil_window_ms=350`. They remain configurable in `/system/etc/opwrp.conf`.

## Verified display geometry

The supplied `dumpsys display` capture reports one mode, 466×466 at
60.000004 Hz, `colorMode=0`, density 320 (319.902 dpi), orientation and install
orientation 0, physical port 129, QCM product 1, and a round display with all
four corner radii 233 centered at (233,233). The renderer clips every pixel to
that circle. `FT2390` and panel ID `0x108004` are from the earlier A.165 bugreport;
the latest live capture did not expose `/proc/cmdline` or `/dev/dri`, so the
active panel/DRM node remain unverified by this telemetry.

## BCB status

No `misc` image exists in the local EDL directory at depth 2, and the live read
is blocked without root. OPWRP strictly reads/clears only the configurable
32-byte BCB command field at offset 0 by default. No OPW2 scratch offsets are
used. The actual live offset/layout and write permissions remain unverified.

## Recovery USB, authentication and sideload boundary

A.165 read-only properties confirm `ro.boot.bootdevice=4744000.sdhci` and
`/dev/block/by-name/{misc,recovery,...}` symlinks. They also show that
`ro.boot.usbcontroller` is absent, while `sys.usb.controller=4e00000.dwc3`
and `/sys/class/udc/4e00000.dwc3` are present. OPWRP includes that controller
fallback in its recovery init block. `/sys/class/drm/card0` and
`card0-DSI-1` plus the `panel0-backlight` path exist, but numeric DRM IDs and
connector sysfs attributes are not readable to the unprivileged shell.

An EDL read-only dump of this A.165 unit confirmed `recovery`, `boot`,
`init_boot`, `vendor_boot`, `dtbo`, `vbmeta` and `vbmeta_system` match the
existing hashes exactly. `misc.img` (1 MiB) has all-zero first 2,048 bytes
(empty BCB command at offset 0) and a single five-byte OEM marker at offset
`0x80c0` (`0x01` + `"roms"`), outside the BCB. Do not overwrite `0x80c0`.

An unlocked A.165 field report confirmed a modified recovery image with a stale
stock AVB footer booted successfully (using a Magisk-patched `init_boot`
ramdisk, not OPWRP). The same report found the stock recovery hash restored
after a Wear OS boot without manual flashing, and `adb shell id -u` crashing
`adbd` with `Could not set SELinux context for subprocess` despite `adb devices`
enumeration. Treat `adb shell` as unreliable in stock recovery and do not assume
a custom recovery persists across a Wear OS boot.

An OPWRP v0.1.0 field test on an unlocked A.165 unit booted straight into the
menu; display and crown navigation worked, WEAR OS reboot succeeded, and ADB
enumerated as recovery `18d1:d001`. The second test confirmed the 120 s idle
failsafe and crown countdown cancel, fastbootd, bootloader, stock recovery and
INFO. ADB sideload connected but stock recovery UI text was clipped on the round
screen. `adb shell` continues to crash `adbd` with the SELinux subprocess error.
`vendor_flash_recovery` ran 29.6 s (status 0) and restored stock recovery after
the Wear OS boot. POWER OFF on the charging dock booted the watch back up.
Keeping recovery across Wear OS boots therefore requires disabling
`vendor_flash_recovery` (for example with the optional Magisk module in
`tools/magisk/opwrp-disable-recovery-restore/`); that workaround is provided but
not yet hardware-verified.

An unreleased test build attempted to switch recovery SELinux to permissive with
`write /sys/fs/selinux/enforce 0` in `init.recovery.qcom.rc`. The hardware test
still produced the same context error and exit 134. The global mode during
that run was not measured. INFO now reads the current state directly.

A separate [Android 14 build](../contrib/recovery-adb/README.md) required
host authentication and used a Recovery-specific policy change. Three shell
requests with on-watch approval across two connections returned UID 2000, `u:r:shell:s0` and Enforcing.
INFO showed the same mode. Stock Recovery returned on the next Wear OS boot.
The tested image is published as `opwrp-recovery-v0.2.0.img` in the
[OPWRP v0.2.0 release](https://github.com/OpWatch-Os/OPWRP/releases/tag/v0.2.0).

Stock recovery sets `ro.adb.secure=1` and `ro.debuggable=0`. `adbd` starts with
recovery root-seclabel support but still requires a trusted host key in the
generic case. The ramdisk has a file-context rule for `/adb_keys`, but the
extracted ramdisk has no `/adb_keys` file; the available local evidence does not
prove the watch's ADB public key is available through mounted data in recovery.
On the unlocked hardware test, the `adb shell` request reached `adbd`, so ADB
authorization was not the blocker for the observed crash.

The stock init file supports `sys.usb.config=sideload` as a configfs ADB
composition but intentionally does not start `adbd` on that property. Stock
recovery's `--sideload` path forks `/system/bin/minadbd`, sets that USB
composition, and coordinates package transfer/verification/install with the
stock recovery process. OPWRP's menu hands off to
`/system/bin/recovery --sideload`; it does not merely request USB config while
leaving the menu running. The handoff is tested only in simulation; no host
package transfer or install was exercised.

Configfs is selected by the Qualcomm recovery rc during `on init`; stock init
sets configfs 0 on `early-init`, then constructs the configfs gadget on `fs`
when the Qualcomm rc has set it to 1. OPWRP requests ADB on `post-fs`, after
the FunctionFS mount action. Live field test confirmed ADB enumeration as
recovery `18d1:d001`; `adb shell` crashes `adbd` with the SELinux subprocess
error. Sideload handoff and fastbootd connection were field-confirmed; stock
recovery sideload UI text is clipped on the round screen, and package
installation has not been reported. Fastbootd, bootloader, stock recovery and
INFO handoffs also passed on hardware.

## Optional live read-only commands

```sh
adb shell getprop ro.build.fingerprint
adb shell getprop ro.build.version.security_patch
adb shell getprop ro.boot.flash.locked
adb shell getprop ro.boot.verifiedbootstate
adb shell getprop ro.oem_unlock_supported
adb shell getprop sys.oem_unlock_allowed
adb shell getevent -lp
adb shell getevent -lt
```

The `getevent` commands are unprivileged and produced the supplied input
telemetry. `su` was unavailable in that capture, so live `/proc/cmdline`,
`/dev/dri`, and `/misc` remain unreadable. Do not use a partition write to
resolve missing BCB, panel, USB or boot-acceptance evidence. The experimental
image remains **do not flash** because its retained AVB footer's digest does
not match the modified recovery body.
