#!/usr/bin/env python
"""Read the plain facts out of a Windows crash dump, without a debugger.

    python Tools/crash_facts.py <dump.dmp> [--map diva.map] [address ...]

Prints what faulted (the code, the instruction, the address it tried to reach
and whether committed memory covers it), the thread that faulted with its
registers and the bounds of its stack, and the return addresses still lying on
that thread's stack. With a linker map, program addresses are named, turning
the stack into a readable call chain.

This is what separates a stack overflow from a wild pointer: an overflow
reaches just past the end of the thread's stack and its chain is one function
repeating, while a wild pointer lands in no region at all or in a heap block,
under an ordinary caller.

Windows error reporting keeps full dumps of crashes that end a process without
a report, in the CrashDumps folder under local app data. Standard library only.
"""
import argparse, bisect, os, struct, sys

THREAD_LIST, MODULE_LIST, EXCEPTION, MEMORY, MEMORY_INFO_LIST, MEMORY_64 = 1, 2, 6, 3, 10, 4
REGION = {0x01000: "a loaded module's image", 0x02000: "a file mapping",
          0x10000: "private memory (heap, stacks, scratch)", 0x040000: "a public mapping"}
STATE = {0x1000: "free", 0x2000: "reserved not committed", 0x4000: "committed"}
SIZE_OF_AMD64_CONTEXT = 1232
CONTEXT_RIP, CONTEXT_RSP, CONTEXT_RBP = 0xF8, 0x98, 0xA0
REGISTERS = [(0x78, "rax"), (0x80, "rcx"), (0x88, "rdx"), (0x90, "rbx"), (0xa8, "rsi"),
             (0xb0, "rdi"), (0xb8, "r8"), (0xc0, "r9"), (0xc8, "r10"), (0xd0, "r11"),
             (0xd8, "r12"), (0xe0, "r13"), (0xe8, "r14"), (0xf0, "r15")]


class Dump:
    def __init__(self, path):
        self.f = open(path, "rb")
        sig, version, count, directory = struct.unpack("<4sIII", self.f.read(16))
        if sig != b"MDMP":
            raise SystemExit("%s is not a Windows crash dump (signature %r)" % (path, sig))
        self.streams = {}
        self.f.seek(directory)
        for _ in range(count):
            kind, size, rva = struct.unpack("<III", self.f.read(12))
            self.streams.setdefault(kind, []).append((size, rva))

    def read(self, rva, size):
        self.f.seek(rva)
        return self.f.read(size)

    def memory_blocks(self):
        """(start, length, offset in file) for the memory the dump carries."""
        if MEMORY_64 in self.streams:
            size, rva = self.streams[MEMORY_64][0]
            total, virtual, blocks, directory = struct.unpack("<QQIQ", self.read(rva, 24))
            self.f.seek(directory)
            rows = [struct.unpack("<QII", self.f.read(16)) for _ in range(blocks)]
        elif MEMORY in self.streams:
            # The 32 bit memory stream: a table of (address, length, file offset).
            size, rva = self.streams[MEMORY][0]
            body = self.read(rva, min(size, 2_000_000))
            count = struct.unpack("<I", body[:4])[0]
            rows = []
            p = 4
            for _ in range(count):
                start, length, at = struct.unpack("<QII", body[p:p + 16])
                rows.append((start, length, at))
                p += 16
        else:
            rows = []
            print('the dump carries no memory bytes, only its structure')
        rows.sort()
        return [(start, length, at) for start, length, at in rows], [r[0] for r in rows]

    def peek(self, addr, size, blocks, starts):
        """The bytes at an address, or None where the dump carries nothing there."""
        i = bisect.bisect_right(starts, addr) - 1
        if i < 0:
            return None
        start, length, at = blocks[i]
        off = addr - start
        if off + size > length:
            return None
        self.f.seek(at + off)
        return self.f.read(size)


def records(d, stream, count):
    """Split a stream into that many entries: fixed stride if the size divides."""
    size, rva = d.streams[stream][0]
    body = d.read(rva, min(size, 4_000_000))
    if count and (size - 4) % count == 0:
        stride = (size - 4) // count
    else:
        stride = None
    return body, stride


def modules_of(d):
    """(base, image size, name) for each loaded module, in address order."""
    body, stride = records(d, MODULE_LIST, count_of(d, MODULE_LIST))
    out, p = [], 4
    for _ in range(count_of(d, MODULE_LIST)):
        base, image, checksum, stamp, name_rva = struct.unpack("<QIIII", body[p:p + 24])
        cv = struct.unpack("<I", body[p + 24:p + 28])[0]
        step = stride or (108 if cv < 8 or cv > 4096 else cv + 108)
        name = text_at(body, name_rva - d.streams[MODULE_LIST][0][1])
        if not name:
            step = 108
        out.append((base, image, name))
        p += step
    return sorted(out)


def count_of(d, stream):
    return struct.unpack("<I", d.read(d.streams[stream][0][1], 4))[0]


def text_at(body, offset):
    if offset < 0 or offset >= len(body):
        return ""
    raw = body[offset:offset + 4096]
    end = raw.find(b"\x00")
    return (raw if end < 0 else raw[:end]).decode("utf-16-le", "replace")


def region_of(regions, addr):
    for start, span, state, protect, kind in regions:
        if start <= addr < start + span:
            return start, span, state, protect, kind
    return None


def load_map(path):
    """(rvas, names, image base) from a linker map, in address order."""
    base, rows = 0, []
    with open(path, "r", errors="replace") as f:
        for line in f:
            parts = line.split()
            if line.lower().startswith("image base"):
                try:
                    base = int(line.split(":")[1].strip(), 16)
                except (IndexError, ValueError):
                    pass
                continue
            if len(parts) >= 4 and ":" in parts[0]:
                try:
                    addr = int(parts[3].lstrip("0") or "0", 16)
                except ValueError:
                    continue
                if addr > 0x1000:
                    rows.append((addr, parts[1]))
    rows.sort()
    return [a - base for a, r in rows], [r for a, r in rows], base


def main():
    ap = argparse.ArgumentParser(description="read facts out of a Windows crash dump")
    ap.add_argument("dump")
    ap.add_argument("--map", help="linker map, to name program addresses")
    ap.add_argument("search", nargs="*", help="addresses to look up, in hex")
    ap.add_argument("--scan", type=int, default=40960, help="how much of the stack to read")
    a = ap.parse_args()

    d = Dump(a.dump)
    print('streams present:', ', '.join(str(x) for x in sorted(d.streams)))
    blocks, starts = d.memory_blocks()
    print("memory blocks carried: %d, %.1f MB" % (len(blocks), sum(b[1] for b in blocks) / 1048576.0))

    regions = []
    if MEMORY_INFO_LIST in d.streams:
        size, rva = d.streams[MEMORY_INFO_LIST][0]
        body = d.read(rva, min(size, 6_000_000))
        entries, stride = struct.unpack("<QQ", body[:16])
        p = 16
        for _ in range(min(entries, 400000)):
            if p + 28 > len(body):
                break
            start, span, state, protect, kind = struct.unpack("<QQIII", body[p:p + 28])
            regions.append((start, span, state, protect, kind))
            p += stride
        regions.sort()

    mods = modules_of(d)
    mstarts = [m[0] for m in mods]
    map_names = map_rows = None
    map_owner = None
    if a.map:
        map_rows, map_names, _ = load_map(a.map)
        stem = os.path.splitext(os.path.basename(a.map))[0]
        for base, image, name in mods:
            if os.path.splitext(os.path.basename(name))[0].lower() == stem.lower():
                map_owner = (base, image)
                break

    def where(addr):
        rows = []
        i = bisect.bisect_right(mstarts, addr) - 1
        module = None
        if i >= 0 and addr < mods[i][0] + mods[i][1]:
            module = mods[i]
            rows.append("%s + 0x%x" % (module[2] or "unnamed", addr - module[0]))
        reg = region_of(regions, addr)
        rows.append("in a %s %s at 0x%012X + 0x%x" % (STATE.get(reg[2], hex(reg[2])),
                    REGION.get(reg[4], hex(reg[4])), reg[0], addr - reg[0]) if reg else "no committed memory here")
        if map_rows and map_owner and module and map_owner[0] == module[0]:
            rva = addr - map_owner[0]
            k = bisect.bisect_right(map_rows, rva) - 1
            if k >= 0:
                rows.append("function %s%s" % (map_names[k], "" if map_rows[k] == rva else " + 0x%x" % (rva - map_rows[k])))
        return "; ".join(rows)

    def describe(addr, label):
        print("%s 0x%016X   %s" % (label, addr, where(addr)))

    size, rva = d.streams[EXCEPTION][0]
    body = d.read(rva, size)
    thread_id = struct.unpack("<I", body[:4])[0]
    code, flags, nxt, ip, param_count = struct.unpack("<IIQQI", body[8:32])
    params = struct.unpack("<15Q", body[32:152])
    print("\n== what faulted ==")
    print("exception code      0x%08X%s" % (code, "   access violation" if code == 0xC0000005 else ""))
    print("faulting thread     %u" % thread_id)
    print("the instruction     %s   (0x%016X)" % (where(ip), ip))
    describe(params[1], "%s attempted   " % ("write" if params[0] >> 63 else "read"))
    if param_count >= 3 and params[2]:
        describe(params[2], "third parameter ")

    body, stride = records(d, THREAD_LIST, count_of(d, THREAD_LIST))
    print("\n== thread %u ==" % thread_id)
    entry = None
    for n in range(count_of(d, THREAD_LIST)):
        p = 4 + n * (stride or 64)
        if struct.unpack("<I", body[p:p + 4])[0] == thread_id:
            entry = body[p:p + (stride or 64)]
            break
    if entry is None:
        print("  thread not in the dump")
        sys.exit(0)
    teb = struct.unpack("<Q", entry[16:24])[0]
    stack_start, stack_size = struct.unpack("<QQ", entry[24:40])
    ctx = None
    for off in range(24, len(entry) - 3):
        if struct.unpack("<I", entry[off:off + 4])[0] == SIZE_OF_AMD64_CONTEXT:
            for rva_at in (off + 8, off + 16):
                spot = struct.unpack("<I", entry[rva_at:rva_at + 4])[0] if rva_at + 4 <= len(entry) else 0
                if spot:
                    candidate = d.read(spot, SIZE_OF_AMD64_CONTEXT)
                    if struct.unpack("<Q", candidate[CONTEXT_RIP:CONTEXT_RIP + 8])[0] == ip:
                        ctx = candidate
                        break
            if ctx:
                break
    if ctx is None:
        print("  no matching register record")
        sys.exit(0)
    rsp, rbp = struct.unpack("<QQ", ctx[CONTEXT_RSP:CONTEXT_RSP + 8]), None
    rsp = struct.unpack("<Q", ctx[CONTEXT_RSP:CONTEXT_RSP + 8])[0]
    rbp = struct.unpack("<Q", ctx[CONTEXT_RBP:CONTEXT_RBP + 8])[0]
    print("  rsp     0x%016X   %s" % (rsp, where(rsp)))
    print("  rbp     0x%016X   %s" % (rbp, where(rbp)))
    for off, name in REGISTERS:
        print("  %-4s      0x%016X" % (name, struct.unpack("<Q", ctx[off:off + 8])[0]))
    print("  stack recorded for the thread: 0x%016X .. 0x%016X" % (stack_start, stack_start + stack_size))
    if teb:
        raw = d.peek(teb, 0x40, blocks, starts)
        if raw:
            pairs = []
            vals = [x for x in struct.unpack("<8Q", raw[:64])]
            for i in range(8):
                for j in range(i + 1, 8):
                    lo, hi = min(vals[i], vals[j]), max(vals[i], vals[j])
                    if hi - lo > 0x2000 and lo and lo < 0x7FFFFFFFFFFF and lo <= rsp <= hi:
                        pairs.append((i, lo, j, hi))
            for i, lo, j, hi in pairs:
                print("  thread control block: 0x%016X + 0x%x = 0x%016X, +0x%x = 0x%016X"
                      % (teb, i * 8, lo, j * 8, hi))
                print("    so the stack runs from 0x%016X down to 0x%016X (%s bytes usable at the crash)"
                      % (hi, lo, format(hi - rsp, ",")))
                reach = params[1]
                inside = lo - 0x10000 <= reach <= hi
                print("    the touched address is %s this stack"
                      % ("inside it" if inside else "%s its bottom by %s bytes"
                         % ("just below" if reach < lo else "far above",
                            format(abs(reach - lo) if reach < lo else abs(reach - hi), ","))))

    print("\n== code addresses still on that stack (newest first) ==")
    hits = 0
    for off in range(0, a.scan, 8):
        raw = d.peek(rsp + off, 8, blocks, starts)
        if not raw:
            break
        value = struct.unpack("<Q", raw)[0]
        i = bisect.bisect_right(mstarts, value) - 1
        if i < 0 or value >= mods[i][0] + mods[i][1] or "ntdll" in mods[i][2].lower():
            continue
        print("  +0x%-6x %s" % (off, where(value)))
        hits += 1
        if hits >= 40:
            print("  ... stopped after 40")
            break
    if not hits:
        print("  nothing readable on the stack points at a loaded module")

    if a.search:
        print("\n== addresses asked about ==")
        for item in a.search:
            describe("", int(item, 16))
    print("\ndump %s (%s bytes)" % (os.path.basename(a.dump), format(os.path.getsize(a.dump), ",")))


if __name__ == "__main__":
    main()
