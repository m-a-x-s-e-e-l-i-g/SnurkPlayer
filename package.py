"""Package a tested SnurkPlayer binary and its matching source archives."""
from pathlib import Path
import hashlib
import json
import re
import subprocess
import sys
import zipfile

ROOT = Path(__file__).resolve().parent
BUILD = ROOT / "build"
OUT = BUILD / "out"
DIST = ROOT / "dist"


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def package(tag):
    if not re.fullmatch(r"v\d+\.\d+\.\d+(?:-[a-zA-Z0-9.-]+)?", tag):
        raise ValueError("Expected a version tag like v0.1.0-alpha.1")
    if subprocess.check_output(["git", "status", "--porcelain"], cwd=ROOT):
        raise RuntimeError("Package from a clean checkout")
    revision = subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=ROOT, text=True).strip()
    DIST.mkdir(exist_ok=True)
    exe = OUT / "SnurkPlayer.exe"
    player = json.loads((OUT / "player.json").read_bytes())
    checks = json.loads((OUT / "compatibility.json").read_bytes())
    decoder = json.loads((OUT / "decoder-tests.json").read_bytes())
    digest = sha(exe)
    for name in ("control-tests.json", "history-tests.json", "media-tests.json", "display-tests.json"):
        report = json.loads((OUT / name).read_bytes())
        if report["player"] != digest or not report["passed"] or not report["tests"]:
            raise ValueError(f"Missing current player checks in {name}")
    if not (digest == player["sha"] == checks["player"] == decoder["sha"] and
            checks["passed"] and checks["cases"] >= 20 and decoder["truncated_rejected"]
            and decoder["touch_exit"] and len(decoder["results"]) >= 4):
        raise ValueError("Run the decoder and compatibility suites on the current executable")
    sources = DIST / "SnurkPlayer-source.zip"
    with zipfile.ZipFile(sources, "w", zipfile.ZIP_DEFLATED) as z:
        for name in subprocess.check_output(["git", "ls-files", "-z"], cwd=ROOT).decode().split("\0"):
            if name:
                z.write(ROOT / name, name)
        for name in ("ffmpeg-7.1.6.tar.xz", "zig-linux.tar.xz", "libmad.zip", "pl_mpeg.zip"):
            z.write(BUILD / name, "build/" + name, compress_type=zipfile.ZIP_STORED)
        for name in ("config.h", "config_components.h"):
            z.write(OUT / name, "build/out/" + name)
    manifest = dict(version=tag, commit=revision, target="wince-mips", launch_api=1,
                    player_sha256=digest, source_sha256=sha(sources), extensions=["mp4", "avi", "mkv"])
    binary = DIST / "SnurkPlayer-wince-mips.zip"
    with zipfile.ZipFile(binary, "w", zipfile.ZIP_DEFLATED) as z:
        z.writestr("manifest.json", json.dumps(manifest, indent=2) + "\n")
        for name in ("SnurkPlayer.exe", "decoder-tests.json", "compatibility.json",
                     "control-tests.json", "history-tests.json", "media-tests.json", "display-tests.json", "FFmpeg-LICENSE", "musl-COPYRIGHT"):
            z.write(OUT / name, name)
        z.writestr("player.json", json.dumps(dict(sha=digest, symbols={"imports":player["symbols"]["imports"]})))
        for name in ("LICENSE", "THIRD-PARTY.txt", "README.md"):
            z.write(ROOT / name, name)
        z.write(BUILD / "zig-linux-x86_64-0.13.0/LICENSE", "Zig-LICENSE")
    with (DIST / "SHA256SUMS.txt").open("w", encoding="ascii", newline="\n") as f:
        for asset in (binary, sources):
            with zipfile.ZipFile(asset) as z:
                if z.testzip():
                    raise ValueError(asset)
            f.write(f"{sha(asset)}  {asset.name}\n")
    print(json.dumps(manifest, indent=2))


if __name__ == "__main__":
    package(sys.argv[1])
