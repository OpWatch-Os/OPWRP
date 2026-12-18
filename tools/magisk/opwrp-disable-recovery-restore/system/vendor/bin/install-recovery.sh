#!/vendor/bin/sh
# OPWRP: disable vendor recovery restore
# This file intentionally shadows /vendor/bin/install-recovery.sh.
# Keeping vendor_flash_recovery from patching the recovery partition lets a
# flashed OPWRP recovery survive Wear OS boots.
exit 0
