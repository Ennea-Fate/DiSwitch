#!/usr/bin/env bash
set -euo pipefail
root="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
cd "$root"
spec=linux/packaging/diswitch.spec
version=$(awk '$1 == "Version:" {print $2}' "$spec")
[[ $version =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]]
top=$(mktemp -d)
trap 'rm -rf "$top"' EXIT
mkdir -p "$top"/{SOURCES,SPECS,BUILD,SRPMS,RPMS} linux/dist
src="diswitch-$version"
mkdir -p "$top/$src/linux"
cp -r LICENSE LICENSES THIRD_PARTY.md README.md i18n "$top/$src/"
cp -r linux/{CMakeLists.txt,*.cpp,*.h,tests,packaging} "$top/$src/linux/"
tar -C "$top" -czf "$top/SOURCES/$src.tar.gz" "$src"
rpmbuild --define "_topdir $top" -ba "$spec"
cp "$top"/RPMS/*/"$src"-*.rpm "$top"/SRPMS/"$src"-*.src.rpm linux/dist/
