#!/usr/bin/env python3
"""Build Snowfall in a disposable copy of the official FM1 Open tree."""

import argparse
import io
import os
import shutil
import subprocess
import sys
import tempfile
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent
OUT = ROOT / "build"
TOOLS = ROOT / "tools"
UPSTREAM = "https://github.com/m-vave/fm1_open.git"
REV = "4c7496daac04a95ff10d1afdcc8f9ead2dbabc41"  # FM1 Open V14
CACHE = OUT / "fm1.git"


def prepare(tree):
    git = ["git", "--git-dir", str(CACHE)]
    if not (CACHE / "HEAD").exists():
        subprocess.run(["git", "init", "--bare", "--quiet", CACHE], check=True)
    if subprocess.run(
        [*git, "cat-file", "-e", REV], stderr=subprocess.DEVNULL, check=False
    ).returncode:
        print("Fetching FM1 Open V14", flush=True)
        subprocess.run(
            [*git, "fetch", "--no-tags", "--depth=1", UPSTREAM, REV + ":refs/heads/fm1-v14"],
            check=True,
        )

    # Export pristine sources every time. Never patch the cache or the checkout.
    archive = subprocess.check_output([*git, "archive", "--format=zip", REV])
    with zipfile.ZipFile(io.BytesIO(archive)) as source:
        source.extractall(tree)
    subprocess.run([*git, "--work-tree", tree, "apply", TOOLS / "fm1.patch"], cwd=tree, check=True)
    for path in (ROOT / "app").rglob("*"):
        if path.suffix in {".c", ".h", ".inc"}:
            dest = tree / path.relative_to(ROOT)
            dest.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(path, dest)


def firmware(tree):
    if os.name == "nt":
        subprocess.run(
            ["powershell", "-NoProfile", "-File", "sdk/Build.ps1", "-FirmwareOnly"],
            cwd=tree,
            check=True,
        )
        image = tree / "build/dx7/generated/FM1_OFFICIAL_OPEN.fwsc"
    else:
        subprocess.run([sys.executable, TOOLS / "device.py"], cwd=tree, check=True)
        image = tree / "build/device/Snowfall.fwsc"
    image.replace(OUT / "Snowfall.fwsc")
    print("Firmware: build/Snowfall.fwsc")


def test(tree):
    shutil.copyfile(ROOT / "tests/preview.ps1", tree / "tools/preview.ps1")
    subprocess.run(["pwsh", "-NoProfile", "-File", "tools/preview.ps1"], cwd=tree, check=True)
    for name in ("scenes.mjs", "check.mjs", "panel.mjs", "audio.mjs"):
        subprocess.run(["node", ROOT / "tests" / name], cwd=tree, check=True)
    for name in ("room", "output"):
        exe = tree / (name + ("-test.exe" if os.name == "nt" else "-test"))
        subprocess.run(
            [
                os.environ.get("CC", "cc"),
                "-std=c11",
                "-O2",
                "-DFM1_OPEN_WEB",
                "-DFM1_HOST_TEST",
                "-Isdk/include",
                ROOT / "tests" / (name + ".c"),
                "-lm",
                "-o",
                exe,
            ],
            cwd=tree,
            check=True,
        )
        subprocess.run([exe], cwd=tree, check=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("target", choices=("firmware", "test"), nargs="?", default="firmware")
    args = parser.parse_args()
    if args.target == "firmware":
        variable = "FM1_PI32_TOOLCHAIN" if os.name == "nt" else "JIELI_TOOLCHAIN"
        if not os.environ.get(variable):
            parser.error(f"Set {variable} to the JieLi toolchain directory. See README.md.")
    OUT.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(dir=OUT) as folder:
        tree = Path(folder)
        prepare(tree)
        if args.target == "test":
            test(tree)
        else:
            firmware(tree)


if __name__ == "__main__":
    main()
