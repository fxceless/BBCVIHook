"""Compare a local release to pinned SDK declarations using only BBC test fixtures."""
from pathlib import Path
import csv
import re
import subprocess
import sys
import tempfile
import pefile

BASE = Path(__file__).resolve().parents[1]
REF = BASE / 'build/ref-054'
VICE = 'vicehook-a91d04538361aacdb3ab553ce732d128ee76a3dd'
VISE = 'VISE-8356152168e12b986cc3365651f4fd9e9b44b514'


def sdk_names():
    inc = (REF / VICE / 'sdk/inc/main.h').read_text(encoding='utf8')
    native = set(re.findall(r'^VH_API .*?\b(\w+)\(', inc, re.M))
    header = (REF / VISE / 'sdk/include/vise.h').read_text(encoding='utf8')
    wire = {}
    for tag in ('host', 'draw', 'anim_pose'):
        body = header.split(f'typedef struct vise_{tag}_api_v1 {{')[1].split('}')[0]
        wire[tag] = re.findall(r'VISE_CALL \*(\w+)\)', body)
    types = (REF / VISE / 'sdk/luau/vise.d.luau').read_text(encoding='utf8')
    types = re.sub(r'--[^\n]*', '', types)
    tables = dict(re.findall(r'^type (Vise\w*Api) = \{(.*?)^\}', types, re.M | re.S))

    def walk(table, prefix='vise'):
        for name, sig in re.findall(r'^    (\w+):\s*(\(|Vise\w*Api\b)', tables[table], re.M):
            path = prefix + '.' + name
            if sig == '(':
                yield path
            else:
                yield from walk(sig, path)

    return native, wire, set(walk('ViseApi'))


def native_inventory():
    header = (REF / VISE / 'sdk/include/vise_natives.hpp').read_text(encoding='utf8')
    mapping = {ns + '::' + key: value for ns, block in re.findall(r'namespace (\w+) \{(.*?)\n\}', header, re.S)
               for key, value in re.findall(r'uint64_t (\w+) = 0x(\w{16})ULL', block)}
    vice_header = (REF / VICE / 'sdk/inc/natives.h').read_text(encoding='utf8')
    vice_ids = set(re.findall(r'0x([0-9A-F]{16})ull', vice_header))
    local = set(re.findall(r'\{0x(\w{16})ULL,', (BASE / 'src/index.inc').read_text()))
    if len(local)!=6829 or set(mapping.values())!=local or vice_ids!=local:
        raise ValueError('native ID sets differ')
    print('Common game native IDs',len(local))
    return mapping


def implementation_inventory(exports, lua):
    """Cross-check public entry points against the pinned implementation files.

    Read wire identifiers for testing only. Never include upstream source or
    the generated lookup inputs in the distributed kit.
    """
    def read_tree(root):
        return '\n'.join(p.read_text(encoding='utf8', errors='replace')
                         for p in sorted(root.rglob('*')) if p.suffix in ('.cpp', '.h', '.hpp', '.cc'))

    actual=set(re.findall(r'^VH_API [^\n(]*?\b(\w+)\(', read_tree(REF/VICE/'src'),re.M))
    if actual!=exports:
        raise ValueError('ViceHook declaration / implementation mismatch: '+str(sorted(actual^exports)))
    root=REF/VISE
    bindings=read_tree(root/'plugins/luau/src')
    observed=set(re.findall(r'"(vise\.[a-z0-9_]+(?:\.[a-z0-9_]+)*)"',bindings))
    # Registry keys, filenames and event names are not function bindings.
    observed-=set('vise.ini vise.save.new_game vise.time.os vise.vfs.anim_registered'.split())
    if observed!=lua-{'vise.wait'}:
        raise ValueError('Review Luau names: '+str(sorted(observed^(lua-{'vise.wait'}))))
    headers=read_tree(root/'core/include/vise')+'\n'+(root/'sdk/include/vise_story.hpp').read_text(encoding='utf8')
    core=read_tree(root/'core/src')
    keys=dict(re.findall(r'\b(\w+)_hash\s*=\s*0x([a-fA-F0-9]{16})[uU]',headers))
    entries={name:keys[tag].upper() for tag,name in
             re.findall(r'\b(\w+)_name\s*=\s*"(VISE::_\w+)"',headers) if tag in keys}
    for tag,name in re.findall(r'offer\(story::(\w+)_hash,\s*\w+,\s*"(VISE::_\w+)"',core):
        entries[name]=keys[tag].upper()
    for pat in (r'\{\s*0x(\w{16})ull,\s*[\w&:]+,\s*"(VISE::_\w+)"',
                r'register_native\(0x(\w{16})ull,\s*[^;]*?"(VISE::_\w+)"'):
        for value,name in re.findall(pat,core):
            entries[name]=value.upper()
    declared=set(re.findall(r'^\s*\| "(VISE::_\w+)"',(root/'sdk/luau/vise.d.luau').read_text(encoding='utf8'),re.M))
    if not declared<=entries.keys() or len(entries)!=len(set(entries.values())):
        raise ValueError('Missing or ambiguous VISE service IDs')
    print('Registry names outside Luau declarations',sorted(entries.keys()-declared))
    return entries


def probe(build, native=None):
    dll = build / 'compat/Release/ViceHook.dll'
    with pefile.PE(str(dll)) as pe:
        exports = {s.name.decode() for s in pe.DIRECTORY_ENTRY_EXPORT.symbols if s.name}
    test = build / 'tests/asi/Release/luau_test.exe'
    with tempfile.TemporaryDirectory(dir=build) as temp:
        Path(temp, 'bbc_api_inventory.luau').write_text("""
local function walk(t,prefix)
    for k,v in pairs(t) do
        if type(v) == "function" then vise.log("bbc-export " .. prefix .. "." .. k)
        elseif type(v) == "table" then walk(v,prefix.."."..k) end
    end
end
walk(vise,"vise")
""", encoding='utf8')
        if native:
            # A throwaway client asks the compiled VM for every public name.
            # Only test results, never the reference table, go in the report.
            body = ['local resolve=vise.native.resolve']
            for key, value in sorted(native.items()):
                body.append(f'assert(resolve("{key}")=="0x{value}","wrong native: {key}")')
            body.append('vise.log("native inventory passed")')
            Path(temp, 'bbc_names.luau').write_text('\n'.join(body), encoding='ascii')
        before = set(test.parent.glob('*/scripts-host/vise.log'))
        subprocess.run([test, dll, build / 'tests/Release/vise_fixture.dll', temp],
                       check=True, stdout=subprocess.DEVNULL, timeout=40)
        logs = set(test.parent.glob('*/scripts-host/vise.log')) - before
        contents = [p.read_text(encoding='utf8') for p in logs]
        names = [set(re.findall(r'bbc-export (vise[\w.]+)', data)) for data in contents]
        if native and not any('native inventory passed' in data for data in contents):
            raise RuntimeError('unverified name inventory')
        actual, = [row for row in names if row]
        if not {'vise.log', 'vise.gameui.phone.app_add'} <= actual:
            raise RuntimeError('incomplete host probe')
    return exports, actual


def main(old, new, out):
    native, wire, lua = sdk_names()
    targets=native_inventory()
    builtins=implementation_inventory(native,lua)
    services='\n'.join((BASE/'src'/file).read_text(encoding='utf8')
                       for file in ('script_natives.cpp','community.inc','communications.inc'))
    handlers=set(re.findall(r'name=="(VISE::_\w+)"',services))
    if not handlers<=builtins.keys():
        raise ValueError('No reference ID for '+str(sorted(handlers-builtins.keys())))
    to_check={key:builtins[key] for key in sorted(handlers)}
    a, b = probe(Path(old)), probe(Path(new),{**targets,**to_check})
    print('Verified name lookups',len(targets))
    print('Verified built-in service lookups',len(to_check))
    rows = []
    inbox={'vise.gameui.phone.'+name for name in
                 ('reminders','reminder_add','feed_post','message_send','picture_set')}
    inputs={'paintNearest','vehiclePaintNearest','vehiclePartValue'}
    limits={name:'game_stream' for name in ('textureSwapAdd','textureSwapRemove','textureSwapReads','textureReplace')}
    limits.update({name:'game_frame' for name in ('presentRegister','presentSeen','presentUnregister','captureScreen','captureScreenState')})
    limits.update({'vise.gameui.'+name:'slot_companion' for name in ('save_get','save_set','save_reset')})
    limits.update({'vise.gameui.map.'+name:'native_map' for name in ('row_add','row_remove')})
    for i, (group, names) in enumerate([('ViceHook', native), ('VISE Luau', lua)]):
        for name in sorted(names):
            rows.append([group, name, 'bound' if name in a[i] else 'absent',
                         'absent' if name not in b[i] else 'bbc_inbox' if name in inbox else
                         'data_required' if name in inputs else limits.get(name,'bound')])
        print(group, 'SDK', len(names), 'before', len(names & a[i]), 'after', len(names & b[i]))
        if (names & a[i]) - b[i]:
            raise ValueError('lost bindings: ' + str((names & a[i]) - b[i]))
    bridge = (BASE / 'src/bridge_abi.h').read_text()
    for tag, names in wire.items():
        print('C ABI', tag, len(names))
        layout = {'host':'Api', 'draw':'Canvas', 'anim_pose':'PoseApi'}.get(tag)
        aliases = dict(zip('draw_rect_gradient push_clip_rect pop_clip_rect create_canvas update_canvas draw_canvas destroy_canvas'.split(),
                           'gradient push pop create update draw destroy'.split()))
        if layout:
            body = bridge.split('struct ' + layout + ' {')[1].split('};')[0]
            pos = 0
            for name in names:
                pos = body.index(aliases.get(name, name), pos) + len(aliases.get(name, name))
        for name in names:
            state = 'slot' if layout else 'absent'
            rows.append(['VISE C ' + tag, name, 'absent' if tag=='anim_pose' else state, state])
    initial={'_CREATE_PED','_CREATE_VEHICLE','_SHOW_OBJECTIVE','_CLEAR_OBJECTIVE','_GET_TEXT_LABEL',
             '_SET_TEXT_LABEL','_CLEAR_TEXT_LABEL'}
    for name in sorted(builtins):
        rows.append(['VISE builtin',name,'handler' if name[6:] in initial else 'absent',
                     'handler' if name in handlers else 'absent'])
    print('VISE named services',len(handlers),'of',len(builtins))
    with open(out, 'w', newline='', encoding='utf8') as file:
        writer = csv.writer(file)
        writer.writerow(['surface', 'function', '0.5.3', 'candidate'])
        writer.writerows(rows)


if __name__ == '__main__':
    main(*sys.argv[1:])
