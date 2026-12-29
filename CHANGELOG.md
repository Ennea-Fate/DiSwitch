# Changelog

## 1.2.0

- Rename PortKey to DiSwitch. Read legacy settings when a new configuration
  is absent, and save changes under DiSwitch.
- Add English and Russian interfaces using a shared Qt Linguist catalog.
  Override automatic selection with `DISWITCH_LANG`.
- Add `--settings` when starting the Windows app.

- Prepare a unified source repository, CI, packaging checks and MIT notices.
- Align the Windows manifest with the executable version. Include the MIT
  license in the installer and RPM. Simplify the Linux menu category.

## 1.1.0

- Configure a pair of inputs. Read VCP `0x60` before switching to the other
  input; cancel on read failure and choose the first input for an unrelated value.
- Retain the old single input as the first selection when upgrading from 1.0.
  Select a different second input and save to finish migration.

## 1.0.0

- Initial single-target switching from the system tray and a keyboard shortcut.
