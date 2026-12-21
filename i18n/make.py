#!/usr/bin/env python3
"""Writes the translation tables from i18n/strings.txt and checks them.

    python3 i18n/make.py          write windows/lang.inc, linux/sorgente/lang.inc, mac/lang.swift, windows/lang.nsh, the
                                  Android Lang.java, and the update log (i18n/changelog.txt -> CHANGELOG.md, ...)
    python3 i18n/make.py --check  only check (CI): every text in the code is translated, %d / %s match, files current

strings.txt: one block per text, separated by an empty line. "en:" is the English text exactly as in the code (escapes
such as \\n kept), then ro (Romanian), es (Spanish, Spain), pt (Portuguese, Portugal), fr (French, France), and only
where they differ: mx (Spanish, Mexico), br (Portuguese, Brazil), ca (French, Canada). Blocks starting with "nsis:"
are the installer's texts (NSIS escapes), named like its LangStrings."""
import os, re, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import extract
import changelog

ROOT = extract.ROOT
COLS = ['ro', 'es', 'mx', 'pt', 'br', 'fr', 'ca']          # table columns after English
BASE = {'mx': 'es', 'br': 'pt', 'ca': 'fr'}                 # an empty variant means: same as its base
FULL = ['ro', 'es', 'pt', 'fr']
SAME = re.compile(r'^[0-9x ]*$|^(DirectX 11|Vulkan|OpenGL|Anti-aliasing|FPS|Ping)$')   # nothing to translate
FMT = re.compile(r'%[-+ #0]*\d*(?:\.\d+)?(?:hh|h|ll|l|hs|ls)?[sdifuxXcgp%]|%@')

def parse(path):
    texts, nsis, block = {}, {}, {}
    def flush():
        if not block: return
        if 'nsis' in block: nsis[block['nsis']] = block
        elif 'en' in block: texts[block['en']] = block
    for raw in open(path, encoding='utf-8').read().split('\n'):
        if raw.startswith('#'): continue
        if not raw.strip():
            flush(); block = {}; continue
        k, _, v = raw.partition(': ')
        if k not in ['en', 'nsis'] + COLS + ['it', 'en_nsis']: raise SystemExit('strings.txt: bad line: ' + raw)
        if k in block: raise SystemExit('strings.txt: %s twice in the block of %r' % (k, block.get('en') or block.get('nsis')))
        if len(v) >= 2 and v[0] == '|' and v[-1] == '|': v = v[1:-1]   # leading / trailing spaces kept
        block[k] = v
    flush()
    return texts, nsis

def value(block, col):
    v = block.get(col)
    if v is None and col in BASE: v = block.get(BASE[col])
    return v

def check(texts, nsis):
    errors = []
    used = {}
    for src, pairs in extract.all_pairs().items():
        if src == 'installer': continue   # its own blocks (nsis:)
        for en, it in pairs:
            used.setdefault(en, set()).add(src)
    for en, srcs in used.items():
        if SAME.match(en): continue
        b = texts.get(en)
        if not b:
            errors.append('not translated (%s): %s' % (','.join(sorted(srcs)), en)); continue
        for c in FULL:
            if not b.get(c): errors.append('missing %s: %s' % (c, en))
    for en, b in texts.items():
        if en not in used: errors.append('not used in the code any more: ' + en)
        want = FMT.findall(en)
        for c in COLS:
            v = b.get(c)
            if v is not None and FMT.findall(v) != want:
                errors.append('%s: %s %s, English has %s: %s' % (c, v, FMT.findall(v), want, en))
            if v is not None and v.count('\\n') != en.count('\\n') and '\\n' in en:
                errors.append('%s: line breaks differ: %s' % (c, en))
    return errors

def only(texts, keys):
    return {k: v for k, v in texts.items() if k in keys}

WIN_RO = str.maketrans('șțȘȚ', 'şţŞŢ')   # Comic Sans on Windows has the older cedilla letters only

def c_table(texts, wide):
    q = 'L"' if wide else '"'
    t = 'WCHAR' if wide else 'char'
    out = ['// Written by i18n/make.py from i18n/strings.txt: do not edit, edit strings.txt and run make.py.',
           '// Columns: English (the key), ro, es, es-MX, pt, pt-BR, fr, fr-CA. nullptr in a variant: same as es / pt / fr.',
           'static const %s* const kTrText[][8] = {' % t]
    for en in sorted(texts):
        b = texts[en]
        cells = [q + en + '"'] + [q + (b[c].translate(WIN_RO) if wide else b[c]) + '"' if b.get(c) is not None else 'nullptr'
                                  for c in COLS]
        out.append('    {' + ', '.join(cells) + '},')
    out.append('};')
    return '\n'.join(out) + '\n'

def swift_table(texts):
    def lit(s): return '"' + s.replace('\\"', '\u0001').replace('"', '\\"').replace('\u0001', '\\"') + '"'
    out = ['// Written by i18n/make.py from i18n/strings.txt: do not edit, edit strings.txt and run make.py.',
           '// Each English text (the key): ro, es, es-MX, pt, pt-BR, fr, fr-CA (nil in a variant: same as es / pt / fr).',
           'let trText: [String: [String?]] = {',
           '    var d = [String: [String?]]()']
    for en in sorted(texts):
        b = texts[en]
        out.append('    d[%s] = [%s]' % (lit(en), ', '.join(lit(b[c]) if b.get(c) is not None else 'nil' for c in COLS)))
    out += ['    return d', '}()']
    return '\n'.join(out) + '\n'

def java_table(texts):
    out = ['// Written by i18n/make.py from i18n/strings.txt: do not edit, edit strings.txt and run make.py.',
           '// Each English text (the key): ro, es, es-MX, pt, pt-BR, fr, fr-CA (null in a variant: same as es / pt / fr).',
           'package io.github.secretofeternity.secretblox;', '', 'final class Lang {',
           '    static final java.util.HashMap<String, String[]> T = new java.util.HashMap<String, String[]>();',
           '    private static void put(String en, String... v) { T.put(en, v); }',
           '    static {']
    for en in sorted(texts):
        b = texts[en]
        cells = ['"' + en + '"'] + ['"' + b[c] + '"' if b.get(c) is not None else 'null' for c in COLS]
        out.append('        put(' + ', '.join(cells) + ');')
    out += ['    }', '}']
    return '\n'.join(out) + '\n'

NSIS_LANGS = [('ROMANIAN', 'ro'), ('SPANISH', 'es'), ('SPANISHINTERNATIONAL', 'mx'), ('PORTUGUESE', 'pt'),
              ('PORTUGUESEBR', 'br'), ('FRENCH', 'fr')]
def nsis_table(nsis):
    out = ['; Written by i18n/make.py from i18n/strings.txt: do not edit, edit strings.txt and run make.py.']
    for name in sorted(nsis):
        for lang, col in NSIS_LANGS:
            v = value(nsis[name], col)
            if v is None: raise SystemExit('installer text %s has no %s' % (name, col))
            out.append('LangString %s ${LANG_%s} "%s"' % (name, lang, v.translate(WIN_RO)))
    return '\n'.join(out) + '\n'

def main():
    texts, nsis = parse(os.path.join(ROOT, 'i18n/strings.txt'))
    errors = check(texts, nsis)
    keys = {src: set(en for en, it in pairs) for src, pairs in extract.all_pairs().items()}
    files = {
        'windows/lang.inc': c_table(only(texts, keys['windows']), True),
        'linux/sorgente/lang.inc': c_table(only(texts, keys['linux']), False),
        'mac/lang.swift': swift_table(only(texts, keys['mac'])),
        'windows/lang.nsh': nsis_table(nsis),
        'android/src/io/github/secretofeternity/secretblox/Lang.java': java_table(only(texts, keys['android'])),
    }
    versions = changelog.parse()   # the update log (i18n/changelog.txt)
    errors += changelog.problems(versions)
    files.update(changelog.files(versions))
    if '--check' in sys.argv:
        for f, content in files.items():
            p = os.path.join(ROOT, f)
            if not os.path.exists(p) or open(p, encoding='utf-8').read() != content:
                errors.append('%s is not up to date: run python3 i18n/make.py' % f)
    else:
        for f, content in files.items():
            open(os.path.join(ROOT, f), 'w', encoding='utf-8').write(content)
    for e in errors: print('TRANSLATION:', e)
    print('%d texts, %d installer texts, %d versions in the update log, %d problems'
          % (len(texts), len(nsis), len(versions), len(errors)))
    sys.exit(1 if errors else 0)

if __name__ == '__main__':
    main()
