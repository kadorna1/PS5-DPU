# PS5-DPU

**Drive Pairing Utilities** is a native PS5 SDL2 payload with five large actions: **Backup, Read, Verify, Restore, Quit**. It has original procedural icon art, a dim drive/arrows/console illustration, an on-screen verbose toggle, and a storage selector.

## What the actions do

| Action | Behavior |
| --- | --- |
| Backup | Copies readable `/system_data/settings/sysreg.*` files and, if already present, `/data/ddd_dump_nonce.bin` and `/data/ddd_dump_cert.bin` into a timestamped `PS5-DPU` folder on the selected storage. If `/dev/sflash0` can be opened read-only, captures two independent 2 MiB reads as `sflash0-a.bin` and `sflash0-b.bin`, reopens the saved files, and checks their SHA-256 hashes and agreement. Writes sizes and hashes to `manifest.txt` only after these checks pass. If SFlash cannot be opened or captured completely, the file artifact backup continues and the status reports that SFlash was skipped. |
| Read | Shows the newest complete archive on the selected storage, including whether the SFlash pair is present. Verbose mode adds filenames and hash prefixes. |
| Verify | Rehashes the newest archive and compares every file with the manifest. When SFlash copies are present, also requires both images to match. This checks archive integrity, not live drive pairing or current SFlash contents. |
| Restore | Verifies the archive, saves current `sysreg.*` files to a `pre-restore-*` folder on the selected storage, then copies archived `sysreg.*` files back to `/system_data/settings`. The `ddd_dump_*` and SFlash images remain archival material and are never written to system locations. |
| Quit | Closes the app. |

Storage is detected using the PS5 SDK's `getmntinfo` syscall wrapper, with `statfs` as a probe fallback. The selector supports `/mnt/usb0` through `/mnt/usb7`, `/mnt/ext0`, `/mnt/ext1`, and `/data`. **DATA is internal storage and can be lost during a system reset.** An external device is preferable for preservation. Some EXT volumes may not allow writing; the app reports file errors in that case.

Every action, including Quit, first asks **“Are you sure you want to [ACTION]?”** Press the same action again within ten seconds to run it. Moving to another action or storage cancels the pending confirmation.

The firmware label first queries the read-only firmware value used by [kstuff-ng](https://github.com/EchoStretch/kstuff-ng) and matches it to an exact registered, non-sentinel table key from commit `ec89c953ade28a85d233cefd8c8fa1c5100fbd95`. Kstuff-ng itself reads the firmware value before selecting an offset table. When the query or table match fails, the SDK's `kernel_get_fw_version` is used. PS5-DPU does not apply or patch kstuff offsets. The generated version index is in `src/kstuff_firmwares.h`; `tools/generate_kstuff_table.py` can refresh it from a local kstuff-ng checkout.

## Controls

- **Left / Right:** choose one of the five actions
- **Cross:** run the selected action
- **Circle:** quit
- **L1 / R1:** cycle mounted storage
- **Triangle:** toggle verbose details

Mouse and keyboard work in the desktop preview: click cards or storage tabs, use Left/Right and Enter, Page Up/Page Down for storage, V for verbose, Esc to quit.

## Build

The PS5 build needs [ps5-payload-sdk](https://github.com/ps5-payload-dev/sdk), CMake, Git, and LLVM. `make ps5` downloads the pinned [PS5 SDL2 fork](https://github.com/ps5-payload-dev/SDL) on the first build and produces `PS5-DPU.elf`. Set `PS5_PAYLOAD_SDK` if the SDK is not at `/opt/ps5-payload-sdk`. A prebuilt SDL2 tree can be supplied with `PS5_SDL_BUILD`.

```sh
make ps5
```

For a desktop preview with SDL2 installed:

```sh
make host
./PS5-DPU-host
```

The ELF is intended for a console with a compatible homebrew payload loader and filesystem permissions. The SDK's `prospero-deploy` can send it to a loader listening on port 9021:

```sh
/opt/ps5-payload-sdk/bin/prospero-deploy -h PS5_IP -p 9021 PS5-DPU.elf
```

GitHub Actions compiles on pushes to `main`, pull requests, and manual runs. It uploads the ELF and checksums as a build artifact. Tags beginning with `v` publish a GitHub release after the build succeeds. The workflow follows the pinned SDK and artifact pattern from [etaHEN-NG](https://github.com/kadorna1/etaHEN-NG/blob/main/.github/workflows/build-release.yml).

## Limits

PS5-DPU preserves **accessible file artifacts**, not a new dump from the disc drive's secure pairing module. It does not perform Sony's registration exchange or confirm that an offline file restore re-pairs a drive. [PlayStation's setup instructions](https://www.playstation.com/en-us/support/hardware/ps5-disc-drive-set-up/) require an internet connection for initial detachable-drive pairing. Restore is meant for the **same console** that produced the archive. A failed multi-file restore can leave some files changed; the pre-restore snapshot is kept on the selected storage.

The optional SFlash capture follows the documented read-only approach of [MODI SFlash](https://github.com/modyfikatorcasper/modi-sflash), but is an independent implementation; that repository distributes the application as binaries, not source. MODI reports that `/dev/sflash0` exposes a 2 MiB image on tested systems and explicitly excludes optical-drive pairing recovery from its verified scope. PS5-DPU requires exactly 2 MiB from each read and rejects mismatched or unreadable saved copies. This path has only been tested with a disposable host fixture here, **not on a PS5**. Device access and image size may vary by firmware, model, jailbreak, and loader. A valid backup does not prove full physical NOR coverage. Raw SFlash restore is deliberately unavailable until a console-tested write and recovery procedure exists.

Only `sysreg.*` files are restored. SHA-256 hashes detect accidental changes to archived files but do not authenticate who created the manifest. Keep the archive private because it can contain console-specific data.

## Check

`tests/run_core_tests.sh` exercises backup, two independent 2 MiB SFlash reads, saved-copy verification, tamper detection, SFlash-unavailable fallback, and file restore against disposable local fixtures. The UI preview is at [assets/preview.png](assets/preview.png). The original vector art sources are [assets/background.svg](assets/background.svg) and [assets/action-icons.svg](assets/action-icons.svg); the payload draws matching shapes directly through SDL2.

The generated bitmap text atlas uses DejaVu Sans Mono glyphs; its license is included at [assets/DEJAVU-LICENSE.txt](assets/DEJAVU-LICENSE.txt).
