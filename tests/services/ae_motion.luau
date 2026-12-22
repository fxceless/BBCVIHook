local v=vise
local a=v.anim
local g=a.graph
local ped=string.rep("4",16)
local atlas=assert(v.gameui.game_atlas())
assert(#atlas.icons.Main_Button_23==4 and atlas.icons.Main_Button_23[2]+atlas.icons.Main_Button_23[4]<=atlas.height)
assert(#atlas.fonts==4 and atlas.width>0 and atlas.height>0)
local glyphs=atlas.fonts[1].glyphs
assert(#glyphs%7==0 and #glyphs>=7*95)
assert(not v.ui.draw_game_atlas(0,0,30,40,0,0,10,10))
assert(v.ui.draw_game_atlas(0,0,30,40,0,0,0.01,0.01))
assert(a.hash("0xFF")==255)
assert(a.play("",55,66).status=="unavailable")
local done=false
v.events.emit("vise.vfs.anim_registered",{name="RoadWalk",kind="network_def",hash32=91,name_hash=92,version=19,
    signals={{hash=4,kind="int"}}})
v.events.emit("vise.vfs.anim_registered",{name="Refused",kind="network_def",hash32=91,signals="broken"})
v.on_tick(function()
    if done then return end
    done=true
    assert(#a.list_custom()==1 and #g.list()==1 and g.has("roadwalk") and g.has(91))
    assert(g.info("0x5c").signals[1].hash==4 and g.info("Refused")==nil)
    assert(not pcall(g.info,42))
    assert(g.set_bool(ped,42,true,3) and g.get_bool(ped,42))
    assert(g.set_int(ped,42,-179,3) and g.get_int(ped,42)==-179)
    assert(g.set_float(ped,"0x2a",0.75,3) and g.get_float(ped,42)==0.75)
    assert(g.set_hash(ped,42,"pose",3) and g.get_hash(ped,42)==v.joaat("pose"))
    assert(g.trigger_event(ped,"rise") and g.send_signal(ped,42))
    assert(not pcall(g.set_int,ped,42,2.5))
    assert(not pcall(v.native.call,"TASK::PLAY_ENTITY_SCRIPTED_ANIM","h,buf->",ped,buffer.create(143)))
    assert(a.play(ped,55,66,{loop=true,upper_body=true,ik_flags=a.ik_flags.DISABLE_ALL}).status=="playing")
    assert(g.request_transition(ped,42,true))
    assert(a.play(ped,56,77).status=="queued")
    v.log("motion and atlas passed")
end)
