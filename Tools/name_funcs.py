import struct
import sys

# 1) Use the program's exception directory to find the exact function that
#    owns each queried image-relative offset.
# 2) Name it by comparing its bytes (relocation sites masked) against every
#    function in the given object files.

EXE = sys.argv[1]
OBJS = []
QUERIES = []
for arg in sys.argv[2:]:
    if arg.lower().endswith(".obj"):
        OBJS.append(arg)
    else:
        QUERIES.append(int(arg, 0))

data = open(EXE, "rb").read()
pe = struct.unpack_from("<I", data, 0x3C)[0]
sections = struct.unpack_from("<H", data, pe + 6)[0]
opt_size = struct.unpack_from("<H", data, pe + 20)[0]
magic = struct.unpack_from("<H", data, pe + 24)[0]
exc_rva, exc_size = struct.unpack_from("<II", data, pe + 24 + 112 + 3 * 8)

secs = []
off = pe + 24 + opt_size
for i in range(sections):
    c = data[off + i * 40: off + i * 40 + 40]
    name = c[:8].split(b"\0")[0].decode("latin1")
    vsize, va, rawsize, rawptr = struct.unpack_from("<IIII", c, 8)
    secs.append((name, va, vsize, rawptr, rawsize))


def rva_to_file(rva):
    for _n, va, vsize, rawptr, rawsize in secs:
        if va <= rva < va + max(vsize, rawsize):
            return rawptr + (rva - va)
    raise SystemExit("rva outside every section: " + hex(rva))


pfile = rva_to_file(exc_rva)
count = exc_size // 12
entries = []
for i in range(count):
    begin, end, _unwind = struct.unpack_from("<III", data, pfile + i * 12)
    entries.append((begin, end))
entries.sort()
print("functions in the exception directory:", len(entries))


def owner(rva):
    lo, hi = 0, len(entries) - 1
    while lo <= hi:
        mid = (lo + hi) // 2
        b, e = entries[mid]
        if rva < b:
            hi = mid - 1
        elif rva >= e:
            lo = mid + 1
        else:
            return b, e
    return None


def obj_functions(path):
    o = open(path, "rb").read()
    _m, nsec, _t, symtab, nsyms, optsiz, _c = struct.unpack_from("<HHIIIHH", o, 0)
    soff = 20 + optsiz
    text = None
    text_index = None
    for i in range(nsec):
        c = o[soff + i * 40: soff + i * 40 + 40]
        if c[:8].split(b"\0")[0] == b".text":
            _vs, _va, rawsize, rawptr, relptr, _ln, nreloc = struct.unpack_from("<IIIIIIH", c, 8)
            text = (rawptr, rawsize, relptr, nreloc)
            text_index = i + 1
    rawptr, rawsize, relptr, nreloc = text
    body = o[rawptr:rawptr + rawsize]
    mask = bytearray(b"\x01" * rawsize)
    for i in range(nreloc):
        vaddr, _s, typ = struct.unpack_from("<IIH", o, relptr + i * 10)
        for b in range(8 if typ == 1 else 4):
            if vaddr + b < rawsize:
                mask[vaddr + b] = 0
    strings = o[symtab + nsyms * 18:]
    funcs = []
    i = 0
    while i < nsyms:
        rec = o[symtab + i * 18: symtab + i * 18 + 18]
        value, section, _typ, storage, aux = struct.unpack_from("<IhHBB", rec, 8)
        raw = rec[:8]
        if raw[:4] == b"\0\0\0\0":
            name = strings[struct.unpack_from("<I", raw, 4)[0]:]
            name = name[:name.index(b"\0")].decode("latin1")
        else:
            name = raw.split(b"\0")[0].decode("latin1")
        if section == text_index and storage in (2, 3) and not name.startswith("."):
            funcs.append((value, name))
        i += 1 + aux
    funcs.sort()
    out = []
    for i, (value, name) in enumerate(funcs):
        end = funcs[i + 1][0] if i + 1 < len(funcs) else rawsize
        out.append((name, value, end - value))
    return body, mask, out


objects = [(p, *obj_functions(p)) for p in OBJS]

for q in QUERIES:
    hit = owner(q)
    if not hit:
        print(hex(q), "-> no owning function in the exception directory")
        continue
    begin, end = hit
    size = end - begin
    fbytes = data[rva_to_file(begin): rva_to_file(begin) + size]
    print(hex(q), "-> function at", hex(begin), "..", hex(end),
          "size", size, " offset inside", hex(q - begin))
    named = 0
    for path, body, mask, funcs in objects:
        for name, value, fsize in funcs:
            if not (size <= fsize <= size + 15):
                continue
            ok = True
            for i in range(size):
                if mask[value + i] and body[value + i] != fbytes[i]:
                    ok = False
                    break
            if ok:
                print("    =", name, "in", path.split("\\")[-1])
                named += 1
    if not named:
        print("    (no byte-identical function in the given objects)")
