# OPWRP Disable Recovery Restore — TEST ONLY

This Magisk module shadows `/vendor/bin/install-recovery.sh` with a no-op script
so that the stock `vendor_flash_recovery` service cannot restore the stock
recovery image after booting Wear OS.

It is intended for an unlocked OnePlus Watch 3 (`OPWWE251`) that already has
Magisk/root on Wear OS.

## Install

1. Flash OPWRP to the recovery partition while unlocked.
2. Install `opwrp-disable-recovery-restore.zip` in Magisk.
3. Reboot Wear OS and keep the module enabled.
4. `adb reboot recovery` should now boot OPWRP instead of stock recovery.

## Important

- **Not field-tested on OPWWE251 yet.** Verify the module is active and check
  that `adb reboot recovery` reaches the OPWRP menu.
- If the module is removed, `vendor_flash_recovery` will restore stock recovery
  on the next Wear OS boot.
- OTA updates may overwrite vendor or otherwise re-enable recovery restoration.
- Keep a verified stock recovery image and a way to restore it.
