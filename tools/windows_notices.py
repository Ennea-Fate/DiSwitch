"""Prepare notices for the MinGW installer from the actual build tools."""
import argparse
import json
from pathlib import Path
import shutil
import subprocess
import tempfile

parser = argparse.ArgumentParser()
for option in ("qt", "qt-source", "mingw", "inno", "payload"):
    parser.add_argument("--" + option, type=Path, required=True)
args = parser.parse_args()
out = args.payload / "Licenses"
out.mkdir(parents=True, exist_ok=True)
version = subprocess.check_output([args.qt / "bin/qmake.exe", "-query", "QT_VERSION"], text=True).strip()
if args.qt_source.name != f"qtbase-everywhere-src-{version}":
    raise SystemExit("Use the matching extracted Qt Base source release")
shutil.copy(args.qt / "config_qtbase.opt", out)
shutil.copy(args.inno / "license.txt", out / "Inno-Setup.txt")
for key, name in (("gcc/COPYING.RUNTIME", "GCC-runtime-exception.txt"),
                  ("mingw-w64/COPYING.MinGW-w64-runtime.txt", "MinGW-runtime.txt"),
                  ("mingw-w64/COPYING.MinGW-w64.txt", "MinGW-w64.txt"),
                  ("winpthreads/COPYING", "winpthreads.txt")):
    shutil.copy(args.mingw / "licenses" / key, out / name)
rust = Path(subprocess.check_output(["rustc", "--print", "sysroot"], text=True).strip())
shutil.copy(rust / "share/doc/rust/COPYRIGHT-library.html", out / "Rust-library.html")
with tempfile.TemporaryDirectory() as tmp:
    result = Path(tmp) / "notices.json"
    subprocess.run([args.qt / "bin/qtattributionsscanner.exe", "--output-format", "json",
                    "-s", "-o", result, args.qt_source / "src"], check=True)
    entries = json.loads(result.read_text(encoding="utf-8"))
notices = ["Qt Base source notices for Qt Core, Gui and Widgets, including optional components."]
for entry in entries:
    if entry["QDocModule"] not in {"qtcore", "qtgui", "qtwidgets"}:
        continue
    notices.append("\n" + entry["Name"] + "\n" + entry["License"])
    notices.append(entry.get("Copyright", ""))
    files = entry.get("LicenseFiles") or [entry["LicenseFile"]]
    if entry.get("CopyrightFile"):
        files = [entry["CopyrightFile"], *files]
    for path in files:
        notices.append(Path(path).read_text(encoding="utf-8"))
if len(notices) == 1:
    raise SystemExit("No Qt notices found")
(out / "Qt-Notices.txt").write_text("\n".join(notices), encoding="utf-8")
