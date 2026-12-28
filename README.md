# Magic Monkei HATS Installer

Download the HATS installer for your device:

| Platform | Current download |
| --- | --- |
| Windows x64 | [Windows 2.1.11](https://github.com/TechRepairs4U/MM-HATS-INSTALLER/releases/tag/windows-v2.1.11) |
| macOS 14+ — Apple Silicon and Intel | [macOS 2.3.2](https://github.com/TechRepairs4U/Hats-App-Mac/releases/tag/macos-v2.3.2) |
| Nintendo Switch | [Switch v2.1.14](https://github.com/TechRepairs4U/MM-HATS-INSTALLER/releases/tag/v2.1.14) |

The Nintendo Switch app source is in [switch/](switch/), with a matching source
archive attached to the Switch release. Build instructions are in
[switch/BUILD_NSP.md](switch/BUILD_NSP.md). No custom Atmosphere source or patches
are included. Windows source is in [desktop/windows/](desktop/windows/); Mac source and releases are in [Hats-App-Mac](https://github.com/TechRepairs4U/Hats-App-Mac).

These updates protect USB game links and recovery files when refreshing HATS.MM,
HATS.Minimalistic and Nexus+MM. The installers clear old patches and startup
files for retired services and fill in missing MM installer resources.
See [Switch changes](switch/INSTALL-REFRESH.txt) and [Windows source](desktop/windows/README.md).

Switch 2.1.14 addresses a crash when opening **Fetch Firmware**. The menu
loads releases first, then looks up fuse counts. Press **X** on the home
screen and choose **Update** to get the latest version.

Switch 2.1.13 recovers from a busy GitHub file server (HTTP 503, error
`0x66A`) by checking the same protection list through the GitHub API.
If your pack already downloaded, open **Cached Downloads**, select the
pack and choose **Launch** again. Both editions still require a valid
protection list before installation.

Switch 2.1.12 retries files in use during backup. If a file under
`atmosphere` or `switch` is still locked and can be safely backed up on
restart, the installer copies and checks it before cleanup. A failed backup
still stops the update. The external Bluetooth pairing database is preserved.

On Switch, keep backups enabled and select **Install option → Refresh Atmosphere
(recommended)** for cleanup. **Overwrite only** keeps older files. The installer
checks required boot and service files before cleanup and reads back copied files
before reporting success.

Switch v2.1.12 reads the **current firmware and running AMS/Magic Monkei build**
directly from the Switch. Firmware installation no longer requires
`HATS_VERSION.txt` or a HATS release-note compatibility check. The old
unverified-HATS/Force dialog is removed; firmware validation, downgrade/fuse
warnings and the final confirmation remain.

Confirmation boxes now wrap and measure their text, grow to fit and scroll long
messages while keeping buttons separate. The v2.1.8 graphics-buffer fix remains.

From NSP v2.1.7 or later, press **X / Check updates**, then **Update**. Earlier
NSPs require one manual installation over the existing app. Startup repair,
installer-theme cleanup, live GitHub exclusions and NSP self-update remain.
Both installers passed simulated SD card checks with five packs. Physical Switch
testing is still pending.

## Install

- **Windows:** download `Magic-Monkei-HATS-Installer.x64.exe`, or extract the Windows x64 ZIP and run the included executable.
- **macOS:** open `Magic-Monkei-HATS-Universal.dmg`, drag the app to Applications, eject the image, then open the installed app. This build is ad-hoc signed; macOS may request per-app opening approval.
- **Switch NRO:** extract the complete installer ZIP to the SD-card root.
- **Switch NSP:** install the NSP over the existing installer, close the previous app completely, and reopen it from HOME.

Choose the correct SD card and keep a backup before using an installer. The app
contains its own confirmations and installation instructions.

## App updates

On Windows, select **Options → Check for app updates…** and then **Update & restart**.
If the installer closes as soon as you open it, [download the fixed Windows EXE](https://github.com/TechRepairs4U/MM-HATS-INSTALLER/releases/download/windows-v2.1.11/Magic-Monkei-HATS-Installer.x64.exe).
Version 2.1.11 fixes startup when a browser adds ` (1)` to the filename or you
rename the EXE. You can update the Windows app without reinstalling HATS on the SD card.

Windows app updates use stable `windows-v…` releases here and require the direct
`Magic-Monkei-HATS-Installer.x64.exe` asset. macOS app updates use the separate
[Hats-App-Mac repository](https://github.com/TechRepairs4U/Hats-App-Mac/releases).
Older desktop builds without an updater need one manual installation first.

The Switch updater uses this repository's [**Latest** release](https://github.com/TechRepairs4U/MM-HATS-INSTALLER/releases/latest).
Older releases and prereleases remain available for existing download links.
Install the new NSP over the previous app, or update the NRO and restart it.

Each release includes `SHA256SUMS.txt`. `INSTALLERS.json` records filenames,
checksums and download locations. No release build or announcement workflow
runs from this repository.
