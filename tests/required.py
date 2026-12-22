"""Check interface requirements observed in public releases, with no mod files in the kit."""
import sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
from modcheck import bridge_exports, scan, PROBES

base = set('nativeInit nativePush64 nativeCall nativeExists scriptRegister scriptWait'.split())
ui = set('drawRect drawText createTexture drawImage'.split())
spawn = set('spawnPed spawnVehicle spawnObject'.split())
controls = set('scriptUnregister blockGameInput keyboardHandlerRegister keyboardHandlerUnregister getGameVersion getGameBase logLine'.split())
required = {
    'Gloves.asi': base | ui | controls | {'showNotification'},
    'Kerosene.asi': base | ui | spawn | controls | {'getHookVersion'},
    'fight_club.dll': base | ui | spawn | {'showNotification'},
}
exports = bridge_exports(sys.argv[1])
if PROBES - exports:
    sys.exit(f"Missing optional probes: {PROBES - exports}")
for name, symbols in required.items():
    if symbols - exports:
        sys.exit(f'{name} missing {symbols - exports}')
    print(f'{name} {len(symbols)} names covered')
samples = list(scan(Path(sys.argv[2]), exports))
if samples[0].get('missing_imports') != [] or 'scriptRegister' not in samples[0]['required']:
    sys.exit('Failed to identify the test plugin')
for arg in sys.argv[3:]:
    for row in scan(Path(arg), exports):
        name = row['file'].split('!')[-1].split('/')[-1]
        if name in required:
            actual = set(row['possible_dynamic' if name == 'fight_club.dll' else 'required'])
            if actual != required[name]:
                sys.exit(f'{name} reference changed {actual ^ required[name]}')
            print(name, 'verified against ZIP')
