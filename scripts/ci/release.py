"""Native candidate deployment and fail-closed artifact checks; no publishing.

Invoked only after configure (desktop) or a successful checked Nix derivation.
All generated files live below --root, outside the source checkout.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import platform
import re
import shutil
import subprocess
import sys
import tarfile
import xml.etree.ElementTree as ET
import zipfile

SOURCE = Path(__file__).resolve().parents[2]


def run(*args, **kwargs):
    return subprocess.run([str(a) for a in args], check=True, **kwargs)


def output(*args):
    return subprocess.check_output([str(a) for a in args], text=True).strip()


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


def nonempty(path):
    require(path.is_file() and not path.is_symlink() and path.stat().st_size > 0,
            f"Missing, empty or symlink file: {path}")


def digest(path):
    h = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            h.update(chunk)
    return h.hexdigest()


def check_junit(path, expected=None):
    nonempty(path)
    root = ET.parse(path).getroot()
    cases = list(root.iter("testcase"))
    require(bool(cases), "CTest report contains no tests")
    names = [case.get("name") for case in cases]
    require(len(set(names)) == len(names), "Duplicate test cases")
    if expected is not None:
        require(set(names) == expected, "CTest report does not match discovered inventory")
    for case in cases:
        require(not any(case.find(kind) is not None for kind in ("failure", "error", "skipped")),
                f"Nonpassing test: {case.get('name')}")
        require(case.get("status", "run") in ("run", "passed"),
                f"Unexpected test status: {case.attrib}")
    return names


def fresh(path):
    require(not path.exists() and not path.is_symlink(), f"Refusing existing staging path: {path}")
    path.mkdir(parents=True)
    return path


def license_into(destination):
    shutil.copy2(SOURCE / "LICENSE", destination / "LICENSE")
    nonempty(destination / "LICENSE")


def qt_licenses_into(stage):
    """Retain license texts shipped by the SDK without assuming archive layout."""
    sdk = Path(os.environ["QT_ROOT_DIR"]).resolve(strict=True)
    candidates = sorted({p for root in (sdk, sdk.parent) for p in root.iterdir()
                         if p.name.upper().startswith(("LICENSE", "LICENCE", "COPYING"))})
    destination = stage / "qt-licenses"
    copied = []
    for index, source in enumerate(candidates):
        # Qt SDK license directories may themselves contain component texts.
        for path in ([source] if source.is_file() else sorted(source.rglob("*"))):
            if path.is_file() and not path.is_symlink():
                target = destination / str(index) / path.relative_to(source.parent)
                target.parent.mkdir(parents=True, exist_ok=True)
                shutil.copy2(path, target)
                copied.append(str(target.relative_to(stage)))
    return copied


def sdk_tool(name):
    sdk = Path(os.environ["QT_ROOT_DIR"]).resolve(strict=True)
    tool = sdk / "bin" / (name + (".exe" if os.name == "nt" else ""))
    resolved = tool.resolve(strict=True)
    require(resolved.is_relative_to(sdk), f"SDK tool escapes SDK: {tool}")
    nonempty(resolved)
    return resolved


def compiler_metadata(build):
    files = list((build / "CMakeFiles").glob("*/CMakeCXXCompiler.cmake"))
    require(len(files) == 1, "Expected one generated C++ compiler record")
    text = files[0].read_text(encoding="utf-8")
    values = {}
    for field in ("ID", "VERSION"):
        match = re.search(r'^set\(CMAKE_CXX_COMPILER_' + field + r' "([^"\n]+)"\)$',
                          text, re.MULTILINE)
        require(match is not None, f"Compiler {field} missing")
        values[field.lower()] = match[1]
    return {"cmake": files[0].parent.name, "compiler": values}


def discovered_tests(inventory):
    names = [test["name"] for test in inventory["tests"]]
    require(bool(names) and len(set(names)) == len(names), "Empty or duplicate CTest inventory")
    return set(names)


def smoke(executable, cwd):
    # Exclude the Qt SDK from PATH and plugin/library search. This exercises the
    # staged platform plugin and deployment, rather than the runner's Qt tree.
    env = {key: value for key, value in os.environ.items()
           if not key.startswith(("QT_", "QML", "DYLD_", "LD_LIBRARY_PATH"))}
    env["QT_QPA_PLATFORM"] = "windows" if os.name == "nt" else "offscreen"
    env["QT_COMMAND_LINE_PARSER_NO_GUI_MESSAGE_BOXES"] = "1"
    env["PATH"] = (str(Path(os.environ["SystemRoot"]) / "System32")
                   if os.name == "nt" else "/usr/bin:/bin")
    result = run(executable, "--help", cwd=cwd, env=env, timeout=45,
                 capture_output=True, text=True)
    require("--show-clipboard" in result.stdout, "Staged executable did not print expected help")


def desktop(root, target):
    require((sys.platform == "darwin") == (target == "macos-arm64"), "Wrong native host")
    require((os.name == "nt") == (target == "windows-x86_64"), "Wrong native host")
    build = root / "build"
    nonempty(build / "CMakeCache.txt")
    run("cmake", "--build", build, "--config", "Release", "--parallel", "3")
    tests = json.loads(output("ctest", "--test-dir", build, "-C", "Release", "--show-only=json-v1"))
    inventory = discovered_tests(tests)
    report = root / "ctest.xml"
    run("ctest", "--test-dir", build, "-C", "Release", "--output-on-failure",
        "--no-tests=error", "--timeout", "240", "--output-junit", report)
    check_junit(report, inventory)
    stage = fresh(root / "stage")
    license_into(stage)
    qt_version = output(sdk_tool("qmake"), "-query", "QT_VERSION")
    require(qt_version == os.environ["QT_VERSION"], "Unexpected Qt SDK version")
    if sys.platform == "darwin":
        app = stage / "FloatingBall.app"
        # Preserve the build bundle's SDK LC_RPATH until source validation/deployment.
        run("ditto", build / "FloatingBall.app", app)
        executable = app / "Contents/MacOS/FloatingBall"
        nonempty(executable)
        nonempty(app / "Contents/Info.plist")
        run("lipo", "-verify_arch", "arm64", executable)
        run(sys.executable, "-B", SOURCE / "scripts/relocate-macos-bundle.py",
            "--validate-source", app, os.environ["QT_ROOT_DIR"])
        run(sdk_tool("macdeployqt"), app, "-no-codesign", "-no-strip", "-always-overwrite")
        # Deploy offscreen explicitly because the deployment tool includes Cocoa
        # by default, while the post-relocation smoke probe uses offscreen.
        plugins = app / "Contents/PlugIns/platforms"
        plugins.mkdir(parents=True, exist_ok=True)
        for name in ("libqcocoa.dylib", "libqoffscreen.dylib"):
            destination = plugins / name
            if not destination.exists():
                shutil.copy2(Path(os.environ["QT_ROOT_DIR"]) / "plugins/platforms" / name, destination)
            nonempty(destination)
        run(sys.executable, "-B", SOURCE / "scripts/relocate-macos-bundle.py", "--standalone", app)
        for path in (app / "Contents/Frameworks/QtNetwork.framework/QtNetwork",
                     app / "Contents/PlugIns/tls/libqsecuretransportbackend.dylib"):
            nonempty(path.resolve(strict=True))
            run("lipo", "-verify_arch", "arm64", path)
        shutil.copy2(SOURCE / "LICENSE", app / "Contents/Resources/LICENSE")
        # Sign nested code first, then the app, using only the local ad hoc identity.
        sys.path.insert(0, str(SOURCE / "scripts"))
        from package_security import MACHO_MAGIC, validate_bundle
        validate_bundle(app)
        for path in sorted(app.rglob("*"), key=lambda p: len(p.parts), reverse=True):
            if path.is_file() and not path.is_symlink():
                with path.open("rb") as stream:
                    macho = stream.read(4) in MACHO_MAGIC
                if macho:
                    run("codesign", "--force", "--sign", "-", "--timestamp=none", path)
        for framework in sorted(app.rglob("*.framework"), key=lambda p: len(p.parts), reverse=True):
            run("codesign", "--force", "--sign", "-", "--timestamp=none", framework)
        run("codesign", "--force", "--sign", "-", "--timestamp=none", app)
        run("codesign", "--verify", "--deep", "--strict", app)
        smoke(executable, stage)
        runtime = f"macOS 14+ arm64; bundled Qt {qt_version}; locally ad hoc signed, not notarized."
    else:
        run("cmake", "--install", build, "--config", "Release", "--prefix", stage)
        executable = stage / "bin/FloatingBall.exe"
        nonempty(executable)
        # Runtime is an explicit prerequisite; do not package a runner-local CRT
        # or imply that the Qt deployment makes the MSVC runtime self-contained.
        run(sdk_tool("windeployqt"), "--release", "--no-compiler-runtime",
            "--dir", executable.parent, executable)
        for name in ("Qt6Core.dll", "Qt6Gui.dll", "Qt6Widgets.dll", "Qt6Network.dll",
                     "platforms/qwindows.dll", "tls/qschannelbackend.dll"):
            nonempty(executable.parent / name)
        smoke(executable, stage)
        runtime = (f"Windows 10/11 x64; bundled Qt {qt_version}. Requires Microsoft Visual C++ "
                   "2015-2022 x64 Redistributable installed separately: "
                   "https://learn.microsoft.com/cpp/windows/latest-supported-vc-redist")
    (stage / "RUNTIME.txt").write_text(runtime + "\n", encoding="utf-8")
    licenses = qt_licenses_into(stage)
    metadata = compiler_metadata(build)
    metadata.update({"qt": qt_version, "bundled_qt_license_texts": licenses})
    return stage, report, runtime, metadata


def linux(root, nix_output, nix_checks):
    require(sys.platform == "linux" and platform.machine() == "x86_64", "Wrong native Linux host")
    store = Path(nix_output).resolve(strict=True)
    require(store.parent == Path("/nix/store"), "Expected a real Nix output")
    nonempty(store / "bin/FloatingBall")
    nonempty(store / "share/licenses/floatingball/LICENSE")
    checks = Path(nix_checks).resolve(strict=True)
    require(checks.parent == Path("/nix/store") and checks != store, "Expected separate Nix checks output")
    evidence = checks / "share/floatingball-ci"
    report = evidence / "ctest.xml"
    nonempty(evidence / "inventory.json")
    inventory = discovered_tests(json.loads((evidence / "inventory.json").read_text(encoding="utf-8")))
    check_junit(report, inventory)
    stage = fresh(root / "stage")
    license_into(stage)
    closure = output("nix-store", "--query", "--requisites", store).splitlines()
    require(str(store) in closure and all(p.startswith("/nix/store/") for p in closure),
            "Incomplete Nix closure inventory")
    require(str(checks) not in closure, "Checks output leaked into runtime closure")
    archive = stage / "closure.nar"
    with archive.open("wb") as stream:
        run("nix-store", "--export", *closure, stdout=stream)
    nonempty(archive)
    (stage / "store-paths.txt").write_text("\n".join(closure) + "\n", encoding="utf-8")
    runtime = ("Linux x86_64 Nix closure, NOT a standalone distro-portable tarball.\n"
               "Requires an existing Nix installation with /nix/store, an X11 or Wayland desktop,\n"
               "and host graphics drivers/desktop services. No compositor or hardware acceptance is claimed.\n"
               "After extracting this archive, import the full closure using:\n"
               "  nix-store --import < closure.nar\n"
               "Use an authorized trusted Nix user/administrator if the daemon rejects unsigned imports.\n"
               "Then launch (the store path must remain unchanged):\n  " + str(store / "bin/FloatingBall") + "\n"
               "The Qt wrapper and optional desktop command helpers are included in the closure.\n")
    (stage / "RUNTIME.txt").write_text(runtime, encoding="utf-8")
    nonempty(evidence / "toolchain.txt")
    fields = dict(line.split("=", 1) for line in
                  (evidence / "toolchain.txt").read_text(encoding="utf-8").splitlines())
    require(set(fields) == {"compiler_id", "compiler_version", "cmake", "qt"}
            and all(fields.values()), "Incomplete Linux toolchain metadata")
    metadata = {"nix": output("nix", "--version"), "store_output": str(store),
                "cmake": fields["cmake"], "qt": fields["qt"],
                "compiler": {"id": fields["compiler_id"], "version": fields["compiler_version"]},
                "flake_lock": json.loads((SOURCE / "flake.lock").read_text(encoding="utf-8"))}
    return stage, report, runtime, metadata


def finish(root, target, stage, report, runtime, metadata):
    # Reuse the bundle validator for regular directory/link containment checking.
    sys.path.insert(0, str(SOURCE / "scripts"))
    from package_security import validate_bundle
    validate_bundle(stage)
    nonempty(stage / "LICENSE")
    nonempty(stage / "RUNTIME.txt")
    dist = fresh(root / "dist")
    version = re.search(r"project\(FloatingBall VERSION (\d+\.\d+\.\d+)",
                        (SOURCE / "CMakeLists.txt").read_text(encoding="utf-8"))
    require(version is not None, "No three-part CMake version")
    commit = output("git", "-C", SOURCE, "rev-parse", "HEAD")
    require(commit == os.environ["GITHUB_SHA"], "Checkout does not match workflow commit")
    stem = f"FloatingBall-{version[1]}-rc-{commit[:12]}-{target}"
    if target == "macos-arm64":
        package = dist / (stem + ".zip")
        run("ditto", "-c", "-k", "--sequesterRsrc", stage, package)
    elif target == "windows-x86_64":
        package = Path(shutil.make_archive(str(dist / stem), "zip", root_dir=stage))
    else:
        package = dist / (stem + ".tar.gz")
        with tarfile.open(package, "w:gz") as archive:
            archive.add(stage, arcname=stem)
    nonempty(package)
    # Read the container back, require actual payload/license entries, and check
    # their bytes. A successful archiver exit or nonempty archive is insufficient.
    if target == "linux-x86_64":
        with tarfile.open(package, "r:gz") as archive:
            members = {item.name: item for item in archive.getmembers()}
            for relative in ("LICENSE", "RUNTIME.txt", "closure.nar", "store-paths.txt"):
                name = stem + "/" + relative
                require(name in members and members[name].isfile(), f"Missing archive entry: {name}")
                with archive.extractfile(members[name]) as stream:
                    h = hashlib.sha256()
                    for chunk in iter(lambda: stream.read(1024 * 1024), b""):
                        h.update(chunk)
                require(h.hexdigest() == digest(stage / relative), f"Archive mismatch: {name}")
    else:
        with zipfile.ZipFile(package) as archive:
            require(archive.testzip() is None, "ZIP CRC check failed")
            payload = ("FloatingBall.app/Contents/MacOS/FloatingBall" if target == "macos-arm64"
                       else "bin/FloatingBall.exe")
            nonempty(stage / payload)
            for path in stage.rglob("*"):
                if path.is_file() and not path.is_symlink():
                    relative = path.relative_to(stage).as_posix()
                    require(hashlib.sha256(archive.read(relative)).hexdigest() == digest(path),
                            f"ZIP payload mismatch: {relative}")
    shutil.copy2(report, dist / "ctest.xml")
    shutil.copy2(stage / "LICENSE", dist / "LICENSE")
    shutil.copy2(stage / "RUNTIME.txt", dist / "RUNTIME.txt")
    provenance = {
        "source": {"repository": os.environ["GITHUB_REPOSITORY"],
                   "commit": commit, "version": version[1]},
        "run_url": f"{os.environ['GITHUB_SERVER_URL']}/{os.environ['GITHUB_REPOSITORY']}/actions/runs/{os.environ['GITHUB_RUN_ID']}",
        "target": target, "toolchain": metadata,
        "tests": check_junit(dist / "ctest.xml"),
        "package": package.name,
    }
    (dist / "PROVENANCE.json").write_text(json.dumps(provenance, indent=2) + "\n", encoding="utf-8")
    expected = {package.name, "ctest.xml", "LICENSE", "RUNTIME.txt", "PROVENANCE.json"}
    checksums = dist / "SHA256SUMS"
    checksums.write_text("".join(f"{digest(dist / name)}  {name}\n" for name in sorted(expected)), encoding="utf-8")
    # Re-read and verify every listed artifact; reject extras and malformed lists.
    entries = [line.split("  ", 1) for line in checksums.read_text(encoding="utf-8").splitlines()]
    require(all(len(entry) == 2 for entry in entries), "Malformed checksum manifest")
    recorded = {name: sha for sha, name in entries}
    require(len(recorded) == len(entries) and set(recorded) == expected,
            "Unexpected, missing or duplicate checksum entry")
    for name, sha in recorded.items():
        nonempty(dist / name)
        require(digest(dist / name) == sha, f"Checksum mismatch: {name}")
    require({p.name for p in dist.iterdir()} == expected | {"SHA256SUMS"},
            "Final artifact set mismatch")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("mode", choices=("linux", "desktop"))
    parser.add_argument("--root", required=True, type=Path)
    parser.add_argument("--platform", choices=("macos-arm64", "windows-x86_64"))
    parser.add_argument("--nix-output")
    parser.add_argument("--nix-checks")
    args = parser.parse_args()
    root = args.root.absolute()
    require(not root.is_relative_to(SOURCE), "Scratch must stay outside the checkout")
    require(root.name.endswith(".noindex"), "App outputs need a .noindex ancestor")
    root.mkdir(parents=True, exist_ok=True)
    if args.mode == "linux":
        require(bool(args.nix_output) and bool(args.nix_checks), "Missing Nix runtime/checks outputs")
        target = "linux-x86_64"
        result = linux(root, args.nix_output, args.nix_checks)
    else:
        require(bool(args.platform), "Missing desktop platform")
        target = args.platform
        result = desktop(root, target)
    finish(root, target, *result)


if __name__ == "__main__":
    main()
