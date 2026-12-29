"""Check tracked sources and release metadata without external packages."""
from pathlib import Path
import re
import subprocess
import sys
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[1]
errors = []


def read(name):
    return (ROOT / name).read_text(encoding="utf-8-sig")


version = re.search(r"project\(diswitch VERSION (\d+\.\d+\.\d+)", read("linux/CMakeLists.txt"))[1]
expected = {
    "linux/packaging/diswitch.spec": [rf"^Version:\s+{re.escape(version)}$", r"^License:\s+MIT$"],
    "linux/main.cpp": [f'#define DISWITCH_VERSION "{re.escape(version)}"'],
    "windows/DiSwitch.manifest": [f'version="{re.escape(version)}\\.0"'],
    "windows/DiSwitch.rc": [
        rf"^{key} {version.replace('.', ',')},0$" for key in ("FILEVERSION", "PRODUCTVERSION")
    ] + [rf'VALUE "{key}", "{re.escape(version)}"' for key in ("FileVersion", "ProductVersion")],
    "CHANGELOG.md": [rf"^## {re.escape(version)}\b"],
}
for file, patterns in expected.items():
    for pattern in patterns:
        if not re.search(pattern, read(file), re.MULTILINE):
            errors.append(f"{file}: expected {pattern}")

tracked = subprocess.check_output(["git", "ls-files", "-z"], cwd=ROOT).decode().split("\0")
for name in filter(None, tracked):
    path = ROOT / name
    if path.suffix.lower() in {".exe", ".dll", ".rpm", ".zip", ".pfx", ".key", ".pem"} or \
            path.name in {"settings.json", ".env"} or {"dist", "build"} & set(Path(name).parts):
        errors.append(f"Unexpected tracked file: {name}")
    if path.suffix in {".ico", ".png"}:
        continue
    text = read(name)
    if re.search(r"(?i)(?:[A-Z]:[\\/]Users[\\/]|-----BEGIN [\w ]*PRIVATE KEY-----)", text):
        errors.append(f"{name}: check for sensitive data")
    if path.suffix == ".md":
        for link in re.findall(r"\]\(([^)#]+)", text):
            if not link.startswith(("https://", "mailto:")) and not (path.parent / link).exists():
                errors.append(f"{name}: missing link target {link}")
sources = set()
for name in tracked:
    if name.endswith((".cpp", ".h")) and "/tests/" not in name:
        sources.update(re.findall(r'QCoreApplication::translate\("DiSwitch", "([^"]+)"\)', read(name)))
catalogs = [name for name in tracked if name.startswith("i18n/diswitch_") and name.endswith(".ts")]
if "i18n/diswitch_ru.ts" not in catalogs or not sources:
    errors.append("Missing Russian catalog or English source messages")
for name in catalogs:
    ts = ET.parse(ROOT / name).getroot()
    if Path(name).stem != "diswitch_" + ts.get("language", ""):
        errors.append(f"{name}: language code mismatch")
    messages = set()
    for msg in ts.findall("./context[name='DiSwitch']/message"):
        source = msg.findtext("source", "")
        translated = msg.findtext("translation", "")
        if not translated.strip() or msg.find("translation").get("type"):
            errors.append(f"{name}: incomplete translation for {source}")
        if sorted(re.findall(r"%\d+", source)) != sorted(re.findall(r"%\d+", translated)):
            errors.append(f"{name}: placeholder mismatch for {source}")
        messages.add(source)
    if messages != sources:
        errors.append(f"{name}: update with lupdate: {messages ^ sources}")
if errors:
    sys.exit("\n".join(errors))
print(f"DiSwitch {version}: source and metadata checks passed.")
