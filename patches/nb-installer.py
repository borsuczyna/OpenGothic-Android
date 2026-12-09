#!/usr/bin/env python3
"""
Unpacker of the New Balance installer (NewBalanceMod.exe + *.bin) for an OpenGothic Android launcher.

A self-contained patch: it carries every file inside and needs neither git nor the files of the original commit.
Run it in the folder of the project (or give the folder):

    python3 nb-installer.py                 # in the project folder
    python3 nb-installer.py path/to/project
    python3 nb-installer.py --dry-run       # only tells what it would do

What it does:
  * adds NbInstaller.java, Lzma1Decoder.java, NbInstallService.java, NbInstallUi.java next to LauncherActivity.java
    (the package is taken from LauncherActivity.java, so a fork with another package works too);
  * adds tools/nb_unpack.py (the unpacker for a PC) and docs/NB_INSTALLER.md;
  * AndroidManifest.xml: the service NbInstallService and the permissions it needs, when missing;
  * LauncherActivity.java: three hooks - the item "Unpack the installer (.exe)" in the menu of a card (only the
    New Balance card when the launcher has one), its click, and NbInstallUi.onResume(this) in onResume().
Running it again changes nothing. Files that exist with other content are replaced only with --force.
Python 3.6+, standard library only.
"""
import argparse
import base64
import os
import re
import sys
import zlib

FILES = {
    'NbInstaller.java': (
        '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'
    ),
    'Lzma1Decoder.java': (
        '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'
        'Hnmqfn+lb7oOgsqzgzjvx297/wMrilrc'
    ),
    'NbInstallService.java': (
        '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'
    ),
    'NbInstallUi.java': (
        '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'
        'NL8+uD74X0Vzx/M='
    ),
    'tools/nb_unpack.py': (
        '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'
        'NsVp'
    ),
    'docs/NB_INSTALLER.md': (
        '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'
    ),
}

JAVA_FILES = ['NbInstaller.java', 'Lzma1Decoder.java', 'NbInstallService.java', 'NbInstallUi.java']
OTHER_FILES = ['tools/nb_unpack.py', 'docs/NB_INSTALLER.md']

PERMISSIONS = [
    'android.permission.FOREGROUND_SERVICE',
    'android.permission.FOREGROUND_SERVICE_DATA_SYNC',
    'android.permission.POST_NOTIFICATIONS',
    'android.permission.WAKE_LOCK',
    'android.permission.MANAGE_EXTERNAL_STORAGE',
]

log_lines = []


def say(msg):
    log_lines.append(msg)
    print(msg)


def content(name):
    return zlib.decompress(base64.b64decode(FILES[name])).decode('utf-8')


def read(path):
    with open(path, encoding='utf-8') as f:
        return f.read()


def write(path, text, args, what):
    if os.path.isfile(path):
        old = read(path)
        if old == text:
            say('  = %s (already up to date)' % what)
            return
        if not args.force and what not in ('AndroidManifest.xml', 'LauncherActivity.java'):
            say('  ! %s exists with other content - kept (use --force to replace)' % what)
            return
    say(('  + ' if not os.path.isfile(path) else '  * ') + what)
    if args.dry_run:
        return
    d = os.path.dirname(path)
    if d and not os.path.isdir(d):
        os.makedirs(d)
    with open(path, 'w', encoding='utf-8', newline='\n') as f:
        f.write(text)


def find_file(root, name, prefer=None):
    found = []
    for dirpath, dirnames, filenames in os.walk(root):
        dirnames[:] = [d for d in dirnames if d not in ('.git', 'build', 'lib', 'node_modules', '.gradle')]
        if name in filenames:
            found.append(os.path.join(dirpath, name))
    if prefer:
        for f in found:
            if prefer in f.replace('\\', '/'):
                return f
    return found[0] if found else None


# ---- manifest -------------------------------------------------------------------------

def patch_manifest(text, package):
    changed = []
    if 'NbInstallService' not in text:
        m = re.search(r'\n([ \t]*)</application>', text)
        if not m:
            raise ValueError('no </application> in AndroidManifest.xml')
        ind = m.group(1) + '    '
        block = ('\n%s<!-- The installer of New Balance (NewBalanceMod.exe + *.bin) unpacked on the phone (NbInstaller.java) -->\n'
                 '%s<service android:name="%s.NbInstallService" android:exported="false"\n'
                 '%s    android:foregroundServiceType="dataSync" />' % (ind, ind, package, ind))
        text = text[:m.start()] + block + text[m.start():]
        changed.append('service NbInstallService')
    missing = [p for p in PERMISSIONS if '"%s"' % p not in text]
    storage = []
    if '"android.permission.READ_EXTERNAL_STORAGE"' not in text:
        storage.append('<uses-permission android:name="android.permission.READ_EXTERNAL_STORAGE" android:maxSdkVersion="29" />')
    if '"android.permission.WRITE_EXTERNAL_STORAGE"' not in text:
        storage.append('<uses-permission android:name="android.permission.WRITE_EXTERNAL_STORAGE" android:maxSdkVersion="29" />')
    if missing or storage:
        m = re.search(r'<manifest\b[^>]*>', text)
        if not m:
            raise ValueError('no <manifest> in AndroidManifest.xml')
        lines = ['<uses-permission android:name="%s" />' % p for p in missing] + storage
        text = text[:m.end()] + ''.join('\n    ' + l for l in lines) + text[m.end():]
        changed.append('permissions: ' + ', '.join(p.split('.')[-1] for p in missing)
                       + (', storage' if storage else ''))
    return text, changed


# ---- launcher -------------------------------------------------------------------------

def enclosing_int_param(text, pos):
    """The name of an int parameter of the method that contains pos (e.g. 'game' of cardMenu(int game, ...))."""
    head = text[:pos]
    ms = list(re.finditer(r'\n[ \t]*(?:private|public|protected|static|final|\s)*void\s+\w+\s*\(([^)]*)\)\s*\{', head))
    if not ms:
        return None
    m = re.search(r'\bint\s+(\w+)', ms[-1].group(1))
    return m.group(1) if m else None


def patch_launcher(text):
    """Returns (text, changes, manual) - manual lists what has to be done by hand."""
    changes, manual = [], []
    if 'NbInstallUi' in text:
        return text, changes, manual
    if 'confirmNbInstall' in text or 'NbInstallService' in text:
        manual.append('LauncherActivity.java already has an older version of the New Balance installer (pickExe/confirmNbInstall); '
                      'it keeps working, the hooks of NbInstallUi were not added')
        return text, changes, manual

    # 1. the menu of a card: the PopupMenu whose listener is set with a lambda
    ms = list(re.finditer(r'([ \t]*)(\w+)\.setOnMenuItemClickListener\(\s*\(?\s*(\w+)\s*\)?\s*->\s*\{', text))
    if ms:
        pick = ms[0]
        for m in ms:
            if re.search(r'void\s+cardMenu\s*\(', text[:m.start()][-3000:]):
                pick = m
                break
        ind, var, item = pick.group(1), pick.group(2), pick.group(3)
        param = enclosing_int_param(text, pick.start())
        cond = 'true'
        if param and re.search(r'static\s+final\s+int\s+NB\s*=', text):
            cond = '%s == NB' % param
        elif param and '"NewBalance"' in text and re.search(r'GAMES\s*\[[^\]]+\]\s*\.folder', text):
            cond = '"NewBalance".equals(GAMES[%s].folder)' % param
        before = '%sNbInstallUi.addMenu(%s.getMenu(), %s);   // New Balance installer\n' % (ind, var, cond)
        inside = '\n%s    if (NbInstallUi.onMenu(this, %s))   // New Balance installer\n%s        return true;' % (ind, item, ind)
        text = text[:pick.start()] + before + text[pick.start():pick.end()] + inside + text[pick.end():]
        changes.append('menu item in %s (%s)' % ('cardMenu' if 'cardMenu' in text else 'the card menu',
                                                  'New Balance card only' if cond != 'true' else 'every card'))
    else:
        manual.append('no PopupMenu with setOnMenuItemClickListener(item -> {...}) found: add by hand\n'
                      '      NbInstallUi.addMenu(popup.getMenu(), true);  and in the listener\n'
                      '      if (NbInstallUi.onMenu(this, item)) return true;')

    # 2. onResume
    m = re.search(r'super\.onResume\(\);', text)
    if m:
        line_start = text.rfind('\n', 0, m.start()) + 1
        ind = re.match(r'[ \t]*', text[line_start:]).group(0)
        text = text[:m.end()] + '\n%sNbInstallUi.onResume(this);   // New Balance installer' % ind + text[m.end():]
        changes.append('NbInstallUi.onResume(this) in onResume()')
    else:
        end = text.rstrip().rfind('}')
        method = ('\n    @Override\n    protected void onResume() {\n        super.onResume();\n'
                  '        NbInstallUi.onResume(this);   // New Balance installer\n    }\n')
        text = text[:end] + method + text[end:]
        changes.append('new onResume() with NbInstallUi.onResume(this)')
    return text, changes, manual


def main():
    ap = argparse.ArgumentParser(description='Unpacker of the New Balance installer for the launcher')
    ap.add_argument('project', nargs='?', default='.', help='folder of the project (default: current)')
    ap.add_argument('--dry-run', action='store_true', help='only tell what would change')
    ap.add_argument('--force', action='store_true', help='replace files of the installer that exist with other content')
    args = ap.parse_args()
    root = os.path.abspath(args.project)

    launcher = find_file(root, 'LauncherActivity.java', 'android/java/')
    if not launcher:
        print('error: LauncherActivity.java not found under %s - is this the OpenGothic Android project?' % root)
        return 2
    ltext = read(launcher)
    m = re.search(r'^\s*package\s+([\w.]+)\s*;', ltext, re.M)
    package = m.group(1) if m else 'org.opengothic.app'
    jdir = os.path.dirname(launcher)
    print('Project : %s' % root)
    print('Launcher: %s (package %s)%s' % (os.path.relpath(launcher, root), package, '  [dry run]' if args.dry_run else ''))

    print('\nNew files:')
    for name in JAVA_FILES:
        text = content(name)
        if package != 'org.opengothic.app':
            text = text.replace('package org.opengothic.app;', 'package %s;' % package, 1)
        write(os.path.join(jdir, name), text, args, os.path.relpath(os.path.join(jdir, name), root))
    for name in OTHER_FILES:
        write(os.path.join(root, name), content(name), args, name)

    manual = []
    print('\nAndroidManifest.xml:')
    manifest = find_file(root, 'AndroidManifest.xml', 'android/AndroidManifest.xml')
    if not manifest:
        manual.append('AndroidManifest.xml not found: add <service android:name="%s.NbInstallService" '
                      'android:exported="false" android:foregroundServiceType="dataSync" />' % package)
        print('  ! not found')
    else:
        try:
            mtext, ch = patch_manifest(read(manifest), package)
            if ch:
                for c in ch:
                    say('  * ' + c)
                if not args.dry_run:
                    with open(manifest, 'w', encoding='utf-8', newline='\n') as f:
                        f.write(mtext)
            else:
                say('  = already has the service and the permissions')
        except ValueError as e:
            manual.append(str(e))
            print('  ! %s' % e)

    print('\nLauncherActivity.java:')
    ntext, ch, man = patch_launcher(ltext)
    manual += man
    if ch:
        for c in ch:
            say('  * ' + c)
        if not args.dry_run:
            with open(launcher, 'w', encoding='utf-8', newline='\n') as f:
                f.write(ntext)
    elif not man:
        say('  = hooks already there')

    if manual:
        print('\nTo do by hand:')
        for x in manual:
            print('  - ' + x)
    print('\n%s. Build the APK as usual; the option is in the menu (three dots) of the card.'
          % ('Nothing written (dry run)' if args.dry_run else 'Done'))
    return 1 if manual else 0


if __name__ == '__main__':
    sys.exit(main())
