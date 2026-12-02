#!/usr/bin/env python3
"""Relocate all non-system Mach-O dependencies into FloatingBall.app/Contents/Frameworks."""
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import sys

MAGIC = {
    b'\xfe\xed\xfa\xce', b'\xce\xfa\xed\xfe',
    b'\xfe\xed\xfa\xcf', b'\xcf\xfa\xed\xfe',
    b'\xca\xfe\xba\xbe', b'\xbe\xba\xfe\xca',
}
SYSTEM_ICONV = '/usr/lib/libiconv.2.dylib'
FORBIDDEN_PREFIXES = ('/nix/', '/opt/homebrew/', '/usr/local/', '/Users/')


def file_digest(path: Path) -> str:
    h = hashlib.sha256()
    with path.open('rb') as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b''):
            h.update(chunk)
    return h.hexdigest()


def iter_machos(root: Path):
    for path in sorted(root.rglob('*')):
        if path.is_file() and not path.is_symlink():
            with path.open('rb') as stream:
                if stream.read(4) in MAGIC:
                    yield path


def is_build_machine_iconv(path: Path) -> bool:
    if path.name != 'libiconv.2.dylib':
        return False
    data = path.read_bytes()
    return b'/nix/store/' in data and b'/share/i18n/csmapper' in data


def loader_rpaths(binary: Path) -> list[str]:
    out = subprocess.check_output(['otool', '-arch', 'arm64', '-l', str(binary)], text=True)
    lines = out.splitlines()
    rpaths = []
    for idx, line in enumerate(lines):
        if line.strip() == 'cmd LC_RPATH' and idx + 2 < len(lines):
            rpaths.append(lines[idx + 2].strip().removeprefix('path ').split(' (offset')[0])
    return rpaths


def relocate_app(app: Path) -> None:
    frameworks = app / 'Contents/Frameworks'
    frameworks.mkdir(parents=True, exist_ok=True)

    origins: dict[Path, Path] = {}
    source_targets: dict[Path, Path] = {}
    content_targets: dict[tuple[str, str], Path] = {}
    framework_origins: dict[Path, Path] = {}

    for existing in frameworks.iterdir():
        if existing.is_file() and not existing.is_symlink():
            content_targets[(existing.name, file_digest(existing))] = existing

    def copy_flat(source: Path) -> Path:
        source = source.resolve()
        if source in source_targets:
            return source_targets[source]
        digest = file_digest(source)
        key = (source.name, digest)
        if key in content_targets:
            target = content_targets[key]
        else:
            target = frameworks / source.name
            if target.exists():
                target = frameworks / f'{source.stem}-{digest[:12]}{source.suffix}'
            if not target.exists():
                shutil.copy2(source, target)
                target.chmod(target.stat().st_mode | 0o200)
            content_targets[key] = target
        source_targets[source] = target
        origins[target.resolve()] = source
        return target

    def resolve(dep: str, binary: Path) -> Path:
        origin = origins.get(binary.resolve())
        if origin is not None and dep.startswith('@loader_path/'):
            cand = origin.parent / dep.removeprefix('@loader_path/')
            if cand.exists():
                return cand.resolve()
        if dep.startswith('@loader_path/'):
            cand = binary.parent / dep.removeprefix('@loader_path/')
            if cand.exists():
                return cand.resolve()
        if dep.startswith('@executable_path/'):
            cand = app / 'Contents/MacOS' / dep.removeprefix('@executable_path/')
            if cand.exists():
                return cand.resolve()
        if dep.startswith('@rpath/'):
            suffix = dep.removeprefix('@rpath/')
            src_bin = origins.get(binary.resolve(), binary)
            for entry in loader_rpaths(src_bin):
                resolved_entry = (
                    entry.replace('@loader_path', str(src_bin.parent))
                    .replace('@executable_path', str(app / 'Contents/MacOS'))
                )
                cand = Path(resolved_entry) / suffix
                if cand.exists():
                    return cand.resolve()
            cand = frameworks / suffix
            if cand.exists():
                return cand.resolve()
        cand = Path(dep)
        if cand.exists():
            return cand.resolve()
        raise RuntimeError(f'Cannot resolve dependency {dep} from {binary}')

    processed: set[Path] = set()
    while True:
        pending = [p for p in iter_machos(app) if p not in processed]
        if not pending:
            break
        for binary in pending:
            binary.chmod(binary.stat().st_mode | 0o200)
            id_lines = subprocess.check_output(
                ['otool', '-arch', 'arm64', '-D', str(binary)], text=True
            ).splitlines()
            current_id = id_lines[1].strip() if len(id_lines) > 1 else None
            deps_out = subprocess.check_output(
                ['otool', '-arch', 'arm64', '-L', str(binary)], text=True
            )
            edits: list[str] = []
            for line in deps_out.splitlines()[1:]:
                dep = line.strip().split(' (')[0]
                if dep == current_id or dep.startswith(('/System/', '/usr/lib/')):
                    continue
                source = resolve(dep, binary)
                if is_build_machine_iconv(source):
                    if dep != SYSTEM_ICONV:
                        edits.extend(['-change', dep, SYSTEM_ICONV])
                    continue
                target = source
                if not source.is_relative_to(app):
                    parts = source.parts
                    fw_idx = next((i for i, p in enumerate(parts) if p.endswith('.framework')), None)
                    if fw_idx is not None:
                        src_fw = Path(*parts[:fw_idx + 1]).resolve()
                        dest_fw = frameworks / src_fw.name
                        prev = framework_origins.get(dest_fw)
                        if prev is not None and prev != src_fw:
                            raise RuntimeError(f'Framework collision: {prev} vs {src_fw}')
                        if not dest_fw.exists():
                            subprocess.run(['ditto', str(src_fw), str(dest_fw)], check=True)
                            for copied in [dest_fw, *dest_fw.rglob('*')]:
                                if not copied.is_symlink():
                                    copied.chmod(copied.stat().st_mode | 0o200)
                        framework_origins[dest_fw] = src_fw
                        target = dest_fw / Path(*parts[fw_idx + 1:])
                        origins[target.resolve()] = source
                    else:
                        target = copy_flat(source)
                if target.resolve() == binary.resolve():
                    continue
                new_dep = '@loader_path/' + os.path.relpath(target, binary.parent)
                if new_dep != dep:
                    edits.extend(['-change', dep, new_dep])

            if len(id_lines) > 1 and binary.is_relative_to(frameworks):
                desired_id = '@rpath/' + str(binary.relative_to(frameworks))
                if current_id != desired_id:
                    edits.extend(['-id', desired_id])

            for rpath in loader_rpaths(binary):
                if rpath.startswith(FORBIDDEN_PREFIXES):
                    edits.extend(['-delete_rpath', rpath])

            if edits:
                subprocess.run(['install_name_tool', *edits, str(binary)], check=True)
            processed.add(binary)

    for copy in list(frameworks.glob('libiconv.2*.dylib')):
        if copy.is_file() and not copy.is_symlink() and is_build_machine_iconv(copy):
            copy.unlink()

    # Final strict audit: no forbidden host/Nix paths in any Mach-O.
    for binary in iter_machos(app):
        deps_out = subprocess.check_output(['otool', '-arch', 'arm64', '-L', str(binary)], text=True)
        for line in deps_out.splitlines()[1:]:
            dep = line.strip().split(' (')[0]
            if dep.startswith(FORBIDDEN_PREFIXES):
                raise SystemExit(f'AUDIT FAILED: {binary} still references {dep}')
        for rpath in loader_rpaths(binary):
            if rpath.startswith(FORBIDDEN_PREFIXES):
                raise SystemExit(f'AUDIT FAILED: {binary} still carries LC_RPATH {rpath}')

    print(f'Relocated & audited {len(processed)} Mach-O files in {app.name}')


def main() -> None:
    if len(sys.argv) != 2:
        raise SystemExit(f'Usage: {sys.argv[0]} /path/to/FloatingBall.app')
    app = Path(sys.argv[1]).resolve()
    if app.suffix != '.app' or not (app / 'Contents/Info.plist').is_file():
        raise SystemExit(f'Not a valid .app bundle: {app}')
    relocate_app(app)


if __name__ == '__main__':
    main()
