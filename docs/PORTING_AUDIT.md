# OPWRP porting findings

## Direct A.165 telemetry supplied for this update

| Area            | Verified observation                                                                                                                                                                                                                                                                                    | Status / implementation                                                                                                                                                                                                                                                                                    |
| --------------- | ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- | ---------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| Build           | Fingerprint `OnePlus/OPWWE251/OPWWE251:14/AW2A.240903.001.A3.OPWWE251_11_A.165.260910/01:user/release-keys`, patch `2026-08-01`.                                                                                                                                                                        | Current target capture is A.165. Earlier full recovery extraction is from A.127.                                                                                                                                                                                                                           |
| Lock            | `ro.boot.flash.locked=1`, verified boot green, `ro.oem_unlock_supported` empty, `sys.oem_unlock_allowed=0`.                                                                                                                                                                                             | Locked-state risk remains; an unlocked A.165 field test accepted a stale AVB footer and booted OPWRP v0.1.0.                                                                                                                                                                                               |
| Privileges      | `su` not found/inaccessible; live cmdline, `/dev/dri` and misc reads blocked.                                                                                                                                                                                                                           | No claims about live kernel command line, DRM node or BCB bytes.                                                                                                                                                                                                                                           |
| Buttons         | `qpnp_pon` event1: crown click KEY_VOLUMEDOWN=114, ~126ms DOWN/UP; bottom button KEY_POWER=116, clean ~101–102ms pairs. `gpio-keys` emitted nothing for either.                                                                                                                                         | Defaults are crown click=next and bottom=select. Both codes configurable.                                                                                                                                                                                                                                  |
| Crown rotation  | `oplus_crown` event3 emits signed int32 REL_WHEEL=8 at ~65Hz / 15.4ms. Direction A: 35 events/~0.61s, +1..+11, sum+103; ~174ms later one -1 recoil. Direction B: 41 events/~0.69s, -12..-1, sum-107. Supplied assumption positive=down.                                                                 | Configurable 30-unit threshold and inversion; direction reset, 120ms quiet timeout, 350ms recoil damping. Simulation covers thresholds, both burst sums, reversal, inversion, and delayed -1.                                                                                                              |
| Touchscreen     | `fts_ts` event2 includes F12/SLEEP, touch, ABS_MT X/Y 0..466.                                                                                                                                                                                                                                           | Touchscreen excluded from navigation devices.                                                                                                                                                                                                                                                              |
| Display         | Single 466×466 mode at 60.000004 Hz, colorMode 0, density 320 / 319.902 dpi, orientations 0, physicalPort129, QCM product1, round flag; four radii233 centered (233,233). Live sysfs confirms `card0`, `card0-DSI-1`, `sde-crtc-0`, `renderD128` under `5e00000.qcom,mdss_mdp`, and `panel0-backlight`. | Renderer clips all pixels against the measured circle; `/dev/dri/card0` matches live card0. Field tests confirmed the OPWRP menu is visible on the hardware panel, so recovery-mode display/DRM handoff works for the menu. Numeric connector/CRTC IDs and sysfs mode contents remain unreadable to shell. |
| Panel identity  | FT2390 / panel ID `0x108004` appears in earlier A.165 bugreport, not this `dumpsys display` capture.                                                                                                                                                                                                    | Kept as earlier evidence, not independently confirmed by current unprivileged capture.                                                                                                                                                                                                                     |
| BCB/misc        | No local misc partition image in EDL backup at depth2; live read blocked. `misc` is `/dev/block/mmcblk0p31` via `/dev/block/by-name/misc`; `recovery` is `mmcblk0p16`.                                                                                                                                  | Command field only, configurable offset default0. Block path confirmed, but live misc contents/layout remain unverified; no OPW2 scratch areas.                                                                                                                                                            |
| USB controller  | A.165 props have **no** `ro.boot.usbcontroller`; Android reports `sys.usb.controller=4e00000.dwc3` and `/sys/class/udc/4e00000.dwc3` exists.                                                                                                                                                            | Stock recovery's `ro.boot.usbcontroller` trigger may not set the controller in recovery. OPWRP sets `sys.usb.controller=4e00000.dwc3` and UDC peripheral mode explicitly before requesting ADB.                                                                                                            |
| Block/Partition | `/dev/block/by-name`: boot `mmcblk0p13`, recovery `mmcblk0p16`, misc `mmcblk0p31`, init_boot `p58`, vendor_boot `p57`, dtbo `p27`, vbmeta `p48`, super `p14`; `/proc/partitions` read denied.                                                                                                           | Confirms non-A/B block layout and stock recovery init paths. Partition sizes remain from known service geometry, not this read.                                                                                                                                                                            |

## EDL read-only dump verification (2026-12-18)

The live A.165 read via `edl r` with `fh_mcu.elf` produced matching hashes for all
checked boot-related partitions: `recovery` equals the EDL backup byte-for-byte
(`a0659108...`), as do `boot`, `init_boot`, `vendor_boot`, `dtbo`, `vbmeta` and
`vbmeta_system`. This confirms the port is based on the exact installed A.165
images.

`misc.img` is 1,048,576 bytes. Its first 2,048 bytes are all zero, so the BCB
`command[32]` at offset 0 is currently empty. The only non-zero region in the
whole partition is five bytes at offset `0x80c0`: `01 72 6f 6d 73` (`0x01` +
ASCII `"roms"`). That OEM/bootloader marker is outside the standard 2 KB BCB
area and must not be overwritten. OPWRP's 32-byte command-field write at offset
0 is therefore consistent with the verified live layout and does not touch the
`0x80c0` marker.

## Field report from unlocked A.165 (2026-12-15)

- A modified recovery image with the stock AVB footer untouched (stale digest)
  was accepted and booted by an unlocked `OPWWE251` A.165 unit. The tested image
  used a ramdisk from a Magisk 31.1 patched `init_boot`, not OPWRP itself; boot
  brought up Wear OS with working root. This confirms unlocked-bootloader
  tolerance of a stale recovery footer on at least one A.165 unit; it does not
  verify OPWRP's recovery menu, display, input or USB behavior.
- After booting Wear OS, the recovery partition SHA-256 matched the stock
  recovery hash without a manual restore. This is consistent with
  `vendor_flash_recovery` restoring stock recovery on Android boot (the local
  A.127 vendor dump contains `vendor_flash_recovery` and
  `/vendor/bin/install-recovery.sh`). Manual fastboot restore remains
  unconfirmed by this report; expect a custom recovery may not survive one
  Wear OS boot unless the vendor restore path is disabled/overridden.
- Stock recovery enumerated in `adb devices`, but `adb shell id -u` crashed
  `adbd` with `Could not set SELinux context for subprocess`. A visible ADB
  device in stock recovery does not mean `adb shell` is usable; do not rely on
  shell logs in stock recovery.
- The reporter had not yet tested OPWRP. This report predates the OPWRP v0.1.0
  hardware tests below, which booted the menu and confirmed display/input/USB
  behavior; it does not by itself verify OPWRP-specific recovery features.

## OPWRP v0.1.0 hardware field test (unlocked A.165)

- OPWRP v0.1.0 was flashed via fastboot and booted directly into the menu.
- Display and crown navigation worked; selecting WEAR OS rebooted the watch
  normally.
- The watch enumerated in `adb devices` as recovery (`18d1:d001`). `adb shell`,
  fastbootd and sideload were not tested by this reporter.
- `vendor_flash_recovery` ran for 29.6 s, exited with status 0, and the recovery
  partition SHA-256 matched stock recovery again (stock recovery restored itself
  after the Wear OS boot).

## OPWRP v0.1.0 second hardware field test (unlocked A.165)

- The 120 s idle failsafe automatically rebooted into Wear OS; pressing the
  crown cancelled the countdown.
- Fastbootd, bootloader, stock recovery and INFO all worked.
- ADB sideload connected, but stock recovery UI text was clipped on both sides
  of the round screen. Package installation was not reported/tested.
- `adb shell` crashed `adbd` with the same `Could not set SELinux context for
subprocess` error as stock recovery.
- POWER OFF booted the watch back up while it was on the charging dock; off-dock
  power-off was not tested.

## Unreleased permissive-SELinux test build (unlocked A.165)

- A test-only image was built to test whether `adb shell` could be unblocked by
  switching recovery SELinux to permissive through
  `write /sys/fs/selinux/enforce 0` in `init.recovery.qcom.rc` (`on early-init`).
  The build was local only and was not pushed or released.
- Hardware result: `adb shell` still aborted `adbd` with
  `Could not set SELinux context for subprocess` (`SIGABRT`, exit 134). Wear OS
  booted normally afterwards.
- Why it did not help: second-stage init is already running in the `init` domain,
  and Android policy denies `setenforce` there (`neverallow`); only the earliest
  boot stage before the domain switch can change enforcing mode. The write was
  therefore ineffective and SELinux stayed enforcing.
- Cause of the original crash: after `adbd` drops privileges to the shell UID it
  remains in `u:r:adbd:s0`. Its shell child calls
  `selinux_android_setcon("u:r:shell:s0")`, which resolves to libselinux
  `setcon()` and writes `/proc/self/attr/current`. The recovery policy lacks the
  required `adbd -> shell` dyntransition permission, so `adbd` hits
  `LOG(FATAL)` and aborts. `--root_seclabel=u:r:su:s0` is not involved because
  the root branch is never taken with `ro.secure=1` and `ro.debuggable=0`.

## Recovery persistence and vendor restore

- By default, the stock recovery partition does not remain replaced across a
  Wear OS boot. The vendor init service `vendor_flash_recovery` runs
  `/vendor/bin/install-recovery.sh` as a `class main` one-shot. That script
  checks the recovery partition against a stock SHA-1; if it differs, it runs
  `applypatch` using `/vendor/recovery-from-boot.p` and the `boot` partition as
  the source and writes the stock recovery image back to the `recovery`
  partition. The local A.127 vendor dump contains the service, script and patch.
- On the unlocked A.165 field test, `vendor_flash_recovery` ran for 29.6 s,
  exited 0, and the recovery partition hash returned to stock.
- Optional test workaround: `tools/magisk/opwrp-disable-recovery-restore/`
  contains a Magisk module that shadows `/vendor/bin/install-recovery.sh` with a
  no-op (`exit 0`) and includes a `post-fs-data.sh` bind-mount fallback. Building
  it with `tools/build_magisk_module.sh` produces
  `build/opwrp-disable-recovery-restore.zip`. Full procedure and caveats:
  [`docs/PERSISTENCE.md`](PERSISTENCE.md). This should let a flashed OPWRP
  recovery survive Wear OS boots and make `adb reboot recovery` enter OPWRP,
  but it has not been tested on OPWWE251 hardware. Removing the module restores
  the stock behavior; OTA updates may also replace/re-enable the vendor restore.

## Recovery image / ABI / AVB

- OPW3 recovery partition is 71,303,168 bytes. EDL recovery is Android boot
  header v4, kernel size0, gzip ramdisk12,077,901 bytes, 4096-byte pages,
  header size1584.
- A.165 bugreport says kernel 5.15.185; extracted full OTA and symbol ELF are
  A.127 / 5.15.170. The kernel ELF, DTS and filesystem extraction are not
  direct A.165 evidence.
- A.165 is 32-bit ARM userspace on ARM64 kernel.
- Recovery AVB footer/VBMeta begins at 12,083,200, size2240, RSA-4096/SHA-256,
  key ID `1867aff7b451b4dc379c4ac0b19242fc9e06d5f3`. The offline image retains
  the footer bytes. `avbtool verify_image` validates the embedded footer
  signature but correctly rejects the changed recovery-body digest.
- The captured live boot state is locked and green; the unlocked field tests
  accepted modified recovery images carrying a stale AVB footer. No complete
  EDL restore path is demonstrated by that test.
- Service recovery differs from EDL recovery: SHA-256
  `1dd47dc24b164422f708a1224180c4dcdfd48eea2c5a384e99209519ce3cdb2d`, AVB
  key ID `2597c218aae470a130f61162feaae70afd97f011`. EDL recovery SHA-256 is
  `a0659108a5f96cb175dfac2e9287c7785015e3963f53de8523e075e7ea09ff4e`.
- Boot image body is 11,911,168 bytes; measured headroom before AVB footer is
  172,032 bytes. This size check does not make it flashable.

## Init, ADB authorization, and sideload

- Stock `ro.adb.secure=1`, `ro.debuggable=0`; `adbd` is disabled in init then
  starts on `sys.usb.config=adb`. Recovery service advertises recovery root
  seclabel support, but `--root_seclabel=u:r:su:s0` does not bypass ADB
  authentication and is not applied on the normal dropped-privilege path.
- `adb shell` failure is a recovery-policy issue, not a USB or ADB
  authorization issue on the unlocked test unit: `adbd` drops to the shell UID
  but keeps `u:r:adbd:s0`; its shell child calls
  `selinux_android_setcon("u:r:shell:s0")`, which requires
  `adbd -> shell` dyntransition. Recovery policy denies it, so `adbd` logs
  `Could not set SELinux context for subprocess` and aborts with `SIGABRT`
  (exit 134). Both stock recovery and OPWRP show the same failure.
- Testing `write /sys/fs/selinux/enforce 0` from second-stage init did not make
  SELinux permissive: init has already transitioned to the `init` domain, where
  policy denies `setenforce`; that switch is only permitted before the domain
  transition. A real fix needs a policy rebuild with the missing transition, a
  patched `adbd`, or menu-based diagnostics instead of an interactive shell.
- File contexts define `/adb_keys` and `/data/misc/adb`, but the extracted
  ramdisk contains no `/adb_keys`. There is no evidence the host's authorized
  key is available in recovery. ADB enumeration and key authorization are
  separate checks; the menu's normal ADB path may connect at USB level while
  remaining unauthorized.
- The adbd init command includes `--root_seclabel=u:r:su:s0`, but recovery
  properties still require secure ADB authentication. No host key is bundled;
  if the watch's key lives only in unmounted/encrypted userdata, host ADB may
  remain unauthorized. Do not infer usable ADB from USB enumeration alone.
- A.165 live properties have no `ro.boot.usbcontroller`, while Android reports
  `sys.usb.controller=4e00000.dwc3` and `/sys/class/udc/4e00000.dwc3` exists.
  The stock recovery trigger `on property:ro.boot.usbcontroller=*` therefore
  may not set the controller name in recovery. OPWRP explicitly sets
  `sys.usb.controller=4e00000.dwc3` and writes the UDC peripheral mode in the
  appended `post-fs` block before requesting ADB.
- Qualcomm rc sets `sys.usb.configfs=1` on init and UDC peripheral mode when
  `ro.boot.usbcontroller` arrives. Stock init sets configfs0 on early-init,
  creates configfs functions on `fs` if sys.usb.configfs=1, mounts FunctionFS on `fs`,
  and binds the gadget only for ADB/fastboot/sideload config after
  `sys.usb.ffs.ready=1`. OPWRP requests ADB at post-fs. For sideload, the stock
  recovery process starts minadbd before setting `sys.usb.config=sideload`,
  matching its stock expectation. We do not start adbd on the sideload property.
- Stock init's `sideload` property branch selects the ADB function/product ID,
  but recovery itself coordinates `minadbd` and the package install session.
  OPWRP's ADB SIDELOAD item clears/confirms the BCB, turns off its display and
  execs `/system/bin/recovery --sideload`; the stock binary handles minadbd
  startup, the USB composition, package streaming, signature verification and
  installation. AOSP Android 14 recovery exposes the `sideload` option, and the
  extracted recovery binary contains the corresponding strings/messages. Field
  tests confirmed the OPWRP handoff and ADB connection, but no package
  transfer/installation result was reported; the stock sideload UI is clipped on
  the round screen.
- Configfs ordering is preserved: Qualcomm rc sets configfs=1 during init;
  stock init creates configfs objects and mounts FunctionFS on `fs`; OPWRP
  requests ADB only after `post-fs`. For sideload, the stock recovery process
  starts minadbd before setting `sys.usb.config=sideload`, matching its stock
  expectation. A separate `start adbd` on the sideload property was removed so
  it cannot race minadbd.
- Stock fastbootd has an init service and configfs function; OPWRP requests
  `none`, then `fastboot`, allowing those existing init property handlers to
  detach ADB and start fastbootd. This was field-confirmed on an unlocked A.165
  unit; bootloader and stock recovery handoff also worked.

- The packer drops update animation frames `loop00003.png` through
  `loop00090.png` to fit below the measured footer boundary. It retains the
  first three frames, but the stock recovery's update animation can
  freeze/truncate during package operations. Other recovery UI assets remain
  unchanged.

## UI geometry and screenshots

- Round clip is applied in the framebuffer primitive using a precomputed
  horizontal limit for each row, radius233 around (233,233). All rectangle,
  text, rounded-corner and highlight drawing passes through that clip.
- Host simulation asserts every pixel outside the disk is black and writes
  screenshots from frames emitted by the actual `src/opwrp-menu.c` / `src/ui.h`
  renderer. PNG exports include raw square framebuffer images, transparent
  round-masked previews and a combined contact sheet under
  `build/screenshots/`.
- Screenshot generator compiles the renderer C source for the host with a
  property API shim. It is not a mockup and is not QEMU output. QEMU user-mode
  previously aborted because host PIDs exceed 65535 for 32-bit Bionic; this
  environment denies PID namespace creation. Full-system QEMU lacks the
  OPW3 kernel/device tree and would not validate DRM/USB hardware.

## Legacy port comparison

- OPW2 recovery assumptions and tests do not establish OPW3 display, input,
  init, ABI, BCB or AVB behavior.
- Prior OPW2 UI bound selection to power and navigation to any other key;
  measured OPW3 uses KEY_POWER for bottom select, KEY_VOLUMEDOWN crown click,
  and a high-rate signed REL_WHEEL crown rotation.
- Prior OPW2 recovery used BCB-adjacent scratch offsets and a 2048-byte BCB
  clear. OPWRP uses no scratch offsets and writes exactly the configurable
  32-byte command field.
- Prior OPW2 display handoff was tested on different hardware. OPWRP still
  dynamically selects the connector/mode, but A.165 DRM node, color format,
  panel handoff and FT2390 quirks are not root-verified.
- `--sideload` option support in stock recovery is inferred from the Android
  recovery source/strings and the extracted binary. Field tests confirmed the
  OPWRP handoff, ADB connection and that stock recovery's sideload UI appears,
  but its text is clipped on both sides of the round screen and package
  installation was not reported. Fastbootd, bootloader, stock recovery and INFO
  handoffs are field-confirmed.

## Remaining unknowns

1. Locked bootloader acceptance of any modified recovery and a complete restore
   route. The generated image fails the stock recovery AVB digest.
2. Working `adb shell`: the recovery policy needs the missing `adbd -> shell`
   transition (or a patched `adbd`/menu diagnostic path). The test-only
   permissive build did not fix the crash.
3. End-to-end sideload package verification and installation; only handoff and
   ADB connection were field-confirmed, and the stock sideload UI text is
   clipped on the round screen.
4. Off-dock POWER OFF behavior; on the charging dock the watch reboots instead.
5. ADB authorization edge cases under locked/secure conditions; the unlocked
   hardware test reached `adbd`, so authorization was not the blocker there.
6. Exhaustive fastbootd operations beyond handoff/connection; handoff was
   field-confirmed.
7. Full recovery telemetry access without a shell; a menu-based diagnostic
   screen or patched `adbd` would be needed for log/partition inspection.
8. Persistent recovery across a Wear OS boot: the optional Magisk module that
   disables `vendor_flash_recovery` still needs hardware verification, and an
   OTA may re-enable the stock restore.
