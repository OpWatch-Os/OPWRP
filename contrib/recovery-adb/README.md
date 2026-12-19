# Authenticated ADB shell on OPWWE251 A.165

**On-watch consent tested on one unlocked 46 mm watch and one PC.** The regular OPWRP `tools/build.sh` output still uses the stock daemon and policy. The tested prebuilt image is published as `opwrp-recovery-v0.2.0.img` in the [OPWRP v0.2.0 release](https://github.com/OpWatch-Os/OPWRP/releases/tag/v0.2.0). This directory contains the paired source patch for Android 14 developers and offline tests; it contains no image or host keys.

## What was measured

The stock, v0.1.0 and permissive-test ramdisks all contained the same `adbd`, `sh` and compiled policy. On this watch the saved Recovery kernel log contained a denial of `setcurrent` for `adbd` acting on itself, with `permissive=0`. The process ID differed from both recorded shell failures. We cannot infer the diagnostic build's runtime mode from that entry.

In the [Android 14 shell child](https://android.googlesource.com/platform/packages/modules/adb/+/0c88a54d6300ddc98f27bfc3ade96190b53b7c86/daemon/shell_service.cpp#371), a failed context change hits a fatal log before exec. The [5.15 kernel](https://android.googlesource.com/kernel/common/+/refs/tags/android13-5.15-2024-01_r7/security/selinux/hooks.c#6542) checks the right to set the current context separately from permission to enter the target domain. [Android 14 policy](https://android.googlesource.com/platform/system/sepolicy/+/7595d4f4c36d27150d247701f3f87fb512b68d18/private/adbd.te#10) normally gates the former on build variant.

| libsepol query                       | A.165 stock | Experimental |
| ------------------------------------ | ----------- | ------------ |
| adbd self, process setcurrent        | denied      | allowed      |
| adbd to shell, process dyntransition | allowed     | allowed      |

The device test used a source-built 32-bit daemon and the watch's A.165 recovery libraries. The compiled recovery policy stayed at version 30. The normalized policy comparison showed one added permission and no new destination domain. The first prototype used a PC-specific public key. The current build contains no host keys.

## On-watch consent

USB ADB starts on entry. A verified USB host triggers a 60-second prompt. The displayed SHA-256 fingerprint is over the binary Android public key, excluding its textual comment. Compare all four lines with your PC before accepting. A short crown press or scroll changes the selection. The bottom button confirms. DENY is selected initially. Timeout, invalid input and a lost connection leave the PC unauthorized.

On the test watch, `adb shell` was blocked before approval and remained blocked after DENY. With a fresh connection, ALLOW ONCE granted a shell. Two commands worked on that connection. A host-side ADB reconnect revoked access, the prompt came back and a new ALLOW ONCE was needed. No host key is written to storage.

Three requests across two approvals returned the following values. The checksums of the running image's daemon, menu and policy matched the local build. The user saw USB AUTHORIZED after approval.

```text
$ adb shell 'id -u; id -Z; getenforce'
2000
u:r:shell:s0
Enforcing
```

Wear OS booted normally. The stock Recovery returned automatically. The hashes of recovery, boot, init_boot, both GPT copies and the boot command field matched the pre-test values. No reset took place.

## Scope of the patch

Use the [paired patch](android14-recovery.patch) in an isolated Android 14 product checkout. Paths are relative to the Android source root. The guards apply to recovery builds in that checkout. The patch also affects other devices if built from the same tree. Keep the platform changes together.

- **Authentication.** The [stock Recovery branch](https://android.googlesource.com/platform/packages/modules/adb/+/0c88a54d6300ddc98f27bfc3ade96190b53b7c86/daemon/main.cpp#215) can skip authorization on unlocked devices. The paired version requires USB host authentication. It verifies the signature on a fresh challenge from the active transport before passing a SHA-256 fingerprint to the menu. The private key stays on the PC. The two processes check kernel peer credentials and SELinux labels on a local socket. A positive response is valid only for the pending transport and its current request. A closed socket, timeout, malformed response or disconnected transport cannot grant access.
- **Privileges.** The daemon drops privileges in Recovery. The shell child requires UID 2000, enforcing mode and the expected source context. It reports errors to the parent and exits on failure. It never falls back to running the command as the daemon.
- **Policy.** The Recovery rule allows the daemon to set its current context. The existing destination restrictions still apply. Do not pair this policy change with the stock daemon. Keep normal platform policy checks enabled.

The regular OPWRP packer reuses the supplied base. The tested image combines this menu with the paired Android source changes and the A.165 recovery policy delta. Do not mix the policy change with a stock daemon or embed a PC key. A daemon with no matching approval UI leaves access closed.

## Revisions and offline tests

| Android source                | Revision                                   |
| ----------------------------- | ------------------------------------------ |
| platform/packages/modules/adb | `0c88a54d6300ddc98f27bfc3ade96190b53b7c86` |
| platform/system/sepolicy      | `7595d4f4c36d27150d247701f3f87fb512b68d18` |

The on-watch build was cross-compiled with NDK r28c for armv7a, API 34. This was a targeted component build using the A.165 base. A full Soong product build has not been run. `base.sha256` records the seven source files before the changes.

From a trusted Android checkout, with `REVIEW` set to the absolute path of this directory, check the revisions and the patch before applying it.

```sh
sha256sum -c "$REVIEW/base.sha256"
git apply --check "$REVIEW/android14-recovery.patch"
```

After applying the paired patch in the isolated checkout, run these checks on Linux. They compile the changed branches with test doubles. They do not authenticate a real host or interact with a device.

```sh
python3 "$REVIEW/check_android_branches.py" .
python3 "$REVIEW/check_recovery_trust.py" .
```

The optional policy reader uses the static libsepol development archive. It evaluates a compiled policy in memory. Exit 0 means both checks passed, 1 means a denied operation and 2 means a reader error.

```sh
cc -O2 -Wall -Wextra -Werror "$REVIEW/policy-check.c" "$(cc -print-file-name=libsepol.a)" -o policy-check
./policy-check "$RECOVERY_POLICY_FILE"
```

The UI state checks use local socket pairs and a mock clock. From the OPWRP root, with `DRM_INCLUDE` pointing to a directory containing `drm/drm.h`, run

```sh
cc -std=gnu11 -Itests/include -I"$DRM_INCLUDE" tests/usb_consent_test.c -lm -o /tmp/opwrp-consent-test
/tmp/opwrp-consent-test
```

## Still open

Test with a second physical PC, other host platform-tools versions and a cable disconnect during the prompt. Fastbootd and sideload were tested on the earlier release only. Locked bootloaders, other firmware and emergency rollback are outside this result.
