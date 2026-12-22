"""Reproduce the 1.0.2.1 handler index from a local EXE. No code is run or copied."""
import argparse
import bisect
import hashlib
from pathlib import Path
import re
import struct

SHA256 = 'e95020b2fa4a721db3df59fdecf75621730ac559d8835252f6c3b658d5a08993'
OUTPUT = Path(__file__).resolve().parents[1] / 'src' / 'index.inc'


def handlers(image):
    if hashlib.sha256(image).hexdigest() != SHA256:
        raise ValueError('Expected the original 1.0.2.1 game_scarlett_master.exe')
    pe, = struct.unpack_from('<I', image, 60)
    count, = struct.unpack_from('<H', image, pe + 6)
    size, = struct.unpack_from('<H', image, pe + 20)
    sections = {}
    for i in range(count):
        name, length, rva, _, offset = struct.unpack_from('<8sIIII', image, pe + 24 + size + 40*i)
        sections[name.rstrip(b'\0')] = rva, image[offset:offset+length]
    base, code = sections[b'.text']
    ranges = [(a-base, b-base) for a, b, _ in struct.iter_unpack('<III', sections[b'.pdata'][1])]
    starts = [a for a, _ in ranges]
    result = {}
    # cmp ctx->count, 0; [save ctx]; js self-identification path.
    # Only accept wrappers that store a constant id through *ctx->args and
    # branch back to the normal call path. Nine leaf functions omit unwind data.
    for m in re.finditer(rb'\x83\x79\x10\x00(?:[\x48\x49]\x89[\xce\xcf\xcb])?', code):
        p = m.end()
        if code[p] == 0x78:
            body = p + 2
            target = body + struct.unpack_from('<b', code, p+1)[0]
        elif code[p:p+2] == b'\x0f\x88':
            body = p + 6
            target = body + struct.unpack_from('<i', code, p+2)[0]
        else:
            continue
        if not body < target < body + 512:
            continue
        if not re.match(rb'[\x48\x49]\x8b[\x01\x03\x06\x07]\x48[\xb9\xba].{8}\x48\x89[\x08\x10]',
                        code[target:target+16], re.S):
            continue
        j = target + 16
        if code[j] == 0xeb:
            back = j + 2 + struct.unpack_from('<b', code, j+1)[0]
        elif code[j] == 0xe9:
            back = j + 5 + struct.unpack_from('<i', code, j+1)[0]
        else:
            raise ValueError(f'Unexpected branch at {base+j:x}')
        start, end = ranges[bisect.bisect_right(starts, m.start()) - 1]
        if end <= m.start():
            start, end = m.start(), starts[bisect.bisect_right(starts, m.start())]
        if back != body or j >= end or m.start() - start > 64 or start % 16:
            raise ValueError(f'Unexpected wrapper at {base+start:x}')
        ident, = struct.unpack_from('<Q', code, target + 5)
        if not ident or ident in result:
            raise ValueError(f'Invalid or duplicate id {ident:x}')
        result[ident] = (base+start, target+5-start)
    if len(result) != 6829 or len({a for a, _ in result.values()}) != len(result):
        raise ValueError(f'Unexpected catalog size or duplicate address ({len(result)})')
    return ''.join(f'{{0x{h:016X}ULL, 0x{rva:08X}, {delta}}},\n'
                   for h, (rva, delta) in sorted(result.items()))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('exe', type=Path)
    parser.add_argument('--write', action='store_true', help='regenerate src/index.inc')
    args = parser.parse_args()
    catalog = handlers(args.exe.read_bytes())
    if args.write:
        OUTPUT.write_bytes(catalog.encode('ascii'))
    elif OUTPUT.read_text(encoding='ascii') != catalog:
        raise SystemExit('Index does not match the supplied title')
    print(f'{len(catalog.splitlines())} unique native ids and handler addresses verified')
