# Building DiSwitch

Run commands from the repository root. Start in a clean checkout. Use Python
3.10+ and Git to run `python tools/check.py` after staging new files. It checks
versions, local Markdown links and common accidental inclusions. It is not a
complete secret scanner.

## Windows x64

Install Visual Studio 2022 Build Tools (Desktop development with C++ and Windows
SDK), stable Rust `x86_64-pc-windows-msvc` through rustup and a matching Qt 6.8+
desktop SDK including `lrelease` and `rcc`. The Rust DLL uses MSVC even when the Qt frontend uses MinGW.
PowerShell example for the Qt online installer layout:

```powershell
.\windows\Build.ps1 -QtRoot C:\Qt\6.12.1\mingw_64 -MinGWRoot C:\Qt\Tools\mingw1510_64 -Test
```

For an MSVC Qt kit use its `msvc2022_64` path instead and omit `-MinGWRoot`.
Do not mix `.lib` and MinGW import libraries. The script runs the Rust unit
tests and uses `windeployqt` to populate `windows\dist\DiSwitch`. Run
`DiSwitch.exe` from that directory. The Windows tests cover parsing and target
selection; UI and hardware behavior still need manual tests.

### MinGW installer

Use Inno Setup 6 with Russian messages installed. The `.iss` file explicitly
lists the MinGW DLLs. Before packaging, stage the reviewed runtime notices
under `windows\dist\DiSwitch\Licenses` (see [dependencies](../THIRD_PARTY.md)).
The installer includes the project MIT license from the repository root.
Download the [Qt Base 6.12.1 source archive](https://download.qt.io/archive/qt/6.12/6.12.1/submodules/qtbase-everywhere-src-6.12.1.tar.xz)
and verify SHA-256 `cd837bb9fd631e20439a04eaa0c2f252f19ad92fdf5adf10229d0fbc2fab2d53`
before extracting into `C:\src`. Publish a copy of that archive with the
Windows installer. If the SDK changes, recheck all versions and notices.

```powershell
$payload = (Resolve-Path .\windows\dist\DiSwitch).Path
python tools/windows_notices.py --qt C:\Qt\6.12.1\mingw_64 --qt-source C:\src\qtbase-everywhere-src-6.12.1 --mingw C:\Qt\Tools\mingw1510_64 --inno "$env:LOCALAPPDATA\Programs\Inno Setup 6" --payload $payload
if ($LASTEXITCODE) { throw 'Unable to prepare notices' }
& "$env:LOCALAPPDATA\Programs\Inno Setup 6\ISCC.exe" "/DPayloadDir=$payload" .\windows\installer\DiSwitch.iss
if ($LASTEXITCODE) { throw 'Installer compilation failed' }
```

Output: `windows\dist\installer`. Installer options are per user; registry
startup uses `HKCU\Software\Microsoft\Windows\CurrentVersion\Run\DiSwitch`.
Keep the Inno AppId stable for upgrades. The helper `Uninstall-DiSwitch.ps1`
opens the uninstaller registered by the installer.

## Linux

Fedora-family example (use an enabled repository providing Qt 6.8+):

```bash
sudo dnf install gcc-c++ cmake make qt6-qtbase-devel qt6-qttools-devel qt6-qtwayland kf6-kglobalaccel-devel ddcutil
cmake -S linux -B linux/build -DDISWITCH_BUILD_TESTS=ON -DCMAKE_BUILD_TYPE=Release
cmake --build linux/build --parallel
ctest --test-dir linux/build --output-on-failure
QT_QPA_PLATFORM=offscreen linux/build/diswitch --version
```

Tests use a temporary configuration and simulated `ddcutil`, without a
monitor. The Qt offscreen check exercises command-line startup only.
For a user-local build, `bash linux/install.sh` installs into `~/.local`
and writes the user autostart entry. Use only one installation method.

### RPM and source RPM

In addition to the dependencies above:

```bash
sudo dnf install rpm-build redhat-rpm-config desktop-file-utils tar gzip
bash linux/packaging/build-rpm.sh
rpm -qilp linux/dist/diswitch-*.x86_64.rpm
```

Run `rpmbuild` as a regular user. The helper stages the Linux sources in a
temporary directory, runs CTest during `%check` and copies both packages to
`linux/dist`. Install the binary `.x86_64.rpm` for the intended Fedora release.
The source RPM also supports `rpmbuild --rebuild` with build dependencies installed.
