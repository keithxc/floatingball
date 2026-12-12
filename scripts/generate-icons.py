#!/usr/bin/env python3
"""Stage portable app icons from the maintained SVG, outside the source tree.

Requires ImageMagick and Pillow. Copy reviewed results into assets/ after rendering.
Apple's layered .icon document is maintained separately, using the same geometry.
"""
import sys
sys.dont_write_bytecode = True
import argparse
import os
import tempfile
from pathlib import Path
import shutil
import subprocess

from build_output_paths import BuildPaths


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", required=True, type=Path)
    args = parser.parse_args()
    source = Path(__file__).resolve().parent.parent / "assets" / "floatingball.svg"
    paths = BuildPaths("icons")
    output = paths.validate(args.output)
    paths.prepare(output)
    paths.mkdir(output.parent)
    # Render privately before publishing. Keep prior files usable until their
    # replacements are complete, even when the caller reuses a staging folder.
    with tempfile.TemporaryDirectory(prefix=".icons-", dir=output.parent) as temporary:
        stage = Path(temporary) / "rendered"
        stage.mkdir(mode=0o700)
        render(source, stage)
        if not output.exists() and not output.is_symlink():
            os.rename(stage, output)
            return
        paths.mkdir(output)
        staged = sorted(stage.rglob('*'))
        for source_file in staged:
            destination = output / source_file.relative_to(stage)
            if source_file.is_dir():
                paths.mkdir(destination)
            elif destination.is_dir() and not destination.is_symlink():
                raise ValueError(f'Icon file destination is a directory: {destination}')
        for source_file in staged:
            if source_file.is_file():
                # Replaces the directory entry itself, including an old leaf symlink.
                os.replace(source_file, output / source_file.relative_to(stage))


def render(source, output):
    from PIL import Image
    master = output / "floatingball-1024.png"
    subprocess.run(["magick", "-background", "none", str(source),
                    "-depth", "8", str(master)], check=True)
    with Image.open(master) as original:
        icon = original.convert("RGBA")
        for size in (16, 32, 48, 64, 128, 256, 512):
            icon.resize((size, size), Image.Resampling.LANCZOS).save(
                output / f"floatingball-{size}.png")
        icon.save(output / "floatingball.ico", sizes=[(s, s) for s in (16, 24, 32, 48, 64, 128, 256)])
        iconset = output / "FloatingBall.iconset"
        iconset.mkdir(exist_ok=True)
        for points in (16, 32, 128, 256, 512):
            for scale in (1, 2):
                pixels = points * scale
                name = f"icon_{points}x{points}{'@2x' if scale == 2 else ''}.png"
                icon.resize((pixels, pixels), Image.Resampling.LANCZOS).save(iconset / name)
        if shutil.which("iconutil"):
            subprocess.run(["iconutil", "-c", "icns", "-o",
                            str(output / "AppIcon.icns"), str(iconset)], check=True)
        else:
            icon.save(output / "AppIcon.icns")


if __name__ == "__main__":
    main()
