#!/usr/bin/env python3
"""Refreshes the files carried by patches/nb-installer.py from the repository (run after a change of them):

    python3 tools/make_nb_installer_patch.py
"""
import base64
import os
import re
import zlib

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PATCH = os.path.join(ROOT, 'patches', 'nb-installer.py')
APP = 'android/java/org/opengothic/app/'
SOURCES = {
    'NbInstaller.java': APP + 'NbInstaller.java',
    'Lzma1Decoder.java': APP + 'Lzma1Decoder.java',
    'NbInstallService.java': APP + 'NbInstallService.java',
    'NbInstallUi.java': APP + 'NbInstallUi.java',
    'tools/nb_unpack.py': 'tools/nb_unpack.py',
    'docs/NB_INSTALLER.md': 'docs/NB_INSTALLER.md',
}

lines = ['FILES = {']
for name, path in SOURCES.items():
    with open(os.path.join(ROOT, path), 'rb') as f:
        b = base64.b64encode(zlib.compress(f.read(), 9)).decode()
    chunks = '\n'.join('        %r' % b[i:i + 100] for i in range(0, len(b), 100))
    lines.append('    %r: (\n%s\n    ),' % (name, chunks))
lines.append('}')

with open(PATCH, encoding='utf-8') as f:
    text = f.read()
text, n = re.subn(r'^FILES = \{\n.*?^\}\n', lambda m: '\n'.join(lines) + '\n', text, count=1, flags=re.S | re.M)
if n != 1:
    raise SystemExit('FILES block not found in ' + PATCH)
with open(PATCH, 'w', encoding='utf-8', newline='\n') as f:
    f.write(text)
print('updated', os.path.relpath(PATCH, ROOT))
