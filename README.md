# DiSwitch

Switch between two monitor inputs with a global hotkey or the system tray.
DiSwitch uses DDC/CI on Windows and Linux. It runs locally and supports
English and Russian.

**[Инструкция на русском](docs/ru.md)** · [Build from source](docs/build.md) ·
[Changes](CHANGELOG.md) · [Contributing](CONTRIBUTING.md)

| Windows 11 | KDE Plasma |
|:---:|:---:|
| ![Windows settings with DisplayPort and USB-C](docs/images/windows-en.png) | ![KDE settings with DisplayPort and USB-C](docs/images/kde-en.png) |

Both screenshots show the running app. The KDE VM uses simulated monitor data.
DiSwitch follows the system language and falls back to English. See
[translations](docs/localization.md) for language overrides and adding a locale.

## Can I use it with my monitor?

The monitor must accept **DDC/CI Input Source (VCP `0x60`) reads and writes**
on each connection you use. Enable DDC/CI in the monitor menu if available.
Some docks, adapters and inactive inputs block communication. A successful
brightness adjustment alone does not establish input switching support.

**Confirmed hardware:** MSI MAG 322UP QD-OLED E16 is the only monitor with a
hardware report so far. The project owner verified switching on real hardware
and reported successful testing on Fedora 45 before the rename. Reports for
other models are welcome in Issues.

Example: a desktop connected by DisplayPort and a laptop connected by USB-C.
Install DiSwitch on each machine. Use the shortcut on the machine currently
displayed. The MSI MAG 322UP QD-OLED E16 in this setup uses `0x0F` for DP and
`0x10` for USB-C. Other models can use different values. DiSwitch changes the
video input only; your keyboard and mouse remain connected to their hosts.

## Install

Use the assets of a verified release when available, or [build locally](docs/build.md).
Releases are unsigned. Compare your download with `SHA256SUMS` from the
release using `Get-FileHash` on Windows or `sha256sum` on Linux. A checksum
detects changed bytes; it does not authenticate the publisher.

| Platform | Setup | Start at login |
|---|---|---|
| Windows 11 x64 | Run the per-user Inno Setup installer. Exit any running copy before upgrading. | Optional installer checkbox |
| Fedora 45 | [Build the RPM on Fedora 45](docs/build.md) and install the matching `.fc45.x86_64.rpm` with DNF | Add `/usr/bin/diswitch` |
| Fedora 42 x86_64 / compatible Nobara | `sudo dnf install ./diswitch-1.2.0-1.fc42.x86_64.rpm` | Add `/usr/bin/diswitch` to desktop autostart |

Fedora 42 is a legacy build target. Package availability depends on your
repositories. Use a maintained distribution for daily use. Linux requires
`ddcutil`, Qt 6.8+ and KF6 GlobalAccel; a particular RPM can require a newer
Qt runtime. The user-local `linux/install.sh` method enables autostart.
When migrating to RPM, retire the old `~/.local/bin/diswitch` launcher and
update the user menu and autostart entries to avoid running two versions.

**Upgrading from PortKey:** exit PortKey and disable its autostart first.
DiSwitch installs separately. Until its own settings exist it reads the old
`PortKey` (Windows) or `portkey` (Linux) settings. Save once in DiSwitch to
create the new file. Then remove the old app and update custom shortcuts.

## First switch

1. Keep both computers awake. Make sure you can restore the input using
   the physical monitor controls before testing.
2. On Windows, right-click the tray icon and open **Settings**.
   On Linux, run `diswitch --settings` or use the application launcher.
3. Detect and select the display. Pick **two different inputs**, record
   a free shortcut, then save. A 1.0 single-input configuration needs a second input.
4. Choose **Switch input**. If the current input is
   outside the pair, DiSwitch selects the first input. A failed read cancels the switch.

On KDE Plasma, DiSwitch registers the shortcut via KGlobalAccel. On GNOME or
other desktops, bind `diswitch --switch` in system settings. This command works
without a tray host. Run `diswitch` without arguments for normal Linux autostart.

## Troubleshooting and removal

- On Linux run `ddcutil detect`, then `ddcutil --display N getvcp 60` with
  the detected number. Check access to `/dev/i2c-*` and distro udev rules.
  Run DiSwitch as your regular user. Try a direct cable if detection fails.
- A black screen may mean the target computer is asleep. Restore the input
  manually. If it switches back immediately, check monitor auto-scan.
- Remove via Windows Installed Apps or `sudo dnf remove diswitch`. User settings
  remain in `%APPDATA%\DiSwitch\settings.json` or
  `${XDG_CONFIG_HOME:-~/.config}/diswitch/settings.json`. They may contain
  device paths, monitor serial numbers and shortcut details. Keep them private.

## Project

`windows/` contains the Qt Widgets app, Rust monitor DLL and Inno Setup project.
`linux/` contains the C++17 Qt app, `ddcutil` adapter, tests and RPM packaging.
See [release checks](docs/release.md) and [security reporting](SECURITY.md).

DiSwitch code and original artwork are [MIT licensed](LICENSE).
[Third-party components](THIRD_PARTY.md) retain their own licenses.
DiSwitch is independent of monitor vendors.
