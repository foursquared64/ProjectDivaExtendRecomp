"""Summarise the relocation records of a decrypted PSP module.

A PSP module is relocatable. Each record says which segment the patched word
lives in (offset base) and which segment the address it builds points into
(address base). A loader that puts the module at address 0 can skip records
whose address base is segment 0, but not the others: those addresses are
relative to the start of a later segment, so that segment's start still has
to be added.

    python prx_relocs.py <module> [address ...]

Prints the segments, a count of records per (type, offset base, address base),
and every record that patches one of the given addresses.
"""
import struct
import sys
from collections import Counter

TYPES = {0: "NONE", 2: "32", 4: "26", 5: "HI16", 6: "LO16", 7: "GPREL16"}


def main():
    data = open(sys.argv[1], "rb").read()
    wanted = {int(a, 16) for a in sys.argv[2:]}
    phoff, = struct.unpack_from("<I", data, 0x1C)
    phentsize, phnum = struct.unpack_from("<HH", data, 0x2A)
    segs = []
    for i in range(phnum):
        t, off, vaddr, _, filesz, memsz, flags, _ = struct.unpack_from(
            "<8I", data, phoff + i * phentsize)
        segs.append((t, off, vaddr, filesz, memsz))
        print("segment %d: type 0x%08X offset 0x%X vaddr 0x%X filesz 0x%X memsz 0x%X"
              % (i, t, off, vaddr, filesz, memsz))

    counts = Counter()
    for t, off, _, filesz, _ in segs:
        if t != 0x700000A0:
            continue
        for p in range(off, off + filesz, 8):
            r_offset, r_info = struct.unpack_from("<II", data, p)
            kind = r_info & 0xFF
            ofs_base = (r_info >> 8) & 0xFF
            addr_base = (r_info >> 16) & 0xFF
            counts[(kind, ofs_base, addr_base)] += 1
            where = r_offset + (segs[ofs_base][2] if ofs_base < len(segs) else 0)
            if where in wanted:
                word, = struct.unpack_from("<I", data, segs[ofs_base][1] + r_offset)
                print("record at 0x%08X: type %s offset base %d address base %d word 0x%08X"
                      % (where, TYPES.get(kind, kind), ofs_base, addr_base, word))

    for (kind, ofs_base, addr_base), n in sorted(counts.items()):
        print("%8d records: type %-7s offset base %d address base %d"
              % (n, TYPES.get(kind, kind), ofs_base, addr_base))


if __name__ == "__main__":
    main()
