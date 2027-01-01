# PS5-DPU

**Drive Pairing Utilities** is a PS5 payload that serves its GUI in the console's built-in browser. On load it attempts to install a **PS5-DPU** title in the **Media** section and opens the browser to `http://127.0.0.1:8149/`. The GUI has five large actions: **Backup, Read, Verify, Restore, Quit**, original disc/drive art, a dim drive/arrows/console illustration, a verbose toggle, and a storage selector. The former SDL2 screen remains available as a desktop preview only.

## What the actions do

| Action | Behavior |
| --- | --- |
| Backup | Copies readable `/system_data/settings/sysreg.*` files and, if already present, `/data/ddd_dump_nonce.bin` and `/data/ddd_dump_cert.bin` into a timestamped `PS5-DPU` folder on the selected storage. For SFlash access, the payload temporarily uses the read access auth ID, opens `/dev/sflash0` read-only, and restores its original auth ID before reading. It captures two independent 2 MiB reads as `sflash0-a.bin` and `sflash0-b.bin`, reopens the saved files, and checks their SHA-256 hashes and agreement. Writes sizes and hashes to `manifest.txt` only after these checks pass. If SFlash cannot be opened or captured completely, the status clearly labels the archive as file-only. |
| Read | Shows the newest complete archive on the selected storage, including whether the SFlash pair is present. Verbose mode adds filenames and hash prefixes. |
| Verify | Rehashes the newest archive and compares every file with the manifest. When SFlash copies are present, also requires both images to match. This checks archive integrity, not live drive pairing or current SFlash contents. |
| Restore | Verifies the archive, saves current `sysreg.*` files to a `pre-restore-*` folder on the selected storage, then copies archived `sysreg.*` files back to `/system_data/settings`. The `ddd_dump_*` and SFlash images remain archival material and are never written to system locations. |
| Quit | Closes the app. |

Storage is detected using the PS5 SDK's `getmntinfo` syscall wrapper, with `statfs` as a probe fallback. The selector supports `/mnt/usb0` through `/mnt/usb7`, `/mnt/ext0`, `/mnt/ext1`, and `/data`. **DATA is internal storage and can be lost during a system reset.** An external device is preferable for preservation. Some EXT volumes may not allow writing; the app reports file errors in that case.

Every action, including Quit, first asks **“Are you sure you want to [ACTION]?”** Press the same action again within ten seconds to run it. The server also enforces this confirmation. Moving to another action or storage cancels the pending confirmation.

The firmware label first queries the read-only firmware value used by [kstuff-ng](https://github.com/EchoStretch/kstuff-ng) and matches it to an exact registered, non-sentinel table key from commit `ec89c953ade28a85d233cefd8c8fa1c5100fbd95`. Kstuff-ng itself reads the firmware value before selecting an offset table. When the query or table match fails, the SDK's `kernel_get_fw_version` is used. PS5-DPU does not apply or patch kstuff offsets. The generated version index is in `src/kstuff_firmwares.h`; `tools/generate_kstuff_table.py` can refresh it from a local kstuff-ng checkout.

## Controls

- **D-pad Left / Right:** choose one of the five actions
- **Cross:** run the selected action
- **Circle:** choose Quit
- **L1 / R1:** cycle mounted storage
- **Triangle:** toggle verbose details

These browser controls use the Gamepad API when available. The console browser's pointer can also click any card or storage tab. Keyboard controls are Left/Right and Enter, Page Up/Page Down for storage, and V for verbose. The desktop SDL2 preview still supports its original controls.

## Build

The PS5 build needs [ps5-payload-sdk](https://github.com/ps5-payload-dev/sdk) and LLVM. `make ps5` builds `PS5-DPU.elf` with the web GUI and Media title assets embedded. Set `PS5_PAYLOAD_SDK` if the SDK is not at `/opt/ps5-payload-sdk`.

```sh
make ps5
```

For the browser GUI on a computer, run `make web-host` and open `http://127.0.0.1:8149/`. This host build still needs local file access for real actions. For the older SDL2 desktop preview:

```sh
make web-host
./PS5-DPU-web-host

make host
./PS5-DPU-host
```

The ELF is intended for a console with a compatible homebrew payload loader and filesystem permissions. The SDK's `prospero-deploy` can send it to a loader listening on port 9021:

```sh
/opt/ps5-payload-sdk/bin/prospero-deploy -h PS5_IP -p 9021 PS5-DPU.elf
```

Once loaded, wait for the PS5-DPU notification and browser window. If the browser does not open, select **PS5-DPU Drive Pairing Utilities** in the **Media** section. When the firmware lacks the direct title-install API, the payload stages its Media title in `/data/homebrew/DPDU00001` for [ShadowMountPlus](https://github.com/PSBrew/ShadowMountPlus) to register. Keep ShadowMountPlus running for this fallback; registration can take several seconds. The title registration persists, but the local server does **not** start automatically after a reboot: load the payload again before opening the tile. The server binds only to `127.0.0.1`; a per-run token and server-side double confirmation protect its action endpoints. Quit stops the server but leaves the title installed. The Media tile uses the `deeplinkUri` mechanism documented by [PS5 Browser Search](https://github.com/kvnhrt/ps5-browser-app); browser launching uses the [PS5 Payload SDK browser sample](https://github.com/ps5-payload-dev/sdk/tree/master/samples/browser). The tile icon and web GUI are original PS5-DPU assets.

GitHub Actions compiles on pushes to `main`, pull requests, and manual runs. It uploads the ELF and checksums as a build artifact. Tags beginning with `v` publish a GitHub release after the build succeeds. The workflow follows the pinned SDK and artifact pattern from [etaHEN-NG](https://github.com/kadorna1/etaHEN-NG/blob/main/.github/workflows/build-release.yml).

## Limits

PS5-DPU preserves **accessible file artifacts**, not a new dump from the disc drive's secure pairing module. It does not perform Sony's registration exchange or confirm that an offline file restore re-pairs a drive. [PlayStation's setup instructions](https://www.playstation.com/en-us/support/hardware/ps5-disc-drive-set-up/) require an internet connection for initial detachable-drive pairing. Restore is meant for the **same console** that produced the archive. A failed multi-file restore can leave some files changed; the pre-restore snapshot is kept on the selected storage.

The optional SFlash capture follows the documented read-only approach of [MODI SFlash](https://github.com/modyfikatorcasper/modi-sflash), but is an independent implementation; that repository distributes the application as binaries, not source. MODI's packaged reader uses a separate payload and a temporary read access auth ID. PS5-DPU performs that open step in its existing payload, then restores the original auth ID before reading either image. MODI reports that `/dev/sflash0` exposes a 2 MiB image on tested systems and explicitly excludes optical-drive pairing recovery from its verified scope. PS5-DPU requires exactly 2 MiB from each read and rejects mismatched or unreadable saved copies. The read path produced and verified a two-image USB00 backup on one PS5 running firmware 13.60. Other firmware, models, jailbreaks, and loaders still need testing. A valid backup does not prove full physical NOR coverage. Raw SFlash restore is deliberately unavailable until a console-tested write and recovery procedure exists.

Only `sysreg.*` files are restored. SHA-256 hashes detect accidental changes to archived files but do not authenticate who created the manifest. Keep the archive private because it can contain console-specific data.

## Check

`tests/run_core_tests.sh` exercises backup, two independent 2 MiB SFlash reads, saved-copy verification, tamper detection, SFlash-unavailable fallback, and file restore against disposable local fixtures. `tests/web_test.sh` checks browser routes, token enforcement, action confirmation, storage selection, backup, and verify on a host fixture. The browser GUI is [web/index.html](web/index.html). The original title icon is [assets/title-icon.png](assets/title-icon.png), generated by [tools/generate_title_icon.py](tools/generate_title_icon.py). The older SDL2 preview is at [assets/preview.png](assets/preview.png). On a PS5 running firmware 13.60, the ShadowMountPlus Media tile and browser GUI were confirmed working, and a USB00 backup with two 2 MiB SFlash images passed archive verification. Restore still needs live console testing.

To capture live console logs, run `python3 tools/capture_klog.py PS5_IP --port 9081 --duration 60 --output diagnostics/klog.log`, replacing the port with your klogsrv port. `diagnostics/` is excluded from Git because raw logs can contain console identifiers.

The generated bitmap text atlas uses DejaVu Sans Mono glyphs; its license is included at [assets/DEJAVU-LICENSE.txt](assets/DEJAVU-LICENSE.txt).
