"""Offline argument audit for the reviewed 1.0.2.1 native wrappers. Needs Capstone and pefile."""
import csv
from pathlib import Path
import re
import sys

import capstone
import pefile
from capstone.x86 import X86_OP_MEM, X86_REG_RAX


def observe(md, code, address):
    """Collect direct loads, without inferring a type from an integer or pointer."""
    accesses = set()
    result = False
    args = False
    context = 'rcx'
    for ins in md.disasm(code, address):
        if ins.mnemonic == 'mov' and ins.op_str in ('rsi, rcx', 'rdi, rcx', 'rbx, rcx', 'r14, rcx'):
            context = ins.op_str.split(',')[0]
        if args:
            for op in ins.operands:
                if op.type != X86_OP_MEM or op.mem.base != X86_REG_RAX:
                    continue
                offset = op.mem.disp
                if offset < 0 or offset % 8 or op.mem.index or not op.access & capstone.CS_AC_READ:
                    raise ValueError(f'Unexpected argument read at {ins.address:x}')
                accesses.add((offset // 8, op.size * 8))
            if ins.mnemonic == 'call' or X86_REG_RAX in ins.regs_access()[1]:
                args = False
        if ins.op_str == f'rax, qword ptr [{context}]':
            args = True
        if f'qword ptr [{context} + 8]' in ins.op_str:
            result = True
    return sorted(accesses), result


def inspect(md, code, address):
    accesses, result = observe(md, code, address)
    reads = {n for first, bits in accesses for n in range(first, first + (bits + 63) // 64)}
    # CLEAR_PED_TASKS leaves the fourth slot reserved on 1.0.2.1.
    if address == 0x044BD540 and reads == {0, 1, 2, 4, 5, 6}:
        reads.add(3)
    if reads != set(range(len(reads))):
        raise ValueError(f'Non-contiguous argument reads at {address:x}')
    return len(reads), result


def verify(exe, write=False):
    root = Path(__file__).resolve().parents[1]
    catalog = {int(h, 16): (int(r, 16), int(d)) for h, r, d in
               re.findall(r'{0x(\w+)ULL, 0x(\w+), (\d+)}', (root / 'src/index.inc').read_text())}
    pe = pefile.PE(exe, fast_load=True)
    md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)
    md.detail = True
    rows = list(csv.DictReader((root / 'sdk/natives.csv').read_text().splitlines()))
    names = {int(r['id'], 16): r['native'] for r in rows}
    checked = 0
    for row in rows:
        key = int(row['id'], 16)
        address, delta = catalog[key]
        if int.from_bytes(pe.get_data(address + delta, 8), 'little') != key:
            raise ValueError(f'Unexpected handler at {address:x}')
        got = inspect(md, pe.get_data(address, delta - 5), address)
        expected = int(row['slots']), row['returns'] != 'void'
        if got != expected:
            raise ValueError(f"{row['native']} expected {expected}, observed {got}")
        checked += 1
    print(f'Checked slot counts and result presence for {checked} named native wrappers')
    lines = ['id,name,wrapper_rva,observed_reads_slot_and_bits,result_pointer_seen']
    for key, (address, delta) in sorted(catalog.items()):
        if int.from_bytes(pe.get_data(address + delta, 8), 'little') != key:
            raise ValueError(f'Unexpected handler at {address:x}')
        try:
            reads, result = observe(md, pe.get_data(address, delta - 5), address)
            evidence = ' '.join(f'{s}/{bits}' for s, bits in reads)
            seen = 'yes' if result else ''
        except ValueError:
            evidence, seen = '', ''
        lines.append(f'0x{key:016X},{names.get(key, "")},0x{address:08X},{evidence},{seen}')
    reference = root / 'sdk/catalog.csv'
    output = '\n'.join(lines) + '\n'
    if write:
        reference.write_bytes(output.encode('ascii'))
    elif reference.read_text() != output:
        raise ValueError('Stale sdk/catalog.csv')
    print(f'Checked reference data for {len(catalog)} VI native IDs')


if __name__ == '__main__':
    verify(sys.argv[1], '--write' in sys.argv[2:])
