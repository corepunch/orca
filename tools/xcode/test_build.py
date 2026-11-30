"""Offline resource-copy regressions for native Xcode and standalone bundles."""
import os
import importlib.util
from pathlib import Path
import plistlib
import shlex
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch


ROOT = Path(__file__).resolve().parents[2]


class HostCodegenTests(unittest.TestCase):
    def test_macos_sysroot_reaches_every_host_compiler_rule(self):
        spec = importlib.util.spec_from_file_location('orca_xcode_build', ROOT / 'tools/xcode/build.py')
        module = importlib.util.module_from_spec(spec)
        with patch.object(sys, 'path', [str(ROOT / 'tools/xcode'), *sys.path]):
            spec.loader.exec_module(module)
        with tempfile.TemporaryDirectory(prefix='orca-xcode-host-') as temporary:
            root, output = Path(temporary) / 'repository', Path(temporary) / 'Derived Data'
            definition = root / 'source/core/core.cgen'
            definition.parent.mkdir(parents=True)
            definition.write_text('module core\n')
            sdk = '/Applications/Xcode QA.app/MacOSX.sdk'
            compiler = '/Applications/Xcode QA.app/Toolchain/clang'
            with patch.dict(os.environ, SDKROOT='/iPhoneOS.sdk', CPATH='/iPhoneOS/include'), \
                    patch.object(module.subprocess, 'check_output', side_effect=[sdk, compiler]) as query, \
                    patch.object(module, 'run') as run:
                module.generate_api(root, output, {'MODULES': ['core'], 'PLUGINS': []})
            for call in query.call_args_list:
                self.assertEqual(call.args[0][:3], ['xcrun', '--sdk', 'macosx'])
                self.assertNotIn('SDKROOT', call.kwargs['env'])
                self.assertNotIn('CPATH', call.kwargs['env'])
            command = run.call_args.args
            variables = dict(value.split('=', 1) for value in map(str, command) if '=' in value)
            # Bundled libxml2 and codegen's compile/link rules all invoke CC.
            self.assertEqual(shlex.split(variables['CC']), [compiler, '-isysroot', sdk])
            self.assertNotIn('HOST_XML_CFLAGS', variables)
            self.assertNotIn('HOST_XML_LIBS', variables)
            self.assertEqual(run.call_args.kwargs['cwd'], output)


class ResourceTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(prefix='orca-xcode-resources-')
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name) / 'repository'
        self.project = self.root / 'apps/chat'
        self.share = self.root / 'share'
        self.project.mkdir(parents=True)
        self.share.mkdir()
        (self.project / 'package.lua').write_text('Name = "Chat"\n')
        (self.project / 'screen.xml').write_text('<Screen/>')
        (self.share / 'runtime.lua').write_text('return true\n')
        self.products = Path(self.temporary.name) / 'products'
        self.bundle = self.products / 'chat.app'
        self.bundle.mkdir(parents=True)
        self.executable = self.bundle / 'chat'
        self.executable.write_bytes(b'Xcode-managed executable')
        self.info = self.bundle / 'Info.plist'
        self.info.write_bytes(plistlib.dumps({'CFBundleIdentifier': 'example.xcode.chat'}))
        self.environment = dict(os.environ, ORCA_ROOT=str(self.root), ORCA_PROJECT=str(self.project),
                                TARGET_BUILD_DIR=str(self.products),
                                UNLOCALIZED_RESOURCES_FOLDER_PATH='chat.app',
                                DERIVED_FILE_DIR=str(Path(self.temporary.name) / 'derived'))

    def resources(self, success=True, **environment):
        result = subprocess.run([sys.executable, str(ROOT / 'tools/xcode/build.py'), 'resources'],
                                cwd=self.root, env=dict(self.environment, **environment),
                                capture_output=True, text=True)
        if success:
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        else:
            self.assertNotEqual(result.returncode, 0, result.stdout + result.stderr)
        return result

    def standalone(self, bundle):
        result = subprocess.run([
            sys.executable, str(ROOT / 'tools/ios/bundle.py'), '--binary', str(self.executable),
            '--bundle', str(bundle), '--project', str(self.project), '--sdk', 'iphonesimulator',
            '--identifier', 'example.standalone.chat', '--minimum', '16.0', '--display-name', 'QA Chat'],
            cwd=self.root, capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def add_development_files(self):
        for parent in (self.project, self.share):
            for name in ('chat.xcodeproj', 'chat.xcworkspace', 'Other.xcassets', 'ci_scripts', '.git', 'build', '__pycache__'):
                directory = parent / name
                directory.mkdir()
                (directory / 'metadata').write_text('development only')
            (parent / 'development.mobileprovision').write_text('signing profile')
        (self.project / 'PrivacyInfo.xcprivacy').write_text('privacy manifest')

    def assert_development_files_absent(self, bundle):
        for parent in (bundle / 'project', bundle / 'share'):
            for name in ('chat.xcodeproj', 'chat.xcworkspace', 'Other.xcassets', 'ci_scripts', '.git',
                         'build', '__pycache__', 'development.mobileprovision', 'PrivacyInfo.xcprivacy'):
                self.assertFalse((parent / name).exists(), str(parent / name))

    def test_copy_keeps_xcode_managed_executable_and_info(self):
        original_executable = self.executable.read_bytes()
        original_info = self.info.read_bytes()
        (self.bundle / 'Assets.car').write_bytes(b'Xcode asset catalog')
        self.resources()
        self.assertEqual((self.bundle / 'project/package.lua').read_bytes(),
                         (self.project / 'package.lua').read_bytes())
        self.assertEqual((self.bundle / 'share/runtime.lua').read_bytes(),
                         (self.share / 'runtime.lua').read_bytes())
        self.assertEqual(self.executable.read_bytes(), original_executable)
        self.assertEqual(self.info.read_bytes(), original_info)
        self.assertEqual((self.bundle / 'Assets.car').read_bytes(), b'Xcode asset catalog')

    def test_refresh_removes_deleted_assets_and_copies_updates(self):
        (self.project / 'deleted.png').write_bytes(b'old project asset')
        (self.share / 'deleted-font.ttf').write_bytes(b'old shared asset')
        self.resources()
        (self.project / 'deleted.png').unlink()
        (self.share / 'deleted-font.ttf').unlink()
        (self.project / 'screen.xml').write_text('<Screen Name="Updated"/>')
        (self.share / 'runtime.lua').write_text('return "updated"\n')
        self.resources()
        self.assertFalse((self.bundle / 'project/deleted.png').exists())
        self.assertFalse((self.bundle / 'share/deleted-font.ttf').exists())
        self.assertEqual((self.bundle / 'project/screen.xml').read_text(), '<Screen Name="Updated"/>')
        self.assertEqual((self.bundle / 'share/runtime.lua').read_text(), 'return "updated"\n')
        self.assertTrue(self.executable.is_file())
        self.assertTrue(self.info.is_file())

    def test_resource_copy_excludes_xcode_projects_workspaces_and_ci_scripts(self):
        self.add_development_files()
        self.resources()
        self.assert_development_files_absent(self.bundle)
        self.assertTrue((self.bundle / 'project/screen.xml').is_file())

    def test_overlap_is_rejected_before_mutating_source_resources(self):
        before = {p.relative_to(self.root): p.read_bytes()
                  for p in self.root.rglob('*') if p.is_file()}
        self.resources(success=False, TARGET_BUILD_DIR=str(self.project.parent),
                       UNLOCALIZED_RESOURCES_FOLDER_PATH=self.project.name)
        after = {p.relative_to(self.root): p.read_bytes()
                 for p in self.root.rglob('*') if p.is_file()}
        self.assertEqual(before, after)

    def test_resources_folder_cannot_escape_target_build_directory(self):
        for relative in ('../escaped', str(self.project)):
            with self.subTest(relative=relative):
                result = self.resources(success=False, UNLOCALIZED_RESOURCES_FOLDER_PATH=relative)
                self.assertIn('relative', result.stderr.lower())
        self.assertFalse((self.products.parent / 'escaped').exists())

    def test_standalone_packaging_also_excludes_xcode_and_ci_metadata(self):
        self.add_development_files()
        bundle = Path(self.temporary.name) / 'standalone/chat.app'
        self.standalone(bundle)
        self.assert_development_files_absent(bundle)
        self.assertEqual((bundle / 'Orca').read_bytes(), self.executable.read_bytes())
        self.assertEqual((bundle / 'PrivacyInfo.xcprivacy').read_text(), 'privacy manifest')
        with (bundle / 'Info.plist').open('rb') as stream:
            self.assertIs(plistlib.load(stream)['ITSAppUsesNonExemptEncryption'], False)

    def test_both_packagers_install_permission_strings_at_bundle_root(self):
        supported = ['de', 'en', 'es', 'fr', 'it', 'ja', 'ko', 'pt-BR', 'ru', 'zh-Hans']
        catalogs = self.project / 'Locales'
        catalogs.mkdir()
        for locale in supported + ['nl']:
            (catalogs / (locale + '.lua')).write_text('return {}\n')
        standalone = Path(self.temporary.name) / 'standalone/chat.app'
        self.resources()
        self.standalone(standalone)
        info = plistlib.loads((standalone / 'Info.plist').read_bytes())
        keys = {'NSCameraUsageDescription', 'NSContactsUsageDescription'}
        defaults = {key: info[key] for key in keys}
        for bundle in (self.bundle, standalone):
            localized = {path.parent.stem: plistlib.loads(path.read_bytes())
                         for path in bundle.glob('*.lproj/InfoPlist.strings')}
            self.assertEqual(sorted(localized), supported)
            self.assertEqual(localized['en'], defaults)
            for locale in supported:
                self.assertEqual(localized[locale].keys(), keys)
                for key in keys:
                    self.assertTrue(localized[locale][key])
                    if locale != 'en':
                        self.assertNotEqual(localized[locale][key], defaults[key])
        (catalogs / 'ja.lua').unlink()
        (catalogs / 'ko.lua').unlink()
        storyboard = self.bundle / 'ja.lproj/LaunchScreen.storyboardc'
        storyboard.mkdir()
        self.resources()
        self.assertFalse((self.bundle / 'ja.lproj/InfoPlist.strings').exists())
        self.assertFalse((self.bundle / 'ko.lproj').exists())
        self.assertTrue(storyboard.is_dir())

    def test_both_packagers_remove_private_accounts_and_server_resources_but_keep_runtime_dotfiles(self):
        backend = self.project / 'backend/appwrite'
        backend.mkdir(parents=True)
        (backend / 'package.json').write_text('{"name":"server-only"}')
        (backend / 'server.js').write_text('server implementation')
        (backend.parent / '.live-accounts.json').write_text('synthetic private account fixture')
        private = ('.live-accounts.json', '.live-run.lock', '.env', '.env.local', 'node_modules')
        for source in (self.project, self.share):
            assets = source / '.runtime'
            assets.mkdir()
            (assets / 'asset.bin').write_bytes(b'needed at runtime')
            ordinary = source / 'assets/backend'
            ordinary.mkdir(parents=True)
            (ordinary / 'catalog.json').write_text('{}')
            for name in private:
                (assets / name).write_text('synthetic developer data')
        standalone = Path(self.temporary.name) / 'standalone/chat.app'
        for label, bundle in (('Xcode', self.bundle), ('Make', standalone)):
            with self.subTest(packager=label):
                # Also prove that rebuilding removes credentials from an older bundle.
                stale = bundle / 'project/backend'
                stale.mkdir(parents=True)
                (stale / '.live-accounts.json').write_text('synthetic stale account fixture')
                (bundle / 'project/.live-accounts.json').write_text('synthetic stale account fixture')
                if label == 'Xcode':
                    self.resources()
                else:
                    self.standalone(bundle)
                self.assertFalse((bundle / 'project/backend').exists())
                self.assertFalse((bundle / 'project/.live-accounts.json').exists())
                for target in (bundle / 'project', bundle / 'share'):
                    self.assertEqual((target / '.runtime/asset.bin').read_bytes(), b'needed at runtime')
                    self.assertTrue((target / 'assets/backend/catalog.json').is_file())
                    for name in private:
                        self.assertFalse((target / '.runtime' / name).exists(), str(target / '.runtime' / name))

    def test_make_icon_compiler_targets_both_devices_and_returns_generated_metadata(self):
        spec = importlib.util.spec_from_file_location('orca_bundle', ROOT / 'tools/ios/bundle.py')
        module = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(module)
        catalog = self.project / 'Assets.xcassets'
        iconset = catalog / 'AppIcon.appiconset'
        iconset.mkdir(parents=True)
        (iconset / 'Contents.json').write_text('{}')
        edition_iconset = catalog / 'AppIcon-surf.appiconset'
        edition_iconset.mkdir()
        (edition_iconset / 'Contents.json').write_text('{}')

        def fake_compile(command, *, check, stdout):
            self.assertTrue(check)
            self.assertEqual(stdout, subprocess.DEVNULL)
            self.assertEqual(command[:5], ['xcrun', '--sdk', 'iphonesimulator', 'actool', str(catalog)])
            self.assertIn('--compile', command)
            self.assertEqual(command[command.index('--compile') + 1], str(self.bundle))
            self.assertEqual(command[command.index('--minimum-deployment-target') + 1], '16.0')
            self.assertEqual(command[command.index('--app-icon') + 1], icon)
            devices = [command[i + 1] for i, value in enumerate(command) if value == '--target-device']
            self.assertEqual(devices, ['iphone', 'ipad'])
            Path(command[command.index('--output-partial-info-plist') + 1]).write_bytes(plistlib.dumps(metadata))

        for edition, icon in ((None, 'AppIcon'), ('surf', 'AppIcon-surf'), ('fishing', 'AppIcon')):
            with self.subTest(edition=edition):
                metadata = {'CFBundleIcons': {'CFBundlePrimaryIcon': {'CFBundleIconName': icon}},
                            'CFBundleIcons~ipad': {'CFBundlePrimaryIcon': {'CFBundleIconName': icon}}}
                with patch.object(module.subprocess, 'run', side_effect=fake_compile) as compiler:
                    self.assertEqual(
                        module.compile_assets(self.project, self.bundle, 'iphonesimulator', '16.0', edition),
                        metadata,
                    )
                    compiler.assert_called_once()
        (iconset / 'Contents.json').unlink()
        with patch.object(module.subprocess, 'run', side_effect=AssertionError('Unexpected toolchain invocation')):
            self.assertEqual(module.compile_assets(self.project, self.bundle, 'iphoneos', '16.0'), {})


if __name__ == '__main__':
    unittest.main()
