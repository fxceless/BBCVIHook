local v=vise
assert(v.menu.sync('{"menus":[{"id":"demo","title":"Actions","items":[{"type":"action","id":"go","label":"Go"}]}]}'))
assert(not v.menu.sync("not json") and v.menu.poll_cmd()==nil)
assert(v.platform()=="windows" and v.version().abi_minor==10)
assert(v.mm3_64("FOO")=="0xE271865701F54561")
assert(v.mm3_64("Hello")=="0xCBD8A7B341BD9B02")
assert(v.mm3_64("")=="0x0000000000000000")
assert(v.native.resolve("VEHICLE::IS_THIS_MODEL_A_CAR")=="0x53852E42645E00E9")
assert(v.native.resolve("VEHICLE::IS_THIS_MODEL_A_HELI")=="0x6241EB3F464A92E9")
assert(v.native.resolve("VEHICLE::_IS_THIS_MODEL_A_JETSKI")=="0xB9874E62FB539C94")
assert(v.joaat_lit("foo")==v.joaat("FOO") and v.joaat_lit("FOO")~=v.joaat("foo"))
assert(v.time.diff(0.25,1.5)==-1.25)
assert(v.time.now({year=1970,month=1,day=1})==43200)
assert(v.time.date("!*t",86400).day==2 and v.time.now()>0 and v.time.clock()>0)
assert(not pcall(v.time.now,{year=1960,month=1,day=1}))
assert(v.input.pad_type()=="none" and v.input.pad_name()==nil and v.input.pad_backend()=="none")
assert(not v.input.is_down("F5") and not v.input.just_pressed("garbage"))
assert(not v.input.pad_is_down("CROSS") and v.input.pad_axis("LX")==0)
assert(not pcall(v.wait,0))
local prior=v.hot.take()
if prior then
    assert(prior.value==23 and prior.self==prior and prior.buffer==prior.copy)
    assert(buffer.tostring(prior.buffer)=="\0\255" and v.hot.take()==nil)
    v.log("services reload passed")
end
v.hot.keep(function()
    local t={value=23,buffer=buffer.fromstring("\0\255")}
    t.self=t
    t.copy=t.buffer
    return t
end)
local events=0
assert(v.timer.every(100,function() error("cancelled") end)>0)
assert(v.timer.clear()==1)
local id
v.timer.after(0,function()
    events+=1
    assert(v.timer.cancel(id) and not v.timer.cancel(id))
    v.timer.after(0,function() events+=1 end)
end)
id=v.timer.after(0,function() events=-200 end)
v.exports.provide("services.echo",function(value)
    value.id=42
    return value,nil,"ok"
end)
v.exports.provide("services.invalid",function() return function() end end)
v.exports.provide("services.fail",function() error("test rejection") end)
v.exports.provide("services.yield",function() v.wait(1) end)
local f=0
v.on_tick(function(dt)
    f+=1
    if f==1 then
        assert(type(dt)=="number" and events==1)
        WAIT(0)
        assert(events==2 and v.stats().ticks>=1 and v.perf.now_ms()>=0)
        assert(#v.perf.stats().scripts>=2)
        v.perf.reset()
        v.log("services resumed")
    elseif f==2 then v.log("services restarted") end
end)
