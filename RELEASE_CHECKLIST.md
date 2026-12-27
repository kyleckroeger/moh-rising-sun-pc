# Release checklist

The steps to cut a release, in order. A release is a version tag `vX.Y.Z`; the automatic build turns it into a draft release on GitHub with the zips, which is checked and then published by hand.

## 1. Before tagging

- [ ] `main` builds and its tests pass on GitHub (Actions, Build).
- [ ] Locally, on the commit to be released, every check in [docs/TESTING.md](docs/TESTING.md) passes, with a few hundred thousand frames of `tools/soak.py`.
- [ ] The README, [docs/SETTINGS.md](docs/SETTINGS.md) and `pc/release/PLAYING.txt` match what the game does (keys, settings, defaults).

## 2. Version bump

- [ ] In `pc/main/version.h`, set `PC_VERSION_MAJOR`, `PC_VERSION_MINOR`, `PC_VERSION_PATCH` and `PC_VERSION_STRING` to the new version, without `-dev` (for example `0.2.0`).
- [ ] Commit it alone: `Version 0.2.0`.

## 3. Tag

- [ ] Tag that commit and push the tag:

  ```sh
  git tag -a v0.2.0 -m "Version 0.2.0"
  git push origin main v0.2.0
  ```

  The tag must be `v` and the same version as `PC_VERSION_STRING`.

## 4. The draft release

- [ ] The tag's run of Actions, Build passes: it builds, runs the tests on Windows, packages, and makes a draft release named for the tag with two zips:
  - `moh-rising-sun-0.2.0-COMMIT-windows-x64.zip`, for players;
  - `moh-rising-sun-0.2.0-COMMIT-windows-x64-debug.zip`, `moh_rising_sun.debug` for crash backtraces.

## 5. Check the package

Download both zips from the draft.

- [ ] COMMIT in their names is the tagged commit (`git rev-parse --short=10 v0.2.0`).
- [ ] The player zip is one folder, `moh-rising-sun-0.2.0-COMMIT-windows-x64`, holding: `moh_rising_sun.exe`; `SDL3.dll`, `webgpu_dawn.dll`, `dxcompiler.dll`, `dxil.dll`, `nod.dll`, `png16.dll`, `zlib1.dll`; `initial_pipeline_cache.db`; `PLAYING.txt` (its first line names `0.2.0 (COMMIT)`); `LICENSE.txt`; `THIRD_PARTY_NOTICES.md`; the `licenses` folder.
- [ ] Not in it: `moh_rising_sun.debug`, `settings.ini`, `bindings.ini`, any game data. About 21 MB (49 MB unzipped).
- [ ] Before the first public release: the licence texts of Dawn and `dxil.dll` are in `licenses` (not collected yet).
- [ ] `THIRD_PARTY_NOTICES.md` names everything shipped; a new or updated library has its license in `licenses`.

## 6. Smoke test the zip in a fresh folder

On Windows, with your own disc image:

- [ ] Run the scripted part from PowerShell. It unzips into a new folder, checks the files, and with a fresh user folder runs `--version`, `--verify-disc` and a short headless run of the first level; it opens no window:

  ```powershell
  powershell -ExecutionPolicy Bypass -File tools\release_smoke.ps1 -Zip PATH\TO\moh-rising-sun-0.2.0-COMMIT-windows-x64.zip -Disc "PATH\TO\disc image.iso" -Work C:\smoke
  ```

  It should end with `all passed`.
- [ ] By hand: unzip the zip into a new folder (not the build folder), rename `%APPDATA%\Medal of Honor Rising Sun` out of the way for a moment (or keep it: then the disc is already chosen), and double-click `moh_rising_sun.exe` in Explorer. No console window; it asks for the disc image, checks it and plays. Play into the first level, open the settings (F1), switch to full screen and back (Alt+Enter), quit. `logs\moh_rising_sun.log` names the version and commit. Put your own user folder back.
- [ ] Note what Windows says about the unsigned `.exe` (SmartScreen, Smart App Control), for the release notes.
- [ ] For a release that changes start-up, the installer or the packaging: the fresh-Windows test below.

## 7. Publish

- [ ] Edit the draft's notes: what changed since the last release, what you need (from the README), anything known not to work yet, and that the `.exe` isn't signed yet. While the version is 0.x, tick "Set as a pre-release".
- [ ] Publish.
- [ ] Download the published zip once more and check it is the one tested (same size and name).

## 8. After the release

- [ ] Set `pc/main/version.h` to the next version with `-dev` (for example `0.2.1-dev`) and commit.

## Later: code signing

Not done. The `.exe` ships unsigned, as Frontline's does: SmartScreen warns (More info, Run anyway, as PLAYING.txt says) and Smart App Control, where it is on, blocks it. Frontline's plan is free signing for open-source projects through the SignPath Foundation; whatever comes of it applies here.

## Fresh-Windows test

A fresh Windows install can download the zip, start the game, find the disc and play. Run it before version 1, and for a release that changes start-up, the Visual C++ runtime prompt or the packaging.

Windows Sandbox would be the quickest way, but it needs Windows 10 or 11 Pro, Enterprise or Education; on Windows Home it isn't available (nor is Hyper-V). On Home, use a virtual machine:

1. Install a free virtual machine program (Oracle VirtualBox or VMware Workstation Pro, which is free for personal use).
2. Download the Windows 11 disc image from Microsoft's Windows 11 download page and install it in a new virtual machine: 4 processor cores, 8 GB of memory, 64 GB of disk. A fresh install turns Smart App Control on (in evaluation mode); leave it so once releases are signed. While they aren't (version 1), it blocks the game: note that, then turn it off (Windows Security, App & browser control, Smart App Control settings) and go on; SmartScreen's warning is expected. It doesn't need to be activated for this.
3. Don't install the Visual C++ Redistributable or anything else: the point is a PC that has nothing.
4. Share a folder from your PC with the virtual machine (VirtualBox: Devices, Shared Folders; tick read-only) holding the release zip, `tools\release_smoke.ps1` and your disc image. Copy the zip into the virtual machine's Downloads, as a player would have it (a zip downloaded through the browser is better still: Windows then marks it as from the internet, which is what Smart App Control judges).
5. Unzip it and double-click `moh_rising_sun.exe`. Note what Windows says: SmartScreen, Smart App Control. With the runtime missing, the game should say so and offer to install it: choose Install, accept Windows' prompt, and the game should start by itself after.
6. Choose the disc image from the shared folder. The virtual machine has no real graphics card, so the game may not start its graphics; if so, note the message, then run the scripted check with Windows' software renderer in PowerShell:

   ```powershell
   powershell -ExecutionPolicy Bypass -File \\VBOXSVR\share\release_smoke.ps1 -Zip $HOME\Downloads\moh-rising-sun-0.2.0-COMMIT-windows-x64.zip -Disc "\\VBOXSVR\share\disc image.iso" -Warp
   ```

   (the share's path depends on its name; `-Warp` draws in software, slowly, but it checks everything else).
7. Snapshot the virtual machine before step 5, so the next release can be tested on the same fresh Windows.

On a Windows edition that has it, Windows Sandbox does the same in one step. Turn it on in Windows Features ("Windows Sandbox"; it needs an administrator and a restart), then save this as `moh-smoke.wsb`, with the folder paths changed to a folder holding the zip, `release_smoke.ps1` and the disc image, and double-click it:

```xml
<Configuration>
  <MappedFolders>
    <MappedFolder>
      <HostFolder>C:\path\to\release-test</HostFolder>
      <SandboxFolder>C:\release-test</SandboxFolder>
      <ReadOnly>true</ReadOnly>
    </MappedFolder>
  </MappedFolders>
  <LogonCommand>
    <Command>powershell -ExecutionPolicy Bypass -NoExit -Command "&amp; C:\release-test\release_smoke.ps1 -Zip (Get-ChildItem C:\release-test\moh-rising-sun-*-windows-x64.zip | Where-Object Name -notlike '*-debug.zip' | Select-Object -First 1).FullName -Disc (Get-ChildItem C:\release-test -Include *.iso,*.rvz,*.gcm,*.wia,*.gcz,*.ciso -Recurse | Select-Object -First 1).FullName -Work C:\smoke"</Command>
  </LogonCommand>
</Configuration>
```

The sandbox opens a window, runs the smoke test in a PowerShell window inside it, and is wiped when closed. Its virtual graphics may need `-Warp` added to the command, as in a virtual machine.
