local items=vise.item
assert(not items.is_available() and #items.list_registered()==0)
assert(not items.register_wheel_item({item_id="offline_camera"}))
assert(not items.is_registered("offline_camera"))
local p=vise.anim.pose
assert(p and not p.is_available())
local function reject(why,ok,msg) assert(not ok and msg==why,tostring(msg)) end
reject("pose batch is empty",p.set_many(1,{}))
reject("bone_out_of_range",p.set(1,-1,{scale=1}))
reject("pose_option_conflict",p.set_many(1,{{bone=1,pos={1,2,3},ttl_ms=15},{bone=3,scale=1,ttl=30}}))
reject("anim pose service unavailable",p.set_many("0x10000",{[1]={rot={0,0,0,1}},skel_head={scale=1.5}},{additive=true}))
reject("invalid ped",p.set(0,"skel_head",{pos={x=0,y=0,z=1}}))
assert(not p.clear_all() and not p.clear(0,1))
local a=vise.audio
assert(not a.engine_unbind(105))
assert(not pcall(a.engine_bind,1,{loops={{path="a.wav",rpm=1500},{path="b.wav",rpm=800}}}))
assert(not a.engine_bind(1,{loops={{path="missing.wav",rpm=500}}}))
vise.log("pose and audio contracts passed")
