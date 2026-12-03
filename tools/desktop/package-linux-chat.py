#!/usr/bin/env python3
"""Stage a portable Linux Orca Chat distribution from an existing ORCA build."""

import argparse
import importlib.util
from pathlib import Path
import shutil


ROOT = Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location('ios_bundle', ROOT / 'tools/ios/bundle.py')
ios_bundle = importlib.util.module_from_spec(spec)
spec.loader.exec_module(ios_bundle)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output', type=Path, help='New directory for the portable application')
    args = parser.parse_args()
    output = args.output.resolve()
    output.mkdir(parents=True)
    runtime = output / 'build'
    (runtime / 'bin').mkdir(parents=True)
    (runtime / 'lib').mkdir()
    shutil.copy2(ROOT / 'build/bin/orca', runtime / 'bin')
    for name in ('liborca.so', 'liblua5.4.so', 'libplatform.so'):
        shutil.copy2(ROOT / 'build/lib' / name, runtime / 'lib')
    shutil.copytree(ROOT / 'build/lib/liborca', runtime / 'lib/liborca')
    shutil.copytree(ROOT / 'build/share', runtime / 'share', ignore=ios_bundle.resource_filter)
    ios_bundle.copy_project(ROOT / 'apps/chat', output / 'apps/chat')
    for name in ('LICENSE', 'THIRD_PARTY_NOTICES.md'):
        shutil.copy2(ROOT / name, output)
    shutil.copy2(ROOT / 'tools/desktop/orca-chat', output)
    (output / 'orca-chat').chmod(0o755)
    shutil.copy2(ROOT / 'tools/desktop/README-linux.md', output / 'README.md')


if __name__ == '__main__':
    main()
