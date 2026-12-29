# Maintainer checklist

Use one tracking issue per release. Record the responsible person, commit,
test environment, evidence and unresolved risks for each gate. A maintainer
owns the decision to ship. Stop on failed tests, unintended monitor writes,
unresolved rights or secrets in history.

## First public repository

- [ ] Review the complete outgoing history and author emails. Check for private
  paths, device data, credentials, binaries and unlicensed assets. Review the
  two original icons and confirm the project name and repository owner.
- [ ] Set the description to “DiSwitch lets you switch between two monitor inputs
  with a global hotkey or a tray menu on Windows and Linux. It uses DDC/CI and
  supports English and Russian.” Suggested topics: `ddc-ci`,
  `qt6`, `rust`, `kde`, `monitor`, `windows`, `linux`.
- [ ] Enable private vulnerability reporting, secret scanning and push
  protection where available. Enable Dependabot alerts. Limit workflow
  permissions to read-only by default. Keep secrets out of pull request builds.
- [ ] Run CI on GitHub. Verify the pinned checkout action, Fedora container
  and Windows Qt download. Require `source`, `linux` and `windows` on
  `main` once they pass. Block force pushes and deletion. Require pull requests
  and an independent reviewer when a second maintainer is available.
- [x] Add Windows and KDE screenshots with alt text and disclose simulated display data.
- [ ] Check the README and issue forms on GitHub. Never imply vendor support.

## Release candidate

1. Pick a fresh semantic version. Update both platforms, the RPM spec,
   resource and manifest versions, examples and changelog. Do not silently
   replace an existing release. Increment the RPM release for packaging-only
   changes at the same upstream version. Reset it on upstream version changes.
2. From a clean checkout run [both builds](build.md), tests and
   `python tools/check.py`. Record compiler and dependency versions. Review
   [runtime licenses and corresponding sources](../THIRD_PARTY.md) before
   distributing any binary. Test the exact final packages in clean systems.
3. Perform the following checks and record pass, fail or blocked for each:

| Area | Expected result |
|---|---|
| Windows install and upgrade | Custom path with spaces; both checkbox states; registry, shortcuts and uninstall verified; settings retained |
| Linux install and upgrade | DNF resolves dependencies; menu and icon work; old local launcher retired; remove succeeds |
| First run and restart | Configure two inputs; cancel leaves settings unchanged; saved configuration starts in tray |
| Shortcut | Windows and KDE Wayland registration, conflict and recovery; GNOME command; no duplicate switch |
| Physical monitor | Verify `0x60` on each host, then both directions, a third input, standby and unplug/replug |
| Failure handling | Missing DDC access or read failure triggers no write; unrelated displays remain unchanged |
| Migration | 1.0 settings retain first input and require a second; user files survive removal |

## Publish and maintain

For the 1.2.0 MinGW build, keep these companion files publicly available
alongside the installer, without an extra fee or account requirement:

- `qtbase-everywhere-src-6.12.1.tar.xz` (Qt Base, including the Windows plugin)
- `gcc-15.1.0.tar.xz` (GCC runtime sources)
- `mingw-builds-0cb18c0.zip` (build scripts and all 11 GCC patches listed by
  the toolchain; upstream revision `0cb18c0ae12f2753de8dfaca26b526a613bb23d0`)
- `mingw-build-info.txt` (configuration supplied with MinGW 15.1.0 rev0)

The source archives are release assets, excluded from the application Git
history. Keep each project's notices intact. Verify `SHA256SUMS` after upload.

- [ ] Create an annotated `vX.Y.Z` tag for the reviewed commit. Prepare a draft
  GitHub Release with installation, upgrade, known limitations and rollback.
- [ ] Document that the assets are unsigned. Generate `SHA256SUMS` for the
  final files using `python tools/checksums.py <release-directory>` and verify fresh downloads.
  Include the source RPM and required third-party notices and source materials.
- [ ] Keep signing credentials outside the repository. Publish only after
  checking the draft. Record the commit and package hashes in the release.
- [ ] Review new reports weekly and dependency updates monthly. For a broken
  release, flag it clearly, point to the last known good version and issue a
  new patch release. Coordinate sensitive issues via [SECURITY.md](../SECURITY.md).
