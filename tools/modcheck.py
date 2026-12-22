"""Inspect Windows mods in bulk. No modules or game code are executed."""
import argparse
from collections import Counter
import json
from pathlib import Path, PurePosixPath
import sys
from zipfile import ZipFile, BadZipFile

try:
    import pefile
except ImportError:
    sys.exit("modcheck requires pefile. Install with python -m pip install pefile")

HERE = Path(__file__).resolve().parent
# Optional probes seen in client binaries. Static and delay imports are always
# checked independently, including unknown and ordinal-only entry points.
PROBES = set("""createFont holdGameSaves audioStop requestPluginReload setHookKey
setPerfLog audioPlay getHookKey autosaveRunning unloadHandlerRegister""".split())
MAX_BINARY = 128 * 1024 * 1024
MAX_ARCHIVE = 1024 * 1024 * 1024


def inspect(data, available):
    with pefile.PE(data=data, fast_load=True) as pe:
        if pe.FILE_HEADER.Machine != 0x8664:
            return {'type': 'unsupported architecture'}
        pe.parse_data_directories(directories=[0, 1, 13])
        exports = {s.name for s in getattr(getattr(pe, 'DIRECTORY_ENTRY_EXPORT', None), 'symbols', [])}
        imports = {}
        for group in ['DIRECTORY_ENTRY_IMPORT', 'DIRECTORY_ENTRY_DELAY_IMPORT']:
            for module in getattr(pe, group, []):
                imports.setdefault(module.dll.lower(), set()).update(
                    e.name.decode('ascii', 'replace') if e.name else f'#{e.ordinal}' for e in module.imports)
        required = imports.get(b'vicehook.dll', set())
        if exports & {b'bbc_vice_bind_v1', b'bbcviGetApi', b'bbc_luau_input_v1'}:
            return {'type': 'BBC runtime'}
        if b'getHookVersion' in exports and b'scriptRegister' in exports:
            return {'type': 'other script runtime', 'status': 'exclude from BBC installation'}
        if b'vise_plugin_init' in exports:
            missing = sorted(required - available)
            return {'type': 'VISE native plugin', 'required': sorted(required), 'missing_imports': missing,
                    'status': 'missing imports' if missing else 'check host capabilities and companion scripts'}
        if b'shvi_plugin_load' in exports:
            return {'type': 'ScriptHook VI plugin', 'status': 'separate ABI required'}
        if b'bbc_mod_init' in exports or b'bbcvi_plugin_v1' in exports or b'bbcvihook.dll' in imports:
            plugin = 'host' if b'bbc_mod_init' in exports else 'script'
            return {'type': 'BBC plugin', 'entry': plugin, 'missing_imports': sorted(required - available)}
        references = b'vicehook.dll' in data.lower() or 'vicehook.dll'.encode('utf-16le') in data.lower()
        possible = {n for n in available | PROBES if n.encode('ascii') + b'\0' in data} - required if references else set()
        if not required and not possible and b'ViceHookOnLoad' not in exports:
            return {'type': 'unclassified native DLL/ASI', 'status': 'check author instructions'}
        missing = sorted(required - available)
        kind = 'ViceHook import' if required else (
            'ViceHook entry' if b'ViceHookOnLoad' in exports else 'possible dynamic ViceHook API')
        return {'type': kind,
                'required': sorted(required), 'missing_imports': missing,
                'possible_dynamic': sorted(possible), 'unmatched_dynamic': sorted(possible - available),
                'status': 'missing imports' if missing else 'requires runtime verification'}


def input_files(path):
    if path.is_dir():
        for child in sorted(path.rglob('*')):
            if child.is_file() and not child.is_symlink() and child.suffix.lower() in ('.asi','.dll','.luau','.zip'):
                yield child
    else:
        yield path


def scan(path, available):
    def result(name, size, read):
        if size > MAX_BINARY:
            return {'file': name, 'type': 'too large'}
        try:
            return {'file': name, **inspect(read(), available)}
        except (OSError, ValueError, RuntimeError, pefile.PEFormatError, BadZipFile) as err:
            return {'file': name, 'type': 'error', 'detail': str(err)}
    for file in input_files(path):
        try:
            if file.suffix.lower() == '.zip':
                with ZipFile(file) as z:
                    used = scripts = 0
                    for entry in z.infolist():
                        suffix = PurePosixPath(entry.filename).suffix.lower()
                        if suffix == '.luau':
                            scripts += 1
                        elif suffix in ('.dll', '.asi'):
                            used += entry.file_size
                            if used > MAX_ARCHIVE:
                                raise ValueError("Archive inspection limit exceeded")
                            yield result(f'{file}!{entry.filename}', entry.file_size, lambda: z.read(entry))
                    if scripts:
                        yield {'file': str(file), 'type': 'Luau scripts', 'count': scripts}
            elif file.suffix.lower() == '.luau':
                yield {'file': str(file), 'type': 'Luau scripts', 'count': 1}
            else:
                yield result(str(file), file.stat().st_size, file.read_bytes)
        except (OSError, BadZipFile, ValueError) as err:
            yield {'file': str(file), 'type': 'error', 'detail': str(err)}


def default_bridge():
    relative = Path("mods/BBCVIHook/compat/ViceHook.dll")
    bundled=HERE.parent/relative
    return bundled if bundled.is_file() else HERE.parent/"dist"/relative


def bridge_exports(path):
    with pefile.PE(str(path), fast_load=True) as pe:
        pe.parse_data_directories(directories=[0])
        names = {e.name.decode('ascii') for e in pe.DIRECTORY_ENTRY_EXPORT.symbols if e.name}
        if 'bbc_vice_bind_v1' not in names:
            raise ValueError("Choose the BBCVIHook compatibility DLL")
        return names


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    default = default_bridge()
    parser.add_argument('--bridge', type=Path, default=default)
    parser.add_argument('paths', type=Path, nargs='+')
    args = parser.parse_args()
    exports = bridge_exports(args.bridge)
    results = [r for p in args.paths for r in scan(p, exports)]
    print(json.dumps({'results': results, 'missing_by_frequency': Counter(
        name for row in results for name in row.get('missing_imports', [])),
        'unmatched_dynamic_by_frequency': Counter(
        name for row in results for name in row.get('unmatched_dynamic', []))}, indent=2))
    sys.exit(any(r.get('missing_imports') or r['type'] == 'error' for r in results))
