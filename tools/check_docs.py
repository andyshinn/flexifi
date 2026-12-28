#!/usr/bin/env python3
"""
Check the links in the documentation that point into this repository.

Both registries show README.md outside the repository, where relative links lead nowhere, so it may
only have absolute ones. Usage: python3 tools/check_docs.py
"""

import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
LINK = re.compile(r'\]\(([^)\s]+)\)')
REPOSITORY = re.compile(r'https://github\.com/andyshinn/flexifi/(?:blob|tree)/main/([^#]*)(?:#(.*))?')
REGISTRY_PAGES = ('README.md',)


def anchors(path):
    text = re.sub(r'^```.*?^```', '', path.read_text(encoding='utf-8'), flags=re.M | re.S)
    for heading in re.findall(r'^#+ (.*)$', text, re.M):
        yield re.sub(r'[^\w\- ]', '', heading.lower()).replace(' ', '-')


def main():
    names = subprocess.run(['git', 'ls-files', '*.md'], cwd=ROOT, check=True, capture_output=True,
                           text=True).stdout.split('\n')
    errors = []
    for name in filter(None, names):
        page = ROOT / name
        for link in LINK.findall(page.read_text(encoding='utf-8')):
            absolute = REPOSITORY.fullmatch(link)
            if absolute:
                target, anchor = ROOT / absolute[1], absolute[2]
            elif re.match(r'[a-z]+:', link):
                continue
            elif name in REGISTRY_PAGES:
                errors.append(f'{name}: {link} is relative, so it does not work on the registry pages')
                continue
            else:
                target, _, anchor = link.partition('#')
                target = page.parent / target if target else page
            if not target.exists():
                errors.append(f'{name}: {link} does not exist')
            elif anchor and target.suffix == '.md' and anchor not in anchors(target):
                errors.append(f'{name}: {link} has no such heading')
    if errors:
        sys.exit('\n'.join(errors))
    print('Links are good')


if __name__ == '__main__':
    main()
