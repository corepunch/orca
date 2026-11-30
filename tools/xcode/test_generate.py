"""Offline behavior checks for generated native iPhone/iPad Xcode projects."""
import json
from contextlib import redirect_stderr, redirect_stdout
from io import StringIO
import os
from pathlib import Path
import plistlib
import re
import runpy
import shutil
import socket
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch
import xml.etree.ElementTree as ET

import pbxproj


ROOT = Path(__file__).resolve().parents[2]
GENERATOR = ROOT / 'tools/xcode/generate.py'


def openstep(value):
    """Write edited project data in Xcode's property-list format."""
    if isinstance(value, dict):
        entries = (openstep(key) + ' = ' + openstep(item) + ';' for key, item in value.items())
        return '{\n' + '\n'.join(entries) + '\n}'
    if isinstance(value, list):
        return '(' + ',\n'.join(map(openstep, value)) + ')'
    return str(value) if isinstance(value, int) else json.dumps(value)


class GenerateProjectTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(prefix='orca-xcode-generator-')
        self.addCleanup(self.temporary.cleanup)
        self.output = Path(self.temporary.name) / 'output'

    def run_generator(self, *args, generator=GENERATOR, success=True):
        argv = [str(generator), *map(str, args)]
        stdout, stderr = StringIO(), StringIO()
        returncode = 0
        with patch.object(sys, 'argv', argv), patch.object(sys, 'path', [str(generator.parent), *sys.path]), \
                patch.dict(sys.modules), redirect_stdout(stdout), redirect_stderr(stderr), \
                patch.object(subprocess, 'Popen', side_effect=AssertionError('Generator launched a child process')), \
                patch.object(socket, 'socket', side_effect=AssertionError('Generator opened a network socket')):
            # A copied fixture must import its own repository configuration.
            sys.modules.pop('common', None)
            sys.modules.pop('pbxproj', None)
            try:
                runpy.run_path(str(generator), run_name='__main__')
            except SystemExit as error:
                returncode = error.code or 0
        result = subprocess.CompletedProcess(argv, returncode, stdout.getvalue(), stderr.getvalue())
        if success:
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        else:
            self.assertNotEqual(result.returncode, 0, result.stdout + result.stderr)
        return result

    def generate(self, app='chat', *args, output=None):
        destination = output or self.output
        self.run_generator(app, '--output', destination, *args)
        return destination / (app + '.xcodeproj')

    def read_project(self, bundle):
        return pbxproj.load(bundle / 'project.pbxproj')

    def configurations(self, project, owner):
        objects = project['objects']
        refs = objects[owner['buildConfigurationList']]['buildConfigurations']
        return {objects[ref]['name']: objects[ref]['buildSettings'] for ref in refs}

    def application(self, project):
        targets = [(uid, obj) for uid, obj in project['objects'].items()
                   if obj['isa'] == 'PBXNativeTarget' and
                   obj['productType'] == 'com.apple.product-type.application']
        self.assertEqual(len(targets), 1)
        return targets[0]

    def effective_configurations(self, project):
        root = project['objects'][project['rootObject']]
        common = self.configurations(project, root)
        _, target = self.application(project)
        return {name: dict(common[name], **settings)
                for name, settings in self.configurations(project, target).items()}

    def read_info(self, bundle, settings):
        path = settings['INFOPLIST_FILE'].replace('$(PROJECT_FILE_PATH)', str(bundle))
        path = path.replace('$(SRCROOT)', str(bundle.parent)).replace('$(PROJECT_DIR)', str(bundle.parent))
        with Path(path).open('rb') as stream:
            return plistlib.load(stream)

    def customize_signing(self, bundle):
        project = self.read_project(bundle)
        _, target = self.application(project)
        expected = {}
        for name, settings in self.configurations(project, target).items():
            values = dict(DEVELOPMENT_TEAM='CUSTOM' + name.upper(),
                          PRODUCT_BUNDLE_IDENTIFIER='example.custom.' + name.lower(),
                          CODE_SIGN_STYLE='Manual', CODE_SIGN_IDENTITY='Apple Distribution',
                          PROVISIONING_PROFILE_SPECIFIER='Custom ' + name,
                          MARKETING_VERSION='2.7', CURRENT_PROJECT_VERSION='42')
            settings.update(values)
            expected[name] = values
        (bundle / 'project.pbxproj').write_text('// !$*UTF8*$!\n' + openstep(project) + '\n')
        return expected

    def test_regeneration_is_deterministic_and_does_not_rewrite_unchanged_files(self):
        bundle = self.generate()
        project = self.read_project(bundle)
        self.assertTrue(all(re.fullmatch('[A-F0-9]{24}', uid) for uid in project['objects']))
        before = {p.relative_to(bundle): p.read_bytes() for p in bundle.rglob('*') if p.is_file()}
        sentinel = 1_700_000_000_000_000_000
        for relative in before:
            os.utime(bundle / relative, ns=(sentinel, sentinel))
        self.generate()
        after = {p.relative_to(bundle): p.read_bytes() for p in bundle.rglob('*') if p.is_file()}
        self.assertEqual(before, after)
        self.assertTrue(all((bundle / relative).stat().st_mtime_ns == sentinel for relative in before))

    def test_native_target_universal_scheme_and_scene_manifest(self):
        bundle = self.generate('chat', '--display-name', 'QA Chat', '--minimum', '17.0')
        project = self.read_project(bundle)
        target_id, target = self.application(project)
        phase_types = [project['objects'][ref]['isa'] for ref in target['buildPhases']]
        self.assertIn('PBXSourcesBuildPhase', phase_types)
        self.assertEqual(set(self.effective_configurations(project)), {'Debug', 'Release'})
        for settings in self.effective_configurations(project).values():
            self.assertEqual(settings['SDKROOT'], 'iphoneos')
            self.assertEqual(set(settings['SUPPORTED_PLATFORMS'].split()), {'iphoneos', 'iphonesimulator'})
            self.assertEqual(settings['TARGETED_DEVICE_FAMILY'].replace(' ', ''), '1,2')
            self.assertEqual(settings['IPHONEOS_DEPLOYMENT_TARGET'], '17.0')
            self.assertEqual(settings['SKIP_INSTALL'], 'NO')
            info = self.read_info(bundle, settings)
            self.assertEqual(info['CFBundleDisplayName'], 'QA Chat')
            self.assertEqual(info['UIDeviceFamily'], [1, 2])
            self.assertIs(info['ITSAppUsesNonExemptEncryption'], False)
            scene = info['UIApplicationSceneManifest']['UISceneConfigurations']
            delegates = scene['UIWindowSceneSessionRoleApplication']
            self.assertTrue(any(item['UISceneDelegateClassName'] == 'OrcaSceneDelegate' for item in delegates))
        scheme = ET.parse(bundle / 'xcshareddata/xcschemes/chat-ios.xcscheme').getroot()
        archive = scheme.find('ArchiveAction')
        self.assertIsNotNone(archive)
        self.assertEqual(archive.get('buildConfiguration'), 'Release')
        entry = scheme.find('BuildAction/BuildActionEntries/BuildActionEntry')
        self.assertEqual(entry.get('buildForArchiving'), 'YES')
        self.assertEqual(entry.get('buildForRunning'), 'YES')
        for reference in scheme.iter('BuildableReference'):
            self.assertEqual(reference.get('BlueprintIdentifier'), target_id)
            self.assertEqual(reference.get('ReferencedContainer'), 'container:chat.xcodeproj')

    def test_app_catalog_languages_are_declared_for_ios(self):
        languages = ['de', 'en', 'es', 'fr', 'it', 'ja', 'ko', 'pt-BR', 'ru', 'zh-Hans']
        for app in ('chat', 'octopus'):
            with self.subTest(app=app):
                bundle = self.generate(app)
                project = self.read_project(bundle)
                root = project['objects'][project['rootObject']]
                self.assertTrue(set(languages).issubset(root['knownRegions']))
                for settings in self.effective_configurations(project).values():
                    self.assertEqual(self.read_info(bundle, settings)['CFBundleLocalizations'], languages)

    def test_package_url_schemes_become_bundle_url_types(self):
        bundle = self.generate('chat')
        project = self.read_project(bundle)
        for settings in self.effective_configurations(project).values():
            types = self.read_info(bundle, settings)['CFBundleURLTypes']
            self.assertEqual(types[0]['CFBundleURLSchemes'], ['appwrite-callback-69f1c06800389dc6a1a0'])
        self.assertNotIn('CFBundleURLTypes', self.read_info(self.generate('octopus'),
            next(iter(self.effective_configurations(self.read_project(self.generate('octopus'))).values()))))

    def test_engine_navigator_contains_only_generated_unity_sources(self):
        project = self.read_project(self.generate())
        objects = project['objects']
        main = objects[objects[project['rootObject']]['mainGroup']]
        groups = {objects[uid].get('name'): objects[uid] for uid in main['children']}
        engine = groups['Engine']
        self.assertEqual(engine['isa'], 'PBXGroup')
        paths = set()
        for uid in engine['children']:
            reference = objects[uid]
            self.assertEqual(reference['isa'], 'PBXFileReference')
            self.assertEqual(reference['sourceTree'], 'DERIVED_FILE_DIR')
            self.assertRegex(reference['path'], r'^u_[\w-]+\.c$')
            paths.add(reference['path'])
        self.assertTrue({'u_core.c', 'u_renderer.c', 'u_credentials.c'} <= paths)
        plugins = groups['Plugins']
        self.assertEqual(plugins['isa'], 'PBXGroup')
        plugin_paths = {objects[uid]['path'] for uid in plugins['children']}
        self.assertEqual(plugin_paths, {'u_UIKit.c', 'u_SceneKit.c', 'u_SpriteKit.c'})
        self.assertTrue(paths.isdisjoint(plugin_paths))
        self.assertTrue(all(objects[uid]['sourceTree'] == 'DERIVED_FILE_DIR' for uid in plugins['children']))
        self.assertNotIn('Platform', groups)
        self.assertNotIn('Generated Sources', groups)
        folders = [obj for obj in objects.values() if obj.get('lastKnownFileType') == 'folder']
        self.assertEqual([obj['name'] for obj in folders], ['Application resources'])
        _, target = self.application(project)
        compiled = {objects[objects[uid]['fileRef']]['path']
                    for phase in target['buildPhases'] if objects[phase]['isa'] == 'PBXSourcesBuildPhase'
                    for uid in objects[phase]['files']}
        native = {objects[uid]['path'] for uid in groups['Native Sources']['children']}
        self.assertEqual(compiled, paths | plugin_paths | native)

    def test_chat_links_bundled_renderer_libraries_in_committed_and_generated_projects(self):
        expected = {'-lfreetype', '-lpng16', '-ljpeg'}
        for label, bundle in (('committed', ROOT / 'apps/chat/chat.xcodeproj'),
                              ('generated', self.generate('chat'))):
            for name, settings in self.effective_configurations(self.read_project(bundle)).items():
                with self.subTest(project=label, configuration=name):
                    self.assertTrue(expected <= set(settings['OTHER_LDFLAGS']),
                                    'Regenerate Chat after changing bundled renderer dependencies')

    def test_chat_device_signing_has_matching_debug_and_release_push_environments(self):
        bundle = self.generate('chat')
        for name, settings in self.effective_configurations(self.read_project(bundle)).items():
            self.assertEqual(settings['ORCA_APNS_ENVIRONMENT'], 'development' if name == 'Debug' else 'production')
            self.assertEqual(settings['CODE_SIGN_ENTITLEMENTS[sdk=iphoneos*]'], '$(ORCA_PROJECT)/Push.entitlements')
            self.assertNotIn('CODE_SIGN_ENTITLEMENTS', settings, 'Simulators must not carry device push entitlements')
            self.assertIn('UserNotifications', settings['OTHER_LDFLAGS'])
        with (ROOT / 'apps/chat/Push.entitlements').open('rb') as stream:
            self.assertEqual(plistlib.load(stream)['aps-environment'], '$(ORCA_APNS_ENVIRONMENT)')
        other = self.generate('octopus')
        for settings in self.effective_configurations(self.read_project(other)).values():
            self.assertNotIn('CODE_SIGN_ENTITLEMENTS[sdk=iphoneos*]', settings)

    def test_chat_icon_catalog_is_compiled_as_a_native_resource(self):
        catalog = ROOT / 'apps/chat/Assets.xcassets'
        self.assertTrue((catalog / 'AppIcon.appiconset').is_dir())
        bundle = self.generate('chat', output=self.output / 'project with spaces')
        project = self.read_project(bundle)
        objects = project['objects']
        _, target = self.application(project)
        resource_phases = [objects[ref] for ref in target['buildPhases']
                           if objects[ref]['isa'] == 'PBXResourcesBuildPhase']
        self.assertEqual(len(resource_phases), 1)
        build_files = [objects[ref] for ref in resource_phases[0]['files']]
        self.assertTrue(all(item['isa'] == 'PBXBuildFile' for item in build_files))
        catalogs = [item for item in build_files
                    if objects[item['fileRef']].get('lastKnownFileType') == 'folder.assetcatalog']
        self.assertEqual(len(catalogs), 1)
        build_file = catalogs[0]
        reference = objects[build_file['fileRef']]
        self.assertEqual(reference['isa'], 'PBXFileReference')
        self.assertEqual(reference['sourceTree'], 'SOURCE_ROOT')
        self.assertEqual((bundle.parent / reference['path']).resolve(), catalog)
        root = objects[project['rootObject']]
        self.assertIn(build_file['fileRef'], objects[root['mainGroup']]['children'])
        for settings in self.effective_configurations(project).values():
            self.assertEqual(settings['ASSETCATALOG_COMPILER_APPICON_NAME'], 'AppIcon')
        # Generating metadata never compiles images or changes the source catalog.
        self.assertFalse((bundle / 'Assets.car').exists())

    def test_chat_privacy_manifest_is_a_native_bundle_resource(self):
        manifest = ROOT / 'apps/chat/PrivacyInfo.xcprivacy'
        with manifest.open('rb') as stream:
            privacy = plistlib.load(stream)
        self.assertIs(privacy['NSPrivacyTracking'], False)
        # The engine reads file metadata with stat(), a required-reason API.
        reasons = {item['NSPrivacyAccessedAPIType']: item['NSPrivacyAccessedAPITypeReasons']
                   for item in privacy['NSPrivacyAccessedAPITypes']}
        self.assertIn('C617.1', reasons['NSPrivacyAccessedAPICategoryFileTimestamp'])
        bundle = self.generate('chat')
        project = self.read_project(bundle)
        objects = project['objects']
        _, target = self.application(project)
        files = [objects[ref] for phase in target['buildPhases'] if objects[phase]['isa'] == 'PBXResourcesBuildPhase'
                 for ref in objects[phase]['files']]
        paths = [(bundle.parent / objects[item['fileRef']]['path']).resolve() for item in files]
        self.assertIn(manifest, paths)

    def test_launch_screens_are_bundled_for_chat_and_octopus(self):
        for app in ('chat', 'octopus'):
            with self.subTest(app=app):
                bundle = self.generate(app, output=self.output / 'project with spaces')
                project = self.read_project(bundle)
                objects = project['objects']
                _, target = self.application(project)
                resources = [objects[objects[ref]['fileRef']]
                             for phase in target['buildPhases']
                             if objects[phase]['isa'] == 'PBXResourcesBuildPhase'
                             for ref in objects[phase]['files']]
                paths = {(bundle.parent / item['path']).resolve() for item in resources}
                app_dir = ROOT / 'apps' / app
                self.assertIn(app_dir / 'LaunchScreen.storyboard', paths)
                self.assertIn(app_dir / 'Assets.xcassets', paths)
                for settings in self.effective_configurations(project).values():
                    info = self.read_info(bundle, settings)
                    self.assertEqual(info['UILaunchStoryboardName'], 'LaunchScreen')
                    self.assertNotIn('UILaunchScreen', info)
                # Every named storyboard resource must exist in the compiled catalog.
                screen = ET.parse(app_dir / 'LaunchScreen.storyboard').getroot()
                self.assertEqual(screen.get('launchScreen'), 'YES')
                for resource in screen.find('resources'):
                    kind = 'imageset' if resource.tag == 'image' else 'colorset'
                    asset = app_dir / 'Assets.xcassets' / (resource.get('name') + '.' + kind)
                    data = json.loads((asset / 'Contents.json').read_text())
                    for image in data.get('images', []):
                        self.assertTrue((asset / image['filename']).is_file())

    def test_application_without_an_app_icon_still_bundles_its_asset_catalog(self):
        fixture = Path(self.temporary.name) / 'repository'
        shutil.copytree(ROOT / 'tools/xcode', fixture / 'tools/xcode',
                        ignore=shutil.ignore_patterns('__pycache__'))
        (fixture / 'tools/ios').mkdir()
        shutil.copy2(ROOT / 'tools/ios/Makefile', fixture / 'tools/ios/Makefile')
        app = fixture / 'apps/plain'
        app.mkdir(parents=True)
        (app / 'package.lua').write_text('Name = "Plain"\n')
        # An unrelated catalog must not select an AppIcon set that does not exist.
        (app / 'Assets.xcassets/AccentColor.colorset').mkdir(parents=True)
        self.run_generator('plain', generator=fixture / 'tools/xcode/generate.py')
        project = self.read_project(app / 'plain.xcodeproj')
        _, target = self.application(project)
        objects = project['objects']
        self.assertTrue(any(objects[ref]['isa'] == 'PBXResourcesBuildPhase' for ref in target['buildPhases']))
        self.assertTrue(any(obj.get('lastKnownFileType') == 'folder.assetcatalog' for obj in objects.values()))
        for settings in self.effective_configurations(project).values():
            self.assertNotIn('ASSETCATALOG_COMPILER_APPICON_NAME', settings)
            info = self.read_info(app / 'plain.xcodeproj', settings)
            self.assertEqual(info['UILaunchScreen'], {})
            self.assertNotIn('UILaunchStoryboardName', info)

    def test_regeneration_preserves_custom_icon_settings_at_both_configuration_levels(self):
        bundle = self.generate('chat')
        project = self.read_project(bundle)
        root = project['objects'][project['rootObject']]
        _, target = self.application(project)
        setting = 'ASSETCATALOG_COMPILER_APPICON_NAME'
        for settings in self.configurations(project, root).values():
            settings[setting] = 'ProjectIcon'
        for settings in self.configurations(project, target).values():
            settings[setting] = 'UserSelectedIcon'
            settings[setting + '[sdk=iphoneos*]'] = 'DeviceIcon'
        (bundle / 'project.pbxproj').write_text('// !$*UTF8*$!\n' + openstep(project) + '\n')
        self.generate('chat')
        project = self.read_project(bundle)
        root = project['objects'][project['rootObject']]
        _, target = self.application(project)
        for settings in self.configurations(project, root).values():
            self.assertEqual(settings[setting], 'ProjectIcon')
        for settings in self.configurations(project, target).values():
            self.assertEqual(settings[setting], 'UserSelectedIcon')
            self.assertEqual(settings[setting + '[sdk=iphoneos*]'], 'DeviceIcon')

    def test_output_outside_apps_uses_relative_repository_paths_and_no_host_artifacts(self):
        bundle = self.generate()
        project = self.read_project(bundle)
        for settings in self.effective_configurations(project).values():
            repository = settings['ORCA_ROOT'].replace('$(SRCROOT)', str(bundle.parent))
            application = settings['ORCA_PROJECT'].replace('$(SRCROOT)', str(bundle.parent))
            self.assertEqual(Path(repository).resolve(), ROOT)
            self.assertEqual(Path(application).resolve(), ROOT / 'apps/chat')
        for path in bundle.rglob('*'):
            if not path.is_file():
                continue
            with self.subTest(file=str(path.relative_to(bundle))):
                text = path.read_text()
                self.assertNotRegex(text, r'(?<=["\s])/(?:Users|home|private/var)/')
                for artifact in ('build/ios/host-deps', 'build/lib/liborca', 'build/bin/orca'):
                    self.assertNotIn(artifact, text)

    def test_regeneration_preserves_custom_signing_and_shared_scheme(self):
        bundle = self.generate()
        expected = self.customize_signing(bundle)
        scheme_path = bundle / 'xcshareddata/xcschemes/chat-ios.xcscheme'
        scheme = ET.parse(scheme_path)
        launch = scheme.getroot().find('LaunchAction')
        launch.set('enableASanStackUseAfterReturn', 'YES')
        variables = ET.SubElement(launch, 'EnvironmentVariables')
        ET.SubElement(variables, 'EnvironmentVariable', key='QA_MODE', value='offline', isEnabled='YES')
        scheme.write(scheme_path, encoding='utf-8', xml_declaration=True)
        customized = scheme_path.read_bytes()
        self.generate()
        project = self.read_project(bundle)
        actual = self.configurations(project, self.application(project)[1])
        for name, settings in expected.items():
            for key, value in settings.items():
                self.assertEqual(actual[name][key], value, name + ': ' + key)
        self.assertEqual(scheme_path.read_bytes(), customized)

    def test_first_generation_and_regeneration_need_no_child_processes_or_network(self):
        bundle = self.generate('chat', '--team', 'EXISTINGTEAM', '--bundle-id', 'example.offline.chat')
        expected = self.customize_signing(bundle)
        scheme_path = bundle / 'xcshareddata/xcschemes/chat-ios.xcscheme'
        customized = scheme_path.read_bytes().replace(b'<LaunchAction ', b'<LaunchAction customFlag="YES" ')
        scheme_path.write_bytes(customized)
        # run_generator forbids every Popen/socket call, including readback on regeneration.
        self.generate()
        project = self.read_project(bundle)
        for name, settings in self.configurations(project, self.application(project)[1]).items():
            for key, value in expected[name].items():
                self.assertEqual(settings[key], value)
        self.assertEqual(scheme_path.read_bytes(), customized)

    def test_explicit_identity_overrides_preserved_settings_when_copying_project(self):
        original = self.generate()
        expected = self.customize_signing(original)
        original_bytes = (original / 'project.pbxproj').read_bytes()
        copied = self.generate('chat', '--settings-from', original, '--team', 'OVERRIDETEAM',
                               '--bundle-id', 'example.override.chat', output=self.output / 'copied')
        for settings in self.effective_configurations(self.read_project(copied)).values():
            self.assertEqual(settings['DEVELOPMENT_TEAM'], 'OVERRIDETEAM')
            self.assertEqual(settings['PRODUCT_BUNDLE_IDENTIFIER'], 'example.override.chat')
            self.assertEqual(settings['CODE_SIGN_STYLE'], 'Manual')
            self.assertEqual(settings['MARKETING_VERSION'], expected['Debug']['MARKETING_VERSION'])
        self.assertEqual((original / 'project.pbxproj').read_bytes(), original_bytes)

    def test_hyphenated_application_gets_its_own_native_target(self):
        # No bundled app has a hyphenated name, so generate one in a copied repository.
        fixture = Path(self.temporary.name) / 'hyphenated'
        shutil.copytree(ROOT / 'tools/xcode', fixture / 'tools/xcode',
                        ignore=shutil.ignore_patterns('__pycache__'))
        (fixture / 'tools/ios').mkdir()
        shutil.copy2(ROOT / 'tools/ios/Makefile', fixture / 'tools/ios/Makefile')
        app_dir = fixture / 'apps/two-words'
        app_dir.mkdir(parents=True)
        shutil.copy2(ROOT / 'apps/Example/package.lua', app_dir / 'package.lua')
        self.run_generator('two-words', generator=fixture / 'tools/xcode/generate.py')
        bundle = app_dir / 'two-words.xcodeproj'
        project = self.read_project(bundle)
        _, target = self.application(project)
        self.assertEqual(target['name'], 'two-words-ios')
        product = project['objects'][target['productReference']]
        self.assertEqual(product['path'], 'two-words.app')
        self.assertTrue((bundle / 'xcshareddata/xcschemes/two-words-ios.xcscheme').is_file())

    def test_all_generates_projects_beside_each_application_and_ignores_non_apps(self):
        fixture = Path(self.temporary.name) / 'repository'
        shutil.copytree(ROOT / 'tools/xcode', fixture / 'tools/xcode',
                        ignore=shutil.ignore_patterns('__pycache__'))
        (fixture / 'tools/ios').mkdir()
        shutil.copy2(ROOT / 'tools/ios/Makefile', fixture / 'tools/ios/Makefile')
        for app in ('chat', 'octopus'):
            app_dir = fixture / 'apps' / app
            app_dir.mkdir(parents=True)
            shutil.copy2(ROOT / 'apps' / app / 'package.lua', app_dir / 'package.lua')
        (fixture / 'apps/not-an-application').mkdir()
        self.run_generator('--all', generator=fixture / 'tools/xcode/generate.py')
        projects = {path.relative_to(fixture / 'apps').as_posix()
                    for path in (fixture / 'apps').glob('*/*.xcodeproj')}
        self.assertEqual(projects, {'chat/chat.xcodeproj', 'octopus/octopus.xcodeproj'})
        self.assertFalse((fixture / 'apps/not-an-application/not-an-application.xcodeproj').exists())

    def test_all_rejects_a_shared_output_or_bundle_identifier(self):
        for args in (('--output', self.output), ('--bundle-id', 'example.invalid.all')):
            with self.subTest(args=args):
                self.run_generator('--all', *args, success=False)
        self.assertFalse(self.output.exists())


if __name__ == '__main__':
    unittest.main()
