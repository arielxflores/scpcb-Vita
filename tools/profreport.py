#!/usr/bin/env python3
"""A psp2prof capture (NAME.p2pf, from scptest.sh's PROF=) read against the build's ELF: where each thread of the
game spends its time, by function, and how busy each core was.

    tools/profreport.py scp54.p2pf scp-vita-54.elf [--top 25] [--psp2-tooling DIR]

Uses Grarak's psp2-tooling (github.com/Grarak/psp2-tooling, GPL-3.0) for the capture format (perf_data.read_p2pf);
symbols from llvm-nm. The Cortex-A9's sampled PC is the target of the last branch, so a sample lands in the block
it names: per function that is exact enough.
"""
import argparse
import bisect
import collections
import os
import subprocess
import sys
from pathlib import Path

ap = argparse.ArgumentParser()
ap.add_argument('p2pf', type=Path)
ap.add_argument('elf', type=Path)
ap.add_argument('--top', type=int, default=25)
ap.add_argument('--psp2-tooling', type=Path, default=Path(os.environ.get('PSP2_TOOLING', 'psp2-tooling')),
                help='a checkout of github.com/Grarak/psp2-tooling (or PSP2_TOOLING)')
ap.add_argument('--nm', default=os.path.join(os.environ['LLVM'], 'bin', 'llvm-nm') if os.environ.get('LLVM') else 'llvm-nm')
a = ap.parse_args()
sys.path.insert(0, str(a.psp2_tooling / 'profile'))
from perf_data import read_p2pf, load_segments, KERNEL_PID  # noqa: E402

cap = read_p2pf(a.p2pf)
samples = cap['samples']
hz = cap['hz']
print(f'{a.p2pf.name}: {len(samples)} samples at {hz} Hz on cores {cap["cores"]:#x} '
      f'({len(samples) / max(1, bin(cap["cores"]).count("1")) / hz:.1f} s), {cap["dropped"]} dropped'
      f'{"" if cap["complete"] else ", incomplete"}')

# the game's process: the one whose own module (not Sce*, not a plugin) has the most samples
by_pid = collections.Counter(s[3] for s in samples)
app_pid, app_mod = None, None
for pid, _ in by_pid.most_common():
    if pid in (KERNEL_PID, 0xFFFFFFFF):
        continue
    own = [m for m in cap['modules'].get(pid, []) if not m[3].startswith('Sce') and m[3] not in ('VitaGrafix', 'kubridge')
           and m[2] & 1]
    if own:
        app_pid, app_mod = pid, max(own, key=lambda m: m[1])
        break
if app_pid is None:
    sys.exit('no game process found in the capture')
print(f'the game: pid {app_pid:#x}, module {app_mod[3]} at {app_mod[0]:#x} ({app_mod[1]} bytes)')

linked_text = min(v for v, _, _, x in load_segments(a.elf) if x)
delta = app_mod[0] - linked_text
nm = subprocess.run([a.nm, '--defined-only', '--numeric-sort', '-S', str(a.elf)], capture_output=True, text=True).stdout
syms = []
for line in nm.splitlines():
    f = line.split()
    if len(f) >= 4 and f[2] in 'tTwW':
        syms.append((int(f[0], 16) & ~1, int(f[1], 16), f[3]))
syms.sort()
starts = [s[0] for s in syms]


def sym(addr):
    i = bisect.bisect_right(starts, addr) - 1
    if i >= 0 and addr < syms[i][0] + max(syms[i][1], 2):
        return syms[i][2]
    return f'?{addr:#x}'


mods = {pid: cap['modules'].get(pid, []) for pid in by_pid}
kmods = cap['modules'].get(KERNEL_PID, [])


def where(pid, pc):
    pc &= ~1
    if pid == app_pid and app_mod[0] <= pc < app_mod[0] + app_mod[1]:
        return sym(pc - delta)
    for v, n, p, name in mods.get(pid, []) + kmods:
        if v <= pc < v + n:
            return f'[{name}]'
    return '[kernel]' if pc >= 0x40000000 else '[?]'


cores = collections.Counter()
idle = collections.Counter()
per_thread = collections.defaultdict(collections.Counter)
for when, pc, thid, pid, cpu, svc, upc, ulr in samples:
    core = cpu & 3
    cores[core] += 1
    tname = cap['threads'].get(thid, (pid, f'thread-{thid:08x}'))[1]
    if pid == KERNEL_PID and 'Idle' in tname:
        idle[core] += 1
        continue
    if pid != app_pid:
        continue
    if pc == 0xFFFFFFFF:
        continue
    w = where(pid, pc)
    if svc & 0x80000000 and pc >= 0x40000000 and upc:
        w = f'{where(pid, upc)} (in a system call)'
    per_thread[(tname, core)][w] += 1

print('\ncores (busy = not the idle thread):')
for c in sorted(cores):
    print(f'  core {c}: {100.0 * (1 - idle[c] / cores[c]):5.1f}% busy')
print()
for (tname, core), cnt in sorted(per_thread.items(), key=lambda kv: -sum(kv[1].values())):
    total = sum(cnt.values())
    print(f'thread {tname} (core {core}): {total} samples, {100.0 * total / max(1, cores[core]):.1f}% of the core')
    for name, n in cnt.most_common(a.top):
        print(f'  {100.0 * n / total:5.1f}%  {name}')
    print()
