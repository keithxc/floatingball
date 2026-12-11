"""Filesystem and signature guards shared by packaging entry points."""
import os
from pathlib import Path
import stat
import subprocess
import uuid

MACHO_MAGIC = {bytes.fromhex(s) for s in (
    'feedface', 'cefaedfe', 'feedfacf', 'cffaedfe',
    'cafebabe', 'bebafeca', 'cafebabf', 'bfbafeca')}


def check_component(candidate, info, verified_mount):
    if os.name == 'nt':
        if info.st_file_attributes & stat.FILE_ATTRIBUTE_REPARSE_POINT:
            raise ValueError(f'Reparse point in trusted path: {candidate}')
        return  # Access to the selected user directory is governed by its Windows ACL.
    if info.st_uid not in (0, os.getuid()):
        raise ValueError(f'Untrusted owner: {candidate}')
    if stat.S_ISLNK(info.st_mode):
        return
    sticky_root = info.st_uid == 0 and stat.S_ISDIR(info.st_mode) and info.st_mode & stat.S_ISVTX
    # The host's device-verified mount is a trust boundary. Its group write bit
    # is intentional. Every directory below it still gets the ordinary check.
    allowed_mode = 0o002 if candidate == verified_mount else 0o022
    if info.st_mode & allowed_mode and not sticky_root:
        raise ValueError(f'Replaceable path: {candidate}')


def trusted_path(path, verified_mount=None):
    """Require non-replaceable ancestors (root-owned sticky temp roots allowed).

    Symlinked resolver installations, including immutable Nix installations, are
    allowed only when both their lexical and physical ancestors are trusted.
    Output callers separately reject symlinks.
    """
    path = Path(path)
    if not path.is_absolute() or '..' in path.parts:
        raise ValueError(f'Expected absolute path without traversal: {path}')
    for candidate in dict.fromkeys([path, *path.parents, path.resolve(), *path.resolve().parents]):
        try:
            info = candidate.lstat()
        except FileNotFoundError:
            continue
        check_component(candidate, info, verified_mount)
    return path


def secure_mkdir(path, verified_mount=None):
    """Create directories relative to pinned, no-follow descriptors."""
    path = trusted_path(path, verified_mount)
    if os.name == 'nt':
        path.mkdir(mode=0o700, parents=True, exist_ok=True)
        return trusted_path(path, verified_mount)
    current = Path(path.anchor)
    fd = os.open('/', os.O_RDONLY | os.O_DIRECTORY)
    try:
        for part in path.parts[1:]:
            current /= part
            try:
                os.mkdir(part, 0o700, dir_fd=fd)
            except FileExistsError:
                pass
            next_fd = os.open(part, os.O_RDONLY | os.O_DIRECTORY | os.O_NOFOLLOW, dir_fd=fd)
            os.close(fd)
            fd = next_fd
            check_component(current, os.fstat(fd), verified_mount)
        trusted_path(path, verified_mount)
    finally:
        os.close(fd)
    return path


def validate_bundle(root):
    """Allow framework version links, but no dangling or escaping links."""
    root = Path(root)
    if root.is_symlink() or not root.is_dir():
        raise ValueError(f'Bundle must be a real directory: {root}')
    physical = root.resolve(strict=True)
    for path in root.rglob('*'):
        if path.is_symlink():
            link = path.readlink()
            lexical = Path(os.path.normpath(path.parent / link))
            if link.is_absolute() or not lexical.is_relative_to(root):
                raise ValueError(f'Escaping or non-relocatable bundle link: {path}')
            try:
                target = path.resolve(strict=True)
            except (OSError, RuntimeError) as exc:
                raise ValueError(f'Dangling bundle link: {path}') from exc
            if not target.is_relative_to(physical):
                raise ValueError(f'Escaping bundle link: {path}')
        elif not (path.is_file() or path.is_dir()):
            raise ValueError(f'Unsupported bundle entry: {path}')


def write_directory(root, relative):
    validate_bundle(root)
    relative = Path(relative)
    if relative.is_absolute() or '..' in relative.parts:
        raise ValueError('Write destination must be relative without traversal')
    target = Path(root) / relative
    for path in [target, *target.parents]:
        if path == Path(root):
            break
        if path.is_symlink():
            raise ValueError(f'Write directory is a symlink: {path}')
    target.mkdir(parents=True, exist_ok=True)
    return target


def verify_developer_signature(path, team, application=True):
    result = subprocess.run(['/usr/bin/codesign', '-d', '--verbose=4', str(path)],
                            check=True, capture_output=True, text=True)
    fields = result.stdout.splitlines() + result.stderr.splitlines()
    if f'TeamIdentifier={team}' not in fields:
        raise RuntimeError(f'Signature team mismatch: {path}')
    if application and not any(line.startswith('Authority=Developer ID Application:') for line in fields):
        raise RuntimeError(f'Expected Developer ID Application certificate: {path}')


def audit_no_nix(root):
    """Reject raw Nix references in every regular file, including non-Mach-O data."""
    root = Path(root)
    validate_bundle(root)
    marker = b'/nix/store/'
    for path in sorted(root.rglob('*')):
        if path.is_symlink() or not path.is_file():
            continue
        tail = b''
        with path.open('rb') as stream:
            for chunk in iter(lambda: stream.read(65536), b''):
                data = tail + chunk
                if marker in data:
                    raise RuntimeError(f'Raw Nix reference in final bundle: {path}')
                tail = data[-(len(marker) - 1):]


def publish_release(candidate, destination, verified_mount=None):
    """Publish a completed immutable run through an atomic per-version pointer.

    Old runs are retained. A pre-existing legacy directory is retained under a
    unique backup name; failed pointer replacement restores that directory.
    """
    import fcntl
    candidate, destination = Path(candidate), Path(destination)
    trusted_path(candidate, verified_mount)
    trusted_path(destination.parent, verified_mount)
    if candidate.parent != destination.parent or not candidate.is_dir() or candidate.is_symlink():
        raise ValueError('Release candidate must be a sibling directory')
    lock_path = destination.parent / ('.' + destination.name + '.lock')
    fd = os.open(lock_path, os.O_CREAT | os.O_RDWR | os.O_NOFOLLOW, 0o600)
    temporary = destination.parent / ('.publish-' + uuid.uuid4().hex)
    backup = None
    try:
        fcntl.flock(fd, fcntl.LOCK_EX)
        if destination.exists() and not destination.is_symlink():
            backup = destination.with_name(destination.name + '-previous-' + uuid.uuid4().hex)
            destination.rename(backup)
        try:
            temporary.symlink_to(candidate.name, target_is_directory=True)
            os.replace(temporary, destination)
        except BaseException:
            if backup is not None:
                backup.rename(destination)
            raise
    finally:
        temporary.unlink(missing_ok=True)
        os.close(fd)


def main(argv=None):
    import argparse
    import sys
    action, *args = sys.argv[1:] if argv is None else argv
    if action == 'bundle':
        validate_bundle(Path(args[0]))
        for relative in args[1:]:
            write_directory(Path(args[0]), relative)
    elif action == 'publish':
        from build_output_paths import BuildPaths
        parser = argparse.ArgumentParser()
        parser.add_argument('--task')
        parser.add_argument('candidate', type=Path)
        parser.add_argument('destination', type=Path)
        options = parser.parse_args(args)
        paths = BuildPaths(options.task or 'release-macos')
        parent = paths.paths['dist'] / 'macos' if options.task else paths.paths['dist']
        candidate, destination = options.candidate, options.destination
        paths.validate(candidate)
        paths.validate(parent)
        if candidate.parent != parent or destination.parent != parent:
            raise ValueError('Publication must stay in the resolved release directory')
        publish_release(candidate, destination, paths.verified_mount)
    elif action == 'no-nix':
        if len(args) != 1:
            raise SystemExit('Usage: package_security.py no-nix APP')
        audit_no_nix(args[0])
    else:
        raise SystemExit('Unknown packaging guard action')


if __name__ == '__main__':
    main()
