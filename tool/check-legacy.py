"""Ratchet the two compatibility trees. Never update the inventory in CI."""
from collections import Counter
from pathlib import Path
import argparse
import json
import re
import subprocess

ROOT = Path(__file__).resolve().parents[1]
OLD = ('source/GcLib/', 'source/TouhouDanmakufu/')
INVENTORY = ROOT/'tool/legacy.tsv'
SUFFIXES = {'.cpp', '.cppm', '.hpp', '.h', '.c', '.cc', '.cxx', '.inc', '.rc', '.ipp', '.inl', '.tpp', '.hxx', '.hh'}
INCLUDE = re.compile(r'^\s*#\s*include\s*[<"]([^>"]+)', re.M)
SYMBOL = re.compile(r'(?m)^[ \t]*(?:[\w:<>,*&]+[ \t]+)*([\w:]+::~?\w+)\s*\([^;{}]*\)\s*(?:const\s*)?(?:noexcept\s*)?(?:->[^;{}]+)?\s*\{')
ENTRY = re.compile(r'\b(\w+)::(CreateInstance|GetInstance|GetBase|DeleteInstance)\s*\(')


def scan(db):
    inventory = Counter()
    build_files = [ROOT / 'CMakeLists.txt', ROOT / 'test/CMakeLists.txt', *(ROOT / 'cmake').rglob('*.cmake')]
    cmake = '\n'.join(p.read_text(encoding='utf-8') for p in build_files if p.name != 'CPM.cmake')
    for section in re.findall(r'target_(?:link_libraries|sources|include_directories)\s*\(\s*dnc_engine\b[^)]*\)',cmake,re.S):
        if re.search(r'woo_(?:common|base)|(?:GcLib|TouhouDanmakufu)/|\$\{(?:common|executor|gstd|config)\}',section):
            raise SystemExit(f'Forbidden engine build edge: {section}')
    known = set()
    for prefix in OLD:
        for file in (ROOT/prefix).rglob('*'):
            if file.is_file() and file.suffix.lower() in SUFFIXES:
                known.add(file.name.lower())
    for folder in ('app', 'engine', 'test', 'tool', *OLD):
        for file in (ROOT/folder).rglob('*'):
            if not file.is_file() or file.suffix.lower() not in SUFFIXES:
                continue
            rel = file.relative_to(ROOT).as_posix()
            code = file.read_text(encoding='utf-8-sig',errors='replace')
            legacy = folder in OLD
            if legacy:
                inventory['file',rel,'-'] += 1
                tree = folder
                inventory['loc',tree,'-'] += sum(bool(line.strip()) for line in code.splitlines())
                for name in SYMBOL.findall(code):
                    inventory['symbol',rel,name]+=1
                for name in re.findall(r'\b(SDL_App(?:Init|Event|Iterate|Quit)|w?WinMain)\s*\(',code):
                    inventory['entry',rel,name]+=1
            for inc in INCLUDE.findall(code):
                path = inc.replace('\\','/')
                if ((path.lower() in known and '/' not in path) or
                        (file.parent/path).resolve().as_posix().lower().startswith(tuple(
                            (ROOT/tree).as_posix().lower()+'/' for tree in OLD)) and (file.parent/path).is_file() or
                        re.search(r'(?i)(?:^|/)(?:GcLib|TouhouDanmakufu|gstd|directx)/',path)):
                    if folder=='engine':
                        raise SystemExit(f'Forbidden dependency: {rel} -> {inc}')
                    inventory['include',rel,path]+=1
            for owner,call in ENTRY.findall(code):
                if folder=='engine':
                    raise SystemExit(f'Forbidden singleton access in {rel}')
                inventory['access',rel,owner+'::'+call]+=1
            if folder=='engine' and re.search(r'\b(?:gstd|directx|woo)::|^\s*(?:export\s+)?import\s+(?:woo|gstd)\b',code,re.M):
                raise SystemExit(f'Legacy namespace dependency in {rel}')
    units=set()
    for item in json.loads(db.read_text(encoding='utf-8')):
        p = (Path(item['directory']) / item['file']).resolve()
        if p.is_relative_to(ROOT):
            for prefix in OLD:
                if not p.is_relative_to(ROOT / prefix):
                    continue
                rel = prefix + p.relative_to(ROOT / prefix).as_posix()
                units.add(rel)
                fields = [item.get('output', ''), item.get('command', ''), *item.get('arguments', [])]
                if any('dnc_engine.dir/' in arg.replace('\\', '/').lower() for arg in fields):
                    raise SystemExit(f'Legacy source compiled into engine: {rel}')
    if not units and known:
        raise SystemExit('No legacy translation units in compile database')
    inventory.update(('compiled',file,'-') for file in units)
    return inventory


def inventory(text):
    counts = Counter()
    for row in text.splitlines():
        kind, file, key, n = row.split('\t')
        counts[kind, file, key] = int(n)
    return counts


def progress(base, current):
    def at(path):
        return subprocess.check_output(
            ['git', 'show', f'{base}:{path}'], cwd=ROOT).decode('utf-8-sig', errors='replace')

    before = inventory(at(INVENTORY.relative_to(ROOT).as_posix()))
    retired = {}
    for line in INVENTORY.with_name('legacy-retired.tsv').read_text(encoding='utf-8').splitlines():
        kind, path, reason = line.split('\t')
        if kind not in ('active', 'dead') or not reason.strip() or path in retired:
            raise SystemExit(f'Invalid retirement record for {path}')
        retired[path] = (kind, reason)
    for prefix in OLD:
        def stats(items):
            result = Counter()
            for (kind, path, _), n in items.items():
                if path.startswith(prefix):
                    result[kind] += n
            return result
        old, new = stats(before), stats(current)
        print(prefix, 'before', dict(old), 'net reduction', dict(old-new))
        removed_symbols = Counter()
        for (kind, path, name), count in (before-current).items():
            if kind == 'symbol' and path.startswith(prefix) and ('file',path,'-') in current:
                removed_symbols[name.split('::')[0]] += count
        if removed_symbols:
            print('retained-file symbol removals by owner (includes moves and inlining)',dict(sorted(removed_symbols.items())))
        deleted = Counter()
        for kind, path, _ in before-current:
            if kind != 'file' or not path.startswith(prefix):
                continue
            if path not in retired:
                raise SystemExit(f'Classify retirement first: {path}')
            category, reason = retired[path]
            loc = sum(bool(row.strip()) for row in at(path).splitlines())
            deleted[category] += loc
            print(category, loc, path, reason)
        print('retired file LOC', dict(deleted), 'retained-file net LOC (mixed edits, no rewrite credit)',
              old['loc']-new['loc']-sum(deleted.values()))


def main():
    parser=argparse.ArgumentParser()
    parser.add_argument('--db',type=Path,default=ROOT/'build/compile_commands.json')
    parser.add_argument('--record',action='store_true')
    parser.add_argument('--progress', metavar='BASE', help='Break down retired files against a Git revision')
    args=parser.parse_args()
    current=scan(args.db)
    previous=inventory(INVENTORY.read_text(encoding='utf-8'))
    if args.progress:
        progress(args.progress, current)
    for prefix in [*OLD,'app/','test/','tool/']:
        counts=Counter()
        for (kind,file,key),n in current.items():
            if file.startswith(prefix):
                counts[kind]+=n
        print(prefix,dict(counts))
    added=current-previous
    removed=previous-current
    # Bootstrap LOC once for the previous inventory format.
    if args.record:
        for prefix in OLD:
            if ('loc',prefix,'-') not in previous:
                added.pop(('loc',prefix,'-'),None)
    if added or (removed and not args.record):
        for label,diff in [('new dependency',added),('remove retired entries',removed)]:
            for key,n in sorted(diff.items())[:20]:
                print(label,key,n)
        raise SystemExit(1)
    if args.record:
        if any(key[0]=='file' for key in removed) and not args.progress:
            raise SystemExit('Use --progress BASE to classify removed files')
        INVENTORY.write_text(''.join(f'{kind}\t{file}\t{key}\t{n}\n' for (kind,file,key),n
                                     in sorted(current.items()) if n),encoding='utf-8',newline='\n')


if __name__=='__main__':
    main()
