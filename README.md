# OPWRP — OnePlus Watch Recovery Project

**Experimental recovery port for OnePlus Watch 3 (`OPWWE251`, Qualcomm Monaco / SW5100).**

> [!WARNING]
> **EXPERIMENTAL — basic hardware boot tested on one unlocked A.165 unit; advanced features remain untested. DO NOT FLASH ON A LOCKED DEVICE.**
> The built image has a copied AVB footer whose signature is intact but whose
> recovery digest is **stale** (the ramdisk is modified). The watch is
> non-A/B and `fastboot boot` is not available, so a broken recovery can leave
> the device with no normal ADB/fastboot path. Test only on an unlocked,
> sacrificial unit with a verified stock-recovery restore.

## Supported devices

| Device                           | Status                                                                                                        |
| -------------------------------- | ------------------------------------------------------------------------------------------------------------- |
| **OnePlus Watch 3 (`OPWWE251`)** | **Current target — experimental; basic boot/menu field-tested on unlocked A.165, advanced features untested** |
| OnePlus Watch 2 (`OPWWE231`)     | Planned — not supported yet                                                                                   |
| OnePlus Watch 2R                 | Planned — not supported yet                                                                                   |
| OnePlus Watch 4                  | Planned — not supported yet                                                                                   |

Only the OnePlus Watch 3 (`OPWWE251`) image is currently built. Do not use this
recovery port or its images on any other watch model.

## At a glance

| Item               | Value                                                                                                                                                     |
| ------------------ | --------------------------------------------------------------------------------------------------------------------------------------------------------- |
| Device             | OnePlus Watch 3 `OPWWE251`                                                                                                                                |
| SoC                | Qualcomm Snapdragon W5 / Monaco `SW5100`                                                                                                                  |
| Target firmware    | `OPWWE251_11_A.165` (Android 14, security patch 2026-08-01)                                                                                               |
| Userspace ABI      | 32-bit ARM (`armeabi-v7a`)                                                                                                                                |
| Kernel             | ARM64 `5.15.185` on A.165                                                                                                                                 |
| Recovery image     | Android boot header v4, ramdisk-only, 68 MiB partition                                                                                                    |
| Status             | **Field-tested on unlocked A.165; v0.2.0 authenticated ADB shell tested on one watch/PC; clipped sideload UI; power-off on dock; default non-persistent** |
| Mounted partitions | Single-slot / non-A/B                                                                                                                                     |

## Releases

- [OPWRP v0.2.0 — authenticated ADB shell test build](https://github.com/OpWatch-Os/OPWRP/releases/tag/v0.2.0) — prebuilt image with on-watch USB approval (tested on one unlocked A.165 watch and one PC; experimental).
- [OPWRP v0.1.0 — Experimental OPWWE251 build](https://github.com/OpWatch-Os/OPWRP/releases/tag/v0.1.0) — first field-tested menu build; `adb shell` broken.

## Estimated chances (engineering estimates, not measurements)

Assuming: **unlocked bootloader**, flashing **only `recovery`**, and a verified
stock A.165 recovery restore available via fastboot.

| Goal                                        |                                                                                                                                            Estimate |
| ------------------------------------------- | --------------------------------------------------------------------------------------------------------------------------------------------------: |
| `fastboot flash recovery` succeeds          |                                                                                                                          **~99% (field-confirmed)** |
| Bootloader accepts image (stale AVB footer) |                                                                          **95%+ on unlocked — field-confirmed with OPWRP v0.1.0 on unlocked A.165** |
| Recovery boots to the menu                  |                                                                                                                  **~90–95% (field-confirmed once)** |
| Menu visible on 466×466 display             |                                                                                                                     **~90% (field-confirmed once)** |
| Buttons + crown work                        |                                                                                                         **~90% (crown navigation field-confirmed)** |
| Working menu: screen + controls             |                                                                                                                  **~85–90% (field-confirmed once)** |
| ADB enumerates                              |                                                                                                   **~85–95% (field-confirmed: 18d1:d001 recovery)** |
| `adb shell` works                           | **Field-confirmed in authenticated v0.2.0 image (UID 2000, `u:r:shell:s0`, Enforcing); on-watch approval required; stock/v0.1.0 base still broken** |
| ADB is authorized                           |                                                                             **v0.2.0 requires explicit on-watch ALLOW ONCE; no host key is stored** |
| Fastbootd works                             |                                                                                                                                 **field-confirmed** |
| End-to-end sideload works                   |                                                   **handoff + ADB connection field-confirmed; stock UI text clipped; package install not reported** |
| Full OPWRP on first try                     |                                                                                                                                          **50–65%** |
| Full OPWRP after one log/iteration          |                                                                                                                                          **60–80%** |

| Brick risk                                          |    Estimate |
| --------------------------------------------------- | ----------: |
| Hard brick / permanent loss of fastboot             |   **<1–2%** |
| Serious issue needing EDL/testpoints                |   **~2–5%** |
| Soft fail (no recovery, restore stock via fastboot) | **~10–20%** |

## Field-tested status (unlocked A.165)

Results below cover OPWRP v0.1.0, the earlier diagnostic build, and the
v0.2.0 authenticated release image. The v0.2.0 image uses the paired Android 14
daemon and policy changes in [`contrib/recovery-adb/`](contrib/recovery-adb/README.md)
and displays a USB key fingerprint on the watch. DENY is the default.
ALLOW ONCE grants a non-root shell for one connection. Reconnecting
requires a new decision. The default `tools/build.sh` output still retains the
stock daemon and policy.

| Area                                             | Result                                                                                                                                                                                                     |
| ------------------------------------------------ | ---------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| `fastboot flash recovery`                        | **Works** (unlocked unit)                                                                                                                                                                                  |
| Boot into OPWRP menu                             | **Works**                                                                                                                                                                                                  |
| 466×466 display / round clipping                 | **Works** (menu visible on hardware)                                                                                                                                                                       |
| Crown navigation and button selection            | **Works**                                                                                                                                                                                                  |
| WEAR OS reboot, bootloader, stock recovery, INFO | **Works**                                                                                                                                                                                                  |
| 120 s idle failsafe + crown cancel               | **Works**                                                                                                                                                                                                  |
| Fastbootd handoff/connection                     | **Works** (not every operation separately exercised)                                                                                                                                                       |
| ADB enumeration (`18d1:d001`)                    | **Works**                                                                                                                                                                                                  |
| `adb shell`                                      | **Works in v0.2.0 authenticated image** — on-watch approval; UID 2000, `u:r:shell:s0`, Enforcing; tested on one watch and one PC. **Broken on v0.1.0 and the default source build** (stock daemon/policy). |
| Sideload handoff / ADB connection                | **Works**                                                                                                                                                                                                  |
| Sideload package installation                    | **Not reported/tested**                                                                                                                                                                                    |
| Stock sideload UI on round screen                | **Broken UI** — text clipped on both sides                                                                                                                                                                 |
| POWER OFF on charging dock                       | **Reboots the watch** (issue)                                                                                                                                                                              |
| POWER OFF off dock                               | **Not verified**                                                                                                                                                                                           |
| `vendor_flash_recovery` restore                  | **Works** — stock recovery restored after Wear OS boot                                                                                                                                                     |
| Persistent across Wear OS boot (default)         | **No** — vendor restore reclaims recovery; optional Magisk workaround provided but untested                                                                                                                |
| Stale AVB footer accepted on unlocked unit       | **Works**                                                                                                                                                                                                  |
| Locked bootloader                                | **Unsupported / not tested**                                                                                                                                                                               |
| SELinux permissive test build                    | Shell still failed. Runtime mode in that build was unconfirmed.                                                                                                                                            |

## Screenshots

Generated from the **actual C UI renderer** (`src/opwrp-menu.c` + `src/ui.h`) compiled
for the host and run in `--sim` mode. Pixels are real renderer output, not mockups.
The superellipse/round mask is applied using the verified 466×466 panel geometry
(radius 233, center 233,233).

![Contact sheet](docs/images/contact_sheet.png)

| Boot / ADB active                                      | Crown click (KEY_VOLUMEDOWN)                                 | Crown burst + recoil damping                               |
| ------------------------------------------------------ | ------------------------------------------------------------ | ---------------------------------------------------------- |
| <img src="docs/images/boot_adb_round.png" width="220"> | <img src="docs/images/key_volumedown_round.png" width="220"> | <img src="docs/images/crown_recoil_round.png" width="220"> |

| Fastbootd USB request                                             | Sideload handoff                                                 | INFO screen                                               |
| ----------------------------------------------------------------- | ---------------------------------------------------------------- | --------------------------------------------------------- |
| <img src="docs/images/fastbootd_requested_round.png" width="220"> | <img src="docs/images/sideload_requested_round.png" width="220"> | <img src="docs/images/info_status_round.png" width="220"> |

Additional raw and round-masked PNGs are generated under `build/screenshots/`
by the PC test helper. Selected copies are tracked in `docs/images/`.

## Features

- **OPWRP menu** on the round 466×466 display with round-panel clipping.
- **Controls verified from A.165 Android telemetry:**
  - crown click = `KEY_VOLUMEDOWN` (114) — navigate;
  - bottom button = `KEY_POWER` (116) — select;
  - `oplus_crown` `EV_REL REL_WHEEL` (8) — signed accumulator with configurable
    step threshold, polarity inversion, direction reset and recoil damping.
- **USB bring-up:** explicitly sets the verified A.165 UDC
  (`4e00000.dwc3`) before requesting `sys.usb.config=adb`, because
  `ro.boot.usbcontroller` is absent on the live unit.
- **Fastbootd toggle:** requests `none` → `fastboot`, reusing stock init handlers.
- **ADB sideload handoff:** clears/verifies BCB, releases the display and execs
  the stock `/system/bin/recovery --sideload` so stock recovery starts minadbd
  and handles package streaming/verification/install.
- **BCB safety:** reads/clears only the configurable 32-byte
  `bootloader_message.command` field (default offset 0). Does not touch the
  OEM marker at `misc+0x80c0`.
- **Watchdog:** init-supervised deadman with heartbeat, stuck/grace/idle/session/battery
  checks; refuses to reboot if BCB clear cannot be confirmed.
- **Exit paths:** `sys.powerctl` only; no raw `reboot()` (recovery SELinux lacks
  `sys_boot`).
- **No in-menu flashing:** menu actions do not write `boot`, `vbmeta` or other
  partitions.

## Verified A.165 telemetry used by this port

- Fingerprint: `OnePlus/OPWWE251/OPWWE251:14/AW2A.240903.001.A3.OPWWE251_11_A.165.260910/01:user/release-keys`
- Locked references: `ro.boot.flash.locked=1`, `ro.boot.verifiedbootstate=green`,
  `ro.boot.vbmeta.device_state=locked`; `ro.boot.slot_suffix` absent (non-A/B).
- Display: single 466×466 @ 60.000004 Hz mode, density 320, colorMode 0,
  round panel radii 233 centered at 233,233. DRM: `card0`, `card0-DSI-1`,
  `sde-crtc-0`, `renderD128`, backlight `panel0-backlight`.
- Inputs: `event1 qpnp_pon` (`KEY_VOLUMEDOWN` 114 / `KEY_POWER` 116),
  `event3 oplus_crown` (`REL_WHEEL` 8, signed deltas).
- USB: `sys.usb.controller=4e00000.dwc3`, UDC `/sys/class/udc/4e00000.dwc3`;
  `ro.boot.usbcontroller` is absent in live props.
- Block map: `recovery -> mmcblk0p16`, `misc -> mmcblk0p31`,
  `boot -> p13`, `init_boot -> p58`, `vendor_boot -> p57`, `dtbo -> p27`,
  `vbmeta -> p48`, `vbmeta_system -> p15`, `super -> p14`.
- **EDL dump confirmation:** all boot-related partitions match the A.165 backup
  hashes byte-for-byte, including `recovery` (`a0659108…`).
- **`misc` dump:** 1 MiB; first 2048 bytes are all zero (BCB command empty).
  Only non-zero region is 5 bytes at `0x80c0`: `01 72 6f 6d 73` (`0x01` + `roms`,
  an OEM/bootloader marker outside the BCB). Do not overwrite it.

Full findings: [`docs/PORTING_AUDIT.md`](docs/PORTING_AUDIT.md).  
Live read-only checks: [`docs/LIVE_CHECKS.md`](docs/LIVE_CHECKS.md).

## Build and verification (offline)

Requirements: Android NDK, Python 3, Pillow, `avbtool`, a stock A.165 recovery dump.

```sh
./tools/build.sh /path/to/stock/recovery.img
```

If the NDK is elsewhere:

```sh
ANDROID_NDK_BIN=/path/to/ndk/toolchains/llvm/prebuilt/linux-x86_64/bin \
  ./tools/build.sh /path/to/stock/recovery.img
```

The build script:

1. compiles the static ARM32 menu;
2. packs only the modified ramdisk into the stock recovery image while preserving
   the original partition tail/footer bytes;
3. verifies CPIO structure, parent-directory ordering, no legacy branding and
   the AVB footer boundary (body must stay below the footer budget);
4. confirms the copied AVB footer signature validates but its recovery body
   digest is intentionally stale;
5. runs the host simulation and regenerates screenshots.

Release and local build artifacts (`build/` is ignored by git):

- `opwrp-recovery-v0.2.0.img` — 68 MiB v0.2.0 release image with authenticated ADB shell
- `opwrp-menu` — static ARM32 Android menu binary (matches v0.2.0 image)
- `build/release-v0.2.0/SHA256SUMS.txt` — hashes of the v0.2.0 release assets
- `build/opwrp-disable-recovery-restore.zip` — optional test-only Magisk module (untested)
- `build/screenshots/` — raw, round-masked and contact-sheet PNGs
- Release hashes: [`docs/SHA256SUMS.txt`](docs/SHA256SUMS.txt)

**Note:** `./tools/build.sh` alone still packs the stock `adbd` and `sepolicy`,
so it does not reproduce the authenticated-shell `v0.2.0` image. The paired
Android 14 source changes and tests are in
[`contrib/recovery-adb/`](contrib/recovery-adb/README.md).

The optional persistence module is built separately:

```sh
./tools/build_magisk_module.sh
```

It shadows `/vendor/bin/install-recovery.sh` with a no-op so
`vendor_flash_recovery` does not restore stock recovery after a Wear OS boot.
It is intended for a rooted/Magisk Wear OS installation and has **not been
field-tested on OPWWE251 yet**.

## Test on a PC

No watch or flash required for the UI/logic test:

```sh
./tools/test_on_pc.sh
```

Custom key sequence:

```sh
./tools/test_on_pc.sh keys 'nnp'
```

Keys: `n`/`v` = crown click, `p` = select, `+`/`-` = captured crown bursts,
`d`/`u` = one wheel step, `~` = delayed recoil, `w` = wait.

QEMU notes and the local PID-namespace command are in
[`docs/QEMU_CAPTURE.md`](docs/QEMU_CAPTURE.md). If `qemu-arm` hits the 32-bit
Bionic PID limit, run it under `sudo unshare -pf --mount-proc qemu-arm ...` or
use the host-compiled real renderer fallback.

## First hardware try (unlocked + sacrificial unit only)

> [!CAUTION]
> **Field-tested on one unlocked A.165 unit; known issues remain: ADB shell
> crashes `adbd` (including in the unreleased permissive-SELinux test build),
> stock sideload UI text is clipped, and POWER OFF on the charging dock boots
> the watch back up. Do not flash the primary watch until a stock recovery
> restore has been demonstrated on the same unlocked unit. `fastboot boot` is
> unsupported by this bootloader, and there are no volume keys for a fallback
> fastboot menu.**

Check/make a stock A.165 backup first, then:

```sh
fastboot getvar unlocked
fastboot flash recovery build/opwrp-recovery-experimental.img
fastboot reboot recovery
```

Restore stock recovery if anything is wrong:

```sh
fastboot flash recovery /path/to/stock-A165-recovery.img
```

The verified A.165 stock recovery SHA-256 is:

```text
a0659108a5f96cb175dfac2e9287c7785015e3963f53de8523e075e7ea09ff4e
```

> [!NOTE]
> **Field report (unlocked OPWWE251, A.165, 2026-12-15):** a modified recovery image
> with the stock AVB footer left untouched (stale digest) was accepted by the
> unlocked bootloader. The test used a Magisk 31.1 patched-init_boot ramdisk, not
> OPWRP itself. The same report observed the recovery partition returning to the
> stock SHA-256 after booting Wear OS without a manual reflash, consistent with
> `vendor_flash_recovery` restoring stock recovery on Android boot. `adb shell`
> in stock recovery crashed `adbd` with `Could not set SELinux context for
subprocess`; USB enumeration does not imply a usable shell.

> [!NOTE]
> **OPWRP v0.1.0 field test (unlocked OPWWE251, A.165):** flashed via fastboot
> and booted straight into the menu. Display and crown navigation worked;
> selecting WEAR OS rebooted the watch normally. The watch enumerated in
> `adb devices` as recovery (`18d1:d001`); `adb shell`, fastbootd and sideload
> were not tested. `vendor_flash_recovery` ran for 29.6 s, exited 0 and restored
> stock recovery (SHA-256 matches stock).

> [!NOTE]
> **OPWRP v0.1.0 second field test (unlocked OPWWE251, A.165):**
>
> - 120 s idle failsafe worked and automatically rebooted into Wear OS; pressing
>   the crown cancels the countdown.
> - Fastbootd, bootloader, stock recovery and INFO all worked.
> - ADB sideload connected, but the stock recovery UI text is clipped on both
>   sides of the round screen.
> - `adb shell` still crashes `adbd` with the same SELinux context error as stock
>   recovery.
> - POWER OFF rebooted the watch when it was on the charging dock; off-dock
>   power-off was not tested.
>
> See `docs/PORTING_AUDIT.md` for the detailed field report.

> [!NOTE]
> **Unreleased permissive-SELinux diagnostic build (unlocked OPWWE251, A.165):**
> a test-only variant added `write /sys/fs/selinux/enforce 0` in
> `init.recovery.qcom.rc` to try to make `adbd`'s shell subprocess transition
> succeed. The shell child still aborted with a context error (exit 134).
> Wear OS booted normally afterwards. The actual runtime mode of that
> diagnostic build was not measured. The INFO page now reports the global
> SELinux mode without requiring a working shell. It displays UNKNOWN if the
> state cannot be read, or SIM in the host simulator.

The image's AVB footer digest is stale; acceptance on an unlocked bootloader is
not guaranteed for every image. Do not flash on a locked bootloader.

## Repository layout

```text
src/
  opwrp-menu.c          OPWRP menu, input, DRM, USB, BCB and watchdog logic
  ui.h                  round-screen menu/info/log layout
  font.h                framebuffer primitives and 5x7 font with round clipping
tools/
  build.sh              build ARM32 menu + pack/verify + host simulation
  build_adb_test.sh     test-only SELinux-permissive diagnostic build (not released)
  build_magisk_module.sh  build optional Magisk module for persistence workaround
  magisk/               Magisk module source (disable vendor recovery restore; untested)
  pack_recovery.py      deterministic ramdisk packer with footer budget check
  verify_recovery.py    CPIO/layout/tail/AVB-structure verifier
  simulate.py           host-compiled real renderer + screenshot export
  test_on_pc.sh         one-command PC test / custom keys / QEMU helper
tests/
  include/sys/system_properties.h  host property API shim for simulation
docs/
  images/               tracked round/raw screenshots and contact sheet
  PORTING_AUDIT.md      file-backed hardware/recovery/signing findings
  PERSISTENCE.md        persistent-recovery tutorial and untested Magisk workaround
  LIVE_CHECKS.md        read-only live checks and remaining unknowns
  QEMU_CAPTURE.md       QEMU limitations and local ARM32 capture command
  SHA256SUMS.txt        hashes of current release assets
```

## Known issues from hardware testing

- **ADB shell depends on the image:** the v0.2.0 release image includes the
  authenticated daemon/policy and gives a non-root shell after on-watch
  approval (tested on one watch and one PC). The default `tools/build.sh`
  output and v0.1.0 still use the stock daemon/policy, where the shell child
  fails its context switch because A.165 denies `setcurrent` for `adbd`.
  See [the Android 14 experiment](contrib/recovery-adb/README.md).
- **Sideload UI text clipping:** ADB sideload connects, but text from the stock
  recovery UI is cut off on both sides of the round screen. This is in the stock
  recovery UI path, not the OPWRP menu renderer.
- **POWER OFF on charging dock:** the watch boots back up when POWER OFF is used
  while sitting on the charging dock. Off-dock behavior is unverified.
- **AVB footer is stale** after ramdisk modification. Unlocked A.165 field tests
  accepted it; locked bootloaders remain unsupported.
- **Custom recovery is not persistent by default:** `vendor_flash_recovery`
  restores stock recovery after a Wear OS boot. Keeping OPWRP across
  `adb reboot recovery` requires disabling that vendor restore; see
  [`docs/PERSISTENCE.md`](docs/PERSISTENCE.md) for the optional, untested Magisk
  workaround. Removing it lets the stock restore happen again on the next Wear
  OS boot.

### Optional persistence workaround (advanced, untested)

See [`docs/PERSISTENCE.md`](docs/PERSISTENCE.md) for the full tutorial, steps,
caveats and rollback. It is **not field-tested on OPWWE251**.

## Safety behavior and limits

- **BCB:** clears only 32 bytes at `misc + bcb_command_offset` (default 0) and
  validates the readback before allowing exit/reboot. Live dump confirms the
  first 2048 bytes are zero; it does not touch the `0x80c0` OEM marker.
- **Watchdog:** uses a heartbeat file; clears BCB before invoking init reboot.
  If BCB cannot be confirmed cleared, it refuses to reboot. If init/ramdisk
  never starts, no software watchdog can run.
- **No A/B slot:** a broken recovery image can prevent normal recovery/fastboot
  access, especially on this watch without `fastboot boot` or volume keys.
- **Untested pieces:** locked/unlocked bootloader acceptance (only one unlocked
  A.165 unit accepted the stale footer), sideload package installation,
  off-dock POWER OFF, full fastbootd operations beyond handoff/connection, and
  ADB authorization edge cases. Recovery display, crown navigation, watchdog,
  BCB read/clear during watchdog exit, fastbootd/bootloader/stock-recovery
  handoff and host-side ADB enumeration are field-confirmed.
- **Removed animation frames:** packer drops 88 stock update-animation frames
  (00003–00090) to fit under the footer boundary; update animation may freeze or
  truncate during package operations.
- **AVB:** copied footer signature is intact but stale for the modified body.
  No private signing key is available; no proof of bootloader acceptance.

## Testers wanted

We need testers for OPWRP, especially for unlocked OnePlus Watch 3 (`OPWWE251`) units and future OnePlus Watch 2 / 2R / Watch 4 ports. If you want to help test, join the OnePlus Watch Modding Discord: https://discord.gg/aaSMgpcucX

## Based on

OPWRP is based on **[sn0wbite](https://github.com/andrei-borcea/sn0wbite)** — the OnePlus Watch 2 custom recovery / boot menu project by `andrei-borcea`. This port adapts the recovery-menu concept and derives parts of the menu implementation for OnePlus Watch 3 (`OPWWE251`), with OPWRP branding and additions driven by live A.165 telemetry.

## Provenance and licensing

OPWRP source code and documentation are project-authored. The recovery ramdisk
contains stock Android/recovery components from the OnePlus A.165 image; those
components remain under their respective owners' licenses. No root license file
has been selected yet — review third-party redistribution rights before
publishing binaries derived from stock firmware.
