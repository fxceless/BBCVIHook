"""Inspect ZIPs and stage recognized mods into a fresh tree without running them."""
import argparse
from collections import Counter
from dataclasses import dataclass, field
import hashlib
import json
from pathlib import Path, PurePosixPath as PathInZip
import re
import shutil
import stat
import tempfile
from zipfile import ZipFile, BadZipFile

import pefile
from modcheck import inspect, bridge_exports, MAX_BINARY, MAX_ARCHIVE, HERE, default_bridge

DATA = {'.txt','.png','.jpg','.jpeg','.json','.ini','.tsv','.luau','.wav','.md',
        '.csv','.cfg','.toml','.xml','.ogg','.ttf','.otf','.webp','.bmp','.gif','.dds'}
LOADERS = {'vicehook.dll','vise_core.dll','viseloader.dll','vise.dll','vise.asi','vise-luau.asi',
           'xinput1_4.dll','dinput8.dll','version.dll','dxgi.dll','winmm.dll',
           'sdl3.dll','bbc_mods.dll','bbcvihook.dll','scripthookvi.dll'}
IGNORE = {'__macosx','.git','docs','tools','source','src','examples','licenses','installers'}
BRIDGE = 'BBCVIHook'
DEFAULT = default_bridge()
RUNTIME_CHECKS = {
    "Streamed textures use the BBC game storage service": {
        "textureSwapAdd", "textureReplace"},
    "Direct frame access requires the BBC host and a supported D3D12 queue": {"presentRegister", "captureScreen"},
    "This operation needs the optional archive utility or prepared assets": {
        "rpfModInstall", "rpfModList", "rpfModUninstall", "textureReplace", "thumbGet"},
    "Extra catalog data is needed": {"paintNearest", "vehiclePaintNearest", "vehiclePartValue"},
    "Each local story slot uses a separate companion file": {
        "vise.gameui.save_get", "vise.gameui.save_set", "vise.gameui.save_reset"},
}
RESERVED = re.compile(r'^(?:aux|prn|con|nul|conin\$|conout\$|(?:com|lpt)[0-9ﾂｹﾂｲﾂｳ])(?:\.|$)',re.I)
# Inventory of the BBC adapter from the disposable script host.
SUPPORTED = set("""
anim.dict_exists anim.graph.get_bool anim.graph.get_float anim.graph.get_hash anim.graph.get_int
anim.graph.has anim.graph.info anim.graph.list anim.graph.request_transition anim.graph.send_signal
anim.graph.set_bool anim.graph.set_float anim.graph.set_hash anim.graph.set_int
anim.graph.trigger_event anim.has_dict_loaded anim.hash anim.is_playing anim.list_custom anim.play
anim.pose.clear anim.pose.clear_all anim.pose.is_available anim.pose.set anim.pose.set_many
anim.release_dict anim.request_dict anim.stop audio.bank_loaded audio.bank_register
audio.bank_unregister audio.engine_bind audio.engine_unbind audio.listener audio.move audio.play
audio.play_at audio.playing audio.stop events.emit events.off events.on exports.call exports.has
exports.list exports.provide exports.revoke gameui.available gameui.cancel gameui.game_atlas
gameui.generation gameui.group gameui.group_close gameui.group_poll gameui.hud gameui.hud_poll
gameui.map.row_add gameui.map.row_remove gameui.map.sprite_add gameui.map.sprite_remove
gameui.map.sprite_swap gameui.map.style_add gameui.map.style_remove gameui.mission_flag
gameui.notice gameui.page gameui.page_close gameui.page_poll gameui.page_update gameui.pause.row_add
gameui.pause.row_remove gameui.phone.app_add gameui.phone.app_lock gameui.phone.app_poll
gameui.phone.app_remove gameui.phone.call_end gameui.phone.call_show gameui.phone.call_state
gameui.phone.call_update gameui.phone.contact_add gameui.phone.contact_choose
gameui.phone.contact_clear gameui.phone.contact_poll gameui.phone.contact_remove
gameui.phone.feed_post gameui.phone.home_apps gameui.phone.home_status gameui.phone.is_open
gameui.phone.label_rows gameui.phone.label_show gameui.phone.label_watch gameui.phone.message_send
gameui.phone.messages gameui.phone.open_app gameui.phone.overlay_set gameui.phone.picture_set
gameui.phone.reminder_add gameui.phone.reminders gameui.phone.screen_rect gameui.phone.screen_state
gameui.phone.select_poll gameui.phone.select_watch gameui.phone.selected_app
gameui.phone.set_screen_rect gameui.phone.unlocked_apps gameui.phone.wallpaper_set
gameui.phone_contact_add gameui.phone_contact_poll gameui.phone_contact_remove gameui.picture_bind
gameui.picture_load gameui.picture_release gameui.picture_rgba gameui.prompt gameui.prompt_hide
gameui.prompt_pressed gameui.radio.station_add gameui.radio.station_remove gameui.radio.tile_set
gameui.save_get gameui.save_reset gameui.save_set gameui.settings.row_add gameui.settings.row_remove
gameui.settings.section_add gameui.settings.section_remove gameui.status gameui.text_clear
gameui.text_key gameui.text_key_release gameui.text_override gameui.text_set gameui.texture_set
gameui.texture_set_release hot.keep hot.take input.is_down input.is_key_down input.just_pressed
input.pad_axis input.pad_backend input.pad_connected input.pad_is_down input.pad_just_pressed
input.pad_name input.pad_type item.is_available item.is_registered item.list_registered
item.register_wheel_item joaat joaat_lit log memory.read memory.read_string menu.poll_cmd menu.sync
mm3_64 native.available native.call native.handle_valid native.interface_call native.resolve on_tick
on_unload perf.now_ms perf.reset perf.stats platform shop.add_item shop.clear shop.is_available
shop.observed_collections shop.observed_count shop.remove_item spawn.add_rule spawn.available
spawn.clear spawn.is_enabled spawn.on_ped spawn.on_spawn spawn.on_vehicle spawn.remove
spawn.set_enabled spawn.stats stats storage.clear storage.get storage.keys storage.remove
storage.set story.flow_active_count story.flow_active_node story.flow_is_running
story.flow_pass_node story.flow_refresh story.flow_status story.is_mission_active
story.list_missions story.run_flow subtitle.clear subtitle.show time.clock time.date time.diff
time.now timer.after timer.cancel timer.clear timer.every ui.available ui.button ui.canvas_create
ui.canvas_destroy ui.canvas_draw ui.canvas_update ui.checkbox ui.draw_game_atlas ui.draw_image
ui.draw_line ui.draw_rect ui.draw_rect_gradient ui.draw_rect_outline ui.draw_text ui.draw_text_px
ui.load_font ui.measure_text ui.measure_text_px ui.on_hud ui.on_menu ui.pop_clip_rect ui.pop_color
ui.pop_font ui.push_clip_rect ui.push_color ui.push_font ui.same_line ui.separator ui.slider_float
ui.slider_int ui.text ui.viewport_size ui.window vehicle_addons.has vehicle_addons.list version wait
wardrobe.add wardrobe.count wardrobe.get wardrobe.has weapon.ammo_catalog weapon.can_register
weapon.catalog weapon.default_ammo weapon.find weapon.is_available weapon.is_registered
weapon.list_registered weapon.register weapon.registered_count
""".split())
CALL = re.compile(r'\bvise\.([a-zA-Z_]\w*(?:\.[a-zA-Z_]\w*)*)\s*\(')
REQUIRE = re.compile(r"""\brequire\s*[(,]?\s*["']([a-zA-Z0-9_-]+)["']""")

# Inventory optional type checks and protected calls separately. Local names
# may be reused across scopes, so these hints must not block an installation.
FIELD = r'[A-Za-z_]\w*(?:[.][A-Za-z_]\w*)+'
ALIAS = re.compile(r'\blocal\s+(\w+)\s*=\s*([^\n;]{0,220})')
CHECK = re.compile(rf'\b(?:type|pcall|xpcall)\s*\(\s*({FIELD})\s*[,)]')
NAMESPACES = {name.rsplit('.',1)[0] for name in SUPPORTED if '.' in name}
UNAVAILABLE_ON_1021 = set()
NAMESPACES.update("anim.pose anim.graph gameui.map gameui.radio spawn story shop item weapon wardrobe memory menu vehicle_addons".split())

def protected_calls(code):
    code=re.sub(r'\(\s*vise\s*::\s*any\s*\)', 'vise', code)
    paths={'vise':{''}}
    def expand(field):
        first,rest=field.split('.',1)
        return [prefix+'.'+rest if prefix else rest for prefix in paths.get(first,())]
    aliases=ALIAS.findall(code)
    for _ in range(3):
        for local,expr in aliases:
            for field in re.findall(FIELD,expr):
                for name in expand(field):
                    if name in NAMESPACES:
                        paths.setdefault(local,set()).add(name)
    found=set()
    for field in CHECK.findall(code):
        for name in expand(field):
            if name.rpartition('.')[0] in NAMESPACES and name not in NAMESPACES and (
                    name not in SUPPORTED or name in UNAVAILABLE_ON_1021):
                found.add('vise.'+name)
    return found

@dataclass
class Plan:
    path: Path
    digest: str = ''
    files: dict = field(default_factory=dict)
    components: dict = field(default_factory=dict)
    missing: set = field(default_factory=set)
    optional: set = field(default_factory=set)
    runtime_checks: set = field(default_factory=set)
    probes: set = field(default_factory=set)
    libraries: set = field(default_factory=set)
    skipped: list = field(default_factory=list)
    errors: list = field(default_factory=list)

    def check_runtime(self, names):
        called = set(names)
        self.runtime_checks.update(note for note,affected in RUNTIME_CHECKS.items() if called & affected)

    def report(self):
        return dict(archive=str(self.path),sha256=self.digest,components=self.components,
                    files=len(self.files),missing_imports=sorted(self.missing),
                    possible_gaps=sorted(self.optional),optional_script_checks=sorted(self.probes),
                    runtime_checks=sorted(self.runtime_checks),
                    excluded_binaries=self.skipped,
                    errors=self.errors,eligible=not self.errors)

def verify_path(name):
    parts = name.split('/')
    if any(p in ('','.','..') or p.endswith(('.',' ')) or RESERVED.match(p) or
           re.search(r'[\x00-\x1f<>:"\\|?*]',p) for p in parts):
        raise ValueError('Invalid archive path ' + repr(name))
    return PathInZip(name)

def fingerprint(stream):
    stream.seek(0)
    digest = hashlib.sha256()
    for data in iter(lambda: stream.read(1024*1024), b''):
        digest.update(data)
    stream.seek(0)
    return digest.hexdigest()

def route(name, row):
    kind = row['type']
    if kind == 'VISE native plugin':
        return BRIDGE + '/plugins'
    if kind == 'BBC plugin':
        return '' if row['entry']=='host' else BRIDGE
    if kind in ('ViceHook entry','ViceHook import'):
        return BRIDGE + '/vice'
    if kind == 'possible dynamic ViceHook API' and 'scriptRegister' in row['possible_dynamic']:
        # Standalone DLLs own their startup. ASIs need the bridge loaded first.
        return '' if name.suffix.lower()=='.dll' else BRIDGE + '/vice'
    return None

def analyze(plan, available):
    with plan.path.open('rb') as stream:
        plan.digest = fingerprint(stream)
        with ZipFile(stream) as archive:
            members, roots, scripts = {}, {}, set()
            total = 0
            if len(archive.infolist()) > 50000:
                raise ValueError('Too many files')
            for item in archive.infolist():
                if item.is_dir():
                    continue
                if item.orig_filename != item.filename or stat.S_ISLNK(item.external_attr >> 16):
                    raise ValueError('Invalid entry or symbolic link')
                p = verify_path(item.filename)
                if any(s.lower() in IGNORE for s in p.parts[:-1]):
                    continue
                if p.suffix.lower() not in DATA | {'.dll','.asi'}:
                    continue
                total += item.file_size
                if total>MAX_ARCHIVE or item.file_size>MAX_BINARY:
                    raise ValueError('Archive exceeds inspection limits')
                if item.flag_bits & 1:
                    raise ValueError('Encrypted ZIP entry')
                if p in members:
                    raise ValueError(f'Duplicate entry {p}')
                members[p] = item
                if p.suffix.lower()=='.luau':
                    if item.file_size > 4*1024*1024:
                        raise ValueError(f'Oversized script {p}')
                    parent = next((x for x in p.parents if x.name.lower()=='scripts'),None)
                    if parent is None:
                        parent = p.parent.parent if p.parent.name.lower()=='lib' else p.parent
                    scripts.add(parent)
                if p.suffix.lower() not in ('.dll','.asi'):
                    continue
                if p.name.lower() in LOADERS:
                    plan.skipped.append(str(p))
                    continue
                row = inspect(archive.read(item),available)
                dest = route(p,row)
                if dest is None:
                    plan.skipped.append(str(p))
                    if row['type']=='ScriptHook VI plugin':
                        plan.errors.append(f'{p} needs the separate ScriptHook VI ABI')
                    continue
                plan.components[str(p)] = row['type']
                plan.missing.update(row.get('missing_imports',[]))
                plan.optional.update(row.get('unmatched_dynamic',[]))
                plan.check_runtime(row.get('required',[])+row.get('possible_dynamic',[]))
                plan.files[str(p)] = str(PathInZip(dest)/p.name)
                roots.setdefault(p.parent,set()).add(dest)

            for p,item in members.items():
                if p.suffix.lower() not in DATA:
                    continue
                parent = next((x for x in p.parents if x in scripts or x in roots),None)
                if parent is None:
                    continue
                rel = p.relative_to(parent)
                if parent in scripts and (parent.name.lower()=='scripts' or p.suffix.lower()=='.luau'
                                          or parent not in roots):
                    dest = BRIDGE+'/scripts'
                    if p.suffix.lower()=='.luau':
                        if len(rel.parts)>1 and (len(rel.parts)!=2 or rel.parts[0].lower()!='lib'):
                            plan.errors.append(f'Unsupported nested Luau entry {rel}')
                            continue
                        if not re.fullmatch('[a-zA-Z0-9_-]{1,128}',p.stem):
                            plan.errors.append(f'Unsupported Luau filename {p.name}')
                            continue
                        if len(rel.parts)==1:
                            plan.components[str(p)]='Luau script'
                        code=archive.read(item).decode('utf-8','replace')
                        code=re.sub(r'--\[\[.*?\]\]|--[^\n]*','',code,flags=re.S)
                        plan.optional.update('vise.'+s for s in set(CALL.findall(code))-(SUPPORTED-UNAVAILABLE_ON_1021))
                        plan.probes.update(protected_calls(code))
                        plan.check_runtime('vise.'+s for s in CALL.findall(code))
                        plan.libraries.update(REQUIRE.findall(code))
                        rel=rel.with_suffix('.luau')
                else:
                    if len(rel.parts)==1 and p.suffix.lower() in ('.md','.txt'):
                        continue
                    if rel.parts[0].lower() in {'bin','plugins','mods','scripts','compat','.data'}:
                        continue
                    if len(roots[parent])!=1:
                        plan.errors.append('Ambiguous shared assets at '+str(parent))
                        continue
                    dest=next(iter(roots[parent]))
                plan.files[str(p)]=str(PathInZip(dest)/rel)

    if plan.missing:
        plan.errors.append('Missing required imports')
    if not plan.components:
        plan.errors.append('No recognized script or plugin entry point')

def plan_batch(files, available):
    plans=[]
    targets={}
    for source in files:
        p = Plan(source)
        plans.append(p)
        try:
            analyze(p,available)
        except (OSError,ValueError,BadZipFile,RuntimeError,pefile.PEFormatError,EOFError) as e:
            p.errors.append(str(e))
        if p.errors:
            continue
        for target in p.files.values():
            parts = PathInZip(target)
            key = target.casefold()
            if parts.suffix.lower() in {'.asi','.dll'}:
                key = 'module/'+parts.name.casefold()
            if key in targets:
                message='Conflicting destination '+target
                p.errors.append(message)
                if targets[key] is not p:
                    targets[key].errors.append(message)
            else:
                targets[key]=p
    libraries = {PathInZip(dst).stem.casefold() for p in plans if not p.errors
                 for dst in p.files.values() if dst.lower().startswith('bbcvihook/scripts/lib/')}
    bundled = HERE.parent/'mods/BBCVIHook/lib'
    if not bundled.is_dir():
        bundled = HERE.parent/'lib'
    libraries.update(f.stem.casefold() for f in bundled.glob('*.luau')
                     if f.name in {'prompt_helpers.luau','list_menu_helpers.luau'})
    for p in plans:
        p.optional.update('require:'+s for s in p.libraries if s.casefold() not in libraries)
    return plans

def summary(plans):
    return {'packages':[p.report() for p in plans],
            'optional_script_checks_by_packages':dict(Counter(x for p in plans for x in sorted(p.probes)).most_common()),
            'missing_by_packages':dict(Counter(x for p in plans for x in sorted(p.missing)).most_common()),
            'possible_gaps_by_packages':dict(Counter(x for p in plans for x in sorted(p.optional)).most_common())}

def stage_plans(plans, output, report=None):
    if output.exists():
        raise ValueError('Choose a fresh staging folder')
    if not plans or any(p.errors for p in plans):
        raise ValueError('Resolve archive errors before staging')
    output.parent.mkdir(parents=True,exist_ok=True)
    with tempfile.TemporaryDirectory(dir=output.parent) as temp:
        work=Path(temp)/'staging'
        work.mkdir()
        for plan in plans:
            with plan.path.open('rb') as stream:
                if fingerprint(stream)!=plan.digest:
                    raise ValueError(f'Archive changed after inspection: {plan.path}')
                with ZipFile(stream) as archive:
                    for name,rel in plan.files.items():
                        target=work/'mods'/verify_path(rel)
                        target.parent.mkdir(parents=True,exist_ok=True)
                        with archive.open(name) as src, target.open('xb') as dst:
                            shutil.copyfileobj(src,dst)
        (work/'compatibility.json').write_text(json.dumps(report or summary(plans),indent=2),encoding='utf8')
        work.rename(output)

def stage(files, output, bridge=DEFAULT, preview=False, skip_blocked=False):
    plans=plan_batch(files,bridge_exports(bridge))
    if not plans:
        raise ValueError('No ZIPs found')
    print(json.dumps(summary(plans),indent=2))
    ready=[p for p in plans if not p.errors]
    if not preview:
        if not output:
            raise ValueError('Choose --output or --dry-run')
        stage_plans(ready if skip_blocked else plans,output,summary(plans))
        print(f'Staged {len(ready)} of {len(plans)} packages in {output.resolve()}. Keep original licenses.')
    return len(ready)==len(plans)

if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('archives',type=Path,nargs='+',help='Windows mod ZIPs or directories of ZIPs')
    parser.add_argument('--bridge',type=Path,default=DEFAULT)
    parser.add_argument('--output',type=Path,help='New private staging directory, outside the game')
    parser.add_argument('--dry-run',action='store_true',help='Print a JSON report only')
    parser.add_argument('--skip-blocked',action='store_true',help='Keep blocked packages in the report only')
    args=parser.parse_args()
    try:
        sources=[]
        for path in args.archives:
            if path.is_dir():
                sources.extend(sorted(p for p in path.rglob('*') if p.is_file() and not p.is_symlink()
                                      and p.suffix.lower()=='.zip'))
            else:
                sources.append(path)
        ok=stage(sources,args.output,args.bridge,args.dry_run,args.skip_blocked)
        raise SystemExit(0 if ok or (args.skip_blocked and not args.dry_run) else 1)
    except (ValueError,OSError,BadZipFile,RuntimeError) as e:
        parser.error(str(e))
