local v=vise
local s=v.spawn
local cars=v.vehicle_addons
local rows=cars.list()
assert(#rows==1 and rows[1].model=="foo" and rows[1].name=="Road Test")
assert(cars.has("FOO") and cars.has("road test") and cars.has("0xE271865701F54561"))
assert(not cars.has("fake") and not cars.has(4))
local done=false
v.on_tick(function()
    if done then return end
    done=true
    local seen,ok=0,false
    local initial=s.stats()
    assert(not initial.game_ped_hook_active and not s.available())
    assert(s.set_enabled(false) and not s.is_enabled() and s.set_enabled(true))
    assert(not s.add_rule({kind="bike",action="block"}))
    assert(not s.add_rule({action="replace",replace_with={}}))
    local a=assert(s.on_ped(function(req)
        seen+=1
        ok=req.model==v.mm3_64("foo") and req.original_model=="0x0000000000000012" and req.heading==12
            and req.source=="vise_native" and req.x==2 and req.z==4
        return "block"
    end,4))
    assert(s.add_rule({kind="ped",action="replace",match="0x12",replace_with={"foo"},priority=3}))
    assert(s.on_ped(function() error("must short circuit") end,5))
    assert(s.on_vehicle(function() error("intentional quarantine") end))
    assert(s.on_spawn(function() return {action="block"} end,"vehicle",6))
    local sig="u64,v3,f32->i32"
    assert(v.native.call("VISE::_CREATE_PED",sig,18,2,3,4,12)==0 and ok and seen==1)
    assert(v.native.call("VISE::_CREATE_VEHICLE",sig,18,2,3,4,12)==-1)
    assert(v.native.call("VISE::_CREATE_VEHICLE",sig,18,2,3,4,12)==-1)
    local after=s.stats()
    assert(after.filter_faults==initial.filter_faults+1 and after.quarantined_filters==1)
    assert(after.vehicle_blocked==initial.vehicle_blocked+2 and after.ped_blocked==initial.ped_blocked+1)
    assert(s.remove(a) and not s.remove(a) and s.clear()==4 and s.stats().active_filters==0)
    v.log("filter tests passed")
end)
