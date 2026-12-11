#!/usr/bin/env python3
"""Isolated packaging policy tests. No builds, signing, installs or network.

Run with FLOATINGBALL_SECURITY_TEST_TMPDIR set to a private scratch directory.
Only Python's standard library is needed; Mach-O/tool responses are mocked.
"""
import sys
sys.dont_write_bytecode = True
import contextlib
import io
import importlib.util
import os
from pathlib import Path
import subprocess
import shutil
import tempfile
import unittest
from unittest import mock

SCRIPTS = Path(__file__).resolve().parents[1] / 'scripts'
sys.path.insert(0, str(SCRIPTS))
import build_output_paths as paths
import package_security as security


def load_script(name, filename):
    spec = importlib.util.spec_from_file_location(name, SCRIPTS / filename)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


relocate = load_script('relocate', 'relocate-macos-bundle.py')
icons = load_script('icons', 'generate-icons.py')


class PackagingSecurityTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        scratch = os.environ.get('FLOATINGBALL_SECURITY_TEST_TMPDIR')
        if not scratch or not Path(scratch).is_absolute():
            raise ValueError('Provide an absolute FLOATINGBALL_SECURITY_TEST_TMPDIR')
        cls.scratch = Path(scratch)
        cls.mount = None
        if paths.platform.node().split('.')[0].lower() == 'mm4':
            # Use the real installed resolver on the real test volume. No stat
            # results or disk identity checks are replaced in these tests.
            physical = paths.BuildPaths('package-policy-test')
            physical.validate(cls.scratch)
            cls.mount = physical.verified_mount

    def setUp(self):
        scratch = self.scratch
        self.temporary = tempfile.TemporaryDirectory(dir=scratch, prefix='package-unit-')
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name).resolve()
        self.checkout = self.root / 'checkout'
        self.checkout.mkdir()
        self.home = self.root / 'account'
        self.home.mkdir()

    def portable(self, **kwargs):
        # Only the resolver discovery/layout is simulated. Host scratch still
        # uses the same filesystem policy as the rest of the suite.
        def fixture_path(path, mount=None):
            return security.trusted_path(path, self.mount if path.is_relative_to(self.root) else mount)

        with mock.patch.object(paths, 'account_home', return_value=self.home), \
                mock.patch.object(paths.platform, 'node', return_value='portable-ci'), \
                mock.patch.object(paths, 'trusted_path', side_effect=fixture_path), \
                mock.patch.dict(os.environ, {'MYGIT_BUILD_ROOT': str(self.root / 'outputs'),
                                             'PATH': os.environ['PATH']}, clear=True):
            return paths.BuildPaths(checkout=self.checkout, **kwargs)

    def app(self):
        app = self.root / 'stage.noindex/FloatingBall.app'
        (app / 'Contents/MacOS').mkdir(parents=True)
        (app / 'Contents/Frameworks').mkdir()
        (app / 'Contents/Info.plist').write_text('fixture')
        self.image(app / 'Contents/MacOS/FloatingBall')
        return app

    def image(self, path, magic=b'\xcf\xfa\xed\xfe'):
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(magic + b'unit fixture')
        return path.resolve()

    def graph(self, app, dependencies, rpaths):
        with mock.patch.object(relocate, 'image_dependencies', side_effect=lambda p: (None, dependencies.get(p, []))), \
                mock.patch.object(relocate, 'loader_rpaths', side_effect=lambda p: rpaths.get(p, [])), \
                mock.patch.object(relocate.subprocess, 'run') as tool:
            result = relocate.dependency_graph(app)
            self.assertTrue(all(c.args[0][:3] == ['lipo', '-verify_arch', 'arm64'] for c in tool.call_args_list))
            return result

    def test_ancestor_resolver_is_not_discovered(self):
        tools = self.root / 'tools'
        tools.mkdir()
        (tools / 'build-paths.py').write_text('# inert, unselected ancestor resolver\n')
        with mock.patch.object(paths.runpy, 'run_path') as run:
            result = self.portable()
        run.assert_not_called()
        self.assertIsNone(result.shared)
        self.assertTrue(result.paths['work'].is_relative_to(self.root / 'outputs/floatingball'))

    def test_invalid_platform_rejected_before_resolver(self):
        for value in ('/absolute', '../parent', 'two/components', '.', '..'):
            with self.subTest(value=value), mock.patch.object(paths.runpy, 'run_path') as run:
                with self.assertRaises(ValueError):
                    self.portable(target=value)
                run.assert_not_called()

    def test_explicit_missing_resolver_fails_closed(self):
        with mock.patch.object(paths.platform, 'node', return_value='portable-ci'), \
                mock.patch.dict(os.environ, {'MYGIT_BUILD_PATHS_RESOLVER': str(self.root / 'absent')}):
            with self.assertRaisesRegex(ValueError, 'Explicit resolver'):
                paths.BuildPaths(checkout=self.checkout)

    def test_mm4_requires_canonical_resolver(self):
        with mock.patch.object(paths.platform, 'node', return_value='mm4'), \
                mock.patch.object(paths, 'account_home', return_value=self.home):
            with self.assertRaisesRegex(ValueError, 'missing; no internal fallback'):
                paths.BuildPaths(checkout=self.checkout)

    def test_portable_valid_platform(self):
        result = self.portable(task='release-1', target='macos-arm64')
        self.assertEqual(result.paths['platform'].name, 'macos-arm64')

    def test_untrusted_writable_ancestor_rejected(self):
        parent = self.root / 'shared'
        parent.mkdir(mode=0o777)
        parent.chmod(0o777)
        with self.assertRaisesRegex(ValueError, 'Replaceable'):
            security.trusted_path(parent / 'new', self.mount)

    def test_verified_mount_exception_is_limited_to_group_write_on_that_mount(self):
        mount = self.root / 'mount'
        child = mount / 'work'
        child.mkdir(parents=True)
        mount.chmod(0o775)
        child.chmod(0o775)
        security.check_component(mount, mount.stat(), mount)
        with self.assertRaises(ValueError):
            security.check_component(mount, mount.stat(), None)
        with self.assertRaises(ValueError):
            security.check_component(child, child.stat(), mount)
        mount.chmod(0o777)
        with self.assertRaises(ValueError):
            security.check_component(mount, mount.stat(), mount)

    def test_output_symlink_rejected(self):
        alias = self.root / 'alias'
        alias.symlink_to(self.home, target_is_directory=True)
        with self.assertRaises(ValueError):
            self.portable().validate(alias / 'new')
        self.assertFalse((self.home / 'new').exists())

    def test_secure_mkdir_preserves_existing_link(self):
        alias = self.root / 'alias'
        alias.symlink_to(self.home, target_is_directory=True)
        with self.assertRaises(OSError):
            security.secure_mkdir(alias / 'new', self.mount)
        self.assertFalse((self.home / 'new').exists())

    def test_secure_mkdir_creates_private_directories(self):
        result = security.secure_mkdir(self.root / 'private/child', self.mount)
        self.assertEqual(result.stat().st_mode & 0o777, 0o700)

    def test_trusted_resolver_symlink_allowed(self):
        resolver = self.root / 'immutable-resolver.py'
        resolver.write_text('# trusted installation fixture\n')
        alias = self.root / 'installed.py'
        alias.symlink_to(resolver)
        self.assertEqual(security.trusted_path(alias, self.mount), alias)

    def test_internal_framework_links_preserved(self):
        app = self.app()
        framework = app / 'Contents/Frameworks/Example.framework'
        self.image(framework / 'Versions/A/Example')
        (framework / 'Versions/Current').symlink_to('A')
        (framework / 'Example').symlink_to('Versions/Current/Example')
        security.validate_bundle(app)
        self.assertTrue((framework / 'Example').is_symlink())

    def test_escaping_bundle_link_rejected_without_write(self):
        app = self.app()
        (app / 'Contents/Resources').symlink_to(self.home, target_is_directory=True)
        with self.assertRaisesRegex(ValueError, 'Escaping'):
            security.write_directory(app, 'Contents/Resources')
        self.assertEqual(list(self.home.iterdir()), [])

    def test_dangling_bundle_link_rejected(self):
        app = self.app()
        (app / 'Contents/Resources').symlink_to('absent')
        with self.assertRaisesRegex(ValueError, 'Dangling'):
            security.validate_bundle(app)

    def test_write_directory_rejects_even_internal_alias(self):
        app = self.app()
        (app / 'Contents/Resources').symlink_to('Frameworks')
        security.validate_bundle(app)
        with self.assertRaisesRegex(ValueError, 'Write directory'):
            security.write_directory(app, 'Contents/Resources')

    def test_all_macho_magics_detected(self):
        app = self.app()
        for index, magic in enumerate(security.MACHO_MAGIC):
            self.image(app / f'Contents/PlugIns/fixture{index}', magic)
        self.assertEqual(len(list(relocate.iter_machos(app))), 9)
        self.assertIs(relocate.MAGIC, security.MACHO_MAGIC)

    def test_executable_runpath_used_for_plugin(self):
        app = self.app()
        executable = app / 'Contents/MacOS/FloatingBall'
        plugin = self.image(app / 'Contents/PlugIns/plugin')
        library = self.image(self.root / 'sdk/libExample.dylib')
        _, graph = self.graph(app, {plugin: ['@rpath/libExample.dylib']}, {executable: [str(library.parent)]})
        self.assertEqual(graph[plugin]['@rpath/libExample.dylib'], library)

    def test_loading_chain_runpath_used(self):
        app = self.app()
        executable = app / 'Contents/MacOS/FloatingBall'
        parent = self.image(self.root / 'sdk/parent.dylib')
        child = self.image(self.root / 'sdk/private/child.dylib')
        _, graph = self.graph(app, {executable: [str(parent)], parent: ['@rpath/child.dylib']},
                              {parent: ['@loader_path/private']})
        self.assertEqual(graph[parent]['@rpath/child.dylib'], child)

    def test_ambiguous_runpath_rejected(self):
        one = self.image(self.root / 'one/shared.dylib')
        two = self.image(self.root / 'two/shared.dylib')
        with self.assertRaisesRegex(RuntimeError, 'ambiguous'):
            relocate.resolve_dependency('@rpath/shared.dylib', one, one, [one.parent, two.parent])

    def test_identical_sources_keep_distinct_targets(self):
        app = self.app()
        one = self.image(self.root / 'one/shared.dylib')
        two = self.image(self.root / 'two/shared.dylib')
        self.assertEqual(one.read_bytes(), two.read_bytes())
        targets = relocate.copy_sources(app, app / 'Contents/Frameworks', {one: {}, two: {}})
        self.assertNotEqual(targets[one], targets[two])

    def test_existing_framework_collision_rejected(self):
        app = self.app()
        existing = app / 'Contents/Frameworks/Example.framework'
        existing.mkdir()
        source = self.image(self.root / 'sdk/Example.framework/Versions/A/Example')
        with self.assertRaisesRegex(RuntimeError, 'Existing framework collision'):
            relocate.copy_sources(app, existing.parent, {source: {}})
        self.assertEqual(list(existing.iterdir()), [])

    def test_final_audit_rejects_missing_dependency(self):
        app = self.app()
        with mock.patch.object(relocate, 'image_dependencies', return_value=(None, ['@loader_path/absent.dylib'])), \
                mock.patch.object(relocate.subprocess, 'run'):
            with self.assertRaisesRegex(RuntimeError, 'Cannot resolve'):
                relocate.audit_bundle(app)

    def test_architecture_failure_propagates_before_edits(self):
        app = self.app()
        with mock.patch.object(relocate, 'loader_rpaths', return_value=[]), \
                mock.patch.object(relocate.subprocess, 'run', side_effect=RuntimeError('missing arm64')):
            with self.assertRaisesRegex(RuntimeError, 'missing arm64'):
                relocate.dependency_graph(app)

    def test_signed_team_and_certificate_checked(self):
        for text, accepted in (
            ('TeamIdentifier=EXPECTED\nAuthority=Developer ID Application: Fixture', True),
            ('TeamIdentifier=OTHER\nAuthority=Developer ID Application: Fixture', False),
            ('TeamIdentifier=EXPECTED\nAuthority=Apple Development: Fixture', False)):
            result = subprocess.CompletedProcess([], 0, '', text)
            with self.subTest(text=text), mock.patch.object(security.subprocess, 'run', return_value=result) as run:
                if accepted:
                    security.verify_developer_signature(self.root / 'fixture', 'EXPECTED')
                else:
                    with self.assertRaises(RuntimeError):
                        security.verify_developer_signature(self.root / 'fixture', 'EXPECTED')
                self.assertEqual(run.call_args.args[0][:3], ['/usr/bin/codesign', '-d', '--verbose=4'])

    def test_signing_mode_conflicts_rejected_without_tools(self):
        for options in (['--notarize', '--adhoc'], ['--adhoc', '--notarize'],
                        ['--identity', 'fixture', '--adhoc'], ['--adhoc', '--sign']):
            result = subprocess.run([shutil.which('bash'), str(SCRIPTS / 'package-macos.sh'), *options],
                                    capture_output=True, text=True)
            self.assertEqual(result.returncode, 2)
            self.assertIn('conflicts', result.stderr)

    def test_resolver_failure_stops_with_inherited_roots(self):
        # Shell functions provide only benign failure responses. No resolver,
        # signing, Nix, app execution or network command can run in this test.
        command = '''python3() { return 29; }; uname() { echo Darwin; };
security() { return 88; }; nix() { return 88; };
export -f python3 uname security nix;
exec "$BASH" "$1"'''
        env = dict(os.environ, MYGIT_WORK_DIR=str(self.home), MYGIT_DIST_DIR=str(self.home))
        result = subprocess.run([shutil.which('bash'), '-c', command, 'unit', str(SCRIPTS / 'package-macos.sh')],
                                env=env, capture_output=True, text=True)
        self.assertEqual(result.returncode, 29)
        self.assertEqual(list(self.home.iterdir()), [])

    def test_icon_rerun_replaces_leaf_symlink_and_preserves_unrelated_files(self):
        output = self.root / 'icons'
        output.mkdir()
        old = self.home / 'other-file'
        old.write_text('original')
        (output / 'fixture.png').symlink_to(old)
        (output / 'notes').write_text('keep')
        fake = mock.Mock()
        fake.validate.return_value = output
        fake.mkdir.side_effect = lambda path: security.secure_mkdir(path, self.mount)
        def render(source, stage):
            (stage / 'fixture.png').write_text('new icon')
        with mock.patch.object(icons, 'BuildPaths', return_value=fake), \
                mock.patch.object(icons, 'render', side_effect=render), \
                mock.patch.object(sys, 'argv', ['icons', '--output', str(output)]):
            icons.main()
            icons.main()
        self.assertFalse((output / 'fixture.png').is_symlink())
        self.assertEqual((output / 'fixture.png').read_text(), 'new icon')
        self.assertEqual(old.read_text(), 'original')
        self.assertEqual((output / 'notes').read_text(), 'keep')

    def test_icon_render_uses_private_stage(self):
        output = self.root / 'new-icons'
        fake = mock.Mock()
        fake.validate.return_value = output
        def render(source, stage):
            self.assertNotEqual(stage, output)
            self.assertEqual(stage.parent.stat().st_mode & 0o777, 0o700)
            (stage / 'fixture.png').write_text('rendered fixture')
        with mock.patch.object(icons, 'BuildPaths', return_value=fake), \
                mock.patch.object(icons, 'render', side_effect=render), \
                mock.patch.object(sys, 'argv', ['icons', '--output', str(output)]):
            icons.main()
        self.assertEqual((output / 'fixture.png').read_text(), 'rendered fixture')
        self.assertFalse(list(self.root.glob('.icons-*')))

    def test_copy_framework_preserves_links_and_source_modes(self):
        app = self.app()
        source = self.image(self.root / 'store/Example.framework/Versions/A/Example')
        framework = relocate.framework_root(source)
        (framework / 'Versions/Current').symlink_to('A')
        (framework / 'Example').symlink_to('Versions/Current/Example')
        source.chmod(0o444)
        targets = relocate.copy_sources(app, app / 'Contents/Frameworks', {source: {}})
        self.assertTrue(targets[source].is_file())
        self.assertTrue(targets[source].stat().st_mode & 0o200)
        self.assertTrue((app / 'Contents/Frameworks/Example.framework/Example').is_symlink())
        self.assertEqual(source.stat().st_mode & 0o777, 0o444)

    def test_relocation_edits_then_audits_finished_bundle(self):
        app = self.app()
        executable = app / 'Contents/MacOS/FloatingBall'
        library = self.image(app / 'Contents/Frameworks/Example.dylib')
        dependencies = {executable: ['@rpath/Example.dylib'], library: []}
        identities = {executable: None, library: str(library)}
        rpaths = {executable: ['@executable_path/../Frameworks'], library: []}
        commands = []
        def run(command, **kwargs):
            commands.append(command)
            if command[0] == 'install_name_tool':
                binary = Path(command[-1])
                args = iter(command[1:-1])
                for option in args:
                    if option == '-change':
                        old, new = next(args), next(args)
                        dependencies[binary] = [new if dep == old else dep for dep in dependencies[binary]]
                    elif option == '-id':
                        identities[binary] = next(args)
                    elif option == '-delete_rpath':
                        rpaths[binary].remove(next(args))
                    else:
                        self.fail('Unexpected tool option ' + option)
            return subprocess.CompletedProcess(command, 0)
        with mock.patch.object(relocate, 'image_dependencies', side_effect=lambda p: (identities[p], dependencies[p])), \
                mock.patch.object(relocate, 'loader_rpaths', side_effect=lambda p: rpaths[p]), \
                mock.patch.object(relocate.subprocess, 'run', side_effect=run), \
                contextlib.redirect_stdout(io.StringIO()):
            relocate.relocate_app(app)
        self.assertEqual(dependencies[executable], ['@loader_path/../Frameworks/Example.dylib'])
        self.assertEqual(identities[library], '@rpath/Example.dylib')
        self.assertEqual(sum(c[0] == 'lipo' for c in commands), 4)

    def test_release_pointer_replacement_retains_previous(self):
        previous, candidate = self.root / 'run-one', self.root / 'run-two'
        previous.mkdir()
        candidate.mkdir()
        destination = self.root / 'release-v1'
        security.publish_release(previous, destination, self.mount)
        self.assertEqual(destination.resolve(), previous)
        security.publish_release(candidate, destination, self.mount)
        self.assertEqual(destination.resolve(), candidate)
        self.assertTrue(previous.is_dir())

    def test_failed_publication_keeps_previous_pointer(self):
        previous, candidate = self.root / 'run-one', self.root / 'run-two'
        previous.mkdir()
        candidate.mkdir()
        destination = self.root / 'release-v1'
        destination.symlink_to(previous.name)
        with mock.patch.object(security.os, 'replace', side_effect=OSError('fixture failure')):
            with self.assertRaises(OSError):
                security.publish_release(candidate, destination, self.mount)
        self.assertEqual(destination.resolve(), previous)
        self.assertFalse(list(self.root.glob('.publish-*')))

    def test_failed_legacy_publication_restores_directory(self):
        candidate, destination = self.root / 'run-two', self.root / 'release-v1'
        candidate.mkdir()
        destination.mkdir()
        (destination / 'complete').write_text('previous')
        with mock.patch.object(security.os, 'replace', side_effect=OSError('fixture failure')):
            with self.assertRaises(OSError):
                security.publish_release(candidate, destination, self.mount)
        self.assertFalse(destination.is_symlink())
        self.assertEqual((destination / 'complete').read_text(), 'previous')

    def test_legacy_release_retained(self):
        candidate, destination = self.root / 'run-two', self.root / 'release-v1'
        candidate.mkdir()
        destination.mkdir()
        (destination / 'complete').write_text('previous')
        security.publish_release(candidate, destination, self.mount)
        backups = list(self.root.glob('release-v1-previous-*'))
        self.assertEqual(len(backups), 1)
        self.assertEqual((backups[0] / 'complete').read_text(), 'previous')


if __name__ == '__main__':
    unittest.main()
