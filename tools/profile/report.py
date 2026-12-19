"""Per-thread, per-function report from RG_PROFILE sample files.

    python tools/profile/report.py PROFILE EXE [--top 25] [--thread NAME] [--cost] [--fps N]
    python tools/profile/report.py --a EXE PROFILE... [--b EXE PROFILE...] [--thread GameThread] [--top 40]

The first form: each thread's samples by function, as a share of its
samples. With --cost, what each function costs instead: the thread's cycles
(QueryThreadCycleTime, exact over the window, with what the sampler's own
suspensions cost it) shared out by the samples taken where the thread had
run since the round before, leaving out those in a system call that waits (a
burst of work ended there, so the sample says where the thread sleeps, not
where its cycles went) unless the thread ran nearly all that time (a wait
with no time left: a 0 ms condition-variable wait spins through one), in
Mcycles per game frame (the game's flips in the window; --fps N: per 1/N of
a second; profiles with no flip are per second).

The second form: the cost of one thread (GameThread by default) in one or two
builds, each the mean of its profiles (each with the executable it was
recorded with): B's largest savings, then its largest increases, then A's
largest functions, each at --top. walk.sh writes a profile with
PROFILE=1 (build/run/NAME.prof); a profile costs the sampled threads some
time, so compare only profiles taken alike. Profiles from before the cycles
were recorded give the first form without --cost.

Names: llvm-nm on the executable (the recompiled game functions under their
map names), demangled by llvm-cxxfilt when it is on PATH. A sample outside
the executable is named by its module and the nearest export below it
(llvm-readobj): exact for the system call stubs, a guess inside large
functions (ucrtbase's memcpy shows as memcmp).
"""

from __future__ import annotations

import argparse
import bisect
import collections
import re
import shutil
import subprocess
import sys
from dataclasses import dataclass, field
from pathlib import Path

# The default image base for x64 PE executables: llvm-nm's addresses.
LINK_BASE = 0x140000000
# The generated code's functions end with their guest address (before their
# parameters, P..., while not demangled).
GUEST = re.compile(r"_0x[0-9a-f]+(?:$|P)")
# The system calls that block: any with Wait in its name (the GPU driver's
# fences, NtGdiDdDDIWaitFor..., and win32u's message waits too), sleeps, yields,
# completion ports and the message loop. Not RtlSleepConditionVariableSRW and
# the like: they run (with libc++ on Windows a wait under 1 ms is a 0 ms wait
# that spins).
WAIT = re.compile(r"^\[[^\]]+\] (Nt|Zw)(\w*Wait|DelayExecution|YieldExecution|RemoveIoCompletion|UserGetMessage)")


@dataclass
class Profile:
    path: str
    base: int
    rounds: int
    seconds: float | None = None
    flips: int | None = None
    counts: dict = field(default_factory=dict)  # (thread label, rip) -> samples
    ran: dict = field(default_factory=dict)  # (thread label, rip) -> (samples where it had run, of them busy)
    cycles: dict = field(default_factory=dict)  # thread label -> cycles over the window
    callers: list = field(default_factory=list)  # (thread label, [rip...], samples)
    modules: list = field(default_factory=list)  # (start, end, name, path or None)


def thread_name(label: str) -> str:
    return label.rsplit("#", 1)[0]


def load_profile(path: str) -> Profile:
    lines = Path(path).read_text(encoding="utf-8", errors="replace").splitlines()
    m = re.match(r"base 0x([0-9a-f]+) rounds (\d+)(?: seconds ([0-9.]+) flips (\d+))?", lines[0])
    if not m:
        sys.exit(f"{path}: not an RG_PROFILE file")
    p = Profile(path, int(m.group(1), 16), int(m.group(2)))
    if m.group(3):
        p.seconds, p.flips = float(m.group(3)), int(m.group(4))
    paths = {}
    for line in lines[1:]:
        head, _, rest = line.partition(" ")
        if head == "module":
            base, size, name = rest.split(" ", 2)
            p.modules.append([int(base, 16), int(base, 16) + int(size, 16), name, None])
        elif head == "modulepath":
            base, where = rest.split(" ", 1)
            paths[int(base, 16)] = where
        elif head == "callers":
            thread, chain, n = rest.split(" ")
            p.callers.append((thread, [int(r, 16) for r in chain.split(",")], int(n)))
        elif head == "cycles":
            thread, n = rest.split(" ")
            p.cycles[thread] = int(n)
        elif head == "ran":
            thread, rip, n, busy = rest.split(" ")
            p.ran[(thread, int(rip, 16))] = (int(n), int(busy))
        elif "#" in head:
            rip, n = rest.split(" ")
            p.counts[(head, int(rip, 16))] = int(n)
        # "stack" lines (RG_PROFILE_STACKS=1) and anything newer: not read here.
    for module in p.modules:
        module[3] = paths.get(module[0])
    p.modules.sort()
    return p


def short(name: str) -> str:
    """A demangled name without its parameters: cut at the first '(' outside
    <>, after naming the anonymous namespace, which has one too."""
    name = name.replace("(anonymous namespace)", "{anon}")
    depth = 0
    for i, ch in enumerate(name):
        if ch == "<":
            depth += 1
        elif ch == ">":
            depth -= 1
        elif ch == "(" and depth == 0 and i > 0:
            return name[:i]
    return name


class Symbols:
    """The executable's functions, by address."""

    _cache: dict = {}

    @classmethod
    def of(cls, exe: str) -> "Symbols":
        key = str(Path(exe).resolve())
        if key not in cls._cache:
            cls._cache[key] = cls(exe)
        return cls._cache[key]

    def __init__(self, exe: str):
        nm = shutil.which("llvm-nm") or shutil.which("nm")
        if not nm:
            sys.exit("llvm-nm not found on PATH")
        out = subprocess.run([nm, "--defined-only", "-n", "--no-demangle", exe], capture_output=True,
                             text=True).stdout
        self.addrs, raw = [], []
        for line in out.splitlines():
            parts = line.split()
            if len(parts) >= 3 and parts[1].lower() == "t":
                self.addrs.append(int(parts[0], 16))
                raw.append(parts[2])
        self.names = raw
        cxxfilt = shutil.which("llvm-cxxfilt")
        if cxxfilt and raw:
            plain = subprocess.run([cxxfilt], input="\n".join(raw), capture_output=True, text=True).stdout
            plain = plain.splitlines()
            if len(plain) == len(raw):
                self.names = [short(n) for n in plain]
        self.folder = Path(exe).resolve().parent
        self.file = Path(exe).name.lower()

    def name(self, rva_at_link_base: int) -> str:
        i = bisect.bisect_right(self.addrs, rva_at_link_base) - 1
        return self.names[i] if i >= 0 else hex(rva_at_link_base)


_exports: dict = {}


def exports(where: Path):
    """A DLL's exports, (RVAs, names) sorted by RVA; empty without llvm-readobj."""
    key = str(where).lower()
    if key in _exports:
        return _exports[key]
    table = ([], [])
    readobj = shutil.which("llvm-readobj")
    if readobj and where.is_file():
        out = subprocess.run([readobj, "--coff-exports", str(where)], capture_output=True, text=True).stdout
        pairs = sorted((int(r, 16), n.strip() or "?")
                       for n, r in re.findall(r"Name: ?(.*)\n\s*RVA: (0x[0-9A-Fa-f]+)", out))
        table = ([a for a, _ in pairs], [n for _, n in pairs])
    _exports[key] = table
    return table


class Namer:
    """Names a profile's samples: a function of the executable, or
    "[module] export" outside it."""

    def __init__(self, profile: Profile, symbols: Symbols):
        self.p, self.sym = profile, symbols
        self.starts = [m[0] for m in profile.modules]
        exe = next((m for m in profile.modules if m[0] == profile.base), None)
        self.exe_end = exe[1] if exe else profile.base + 0x40000000
        self.cache = {}

    def inside(self, rip: int) -> bool:
        return self.p.base <= rip < self.exe_end

    def __call__(self, rip: int) -> str:
        if rip in self.cache:
            return self.cache[rip]
        if self.inside(rip):
            name = self.sym.name(rip - self.p.base + LINK_BASE)
        else:
            i = bisect.bisect_right(self.starts, rip) - 1
            module = self.p.modules[i] if i >= 0 and rip < self.p.modules[i][1] else None
            if module is None:
                name = "[?]"
            else:
                start, _, mname, where = module
                candidates = [Path(where)] if where else []
                candidates += [self.sym.folder / mname, Path("C:/Windows/System32") / mname]
                found = next((c for c in candidates if c.is_file()), None)
                ea, en = exports(found) if found else ([], [])
                j = bisect.bisect_right(ea, rip - start) - 1
                name = f"[{mname}] {en[j]}" if j >= 0 else f"[{mname}]"
        self.cache[rip] = name
        return name


def group_of(name: str, inside: bool) -> str:
    if not inside:
        return name.split("]", 1)[0] + "]"
    return "guest code" if GUEST.search(name) else "runtime and ours"


def frames_of(p: Profile, fps: float | None) -> tuple[float, str]:
    """What the cost is divided by, and its unit."""
    if fps:
        return p.seconds * fps, f"per 1/{fps:g} s"
    if p.flips:
        return float(p.flips), "per game frame"
    return p.seconds, "per second"


def cost(p: Profile, symbols: Symbols, thread: str, fps: float | None):
    """One thread's Mcycles by function and by group, divided by frames_of.
    Returns (by function, by group, total, unit, samples, left out)."""
    if p.seconds is None or not p.cycles:
        sys.exit(f"{p.path}: no cycle counts (a profile from before they were recorded); record it again")
    name = Namer(p, symbols)
    total = sum(n for label, n in p.cycles.items() if thread_name(label) == thread)
    by_func = collections.Counter()
    by_group = collections.Counter()
    waits = 0
    for (label, rip), (n, busy) in p.ran.items():
        if thread_name(label) != thread:
            continue
        func = name(rip)
        if WAIT.search(func):
            waits += n - busy
            n = busy
        if n:
            by_func[func] += n
            by_group[group_of(func, name.inside(rip))] += n
    counted = sum(by_func.values())
    frames, unit = frames_of(p, fps)
    scale = total / counted / frames / 1e6 if counted and frames else 0.0
    return ({k: v * scale for k, v in by_func.items()}, {k: v * scale for k, v in by_group.items()},
            total / frames / 1e6 if frames else 0.0, unit, counted, waits)


def mean_cost(group: list[str], thread: str, fps: float | None):
    exe, profiles = group[0], group[1:]
    if not profiles:
        sys.exit("--a and --b take the executable, then its profiles")
    symbols = Symbols.of(exe)
    funcs, groups, total, units = collections.Counter(), collections.Counter(), 0.0, set()
    for path in profiles:
        f, g, t, unit, _, _ = cost(load_profile(path), symbols, thread, fps)
        funcs.update({k: v / len(profiles) for k, v in f.items()})
        groups.update({k: v / len(profiles) for k, v in g.items()})
        total += t / len(profiles)
        units.add(unit)
    if len(units) > 1:
        sys.exit(f"the profiles' costs are in different units ({', '.join(sorted(units))}): "
                 "a window with no game frame is per second; give --fps N")
    return funcs, groups, total, units.pop()


def report_samples(p: Profile, symbols: Symbols, args) -> None:
    name = Namer(p, symbols)
    per_thread = collections.Counter()
    inside = collections.Counter()
    per_thread_func = collections.defaultdict(collections.Counter)
    for (label, rip), n in p.counts.items():
        thread = thread_name(label)
        if args.thread and thread != args.thread:
            continue
        per_thread[thread] += n
        inside[thread] += n if name.inside(rip) else 0
        per_thread_func[thread][name(rip)] += n
    # Samples outside the executable, by the innermost exe functions on the
    # stack: what in the game or runtime called into the driver or a wait.
    callers = collections.defaultdict(collections.Counter)
    for label, chain, n in p.callers:
        frames = [name(r) for r in chain]
        # SDL is linked in: name its innermost entry, then the first two
        # callers outside it.
        outer = [f for f in frames if not re.match(r"(SDL_|VULKAN_|D3D|METAL_)", f)]
        inner = [f for f in frames if re.match(r"(SDL_|VULKAN_|D3D|METAL_)", f)]
        key = " <- ".join(inner[:1] + outer[:2]) if inner else " <- ".join(outer[:3])
        callers[thread_name(label)][key] += n

    window = f", {p.seconds:.1f} s, {p.flips} game frames" if p.seconds is not None else ""
    print(f"{p.rounds} sampling rounds{window}")
    for thread, n in per_thread.most_common():
        line = f"\n== {thread}: {n} samples, {inside[thread] * 100 // max(n, 1)}% inside the executable"
        cycles = sum(c for label, c in p.cycles.items() if thread_name(label) == thread)
        if cycles and p.seconds:
            frames, unit = frames_of(p, args.fps)
            line += f"; {cycles / p.seconds / 1e6:.0f} Mcycles a second, {cycles / frames / 1e6:.2f} {unit}"
        print(line)
        for func, c in per_thread_func[thread].most_common(args.top):
            print(f"  {c * 100 / n:5.1f}%  {func}")
        if callers[thread]:
            print("  -- outside the executable, by caller:")
            for chain, c in callers[thread].most_common(args.top):
                print(f"  {c * 100 / n:5.1f}%  {chain}")


def report_cost(p: Profile, symbols: Symbols, args) -> None:
    spent = collections.Counter()
    for label, c in p.cycles.items():
        spent[thread_name(label)] += c
    # The threads found running in the window, the busiest first.
    running = {thread_name(label) for label, _ in p.ran}
    threads = [t for t, _ in spent.most_common() if t in running]
    if args.thread:
        threads = [t for t in threads if t == args.thread]
    print(f"{p.rounds} sampling rounds, {p.seconds:.1f} s, {p.flips} game frames")
    for thread in threads:
        funcs, groups, total, unit, counted, waits = cost(p, symbols, thread, args.fps)
        print(f"\n== {thread}: {total:.2f} Mcycles {unit}, shared by the {counted} samples that found it had run "
              f"({waits} more in a wait, left out)")
        for k, v in sorted(groups.items(), key=lambda kv: -kv[1])[:8]:
            print(f"  {v:7.3f} {100 * v / total if total else 0:5.1f}%  {k}")
        print()
        for k, v in sorted(funcs.items(), key=lambda kv: -kv[1])[:args.top]:
            print(f"  {v:7.3f} {100 * v / total if total else 0:5.1f}%  {k}")


def report_compare(args) -> None:
    fa, ga, ta, unit = mean_cost(args.a, args.thread, args.fps)
    if args.b:
        fb, gb, tb, unit_b = mean_cost(args.b, args.thread, args.fps)
        if unit_b != unit:
            sys.exit(f"A is {unit}, B {unit_b}: give --fps N")
    sides = f"A {len(args.a) - 1}" + (f", B {len(args.b) - 1}" if args.b else "")
    print(f"{args.thread}, Mcycles {unit}, the mean of each side's profiles ({sides})")
    if not args.b:
        print(f"total {ta:.2f}")
        for k, v in sorted(ga.items(), key=lambda kv: -kv[1])[:10]:
            print(f"  {v:7.3f} {100 * v / ta if ta else 0:5.1f}%  {k}")
        print()
        for k, v in sorted(fa.items(), key=lambda kv: -kv[1])[:args.top]:
            print(f"  {v:7.3f} {100 * v / ta if ta else 0:5.1f}%  {k}")
        return
    change = f" ({100 * (tb - ta) / ta:+.1f}%)" if ta else ""
    print(f"total  A {ta:.2f}  B {tb:.2f}  B-A {tb - ta:+.2f}{change}")
    for k in sorted(set(ga) | set(gb), key=lambda k: -(ga.get(k, 0) + gb.get(k, 0)))[:10]:
        print(f"  A {ga.get(k, 0):7.3f}  B {gb.get(k, 0):7.3f}  B-A {gb.get(k, 0) - ga.get(k, 0):+7.3f}  {k}")
    keys = set(fa) | set(fb)

    def rows(title, order):
        print(f"\n{title}")
        for k in sorted(keys, key=order)[:args.top]:
            print(f"  A {fa.get(k, 0):7.3f}  B {fb.get(k, 0):7.3f}  B-A {fb.get(k, 0) - fa.get(k, 0):+7.3f}  {k}")

    rows("B's largest savings (B-A most negative)", lambda k: fb.get(k, 0) - fa.get(k, 0))
    rows("B's largest increases (B-A most positive)", lambda k: fa.get(k, 0) - fb.get(k, 0))
    rows("A's largest functions", lambda k: -fa.get(k, 0))


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.strip().splitlines()[0])
    ap.add_argument("profile", nargs="?")
    ap.add_argument("exe", nargs="?")
    ap.add_argument("--top", type=int, default=25)
    ap.add_argument("--thread", help="only this thread (the name before '#'); --a/--b: default GameThread")
    ap.add_argument("--cost", action="store_true", help="Mcycles per game frame by function")
    ap.add_argument("--fps", type=float, help="divide by seconds x FPS instead of the game's flips")
    ap.add_argument("--a", nargs="+", metavar="EXE PROFILE", help="a build's executable, then its profiles")
    ap.add_argument("--b", nargs="+", metavar="EXE PROFILE", help="another build's, compared with --a")
    args = ap.parse_args()
    if args.a:
        if args.profile:
            ap.error("give a profile and its executable, or --a (and --b), not both")
        args.thread = args.thread or "GameThread"
        report_compare(args)
        return 0
    if args.b:
        ap.error("--b goes with --a")
    if not args.profile or not args.exe:
        ap.error("give a profile and the executable it was recorded with, or --a EXE PROFILE...")
    p = load_profile(args.profile)
    symbols = Symbols.of(args.exe)
    if args.cost:
        if p.seconds is None or not p.cycles:
            sys.exit(f"{args.profile}: no cycle counts (a profile from before they were recorded); "
                     "the report without --cost reads it")
        report_cost(p, symbols, args)
    else:
        report_samples(p, symbols, args)
    return 0


if __name__ == "__main__":
    sys.exit(main())
