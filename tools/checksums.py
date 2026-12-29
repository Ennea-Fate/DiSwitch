"""Write a sha256sum-compatible manifest for one flat release directory."""
from hashlib import sha256
from pathlib import Path
import argparse

parser = argparse.ArgumentParser()
parser.add_argument("directory", type=Path)
directory = parser.parse_args().directory
manifest = directory / "SHA256SUMS"
lines = []
for path in sorted(directory.iterdir()):
    if path == manifest or not path.is_file():
        continue
    digest = sha256()
    with path.open("rb") as stream:
        for data in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(data)
    lines.append(f"{digest.hexdigest()}  {path.name}\n")
if not lines:
    raise SystemExit("No release assets found")
manifest.write_text("".join(lines), encoding="utf-8", newline="\n")
