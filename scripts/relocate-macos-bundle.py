#!/usr/bin/env python3
"""Relocate arm64 Mach-O closures, resolving original runpaths before editing."""
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import sys

from package_security import MACHO_MAGIC, validate_bundle, write_directory

MAGIC = MACHO_MAGIC
SYSTEM_ICONV = '/usr/lib/libiconv.2.dylib'
FORBIDDEN_PREFIXES = ('/nix/', '/opt/homebrew/', '/usr/local/', '/Users/')


def iter_machos(root):
    for path in sorted(root.rglob('*')):
        if path.is_file() and not path.is_symlink():
            with path.open('rb') as stream:
                if stream.read(4) in MAGIC:
                    yield path


def is_build_machine_iconv(path):
    if path.name != 'libiconv.2.dylib':
        return False
    # Bounded overlap catches markers crossing read boundaries.
    markers = (b'/nix/store/', b'/share/i18n/csmapper')
    found = set()
    tail = b''
    with path.open('rb') as stream:
        for chunk in iter(lambda: stream.read(65536), b''):
            data = tail + chunk
            found.update(m for m in markers if m in data)
            tail = data[-64:]
    return len(found) == len(markers)


def loader_rpaths(binary):
    out = subprocess.check_output(['otool', '-arch', 'arm64', '-l', str(binary)], text=True)
    lines = out.splitlines()
    return [lines[i + 2].strip().removeprefix('path ').split(' (offset')[0]
            for i, line in enumerate(lines)
            if line.strip() == 'cmd LC_RPATH' and i + 2 < len(lines)]


def image_dependencies(binary):
    ids = subprocess.check_output(['otool', '-arch', 'arm64', '-D', str(binary)], text=True).splitlines()
    identity = ids[1].strip() if len(ids) > 1 else None
    out = subprocess.check_output(['otool', '-arch', 'arm64', '-L', str(binary)], text=True)
    deps = [line.strip().split(' (')[0] for line in out.splitlines()[1:]]
    return identity, [dep for dep in deps if dep != identity]


def system_dependency(dep):
    return dep.startswith(('/System/', '/usr/lib/'))


def expand_path(value, loader, executable):
    if value == '@loader_path' or value.startswith('@loader_path/'):
        return loader.parent / value[len('@loader_path'):].lstrip('/')
    if value == '@executable_path' or value.startswith('@executable_path/'):
        return executable.parent / value[len('@executable_path'):].lstrip('/')
    if value.startswith('/'):
        return Path(value)
    raise RuntimeError(f'Unsupported load path: {value}')


def resolve_dependency(dep, binary, executable, runpaths):
    if dep.startswith('@rpath/'):
        candidates = { (base / dep[len('@rpath/'):]).resolve(strict=True)
                      for base in runpaths if (base / dep[len('@rpath/'):]).is_file() }
        if len(candidates) != 1:
            raise RuntimeError(f'Missing or ambiguous dependency {dep} from {binary}: {candidates}')
        return candidates.pop()
    candidate = expand_path(dep, binary, executable)
    if not candidate.is_file():
        raise RuntimeError(f'Cannot resolve dependency {dep} from {binary}')
    return candidate.resolve(strict=True)


def framework_root(path):
    return next((p for p in path.parents if p.suffix == '.framework'), None)


def dependency_graph(app):
    """Snapshot closures before mutations, including executable runpaths for plugins.

    Different loader chains must agree on every source dependency. Ambiguity is
    rejected rather than picking a same-named library by search order.
    """
    executable = app / 'Contents/MacOS/FloatingBall'
    exe_paths = tuple(expand_path(p, executable, executable) for p in loader_rpaths(executable))
    metadata, graph = {}, {}
    queue = [(p.resolve(), exe_paths, frozenset()) for p in iter_machos(app)]
    seen = set()
    frameworks_seen = set()
    while queue:
        source, inherited, ancestors = queue.pop()
        if source in ancestors:
            continue
        key = (source, inherited)
        if key in seen:
            continue
        seen.add(key)
        if source not in metadata:
            subprocess.run(['lipo', '-verify_arch', 'arm64', str(source)], check=True,
                           capture_output=True)
            identity, deps = image_dependencies(source)
            rpaths = loader_rpaths(source)
            metadata[source] = (identity, deps, rpaths)
        identity, deps, rpaths = metadata[source]
        paths = tuple(dict.fromkeys([*(expand_path(p, source, executable) for p in rpaths), *inherited]))
        edges = {}
        for dep in deps:
            if system_dependency(dep):
                continue
            resolved = resolve_dependency(dep, source, executable, paths)
            if is_build_machine_iconv(resolved):
                edges[dep] = SYSTEM_ICONV
                continue
            edges[dep] = resolved
            queue.append((resolved, paths, ancestors | {source}))
            framework = framework_root(resolved)
            if framework and not framework.is_relative_to(app) and framework not in frameworks_seen:
                frameworks_seen.add(framework)
                queue.extend((p.resolve(), paths, ancestors | {source}) for p in iter_machos(framework))
        if source in graph and graph[source] != edges:
            raise RuntimeError(f'Conflicting loader chains for {source}')
        graph[source] = edges
    return metadata, graph


def copy_sources(app, frameworks, graph):
    targets, copied_frameworks = {}, {}
    for source in sorted(graph):
        if source.is_relative_to(app):
            targets[source] = source
            continue
        framework = framework_root(source)
        if framework:
            destination = frameworks / framework.name
            previous = copied_frameworks.get(destination)
            if previous is not None and previous != framework:
                raise RuntimeError(f'Framework collision: {previous} vs {framework}')
            if previous is None:
                if destination.exists() or destination.is_symlink():
                    raise RuntimeError(f'Existing framework collision: {destination}')
                validate_bundle(framework)
                shutil.copytree(framework, destination, symlinks=True)
                validate_bundle(destination)
                for copied in [destination, *destination.rglob('*')]:
                    if not copied.is_symlink():
                        copied.chmod(copied.stat().st_mode | 0o200)
                copied_frameworks[destination] = framework
            targets[source] = destination / source.relative_to(framework)
        else:
            # Distinct source paths can have identical bytes but different
            # @loader_path closures; never collapse them by file digest.
            suffix = hashlib.sha256(os.fsencode(source)).hexdigest()[:16]
            destination = frameworks / f'{source.stem}-{suffix}{source.suffix}'
            if destination.exists() or destination.is_symlink():
                raise RuntimeError(f'Library target collision: {destination}')
            shutil.copy2(source, destination)
            targets[source] = destination
    validate_bundle(app)
    return targets


def audit_bundle(app):
    validate_bundle(app)
    executable = app / 'Contents/MacOS/FloatingBall'
    for binary in iter_machos(app):
        subprocess.run(['lipo', '-verify_arch', 'arm64', str(binary)], check=True, capture_output=True)
        _, deps = image_dependencies(binary)
        for dep in deps:
            if system_dependency(dep):
                continue
            # All rewritten dependencies must resolve in the finished bundle.
            target = resolve_dependency(dep, binary, executable, ())
            if not target.is_relative_to(app):
                raise RuntimeError(f'AUDIT FAILED: {binary} references external {dep}')
        for rpath in loader_rpaths(binary):
            if rpath.startswith(FORBIDDEN_PREFIXES):
                raise RuntimeError(f'AUDIT FAILED: {binary} carries host LC_RPATH {rpath}')


def relocate_app(app):
    app = Path(app).absolute()
    validate_bundle(app)
    app = app.resolve(strict=True)
    frameworks = write_directory(app, 'Contents/Frameworks')
    metadata, graph = dependency_graph(app)
    targets = copy_sources(app, frameworks, graph)
    for source, edges in graph.items():
        binary = targets[source]
        binary.chmod(binary.stat().st_mode | 0o200)
        edits = []
        for dep, target in edges.items():
            new_dep = target if isinstance(target, str) else '@loader_path/' + os.path.relpath(targets[target], binary.parent)
            if new_dep != dep:
                edits.extend(['-change', dep, new_dep])
        identity, _, rpaths = metadata[source]
        if identity and binary.is_relative_to(frameworks):
            desired = '@rpath/' + str(binary.relative_to(frameworks))
            if identity != desired:
                edits.extend(['-id', desired])
        for rpath in rpaths:
            if rpath.startswith(FORBIDDEN_PREFIXES):
                edits.extend(['-delete_rpath', rpath])
        if edits:
            subprocess.run(['install_name_tool', *edits, str(binary)], check=True)
    audit_bundle(app)
    print(f'Relocated & audited {len(graph)} Mach-O files in {app.name}')


def main():
    if len(sys.argv) != 2:
        raise SystemExit(f'Usage: {sys.argv[0]} /path/to/FloatingBall.app')
    app = Path(sys.argv[1]).absolute()
    if app.suffix != '.app' or not (app / 'Contents/Info.plist').is_file():
        raise SystemExit(f'Not a valid .app bundle: {app}')
    relocate_app(app)


if __name__ == '__main__':
    main()
