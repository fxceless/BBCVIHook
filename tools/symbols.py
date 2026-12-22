"""Build the name index from game facts and an independently verified local RVA index.

Input is a TSV of qualified function name, hexadecimal id, hexadecimal RVA, cell count.
Reference for name spellings and register counts: ragetools/vi-natives dist
e1fc1bdeb6a6d87d8c51b0547f2f4314dc65d49b. Only exact game matches are accepted.
"""
from pathlib import Path
import re
import sys

src=Path(__file__).resolve().parents[1]/'src'
index={int(h,16):int(r,16) for h,r in re.findall(r'\{0x([0-9A-F]+)ULL, 0x([0-9A-F]+),',
                                               (src/'index.inc').read_text('ascii'))}
rows={}
used=set()
for line in Path(sys.argv[1]).read_text('ascii').splitlines():
    name,value,address,cells=line.split('\t')
    key=int(value,16)
    if not re.fullmatch(r'\w+::\w+',name) or name in rows or key in used:
        raise ValueError(f'Invalid or duplicate function {name}')
    if index.get(key)!=int(address,16):
        raise ValueError(f'Game wrapper differs at {name} {key:X} {index.get(key)} {address}')
    rows[name]=(key,int(cells))
    used.add(key)
if len(used)!=len(index) or not index:
    raise ValueError('Incomplete index')
print(len(rows),'individually verified game wrapper IDs and RVAs')
(src/'native_names.inc').write_bytes(''.join(
    f'{{"{name}",0x{rows[name][0]:016X}ULL}},\n' for name in sorted(rows)).encode('ascii'))
(src/'native_widths.inc').write_bytes(''.join(
    f'{{0x{key:016X}ULL,{n}}},\n' for key,n in sorted(rows.values())).encode('ascii'))
