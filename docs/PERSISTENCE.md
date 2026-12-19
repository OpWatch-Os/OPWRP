# Persistent OPWRP recovery — advanced, untested

> [!WARNING]
> **This procedure is experimental and has not been field-tested on OPWWE251.**
> It requires an unlocked bootloader and root/Magisk on Wear OS. Keep a verified
> A.165 stock recovery image and a working restore path. Do not use on a locked
> watch.

## Why OPWRP is not persistent by default

The stock Wear OS vendor init service `vendor_flash_recovery` runs
`/vendor/bin/install-recovery.sh` after boot. That script checks the recovery
partition's stock SHA-1; if the image differs, it runs `applypatch` using
`/vendor/recovery-from-boot.p` and the boot partition to rewrite the stock
recovery image back into the recovery partition. OPWRP flashed with
`fastboot flash recovery` therefore gets replaced after the first Wear OS boot
in the current v0.1.0/v0.2.0 release setup.

## What the workaround does

The source in `tools/magisk/opwrp-disable-recovery-restore/` is a Magisk module
that shadows `/vendor/bin/install-recovery.sh` with a no-op script:

```sh
#!/vendor/bin/sh
exit 0
```

It also ships a `post-fs-data.sh` fallback that bind-mounts that no-op script
over `/vendor/bin/install-recovery.sh` if Magisk does not overlay `/vendor/bin`.
With the vendor restore blocked, the flashed OPWRP recovery can survive Wear OS
boots and `adb reboot recovery` should enter OPWRP.

**Status: untested on OPWWE251 hardware.** The module may not win the timing,
SELinux context, or OTA/vendor-update edge cases described below.

## Requirements

- OnePlus Watch 3 `OPWWE251`, unlocked bootloader
- Magisk/root working on Wear OS (for example a Magisk-patched `init_boot`)
- PC with `adb` and `fastboot`
- Verified stock A.165 recovery image, SHA-256:
  `a0659108a5f96cb175dfac2e9287c7785015e3963f53de8523e075e7ea09ff4e`
- Understanding that this is experimental and can leave recovery unavailable
  if steps go wrong

## Build the module

```sh
./tools/build_magisk_module.sh
```

This produces the git-ignored artifact:

```text
build/opwrp-disable-recovery-restore.zip
```

The ZIP contains `module.prop`, `post-fs-data.sh`, and
`system/vendor/bin/install-recovery.sh`. It is a test-only module and is not
part of the OPWRP release.

## Steps

1. Build the module and install
   `build/opwrp-disable-recovery-restore.zip` in the Magisk app on Wear OS.
2. Reboot Wear OS and confirm the module is enabled in Magisk.
3. If the recovery partition currently contains stock recovery, flash OPWRP:

   ```sh
   fastboot flash recovery build/opwrp-recovery-experimental.img
   ```

   Do not flash on a locked bootloader; the image keeps a stale AVB footer.

4. From Wear OS, test persistence:

   ```sh
   adb reboot recovery
   ```

   Expected result: the watch boots the OPWRP menu instead of stock recovery.
   **This expected result has not been hardware-verified yet.**

5. To verify the current boot after the next Wear OS boot, repeat
   `adb reboot recovery`; a rooted adb shell on Wear OS can also inspect
   `/vendor/bin/install-recovery.sh` to confirm the no-op shadow is active.

## Revert / restore

- Remove the Magisk module and reboot Wear OS. The stock
  `vendor_flash_recovery` service should restore the stock recovery on the next
  Wear OS boot.
- With the module active, the vendor restore is suppressed, so manually restore
  stock recovery if needed:

  ```sh
  fastboot flash recovery /path/to/stock-A165-recovery.img
  ```

- Verify the stock SHA-256 matches
  `a0659108a5f96cb175dfac2e9287c7785015e3963f53de8523e075e7ea09ff4e`.

## Caveats

- **Untested on hardware.** The module path, Magisk overlay timing and SELinux
  execution context still need validation on OPWWE251.
- **OTA updates** may overwrite `/vendor` or otherwise re-enable stock recovery
  restoration; the module may need reinstalling or updating after an OTA.
- The module only disables recovery restoration. It does not fix the broken
  `adb shell` in recovery, AVB, sideload UI clipping, or POWER OFF on the dock.
- Removing the module re-enables the stock restore path at the next Wear OS
  boot.
- There is still no A/B fallback, no `fastboot boot`, and no volume-key
  fallback fastboot menu. Keep a verified stock recovery image available.
