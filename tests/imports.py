"""Synthetic scale and integrity checks, never load any plugin."""
import json
from pathlib import Path
import sys
from tempfile import TemporaryDirectory
from zipfile import ZipFile
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"tools"))
from import_mod import plan_batch, stage_plans, summary

def archive(i,rel,source="return true"):
    p=root/f"{i}.zip"
    with ZipFile(p,"w") as z:
        z.writestr("package/bin/"+rel,source)
        z.writestr("package/bin/xinput1_4.dll",b"excluded")
        z.writestr("package/bin/ViceHook.dll",b"excluded")
        z.writestr("package/bin/vise_core.dll",b"excluded")
    return p

with TemporaryDirectory() as folder:
    root=Path(folder)
    files=[archive(i,f"scripts/mod{i}.luau",'local p=require("prompt_helpers")') for i in range(600)]
    plans=plan_batch(files,set())
    assert len(plans)==600 and all(len(p.files)==1 and not p.errors for p in plans)
    assert not summary(plans)["possible_gaps_by_packages"]
    stage_plans(plans,root/"out")
    assert len(list((root/"out/mods/BBCVIHook/scripts").glob("*.luau")))==600
    assert not list((root/"out").rglob("*.dll"))
    assert len(json.loads((root/"out/compatibility.json").read_text())["packages"])==600
    for rel in ["../../unsafe.luau","scripts/aux.luau","scripts/a:b.luau","scripts/.data/foo.luau"]:
        assert plan_batch([archive(601,rel)],set())[0].errors,rel
    sample=archive(603,"scripts/test.luau",'''local root=(vise :: any).gameui
local phone=root.phone
if type(phone.ringtone_set)=="function" then pcall(phone.ringtone_set,"bell") end
pcall(root.phone_contact_add,"Test")
pcall(vise.storage.clear)
-- type(phone.missing_in_comment)
''')
    hints=plan_batch([sample],set())
    assert hints[0].probes=={'vise.gameui.phone.ringtone_set'}
    assert not hints[0].errors and not hints[0].optional
    assert summary(hints)['optional_script_checks_by_packages']=={'vise.gameui.phone.ringtone_set':1}
    review=archive(604,"scripts/review.luau",'vise.gameui.save_get("probe")\nvise.story.list_missions()\nvise.gameui.map.row_add("a",{})')
    info=plan_batch([review],set())[0]
    assert not info.optional and not info.errors and "companion file" in info.report()["runtime_checks"][0]
    info.check_runtime(["textureSwapAdd", "textureReplace", "presentRegister"])
    assert len(info.report()["runtime_checks"])==4
    collision=plan_batch([files[0],archive(602,"scripts/MOD0.luau")],set())
    assert all(p.errors for p in collision)
    archive(0,"scripts/mod0.luau","changed")
    try:
        stage_plans(plans[:1],root/"tampered")
        raise AssertionError("Accepted a replacement archive")
    except ValueError as error:
        assert "changed" in str(error)
    assert not (root/"tampered").exists()
print("600 synthetic packages staged, conflicts, invalid paths and changed inputs rejected")
