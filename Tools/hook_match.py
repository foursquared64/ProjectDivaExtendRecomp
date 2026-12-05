#!/usr/bin/env python
"""Find, in Extend's generated C, the code that each Project DIVA 1 hook address names.

The six feature files in src/host carry addresses from Project DIVA 1, whose dumped
module sits at 0x08804000. Extend's module is loaded at 0 and its code is laid out
differently, so those addresses have to be found again rather than shifted. This
script does the finding mechanically and costs nothing beyond reading: it takes the
first N instructions at each old address with allegrexrecomp dis, turns them into
text (drop the machine word, collapse spaces, replace jump targets with a marker
because the addresses differ between the two games), and looks for that same run of
instructions in the comments of Extend's generated units. Every comment in a
generated unit is an address and the original instruction, so a match hands back the
Extend address of the first instruction. Data addresses disassemble as noise and come
back NONE, which is the honest answer.

Usage:  python Tools/hook_match.py [--lines N] [--only FILE ...] > build\\logs\\hook_match.txt
"""
import os, re, subprocess, sys, collections

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ALLEGREX = os.path.join(ROOT, "build", "game", "third_party", "psprecomp",
                        "tools", "allegrexrecomp", "allegrexrecomp.exe")
PD1_DUMP = r"C:\ProjectDiva\ppsspp_win\memstick\PSP\SYSTEM\DUMP\ULJM05472_EBOOT.BIN"
GEN = os.path.join(ROOT, "build", "game", "generated")
HOSTS = os.path.join(ROOT, "src", "host")
TARGET = re.compile(r"0x[0-9A-Fa-f]{8}")
TOKEN = re.compile(r"0x[0-9A-Fa-f]{6,8}u?\b")
COMMENT = re.compile(r"/\*\s+([0-9A-Fa-f]{8})\s+(.*?)\s*\*/")
N_LINES = 12


def norm(text):
    """One instruction, as text: no machine word, single spaces, targets alike."""
    text = text.strip()
    if not text:
        return ""
    # dis prints "addr  word  mnemonic  operands"; drop the first two fields.
    parts = text.split(None, 2)
    if len(parts) == 3 and len(parts[1]) == 8:
        text = parts[2]
    text = TARGET.sub("<t>", text)
    return re.sub(r"\s+", " ", text).lower()


def old_instructions(addr, n):
    out = subprocess.run([ALLEGREX, "dis", PD1_DUMP, "0x%08X" % addr, str(n)],
                         capture_output=True, text=True, errors="replace")
    lines = [norm(l) for l in out.stdout.splitlines() if l.strip()]
    return [l for l in lines if l and "<t>" not in l.replace("jal", "") or True][:n]


def read_hosts(only):
    """Every address each host file names, with the name it is called by."""
    sites = []
    for name in sorted(os.listdir(HOSTS)):
        if not name.endswith(".c"):
            continue
        if only and name not in only:
            continue
        path = os.path.join(HOSTS, name)
        text = open(path, "r", encoding="utf-8", errors="replace").read().splitlines()
        for i, line in enumerate(text):
            for m in TOKEN.finditer(line):
                a = int(m.group(0).rstrip("u"), 16)
                if 0x08000000 <= a < 0x0C000000:
                    label = ""
                    dm = re.search(r"#define\s+(\w+)", line)
                    if dm:
                        label = dm.group(1)
                    sites.append((name, i + 1, label or "site", a))
    return sites


def corpus(gen=GEN):
    """Generated unit -> list of (address, instruction text) from the comments."""
    for name in sorted(os.listdir(gen)):
        if not name.endswith(".c"):
            continue
        text = open(os.path.join(gen, name), "r", encoding="utf-8",
                    errors="replace").read().splitlines()
        rows = []
        for line in text:
            m = COMMENT.search(line)
            if m:
                rows.append((int(m.group(1), 16), norm(m.group(2))))
        yield name, rows


def find(want, rows, max_gap):
    """Where the wanted run appears in this unit's comment stream."""
    hits = []
    n = len(want)
    for i in range(len(rows) - n + 1):
        j, k, ok = i, 0, True
        while k < n:
            if rows[j][1] == want[k]:
                k += 1
                j += 1
                if j > len(rows) or j - i - k > max_gap:
                    ok = False
                    break
            else:
                # a comment that is not part of the run: allow a small gap
                if j - i - k >= max_gap:
                    ok = False
                    break
                j += 1
        if ok:
            hits.append(rows[i][0])
    return hits


def main():
    argv = sys.argv[1:]
    max_gap = 0
    only = None
    gen = GEN
    if "--gen" in argv:
        gen = argv[argv.index("--gen") + 1]
    if "--gap" in argv:
        max_gap = int(argv[argv.index("--gap") + 1])
    if "--only" in argv:
        only = argv[argv.index("--only") + 1:]
    sites = read_hosts(only)
    uniq = {}
    for f, ln, label, a in sites:
        uniq.setdefault(a, []).append((f, ln, label))
    print("sites read %d, distinct addresses %d, %d instructions each"
          % (len(sites), len(uniq), N_LINES), file=sys.stderr)
    seqs = {}
    for a in sorted(uniq):
        seqs[a] = old_instructions(a, N_LINES)
    units = list(corpus(gen))
    print("corpus units %d, comment lines %d"
          % (len(units), sum(len(r) for _, r in units)), file=sys.stderr)
    tally = collections.Counter()
    out = []
    for a in sorted(uniq):
        want = [s for s in seqs[a] if s and not s.startswith("nop")]
        if not want:
            out.append((a, "NOSEED", 0, ""))
            continue
        matches = []
        for name, rows in units:
            for h in find(want, rows, max_gap):
                matches.append((h, name))
        seen = sorted(set(matches))
        where = "; ".join("%s:%s" % (f, ln) for f, ln, label in uniq[a])
        if not seen:
            tally["none"] += 1
            out.append((a, "NONE", 0, where))
        elif len(seen) == 1:
            tally["unique"] += 1
            out.append((a, "ONE", seen[0][0], "%s (in %s) <- %s" % (seen[0], where, "")))
        else:
            tally["many"] += 1
            out.append((a, "MANY", len(seen),
                        "%s candidates: %s / %s" % (len(seen),
                         ",".join("0x%08X@%s" % (h, n) for h, n in seen[:6]), where)))
    for a, kind, v, note in out:
        print("%08X %-6s %s %s" % (a, kind, ("0x%08X" % v if kind in ("ONE",) else str(v)), note))
    print("tally " + ", ".join("%s=%d" % kv for kv in sorted(tally.items())), file=sys.stderr)


main()
