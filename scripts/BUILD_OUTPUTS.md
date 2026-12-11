# Local build output boundary

On mm4 these wrappers require the deployed `~/mygit/tools/build-paths.py` and
its verified external-volume identity/free-space checks. Missing resolver,
missing/wrong disk, insufficient reserve or internal override fails before
creating output or launching build/test tools. Other hosts and standalone CI
checkouts use the account's shared resolver when installed and retain a portable
fallback when it is absent. Explicit output roots are validated as exact roots;
they do not acquire another project/checkout hierarchy. Compiler caches, SwiftPM
scratch/cache/config/security (where used), Xcode DerivedData/package caches,
Python bytecode, temporary files, evidence and tool outputs are configured via
actual flags/environment. Application-producing paths require `.noindex`.

Use `bash scripts/build.sh [build|test]` for local CMake builds. It resolves
and validates FLOATINGBALL_BINARY_DIR (default external `cmake.noindex`) before
CMake; CTest output, JUnit and logs are explicit external paths. Existing CMake
binary-directory test fixtures and actool temp/assets remain beneath that
validated binary tree. `generate-icons.py --output ABSOLUTE_PATH` validates
its staging destination before image-tool execution and sets compiler/image
temp/cache paths. There is no existing CPack/Android/Xcode project wrapper here;
Nix derivations and SDK/dependency management remain outside this change.

These are wrapper guarantees. Direct `swift`, `xcodebuild`, `cmake`, IDE/GUI
builds or direct invocation of a generated benchmark binary bypass this setup;
the caller must supply the same paths and preflight itself. SDKs, runtimes,
source-generation outputs and app runtime storage retain their managed paths.
No historical output is automatically migrated or deleted.

Resolver discovery never searches checkout ancestors. On non-mm4 hosts an
explicit `MYGIT_BUILD_PATHS_RESOLVER` (or the packaging compatibility variable
`FLOATINGBALL_BUILD_PATHS`) must name a trusted existing absolute file. mm4
always uses the account installation and its physical disk identity and reserve
checks. The verified mount may be group-writable. Access to that authorized
volume is trusted, particularly when macOS volume ownership is disabled.
Below the mount, POSIX output directories must be owned by root or the current
account and reject group/other writes. The same checks include ancestors on
portable POSIX hosts, with an allowance for root-owned sticky temp directories.
Directory creation uses no-follow descriptors on POSIX. Windows uses the
selected user directory's ACL and rejects reparse points.

Icon rendering uses a private sibling directory. A rerun replaces completed icon
files by rename, preserving unrelated files in the selected destination.
macOS packaging stages each run independently beneath `.noindex`, rejects
escaping/dangling bundle links and preserves internal framework version links.
Completed release directories are retained; a per-version lock serializes the
final `release-vVERSION` symlink update after checksumming. A legacy directory
at that name is retained as `release-vVERSION-previous-UUID` on first update.
Failed runs and old releases are never automatically removed. Dependency
relocation snapshots original loader chains and requires unambiguous source
resolution, unique source destinations and arm64 in every detected Mach-O.

`scripts/package-macos.sh` keeps its default Nix/ad-hoc `release-macos` task
and `dist/release-vVERSION` publication, along with existing Developer ID and
notarization options. For a local ad-hoc preflight, use:

```sh
bash scripts/package-macos.sh --adhoc \
  --preflight-task sprint-dec12-w8-release-preflight \
  --app /absolute/cmake.noindex/FloatingBall.app \
  --qt-prefix /absolute/Qt/6.x/macos
```

The task is one safe path component. Its output still comes from the shared
`BuildPaths(task)` resolver and verified volume policy; publication is an atomic
`dist/macos/release-vVERSION` pointer to a retained sibling run. This task flag
rejects Developer ID and notarization options.
Without the paired source flags the preflight continues to use the Nix build.
The paired `--app`/`--qt-prefix` flags require `--preflight-task`, reject
`--nix-out`, and perform no Nix resolution. Supply a clean CMake-built arm64
app linked against that exact standalone Qt SDK; pre-deployed Qt frameworks or
an app linked to another SDK fail the dependency-root check. The SDK must have
an executable Mach-O `bin/macdeployqt`, arm64-capable QtCore framework, and
the Cocoa and offscreen platform plugins (universal SDK binaries are supported).

The matching SDK's `macdeployqt -no-codesign -no-strip -always-overwrite` stages
Qt with Qt/DYLD environment overrides cleared. The existing relocator then
prunes framework Headers, PrivateHeaders, Modules and debug/development files,
preserving runtime framework links, Info.plist and privacy resources. Original
dependency paths resolve before all non-system absolute rpaths (including
external-volume task paths) are removed. Ad-hoc signing, standalone smoke test,
DMG/ZIP creation and hashes follow the existing flow. The paired mode scans
every final app file for raw `/nix/store/` references after relocation and again after
signing/smoke testing. Any match fails; embedded strings are never patched.
This command creates local artifacts only; it does not install, upload or
notarize a preflight build. Failed preflight stages remain available for review.

The isolated standard-library regression suite is `tests/test_package_security.py`.
Set `FLOATINGBALL_SECURITY_TEST_TMPDIR` to an existing private scratch directory
and run `python3 -B tests/test_package_security.py`. It mocks Mach-O/signature
inspection and image rendering; it never builds, signs, installs or uses network.
On mm4 the suite verifies its scratch volume with the installed resolver.
