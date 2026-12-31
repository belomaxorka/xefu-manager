# XeFu Manager

XeFu Manager lets you switch Xbox 360 backward compatibility cores and update game profiles for the original Xbox. It runs directly on the console. Once you finish setup, you can check [Goatman13's profiles](https://github.com/Goatman13/xefu/tree/main/Configs) over HTTPS without a PC, Aurora or a DashLaunch plugin.

[Download the English development build](https://github.com/belomaxorka/xefu-manager/releases/tag/dev) · [Stable releases](https://github.com/belomaxorka/xefu-manager/releases/latest) · [Game compatibility list](https://consolemods.org/wiki/Xbox_360:Original_Xbox_Games_Compatibility_List)

The current source and the `dev` build use English. The original `v1.1.0` release has a Russian interface.

## Installation

**Back up `HddX:\Compatibility` and your game saves before you start.** Keep the backup on another device. Core selection affects every original Xbox game. Some games cannot read saves made with another core.

### What you need

- An Xbox 360 that can run homebrew, with the standard [Hacked XeFu Pack](https://consolemods.org/wiki/File:Hacked_Xefu_Pack.zip) dated October 10, 2026 already installed. Check that `HddX:\Compatibility\Configs` exists. The manager also recognizes [Config Loader installed in the XeFu7 slot](https://github.com/Goatman13/xefu#without-xefu-spoofer).
- Your own copy of the same `Hacked_Xefu_Pack.zip` and Python 3.11 or later on a computer. The release includes the manager. You supply the emulator files.
- An internet connection for the certificate download during setup and for profile updates on the console. Set the console clock correctly so it can verify HTTPS certificates.

The setup script checks the pack against this SHA-256 digest before extracting files.

```text
79d77975d1c70d473be76578c516edf000e0b38d3fe09714b626471d2ccccda2
```

### First installation

1. Download the `XeFu-Manager-*.zip` asset and `SHA256SUMS` from the same release. Verify the ZIP and extract it. The separate **Source code** downloads omit the compiled `default.xex`.
2. Put `Hacked_Xefu_Pack.zip` next to `prepare.py`. Open a terminal in that folder and run `python3 prepare.py Hacked_Xefu_Pack.zip`. On Windows, use `py -3 prepare.py Hacked_Xefu_Pack.zip`.
3. Copy the **contents** of `xe-dist` into `Hdd1:\Apps\XeFu Manager\`. The executable should be at `Hdd1:\Apps\XeFu Manager\default.xex`.
4. Start `default.xex` from a file manager. To list the app in FreeStyle Dash, add the app folder as a scan path with depth **1** and category **Homebrew**. Original Xbox games appear separately under **Xbox Classic**.
5. Wait for the installation check to finish. **Active** shows the current mode. You can exit and launch a game from your dashboard without opening the manager again.

For offline setup, supply a local copy of the [pinned CA bundle](licenses/sources.txt) with `--ca /path/to/cacert.pem`. The script verifies its checksum before copying it.

### Updating the manager

If you use the same XeFu pack and certificate bundle, replace only `default.xex`. Keep your existing `managed.txt`, `manual.txt` if present, and `Backups` folder. If a previous operation was interrupted, keep the recovery files and let the manager finish recovery before changing the installation.

## Controls

| Button | Action |
| --- | --- |
| D-pad | Browse the 15 available modes. Browsing leaves the active mode unchanged. |
| A | Open the confirmation prompt. Press A again to apply the selected mode. |
| X | Check GitHub for profile updates, or retry a failed installation check. |
| Y | Turn automatic profile checks at manager startup on or off. |
| B or Back | Cancel confirmation or exit once the current operation finishes. |

Keep the console on while the manager writes files. If a game reports a damaged save after a core change, switch back to the previous mode before attempting to save again.

## Choosing a mode

| Mode | How it works |
| --- | --- |
| **Auto + Config Loader** | Keeps automatic core selection. Games assigned to XeFu7 can use external profiles. |
| **Auto from ZIP** | Restores the original core layout from the supported pack. External profiles stay on disk. |
| **XeFu7 + Config Loader** | Forces all original Xbox games to use the loader in the XeFu7 slot. |
| **Individual cores** | Uses one of 12 cores for every game, with external profiles disabled. |

## Profile updates and recovery

Automatic checks are on by default. They run when you open XeFu Manager. Starting a game on its own does not trigger a check.

- Each check uses one GitHub revision. The manager downloads only new or changed profiles and verifies their sizes and Git blob IDs before installation. It never downloads executable updates.
- The manager recognizes 136-byte files named `XXXXXXXX.bin` or `XXXXXXXX_XXXXXXXXXXXXXXXX.bin`, where each `X` is a hexadecimal digit. It skips manual variants and documentation.
- The manager preserves local edits and profiles removed upstream. It backs up managed files in `Backups` before replacing them and tracks installed versions in `managed.txt`. After an interruption, retry the update so it can reconcile `pending.txt` with the files on disk.
- The core switcher checks SHA-256 fingerprints before writing. If a switch is interrupted, it uses `HddX:\Compatibility\xfmgr.tx` to try to restore the previous layout on the next launch. If verification fails, keep the journal and your backup.

## Building from source

Use Linux or Debian on WSL 2. Install Python 3.11+, Git, CMake, Ninja, a host C compiler and [xsdk](https://github.com/xenosworks/xsdk/blob/main/docs/GETTING_STARTED.md). The build expects the SDK in `~/xsdk` and its toolchain in `~/xsdk-gcc`. See [dependency versions and licenses](licenses/sources.txt) for the tested revisions.

From the repository root, set the path to your copy of the pack and run the build scripts.

```bash
export XEFU_PACK=/path/to/Hacked_Xefu_Pack.zip
bash xe-net/build.sh
python3 -B prepare.py "$XEFU_PACK"
bash src/build.sh
```

The first script builds static curl and Mbed TLS libraries from pinned revisions. The preparation script creates the local resources. The last script builds `xe-dist/default.xex`. The `xe-dist` directory contains files from your pack and is excluded from Git.

## Testing

Run these commands after preparing the dependencies and local resources. The host tests use `libcrypto.so.3` and `libcurl.so.4`.

```bash
cc -std=c17 -Wall -Wextra -Werror -Isrc tests/screen_test.c src/screen.c -o xe-build/test-screen
./xe-build/test-screen
python3 -B tests/test_changelog.py
bash tests/updater.sh
python3 -B tests/test_core.py
```

The layout test covers 22 screen modes, including 640×480 and 720×480. The updater tests use simulated GitHub responses. The core tests exercise all 15 modes and recovery after interrupted writes on a temporary copy of your pack. These tests run without connecting to a console.

Hardware testing of the original 1.1 build covered the 640×480 display, HddX access, switching from forced XeFu7 to automatic selection with Config Loader, and both manual and automatic GitHub checks. All profiles were current at the time. Profile replacement and recovery were tested on a PC.

## Releases

A successful push build on `main` updates the [rolling dev release](https://github.com/belomaxorka/xefu-manager/releases/tag/dev). Pushing a version tag such as `v1.1.0` creates a separate stable release with a ZIP, `SHA256SUMS` and a changelog covering changes since the previous stable tag.

The changelog follows first-parent history. To write a user-facing entry, add an English `Release-note` trailer after a blank line in the commit message.

```text
Release-note: Improve text layout on small displays.
```

Without a trailer, the generator uses the commit subject. If the text fails its checks for unsupported characters, links, mentions or sensitive information, the generator lists the affected components in English.

Third-party components retain their own licenses. This project is independent of Microsoft, ConsoleMods and the XeFu developers.
