# Magic Monkei HATS Installer for Windows 2.1.9

This is the complete Windows application source, including the core installer,
WinUI interface, artwork, formatting helper, app updater and regression tests.

On Windows with the .NET 10 SDK installed:

```powershell
powershell -File .\source\build.ps1
powershell -File .\source\test.ps1
```

NuGet dependencies are restored from the project files. The build produces the
self-contained x64 executable in `application/`.

The current HATS pack defines which utilities and settings are installed, so
HOC and new or renamed utilities are no longer skipped by an old catalogue.
Matching pack files replace old versions; unrelated games and saves stay put.

Only `bootloader/ini/android.ini` and the older `00-android.ini` boot configuration
are retained. Successful installs never copy the previous bootloader INIs back.
The old HOME Menu theme at `atmosphere/contents/0100000000001000` is backed up
and removed to prevent update boot crashes. A failed install still attempts
recovery from its verified backup. Desktop backups remain enabled by default.

The app updater uses `TechRepairs4U/MM-HATS-INSTALLER` Windows releases and the
direct `Magic-Monkei-HATS-Installer.x64.exe` asset. Release version and EXE version
must match. Switch releases must not attach this executable under a different
version number.

Run the current pack integration test with:

```powershell
dotnet run --project source/Hats.Tests -c Release -- --refresh-pack C:\path\HATS.MM.zip --exclusions-file C:\path\hats-exclusions.json
```

This test uses temporary folders and compares every eligible pack file after a
fresh install and a simulated stale-file update. It does not install to an SD card.
