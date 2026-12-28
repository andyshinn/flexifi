#!/usr/bin/env python3
"""
Check that every file that names the version agrees, or set a new version in all of them.

Usage:
    python3 tools/check_release.py                       # CI: the files agree with each other
    python3 tools/check_release.py --tag 2.0.0           # release: and with the tag
    python3 tools/check_release.py --tag 2.0.0 --notes notes.md   # and write that version's notes
    python3 tools/check_release.py --set 2.0.1           # before a release
"""

import argparse
import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent

# Both registries accept this: PlatformIO allows only lowercase letters, digits, dots and dashes.
NUMBER = r'(?:0|[1-9]\d*)'
VERSION = re.compile(rf'{NUMBER}\.{NUMBER}\.{NUMBER}(?:-[a-z]+\.{NUMBER})?')

LIBRARY = 'library.json'
COMPONENTS = ('idf_component.yml', 'idf/local/flexifi/idf_component.yml')
COMPONENT_VERSION = re.compile(r'^(version: ")([^"]*)(")$', re.M)
LIBRARY_VERSION = re.compile(r'^(    "version": ")([^"]*)(",)$', re.M)
# "^2.0.0" does not match 2.0.0-rc.1, so the examples must always ask for the version they ship with.
EXAMPLE_VERSION = re.compile(r'^(  andyshinn/flexifi:\n    version: "\^)([^"]*)(")$', re.M)
# A path to the repository itself only works in a checkout named flexifi.
EXAMPLE_PATH = re.compile(r'^    override_path: "?\.\./\.\./\.\./local/flexifi/?"?$', re.M)


def example_manifests():
    return [f'{path.relative_to(ROOT).as_posix()}/main/idf_component.yml'
            for path in sorted((ROOT / 'idf/examples').iterdir()) if (path / 'main').is_dir()]


def version_lines():
    """Every (file, pattern) that holds the version."""
    yield LIBRARY, LIBRARY_VERSION
    for name in COMPONENTS:
        yield name, COMPONENT_VERSION
    for name in example_manifests():
        yield name, EXAMPLE_VERSION


def release_notes(version):
    """The text under "## <version> - <date>". A pre-release may use the notes of its release."""
    text = (ROOT / 'RELEASE_NOTES.md').read_text(encoding='utf-8')
    for name in (version, version.split('-')[0]):
        match = re.search(rf'^## {re.escape(name)} - \d{{4}}-\d\d-\d\d\n(.*?)(?=^## |\Z)', text, re.M | re.S)
        if match:
            return re.sub(r'\n---\s*\Z', '\n', match[1]).strip()
    return None


def set_version(version):
    for name, pattern in version_lines():
        path = ROOT / name
        text, count = pattern.subn(rf'\g<1>{version}\g<3>', path.read_text(encoding='utf-8'))
        if count != 1:
            sys.exit(f'{name}: no version line to change')
        path.write_text(text, encoding='utf-8')


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--tag', help='the version must be this')
    parser.add_argument('--notes', type=Path, help='write the notes of this version here')
    parser.add_argument('--set', metavar='VERSION', help='change the version first')
    args = parser.parse_args()

    for value in (args.tag, args.set):
        if value is not None and not VERSION.fullmatch(value):
            sys.exit(f'"{value}" is not a version such as 2.0.0 or 2.0.0-rc.1')
    if args.set:
        set_version(args.set)

    version = args.tag or json.loads((ROOT / LIBRARY).read_text(encoding='utf-8'))['version']
    errors = []
    if not VERSION.fullmatch(version):
        errors.append(f'{LIBRARY}: "{version}" is not a version such as 2.0.0 or 2.0.0-rc.1')
    for name, pattern in version_lines():
        path = ROOT / name
        found = pattern.search(path.read_text(encoding='utf-8')) if path.is_file() else None
        if not found:
            errors.append(f'{name}: no version found')
        elif found[2] != version:
            errors.append(f'{name}: has {found[2]}, not {version}')
    for name in example_manifests():
        path = ROOT / name
        if path.is_file() and not EXAMPLE_PATH.search(path.read_text(encoding='utf-8')):
            errors.append(f'{name}: needs "override_path: ../../../local/flexifi"')
    notes = release_notes(version)
    if not notes:
        errors.append(f'RELEASE_NOTES.md: no text under a heading "## {version} - YYYY-MM-DD"')
    if errors:
        sys.exit('\n'.join(errors))
    if args.notes:
        args.notes.write_text(notes + '\n', encoding='utf-8')
    print(f'Version {version}: manifests and release notes agree')


if __name__ == '__main__':
    main()
