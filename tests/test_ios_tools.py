"""Offline regressions for standalone iOS packaging, signing and device selection."""
import importlib.util
import json
from pathlib import Path
import plistlib
import shutil
import subprocess
import sys
import tempfile
import unittest


ROOT = Path(__file__).resolve().parent.parent


def load_tool(name):
    spec = importlib.util.spec_from_file_location('ios_' + name, ROOT / 'tools/ios' / (name + '.py'))
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


deploy, sign, bundle = load_tool('deploy'), load_tool('sign'), load_tool('bundle')


def physical_device(identifier, kind='iPhone', reality='physical', name=None):
    return {'identifier': identifier,
            'hardwareProperties': {'deviceType': kind, 'reality': reality, 'udid': 'hardware-' + identifier},
            'deviceProperties': {'name': name or identifier}}


class DeviceSelectionTests(unittest.TestCase):
    def test_auto_family_selects_a_phone_or_tablet_and_ignores_other_devices(self):
        for kind in ('iPhone', 'iPad'):
            devices = [physical_device('watch', 'AppleWatch'),
                       physical_device('sim', kind, reality='simulated'),
                       physical_device('target', kind)]
            with self.subTest(kind=kind):
                self.assertEqual(deploy.select_device(devices, 'auto'), 'target')

    def test_auto_family_requires_an_unambiguous_physical_device(self):
        devices = [physical_device('phone'), physical_device('tablet', 'iPad')]
        for candidates in ([], devices):
            with self.subTest(count=len(candidates)), self.assertRaises(ValueError):
                deploy.select_device(candidates, 'auto')
        self.assertEqual(deploy.select_device(devices, 'auto', 'hardware-tablet'), 'tablet')

    def test_automatic_selection_ignores_simulated_and_other_families(self):
        devices = [physical_device('tablet', 'iPad'), physical_device('sim', reality='simulated'),
                   physical_device('phone')]
        self.assertEqual(deploy.select_device(devices, 'iPhone'), 'phone')
        self.assertEqual(deploy.select_device(devices, 'iPad'), 'tablet')

    def test_automatic_selection_rejects_zero_or_multiple_physical_devices(self):
        for devices in ([], [physical_device('one'), physical_device('two')]):
            with self.subTest(count=len(devices)), self.assertRaises(ValueError):
                deploy.select_device(devices, 'iPhone')

    def test_single_wired_device_wins_over_network_paired_devices(self):
        def connected(identifier, transport, kind='iPhone'):
            device = physical_device(identifier, kind)
            device['connectionProperties'] = {'transportType': transport}
            return device
        devices = [connected('tablet', 'localNetwork', 'iPad'), connected('phone', 'wired')]
        self.assertEqual(deploy.select_device(devices, 'auto'), 'phone')
        with self.assertRaises(ValueError):
            deploy.select_device(devices + [connected('other', 'wired')], 'auto')

    def test_explicit_device_accepts_coredevice_id_name_and_provisioning_udid(self):
        devices = [physical_device('one', name='My Phone'), physical_device('two')]
        for selector in ('one', 'My Phone', 'hardware-one'):
            with self.subTest(selector=selector):
                self.assertEqual(deploy.select_device(devices, 'iPhone', selector), 'one')
        with self.assertRaises(ValueError):
            deploy.select_device(devices, 'iPad', 'one')

    def test_duplicate_names_require_an_identifier(self):
        devices = [physical_device('one', name='Phone'), physical_device('two', name='Phone')]
        with self.assertRaises(ValueError):
            deploy.select_device(devices, 'iPhone', 'Phone')

    def test_simulator_uses_family_metadata_and_prefers_booted_device(self):
        shutdown = {'udid': 'one', 'name': 'QA phone', 'state': 'Shutdown', 'isAvailable': True,
                    'deviceTypeIdentifier': 'com.apple.CoreSimulator.SimDeviceType.iPhone-17'}
        booted = dict(shutdown, udid='two', name='Renamed test device', state='Booted')
        unavailable = dict(shutdown, udid='three', isAvailable=False)
        tablet = dict(shutdown, udid='four', deviceTypeIdentifier='com.apple.CoreSimulator.SimDeviceType.iPad-Pro')
        payload = {'devices': {'runtime': [shutdown, booted, unavailable, tablet]}}
        self.assertEqual(deploy.select_simulator(payload, 'iPhone')['udid'], 'two')
        self.assertEqual(deploy.select_simulator(payload, 'iPhone', 'one')['udid'], 'one')
        self.assertEqual(deploy.select_simulator(payload, 'iPad')['udid'], 'four')
        with self.assertRaises(ValueError):
            deploy.select_simulator(payload, 'iPhone', 'three')
        with self.assertRaises(ValueError):
            deploy.select_simulator({'devices': {'runtime': [shutdown, dict(shutdown, udid='duplicate')]}},
                                    'iPhone', 'QA phone')

    def test_auto_simulator_family_can_select_a_renamed_tablet(self):
        phone = {'udid': 'phone', 'name': 'QA phone', 'state': 'Shutdown', 'isAvailable': True,
                 'deviceTypeIdentifier': 'com.apple.CoreSimulator.SimDeviceType.iPhone-17'}
        tablet = dict(phone, udid='tablet', name='QA tablet', state='Booted',
                      deviceTypeIdentifier='com.apple.CoreSimulator.SimDeviceType.iPad-Pro')
        watch = dict(phone, udid='watch', name='AAA watch', state='Booted',
                     deviceTypeIdentifier='com.apple.CoreSimulator.SimDeviceType.Apple-Watch')
        payload = {'devices': {'runtime': [phone, tablet, watch]}}
        self.assertEqual(deploy.select_simulator(payload, 'auto')['udid'], 'tablet')
        self.assertEqual(deploy.select_simulator(payload, 'auto', 'phone')['udid'], 'phone')


class SigningTests(unittest.TestCase):
    def test_profile_wildcards_respect_bundle_and_team_boundaries(self):
        for pattern, identifier, expected in (
                ('TEAM.org.orca.chat', 'TEAM.org.orca.chat', True),
                ('TEAM.org.orca.*', 'TEAM.org.orca.chat', True),
                ('TEAM.*', 'TEAM.org.orca.chat', True),
                ('TEAM.org.orca.*', 'TEAM.org.orca', False),
                ('TEAM.org.orca.*', 'TEAM.org.orcachat', False),
                ('OTHER.*', 'TEAM.org.orca.chat', False),
                ('TEAM.org.other', 'TEAM.org.orca.chat', False)):
            with self.subTest(pattern=pattern, identifier=identifier):
                self.assertEqual(sign.matches(pattern, identifier), expected)

    def test_keychain_group_must_be_authorized_by_the_profile(self):
        with self.assertRaises(ValueError):
            sign.signing_entitlements('TEAM.org.orca.chat', 'TEAM', ['TEAM.org.other.*'])
        entitlements = sign.signing_entitlements('TEAM.org.orca.chat', 'TEAM', ['TEAM.*'])
        self.assertEqual(entitlements['keychain-access-groups'], ['TEAM.org.orca.chat'])
        self.assertEqual(entitlements['application-identifier'], 'TEAM.org.orca.chat')

    def test_simulator_identity_keeps_keychain_groups_private_to_each_app(self):
        def bundle(identifier):
            return {'CFBundleSupportedPlatforms': ['iPhoneSimulator'], 'CFBundleIdentifier': identifier}
        chat = sign.simulator_entitlements(bundle('org.orca.chat'))
        other = sign.simulator_entitlements(bundle('org.orca.other'))
        # Only the identity is simulated; simulators refuse entitled ad hoc signatures.
        self.assertEqual(chat, {'application-identifier': 'ORCASIM000.org.orca.chat'})
        self.assertNotEqual(chat, other)

    def test_widgets_share_the_app_group_named_in_the_bundle(self):
        bundle = {'CFBundleSupportedPlatforms': ['iPhoneSimulator'], 'CFBundleIdentifier': 'org.orca.weather',
                  'ORCAAppGroup': 'group.org.orca.weather'}
        self.assertEqual(sign.simulator_entitlements(bundle), {
            'application-identifier': 'ORCASIM000.org.orca.weather',
            'com.apple.security.application-groups': ['group.org.orca.weather']})
        spec = importlib.util.spec_from_file_location('orca_widget', ROOT / 'tools/ios/widget.py')
        widget = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(widget)
        info = widget.info_plist('WeatherWidget', 'org.orca.weather.widget', {'CFBundleDisplayName': 'Weather'},
                                 'group.org.orca.weather', 'iphonesimulator', '16.0')
        self.assertEqual(info['NSExtension'], {'NSExtensionPointIdentifier': 'com.apple.widgetkit-extension'})
        self.assertEqual((info['CFBundlePackageType'], info['ORCAAppGroup']), ('XPC!', 'group.org.orca.weather'))
        self.assertEqual(widget.target('arm64', 'iphonesimulator', '16.0'), 'arm64-apple-ios16.0-simulator')

    def test_push_entitlement_is_copied_only_from_a_development_profile(self):
        entitlements = sign.signing_entitlements('TEAM.org.orca.chat', 'TEAM', ['TEAM.*'], 'development')
        self.assertEqual(entitlements['aps-environment'], 'development')
        self.assertNotIn('aps-environment', sign.signing_entitlements('TEAM.org.orca.chat', 'TEAM', ['TEAM.*']))
        for value in ('production', '', 'sandbox'):
            with self.subTest(value=value), self.assertRaises(ValueError):
                sign.signing_entitlements('TEAM.org.orca.chat', 'TEAM', ['TEAM.*'], value)

    @unittest.skipUnless(shutil.which('derq'), 'derq is part of macOS')
    def test_simulated_entitlements_are_rewritten_only_when_the_app_changes(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / 'simulated.xcent'
            sign.write_simulated_entitlements(path, 'org.orca.chat')
            der = path.with_suffix('.xcent.der')
            self.assertEqual(plistlib.loads(path.read_bytes()), {'application-identifier': 'ORCASIM000.org.orca.chat'})
            self.assertIn(b'ORCASIM000.org.orca.chat', der.read_bytes())
            stamp = path.stat().st_mtime_ns
            sign.write_simulated_entitlements(path, 'org.orca.chat')
            self.assertEqual(path.stat().st_mtime_ns, stamp, 'An unchanged identity must not relink')
            sign.write_simulated_entitlements(path, 'org.orca.octopus')
            self.assertIn(b'org.orca.octopus', der.read_bytes())

    def test_simulator_signing_refuses_physical_bundles_and_missing_identity(self):
        for bundle in ({'CFBundleSupportedPlatforms': ['iPhoneOS'], 'CFBundleIdentifier': 'org.orca.chat'},
                       {'CFBundleSupportedPlatforms': ['iPhoneSimulator']},
                       {'CFBundleIdentifier': 'org.orca.chat'}):
            with self.subTest(bundle=bundle), self.assertRaises(ValueError):
                sign.simulator_entitlements(bundle)


class BuildConfigurationTests(unittest.TestCase):
    def invoke_app_target(self, target, *variables):
        with tempfile.TemporaryDirectory(prefix='orca-ios-make-') as folder:
            capture = Path(folder) / 'capture.py'
            capture.write_text('import json, sys\nprint(json.dumps(sys.argv[1:]))\n')
            result = subprocess.run(['make', target, 'UNAME_S=Linux',
                                     'MAKE=' + sys.executable + ' ' + str(capture), *variables],
                                    cwd=ROOT, capture_output=True, text=True)
        invocations = [json.loads(line) for line in result.stdout.splitlines() if line.startswith('[')]
        return result, invocations

    def test_named_ios_targets_route_each_app_to_the_device_installer(self):
        for app in ('chat', 'octopus'):
            with self.subTest(app=app):
                result, invocations = self.invoke_app_target(app + '-ios')
                self.assertEqual(result.returncode, 0, result.stderr)
                self.assertEqual(len(invocations), 1, result.stdout)
                arguments = invocations[0]
                self.assertIn('tools/ios/Makefile', arguments)
                self.assertIn('SDK=iphoneos', arguments)
                self.assertIn('PROJECT=apps/' + app, arguments)
                self.assertIn('BUNDLE_ID=org.orca.' + app, arguments)
                self.assertIn('DEVICE_TYPE=auto', arguments)
                self.assertIn('install', arguments)

    def test_named_ios_target_preserves_project_and_signing_overrides(self):
        with tempfile.TemporaryDirectory(prefix='orca external project ') as folder:
            project = Path(folder)
            (project / 'package.lua').write_text('Name = "External"\n')
            result, invocations = self.invoke_app_target(
                'external-ios', 'PROJECT=' + str(project), 'BUNDLE_ID=com.example.external',
                'DISPLAY_NAME=External App', 'DEVICE_TYPE=iPad', 'DEVICE=My Tablet',
                'TEAM=EXAMPLE', 'PROFILE=/tmp/example profile.mobileprovision')
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(len(invocations), 1, result.stdout)
        for argument in ('PROJECT=' + str(project), 'BUNDLE_ID=com.example.external',
                         'DISPLAY_NAME=External App', 'DEVICE_TYPE=iPad'):
            self.assertIn(argument, invocations[0])
        # Make exports command-line options through MAKEFLAGS for the recursive installer.
        self.assertNotIn('dependencies.py', result.stdout)

    def test_missing_app_is_rejected_before_any_submake_build(self):
        result, invocations = self.invoke_app_target('missing-ios-regression-app-ios')
        self.assertNotEqual(result.returncode, 0)
        self.assertIn('package.lua', result.stdout + result.stderr)
        self.assertEqual(invocations, [])

    def test_invalid_sdk_and_arch_fail_before_toolchain_or_downloads(self):
        for sdk, arch, diagnostic in (('macosx', 'arm64', 'SDK must'),
                                      ('iphoneos', 'x86_64', 'require ARCH=arm64'),
                                      ('iphonesimulator', 'bad-arch', 'ARCH must')):
            with self.subTest(sdk=sdk, arch=arch):
                result = subprocess.run(['make', '-f', 'tools/ios/Makefile', '-n', 'app',
                                         'SDK=' + sdk, 'ARCH=' + arch], cwd=ROOT,
                                        capture_output=True, text=True)
                self.assertNotEqual(result.returncode, 0)
                self.assertIn(diagnostic, result.stderr)
                self.assertNotIn('xcrun', result.stdout)
                self.assertNotIn('dependencies.py', result.stdout)


class BundleTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(prefix='orca-ios-tools-')
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)
        self.project = self.root / 'apps/chat'
        self.project.mkdir(parents=True)
        (self.project / 'package.lua').write_text('Name = "Chat"\n')
        (self.project / 'screen.xml').write_text('<Screen/>')
        (self.project / '.git').mkdir()
        (self.project / '.git/config').write_text('development metadata')
        (self.root / 'share/orca').mkdir(parents=True)
        (self.root / 'share/orca/startup.lua').write_text('return true')
        self.binary = self.root / 'Orca'
        self.binary.write_bytes(b'test executable')
        self.bundle = self.root / 'output/Orca.app'

    def package(self, sdk='iphonesimulator', bundle=None, binary=None):
        return subprocess.run([
            sys.executable, str(ROOT / 'tools/ios/bundle.py'), '--binary', str(binary or self.binary),
            '--bundle', str(bundle or self.bundle), '--project', str(self.project), '--sdk', sdk,
            '--identifier', 'org.orca.test', '--minimum', '16.0', '--display-name', 'ORCA Test'],
            cwd=self.root, capture_output=True, text=True)

    def test_universal_metadata_and_runtime_resources_for_both_sdks(self):
        for sdk, platform in (('iphoneos', 'iPhoneOS'), ('iphonesimulator', 'iPhoneSimulator')):
            with self.subTest(sdk=sdk):
                result = self.package(sdk)
                self.assertEqual(result.returncode, 0, result.stderr)
                info = plistlib.loads((self.bundle / 'Info.plist').read_bytes())
                self.assertEqual(info['UIDeviceFamily'], [1, 2])
                self.assertEqual(info['CFBundleSupportedPlatforms'], [platform])
                self.assertIn('UIInterfaceOrientationPortraitUpsideDown', info['UISupportedInterfaceOrientations~ipad'])
                scene = info['UIApplicationSceneManifest']['UISceneConfigurations']['UIWindowSceneSessionRoleApplication'][0]
                self.assertEqual(scene['UISceneDelegateClassName'], 'OrcaSceneDelegate')
                self.assertEqual((self.bundle / 'Orca').read_bytes(), self.binary.read_bytes())
                self.assertTrue((self.bundle / 'project/package.lua').is_file())
                self.assertTrue((self.bundle / 'share/orca/startup.lua').is_file())
                self.assertFalse((self.bundle / 'project/.git').exists())

    def test_project_editorial_files_stay_out_of_device_bundle(self):
        (self.project / '.bundleignore').write_text('# authoring only\n\nARTICLES.md\nDK_CONTENTS.md\n')
        for name in ('ARTICLES.md', 'DK_CONTENTS.md'):
            (self.project / name).write_text('private index')
        sub = self.project / 'Content'
        sub.mkdir()
        (sub / 'ARTICLES.md').write_text('a genuinely bundled resource')
        result = self.package()
        self.assertEqual(result.returncode, 0, result.stderr)
        out = self.bundle / 'project'
        for name in ('.bundleignore', 'ARTICLES.md', 'DK_CONTENTS.md'):
            self.assertFalse((out / name).exists())
        self.assertTrue((out / 'Content/ARTICLES.md').is_file())

    def test_external_project_references_are_bundled_beside_the_project(self):
        # Chat loads Octopus through `../octopus`; the bundle must resolve it the same way.
        (self.project / 'package.lua').write_text(
            'Name = "Chat"\nProjectReferences = {\n  { Name = "api", Path = "api" },\n'
            '  { Name = "Octopus", Path = "../octopus" },\n}\n')
        (self.project / 'api').mkdir()
        (self.project / 'api/chat.lua').write_text('return {}')
        octopus = self.root / 'apps/octopus'
        (octopus / 'api').mkdir(parents=True)
        (octopus / 'package.lua').write_text('Name = "Octopus"\n')
        (octopus / 'api/octopus.lua').write_text('return {}')
        (octopus / 'node_modules').mkdir()
        result = self.package()
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertTrue((self.bundle / 'project/api/chat.lua').is_file())
        self.assertTrue((self.bundle / 'octopus/api/octopus.lua').is_file())
        self.assertFalse((self.bundle / 'octopus/node_modules').exists())
        (self.project / 'package.lua').write_text('Name = "Chat"\nProjectReferences = { { Name = "X", Path = "../../x" } }\n')
        (self.root / 'x').mkdir()
        self.assertNotEqual(self.package().returncode, 0)

    def test_catalog_languages_are_declared_and_bundled(self):
        catalogs = self.project / 'Locales'
        catalogs.mkdir()
        for language in ('ru', 'en'):
            (catalogs / (language + '.lua')).write_text('return {}\n')
        (catalogs / 'init.lua').write_text('return {}\n')
        result = self.package()
        self.assertEqual(result.returncode, 0, result.stderr)
        info = plistlib.loads((self.bundle / 'Info.plist').read_bytes())
        self.assertEqual(info['CFBundleLocalizations'], ['en', 'ru'])
        self.assertTrue((self.bundle / 'project/Locales/ru.lua').is_file())

    def test_repackaging_removes_deleted_resources_and_obsolete_signatures(self):
        self.assertEqual(self.package().returncode, 0)
        (self.project / 'screen.xml').unlink()
        (self.bundle / 'embedded.mobileprovision').write_bytes(b'obsolete profile')
        (self.bundle / '_CodeSignature').mkdir()
        (self.bundle / '_CodeSignature/CodeResources').write_bytes(b'obsolete signature')
        result = self.package()
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertFalse((self.bundle / 'project/screen.xml').exists())
        self.assertFalse((self.bundle / 'embedded.mobileprovision').exists())
        self.assertFalse((self.bundle / '_CodeSignature').exists())

    def test_invalid_inputs_preserve_an_existing_bundle(self):
        self.bundle.mkdir(parents=True)
        sentinel = self.bundle / 'keep'
        sentinel.write_text('preserve')
        for kwargs in ({'sdk': 'macosx'}, {'binary': self.root / 'missing'}):
            with self.subTest(kwargs=kwargs):
                self.assertNotEqual(self.package(**kwargs).returncode, 0)
                self.assertEqual(sentinel.read_text(), 'preserve')

    def test_bundle_cannot_overlap_source_trees(self):
        for target in (self.project / 'Recursive.app', self.root / 'share/Recursive.app'):
            with self.subTest(target=target):
                self.assertNotEqual(self.package(bundle=target).returncode, 0)
                self.assertFalse(target.exists())
        self.assertTrue((self.project / 'package.lua').is_file())
        self.assertTrue((self.root / 'share/orca/startup.lua').is_file())

    def test_capabilities_add_only_the_usage_strings_a_project_asks_for(self):
        result = self.package()
        self.assertEqual(result.returncode, 0, result.stderr)
        info = plistlib.loads((self.bundle / 'Info.plist').read_bytes())
        self.assertNotIn('NSLocationWhenInUseUsageDescription', info)
        (self.project / 'package.lua').write_text('Name = "Chat"\nCapabilities = { "location" }\n')
        result = self.package()
        self.assertEqual(result.returncode, 0, result.stderr)
        info = plistlib.loads((self.bundle / 'Info.plist').read_bytes())
        self.assertIn('only when you ask', info['NSLocationWhenInUseUsageDescription'])
        self.assertNotIn('UIBackgroundModes', info)
        (self.project / 'package.lua').write_text('Name = "Chat"\nCapabilities = { "background-refresh" }\n')
        result = self.package()
        self.assertEqual(result.returncode, 0, result.stderr)
        info = plistlib.loads((self.bundle / 'Info.plist').read_bytes())
        self.assertEqual(info['UIBackgroundModes'], ['fetch'])
        self.assertEqual(info['BGTaskSchedulerPermittedIdentifiers'], ['org.orca.test.refresh'])
        self.assertNotIn('NSLocationWhenInUseUsageDescription', info)
        (self.project / 'package.lua').write_text('Name = "Chat"\nCapabilities = { "teleport" }\n')
        self.assertNotEqual(self.package().returncode, 0)

    def test_weather_asks_for_location(self):
        self.assertIn('location', bundle.capabilities(ROOT / 'apps/Weather'))

    def test_a_dark_launch_background_becomes_a_dark_launch_screen(self):
        self.assertEqual(bundle.launch_background(ROOT / 'apps/Weather'), (0.0, 0.0, 0.0))
        self.assertIsNone(bundle.launch_background(self.project))
        self.assertEqual(bundle.launch_info((0.0, 0.0, 0.0)),
                         {'UILaunchScreen': {'UIColorName': 'LaunchBackground'}, 'UIUserInterfaceStyle': 'Dark'})
        self.assertNotIn('UIUserInterfaceStyle', bundle.launch_info((1.0, 1.0, 1.0)))
        catalog = bundle.launch_catalog(self.root, (0.0, 0.5, 1.0))
        colour = json.loads((catalog / 'LaunchBackground.colorset/Contents.json').read_text())
        self.assertEqual(colour['colors'][0]['color']['components'],
                         {'red': '0.000', 'green': '0.500', 'blue': '1.000', 'alpha': '1.000'})
        (self.project / 'package.lua').write_text('Name = "Chat"\nLaunchBackground = "black"\n')
        with self.assertRaises(ValueError):
            bundle.launch_background(self.project)


class EditionTests(unittest.TestCase):
    def test_weather_declares_an_edition_per_activity(self):
        names = bundle.editions(ROOT / 'apps/weather')
        self.assertEqual(names['surf'], "Surfers' Weather")
        self.assertEqual(names['fishing'], "Fishers' Weather")
        for key in names:
            self.assertTrue((ROOT / 'apps/weather/activities' / (key + '.lua')).is_file(), key)

    def test_stamp_writes_build_lua_and_rejects_unknown_editions(self):
        with tempfile.TemporaryDirectory() as target:
            self.assertEqual(bundle.stamp_edition(ROOT / 'apps/weather', target, 'surf'), "Surfers' Weather")
            self.assertIn('edition = "surf"', (Path(target) / 'build.lua').read_text())
            with self.assertRaises(ValueError):
                bundle.stamp_edition(ROOT / 'apps/weather', target, 'bowling')


if __name__ == '__main__':
    unittest.main()
