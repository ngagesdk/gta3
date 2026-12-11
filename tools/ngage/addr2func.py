"""Crash address -> function, from the linked ELF the toolchain keeps next to
the app (gta3.exe.elf, linked at 0x400000).

usage: addr2func.py <gta3.exe.elf> <address> [<address> ...] [--base 0xE0000000]

--base is where the device or emulator put the code: an address from the
crash log minus base plus 0x400000 is the ELF address. EKA2L1 (N-Gage) loads
the game's code at 0xE0000000 (pc 0xe015af28 -> CAutomobile::PreRender).
An address already in the ELF's range (0x400000...) is looked up as it is.
Standard library only.
"""
import argparse, bisect, struct, sys

LINK_BASE = 0x400000


def functions(path):
    d = open(path, 'rb').read()
    if d[:4] != b'\x7fELF':
        raise SystemExit('%s: not an ELF file' % path)
    shoff, = struct.unpack_from('<I', d, 0x20)
    shentsize, shnum, _ = struct.unpack_from('<HHH', d, 0x2e)
    secs = [struct.unpack_from('<10I', d, shoff + i * shentsize) for i in range(shnum)]
    def name(off, base):
        return d[base + off:d.index(b'\0', base + off)].decode('latin-1')
    syms = []
    for s in secs:
        if s[1] != 2:                               # SHT_SYMTAB
            continue
        strtab = secs[s[6]][4]
        for i in range(s[5] // 16):
            st_name, val, size, info, _, _ = struct.unpack_from('<IIIBBH', d, s[4] + i * 16)
            if info & 15 == 2 and val:              # STT_FUNC
                syms.append((val & ~1, size, name(st_name, strtab)))
    syms.sort()
    return syms


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    ap.add_argument('elf')
    ap.add_argument('address', nargs='+')
    ap.add_argument('--base', default='0xE0000000', help='load address of the code (default: EKA2L1)')
    args = ap.parse_args()
    syms = functions(args.elf)
    starts = [s[0] for s in syms]
    base = int(args.base, 16)
    for text in args.address:
        a = int(text, 16)
        elf = a if a < base else a - base + LINK_BASE
        i = bisect.bisect_right(starts, elf) - 1
        if i < 0:
            print('%s: before the first function' % text)
            continue
        start, size, fn = syms[i]
        where = '%s+0x%x' % (fn, elf - start)
        if size and elf - start >= size:
            where += ' (past its end: not in a known function)'
        print('%s -> 0x%x %s' % (text, elf, where))


if __name__ == '__main__':
    sys.exit(main())
