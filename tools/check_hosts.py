"""Check BBC SDK v1 exports in local host DLLs without loading them. Requires pefile."""
import hashlib
from pathlib import Path
import sys
import pefile

required = {b'bbc_sdk_' + name for name in
            [b'version', b'log', b'register_switch', b'register_choice', b'set_dynamic_label', b'detour']}


def inspect(path):
    pe = pefile.PE(str(path), fast_load=True)
    pe.parse_data_directories(directories=[pefile.DIRECTORY_ENTRY['IMAGE_DIRECTORY_ENTRY_EXPORT']])
    exports = {s.name: s for s in pe.DIRECTORY_ENTRY_EXPORT.symbols}
    if pe.FILE_HEADER.Machine != 0x8664 or not required.issubset(exports):
        return 'missing x64 SDK exports'
    # A different code sequence needs manual review. Never run a DLL for this test.
    version = exports[b'bbc_sdk_version']
    if pe.get_data(version.address, 6) != bytes.fromhex('b8 01 00 00 00 c3'):
        return 'unconfirmed SDK version'
    return 'SDK v1 exports present'


if __name__ == '__main__':
    seen = set()
    good = 0
    for arg in sys.argv[1:]:
        p = Path(arg)
        digest = hashlib.sha256(p.read_bytes()).digest()
        if digest in seen:
            continue
        seen.add(digest)
        status = inspect(p)
        print(f'{p}  {status}')
        good += int(status == 'SDK v1 exports present')
    print(f'{good}/{len(seen)} distinct binaries have the required SDK v1 exports')
    if not seen or good != len(seen):
        sys.exit(1)
