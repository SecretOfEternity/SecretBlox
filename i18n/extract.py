#!/usr/bin/env python3
"""Finds every text SecretBlox shows (the Italian / English pairs in the code) so it can be translated.

The English text is the key: Windows and Linux call TR(italian, english), the Mac calls T(italian, english), and at
run time a language other than Italian or English looks the English text up in the table that make.py writes from
strings.txt."""
import re, sys, os

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')

def c_literals(text, pos):
    """Reads one argument made of adjacent string literals (L"..." "...") starting at pos.
    Returns (value with escapes kept as in the source, new pos) or (None, pos) if the argument is not literals."""
    out, i, found = '', pos, False
    while True:
        m = re.compile(r'\s*(?://[^\n]*\n\s*)*L?"').match(text, i)
        if not m: break
        i = m.end()
        start = i
        while text[i] != '"':
            i += 2 if text[i] == '\\' else 1
        out += text[start:i]
        i += 1
        found = True
    return (out, i) if found else (None, pos)

def pairs_c(path, fn='TR'):
    text = open(path, encoding='utf-8').read()
    res = []
    for m in re.finditer(r'\b%s\(' % fn, text):
        it, p = c_literals(text, m.end())
        if it is None: continue
        m2 = re.compile(r'\s*,').match(text, p)
        if not m2: continue
        en, p = c_literals(text, m2.end())
        if en is None: continue
        res.append((en, it))
    return res

def pairs_tables(path):
    """Tables of Italian / English texts used through TR(row.it, row.en) or a language switch."""
    text = open(path, encoding='utf-8').read()
    res = []
    m = re.search(r'kOptRows\[\d+\] = \{(.*?)\n\};', text, re.S)
    if m:
        for row in re.finditer(r'\{L"([^"]*)", L"([^"]*)", \d+, \{([^}]*)\},\s*\{([^}]*)\}\}', m.group(1)):
            res.append((row.group(2), row.group(1)))
            its = re.findall(r'L"([^"]*)"', row.group(3)); ens = re.findall(r'L"([^"]*)"', row.group(4))
            res += list(zip(ens, its))
    m = re.search(r'ProfileName\(int p\) \{\s*static const W?C?H?A?R?\*? ?(?:char)?\*? ?it\[5\] = \{([^}]*)\};\s*static const [^=]*en\[5\] = \{([^}]*)\};', text)
    if m:
        its = re.findall(r'"([^"]*)"', m.group(1)); ens = re.findall(r'"([^"]*)"', m.group(2))
        res += list(zip(ens, its))
    return res

def swift_literals(text, pos):
    """One argument made of string literals joined with + (escapes kept), like c_literals."""
    out, i, found = '', pos, False
    while True:
        m = re.compile(r'\s*(?:\+\s*)?"' if found else r'\s*"').match(text, i)
        if not m: break
        i = m.end()
        start = i
        while text[i] != '"':
            i += 2 if text[i] == '\\' else 1
        out += text[start:i]
        i += 1
        found = True
    return (out, i) if found else (None, pos)

def pairs_gui_rows(path):
    """The Linux window's table of choices: {"it", "en", "key", {{"it", "en"}, ...}}"""
    text = open(path, encoding='utf-8').read()
    m = re.search(r'std::vector<OptRow> optRows\(\) const \{(.*?)\n    \}', text, re.S)
    if not m: return []
    return [(en, it) for it, en in re.findall(r'\{"([^"]*)", "([^"]*)"', m.group(1))]

def pairs_swift(path):
    text = open(path, encoding='utf-8').read()
    res = []
    for m in re.finditer(r'\bT\(', text):
        it, p = swift_literals(text, m.end())
        if it is None: continue
        m2 = re.compile(r'\s*,').match(text, p)
        if not m2: continue
        en, p = swift_literals(text, m2.end())
        if en is None: continue
        res.append((en, it))
    return res

def pairs_java(path):
    """T("italian" + "...", "english" + "...") in the Android app (Java joins literals with +, like Swift)"""
    return pairs_swift(path)

def pairs_nsis(path):
    text = open(path, encoding='utf-8').read()
    en = dict(re.findall(r'LangString (\w+) \$\{LANG_ENGLISH\} "([^"]*)"', text))
    it = dict(re.findall(r'LangString (\w+) \$\{LANG_ITALIAN\} "([^"]*)"', text))
    return [(en[k], it.get(k, '')) for k in en]

def all_pairs():
    srcs = {
        'windows': pairs_c(os.path.join(ROOT, 'windows/SecretBlox.cpp')) + pairs_tables(os.path.join(ROOT, 'windows/SecretBlox.cpp')),
        'linux': pairs_c(os.path.join(ROOT, 'linux/sorgente/secretblox.cpp')) + pairs_tables(os.path.join(ROOT, 'linux/sorgente/secretblox.cpp'))
                 + pairs_c(os.path.join(ROOT, 'linux/sorgente/gui.cpp')) + pairs_c(os.path.join(ROOT, 'linux/sorgente/gui.cpp'), 'QT') + pairs_gui_rows(os.path.join(ROOT, 'linux/sorgente/gui.cpp')),
        'mac': pairs_swift(os.path.join(ROOT, 'mac/main.swift')) + pairs_swift(os.path.join(ROOT, 'mac/window.swift')),
        'installer': pairs_nsis(os.path.join(ROOT, 'windows/installer.nsi')),
        'android': pairs_java(os.path.join(ROOT, 'android/src/io/github/secretofeternity/secretblox/MainActivity.java')),
    }
    return srcs

if __name__ == '__main__':
    seen = {}
    for src, pairs in all_pairs().items():
        for en, it in pairs:
            if '\\(' in en: print('# INTERPOLATION (rewrite as a format):', src, en, file=sys.stderr)
            seen.setdefault(en, (it, set()))[1].add(src)
    for en, (it, srcs) in seen.items():
        print('[%s]\nit: %s\nen: %s\n' % (','.join(sorted(srcs)), it, en))
    print(len(seen), 'texts', file=sys.stderr)
