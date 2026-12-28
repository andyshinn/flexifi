#!/usr/bin/env python3
"""
Check that a packed library or component holds what it needs, and nothing else.

Usage:
    python3 tools/check_package.py arduino Flexifi-2.0.0.tar.gz
    python3 tools/check_package.py idf dist/flexifi_2.0.0.tgz

The expected files come from the repository, so a new source file needs no change here.
"""

import subprocess
import sys
import tarfile
from fnmatch import fnmatch
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent

# fnmatch patterns, where "*" also matches "/".
PACKAGES = {
    'arduino': {
        'files': ('library.json', 'LICENSE', 'README.md', 'arduino/README.md', 'arduino/src/*',
                  'arduino/examples/*', 'common/flexifi/*'),
        'required': ('arduino/src/Flexifi.h', 'arduino/src/generated/web_assets.h', 'arduino/examples/basic_usage/*',
                     'common/flexifi/parameter.cpp'),
        'rewritten': (),
    },
    'idf': {
        'files': ('idf_component.yml', 'CMakeLists.txt', 'Kconfig', 'LICENSE', 'README.md', 'API.md',
                  'idf/README.md', 'idf/include/*', 'idf/src/*', 'idf/examples/*', 'common/flexifi/*',
                  'web/templates/*', 'web/css/*', 'web/js/*'),
        'required': ('Kconfig', 'API.md', 'idf/include/flexifi.hpp', 'idf/examples/basic/main/main.cpp',
                     'idf/examples/own_page/main/*', 'common/flexifi/parameter.cpp', 'web/js/portal.js'),
        # compote adds the repository and commit to the manifest.
        'rewritten': ('idf_component.yml',),
    },
}


def matches(name, patterns):
    return any(fnmatch(name, pattern) for pattern in patterns)


def main():
    if len(sys.argv) != 3 or sys.argv[1] not in PACKAGES:
        sys.exit(__doc__)
    package = PACKAGES[sys.argv[1]]
    with tarfile.open(sys.argv[2]) as archive:
        packed = {member.name.removeprefix('./'): archive.extractfile(member).read()
                  for member in archive if member.isfile()}

    tracked = subprocess.run(['git', 'ls-files', '-z'], cwd=ROOT, check=True, capture_output=True,
                             text=True).stdout.split('\0')
    expected = {name for name in tracked if name and matches(name, package['files'])}

    errors = [f'not needed: {name}' for name in sorted(packed.keys() - expected)]
    errors += [f'missing: {name}' for name in sorted(expected - packed.keys())]
    errors += [f'missing: {pattern}' for pattern in package['required']
               if not any(fnmatch(name, pattern) for name in packed)]
    errors += [f'differs from the repository: {name}' for name in sorted(expected & packed.keys())
               if not matches(name, package['rewritten']) and packed[name] != (ROOT / name).read_bytes()]
    for name in sorted(packed):
        print(f'{len(packed[name]):8} {name}')
    if errors:
        sys.exit('\n'.join(errors))
    print(f'{len(packed)} files, {sum(map(len, packed.values()))} bytes: as expected')


if __name__ == '__main__':
    main()
