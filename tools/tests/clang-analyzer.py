#!/usr/bin/env python3
"""Run clang's static analyzer over our campaign/p6014 C sources.

Uses the real build flags from ninja's compile commands (build-p6014 for the
campaign sources, build-mm for classic comm.c).  Prints one line per finding
for local files (third-party json.h noise and dead-store notes are filtered).

Usage: tools/tests/clang-analyzer.py [--all]
  --all   also print dead-code / third-party findings
"""
import concurrent.futures
import os
import shlex
import subprocess
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))


def commands(build):
    out = subprocess.check_output(
        ['ninja', '-C', os.path.join(ROOT, build), '-t', 'commands'],
        text=True, errors='replace')
    result = {}
    for line in out.splitlines():
        if ' -c ' not in line or line.startswith(': &&'):
            continue
        try:
            toks = shlex.split(line)
        except ValueError:
            continue
        src = None
        for i, tok in enumerate(toks):
            if tok == '-c' and i + 1 < len(toks):
                src = toks[i + 1]
                break
        if src:
            result[os.path.abspath(os.path.join(ROOT, src))] = (build, toks)
    return result


def collect_targets(camp, mm):
    targets = []
    camp_root = os.path.join(ROOT, 'src/uqm/campaign6014')
    for dirpath, _, files in os.walk(camp_root):
        for name in files:
            if not name.endswith('.c'):
                continue
            path = os.path.abspath(os.path.join(dirpath, name))
            if path in camp:
                targets.append(path)
    extra = [
        'src/uqm/tzo/tzo.c',
        'src/uqm/tzo/uqm-questmark.c',
        'src/uqm/debugtools.c',
        'src/uqm/commglue.c',
        'src/uqm/setupmenu.c',
        'src/uqm/gameinp.c',
        'src/libs/input/sdl/input.c',
    ]
    for rel in extra:
        path = os.path.abspath(os.path.join(ROOT, rel))
        if path in camp and path not in targets:
            targets.append(path)
    # Root engine files with p6014 campaign patches (#ifdef P6014_CAMPAIGN).
    for dirpath, _, files in os.walk(os.path.join(ROOT, 'src/uqm')):
        if '/campaign6014' in dirpath or '/tzo' in dirpath:
            continue
        for name in files:
            if not name.endswith('.c'):
                continue
            path = os.path.abspath(os.path.join(dirpath, name))
            if path not in camp or path in targets:
                continue
            try:
                with open(path, errors='replace') as f:
                    if 'P6014_CAMPAIGN' in f.read():
                        targets.append(path)
            except OSError:
                pass
    comm = os.path.abspath(os.path.join(ROOT, 'src/uqm/comm.c'))
    if comm in mm:
        targets.append(comm)
    return sorted(targets)


def analyzer_args(toks, build):
    args = ['/usr/bin/clang', '--analyze', '-Xanalyzer',
            '-analyzer-output=text', '-o', '/dev/null']
    skip_next = False
    for i, tok in enumerate(toks):
        if i == 0:
            continue
        if skip_next:
            skip_next = False
            continue
        if tok in ('-o', '-MF', '-MT', '-MQ'):
            skip_next = True
            continue
        if tok in ('-MD', '-MMD', '-c'):
            continue
        args.append(tok)
    return args, os.path.join(ROOT, build)


def analyze(item):
    path, (build, toks) = item
    args, cwd = analyzer_args(toks, build)
    try:
        proc = subprocess.run(args, cwd=cwd, capture_output=True, text=True,
                              timeout=180)
        out = proc.stdout + proc.stderr
    except subprocess.TimeoutExpired:
        return path, ['TIMEOUT']
    findings = [line for line in out.splitlines()
                if 'warning:' in line or 'error:' in line]
    return path, findings


def main():
    show_all = '--all' in sys.argv[1:]
    camp = commands('build-p6014')
    mm = commands('build-mm')
    targets = collect_targets(camp, mm)
    work = [(path, camp.get(path) or mm[path]) for path in targets]
    with concurrent.futures.ThreadPoolExecutor(max_workers=8) as pool:
        results = list(pool.map(analyze, work))

    total = 0
    for path, findings in results:
        rel = os.path.relpath(path, ROOT)
        kept = []
        for line in findings:
            if not show_all and (
                    'thirdparty/json.h' in line
                    or 'deadcode.DeadStores' in line):
                continue
            kept.append(line.replace(ROOT + '/', ''))
        for line in kept:
            print(line)
        total += len(kept)
    print(f'analyzed {len(targets)} files, {total} finding(s)')
    return 0


if __name__ == '__main__':
    sys.exit(main())
