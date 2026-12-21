#!/usr/bin/env python3
"""SecretBlox's update log, from i18n/changelog.txt.

    python3 i18n/make.py                    writes it all (with the translations): CHANGELOG.md, CHANGELOG.it.md and the
                                            copies built into the programs (Windows, Linux, Mac, Android)
    python3 i18n/changelog.py --notes       the release notes (GitHub), on standard output

Inside the programs the log is one text per language, in the order 1 it, 2 en, 3 ro, 4 es, 5 es-MX, 6 pt, 7 pt-BR, 8 fr,
9 fr-CA (index = language - 1): a version is a line "1.11.3 alpha  ·  21/12/2026", its points are lines starting with
"• ", and an empty line comes before the next version."""
import os, re, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
LANGS = ['it', 'en', 'ro', 'es', 'mx', 'pt', 'br', 'fr', 'ca']
BASE = {'mx': 'es', 'br': 'pt', 'ca': 'fr'}
NEED = ['it', 'en', 'ro', 'es', 'pt', 'fr']
BULLET = '\u2022 '
REPO = 'https://github.com/SecretOfEternity/SecretBlox'


def parse(path=os.path.join(ROOT, 'i18n/changelog.txt')):
    """[(version, date, [ {lang: text} ])], newest first"""
    versions, point = [], None
    for n, raw in enumerate(open(path, encoding='utf-8').read().split('\n'), 1):
        line = raw.rstrip()
        if line.startswith('#'): continue
        if not line:
            point = None
            continue
        if line.startswith('== '):
            v, _, d = line[3:].partition('|')
            if not re.match(r'^\d\d/\d\d/\d{4}$', d.strip()): raise SystemExit('changelog.txt:%d: date dd/mm/yyyy' % n)
            versions.append((v.strip(), d.strip(), []))
            point = None
            continue
        k, sep, text = line.partition(': ')
        if not sep or k not in LANGS or not versions: raise SystemExit('changelog.txt:%d: bad line: %s' % (n, line))
        if point is None:
            point = {}
            versions[-1][2].append(point)
        if k in point: raise SystemExit('changelog.txt:%d: %s twice in one point' % (n, k))
        point[k] = text.strip()
    return versions


def problems(versions):
    errors, seen = [], set()
    for v, d, points in versions:
        if v in seen: errors.append('changelog: %s twice' % v)
        seen.add(v)
        if not points: errors.append('changelog: %s has no points' % v)
        for p in points:
            for l in NEED:
                if not p.get(l): errors.append('changelog: %s: a point has no %s (%s)' % (v, l, p.get('en', '?')[:40]))
    version = ''
    for line in open(os.path.join(ROOT, 'VERSION'), encoding='utf-8'):
        if line.startswith('version='): version = line[8:].strip()
    if versions and versions[0][0] != version:
        errors.append('changelog: the newest version is %s, VERSION says %s (write its points in i18n/changelog.txt)'
                      % (versions[0][0], version))
    return errors


def text(p, lang):
    return p.get(lang) or p.get(BASE.get(lang, ''), '') or p.get('en', '')


def plain(versions, lang):
    out = []
    for i, (v, d, points) in enumerate(versions):
        if i: out.append('')
        out.append('%s  \u00b7  %s' % (v, d))
        out += [BULLET + text(p, lang) for p in points]
    return '\n'.join(out)


def markdown(versions, lang, title, other):
    out = ['# ' + title, '', other, '']
    for v, d, points in versions:
        out += ['## %s \u2014 %s' % (v, d), '']
        out += ['- ' + text(p, lang) for p in points]
        out.append('')
    return '\n'.join(out)


def notes(versions):
    v, d, points = versions[0]
    out = ['Download the file for your system: SecretBlox-Setup.exe (Windows), SecretBlox-Mac.zip (Mac), '
           'SecretBlox-Linux.zip (Linux, Sober), SecretBlox-Android.apk (Android). Instructions are on the main page. / '
           'Scarica il file per il tuo sistema; le istruzioni sono nella pagina principale.', '',
           '## What\'s new in %s' % v, '']
    out += ['- ' + text(p, 'en') for p in points]
    out += ['', '## Novit\u00e0 della %s' % v, '']
    out += ['- ' + text(p, 'it') for p in points]
    out += ['', '<details><summary><b>Every version / Tutte le versioni (%s \u2192 %s)</b></summary>' % (versions[-1][0], v),
            '']
    for lang, name in (('en', 'English'), ('it', 'Italiano')):
        out += ['### ' + name, '']
        for ver, date, pts in versions:
            out += ['**%s** \u2014 %s' % (ver, date), '']
            out += ['- ' + text(p, lang) for p in pts]
            out.append('')
    out += ['</details>', '',
            'Every version: [CHANGELOG.md](%s/blob/main/CHANGELOG.md) \u00b7 Tutte le versioni: '
            '[CHANGELOG.it.md](%s/blob/main/CHANGELOG.it.md)' % (REPO, REPO), '']
    return '\n'.join(out)


HEAD = 'Written by i18n/make.py from i18n/changelog.txt: do not edit, edit changelog.txt and run make.py.'
WIN_RO = str.maketrans('\u0219\u021b\u0218\u021a', '\u015f\u0163\u015e\u0162')   # Comic Sans: the cedilla letters only


def c_lit(s, wide):
    s = s.replace('\\', '\\\\').replace('"', '\\"')
    lines = s.split('\n')
    pre = 'L"' if wide else '"'
    return '\n'.join('        ' + pre + l + ('\\n' if i < len(lines) - 1 else '') + '"' for i, l in enumerate(lines))


def c_file(versions, wide):
    t = 'WCHAR' if wide else 'char'
    out = ['// ' + HEAD,
           '// The update log, one text per language: it, en, ro, es, es-MX, pt, pt-BR, fr, fr-CA (index = language - 1).',
           'static const %s* const kChangelog[9] = {' % t]
    for l in LANGS:
        s = plain(versions, l)
        if wide and l == 'ro': s = s.translate(WIN_RO)
        out.append('    // ' + l)
        out.append(c_lit(s, wide) + ',')
    out.append('};')
    return '\n'.join(out) + '\n'


def swift_file(versions):
    def lit(s): return '"' + s.replace('\\', '\\\\').replace('"', '\\"').replace('\n', '\\n') + '"'
    out = ['// ' + HEAD,
           '// The update log, one text per language: it, en, ro, es, es-MX, pt, pt-BR, fr, fr-CA (the order of langCodes).',
           'let changelogText: [String] = [']
    out += ['    ' + lit(plain(versions, l)) + ',' for l in LANGS]
    out.append(']')
    return '\n'.join(out) + '\n'


def java_file(versions):
    def lit(s): return '"' + s.replace('\\', '\\\\').replace('"', '\\"').replace('\n', '\\n') + '"'
    out = ['// ' + HEAD,
           '// The update log, one text per language: it, en, ro, es, es-MX, pt, pt-BR, fr, fr-CA (index = lang - 1).',
           'package io.github.secretofeternity.secretblox;', '', 'final class Changelog {',
           '    static final String[] TEXT = {']
    out += ['        ' + lit(plain(versions, l)) + ',' for l in LANGS]
    out += ['    };', '}']
    return '\n'.join(out) + '\n'


def files(versions=None):
    versions = versions or parse()
    return {
        'CHANGELOG.md': markdown(versions, 'en', 'SecretBlox: update log',
                                 'Every version, newest first. In Italian: [CHANGELOG.it.md](CHANGELOG.it.md). The same log '
                                 'is inside SecretBlox ("What\'s new"), in every language of the program.'),
        'CHANGELOG.it.md': markdown(versions, 'it', 'SecretBlox: cronologia degli aggiornamenti',
                                    'Tutte le versioni, dalla pi\u00f9 nuova. In inglese: [CHANGELOG.md](CHANGELOG.md). La '
                                    'stessa cronologia \u00e8 dentro SecretBlox ("Novit\u00e0"), in ogni lingua del programma.'),
        'windows/changelog.inc': c_file(versions, True),
        'linux/sorgente/changelog.inc': c_file(versions, False),
        'mac/changelog.swift': swift_file(versions),
        'android/src/io/github/secretofeternity/secretblox/Changelog.java': java_file(versions),
    }


if __name__ == '__main__':
    vs = parse()
    errs = problems(vs)
    for e in errs: print(e, file=sys.stderr)
    if errs: sys.exit(1)
    if '--notes' in sys.argv: sys.stdout.write(notes(vs))
    else: print('%d versions, %d points' % (len(vs), sum(len(p) for v, d, p in vs)))
