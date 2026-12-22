local g=vise.gameui
local key="test-progress"
assert(g.save_get("Save Game Data")==false)
assert(not pcall(g.save_set,key,0,"bad"))
local ran=false
vise.on_tick(function()
    if ran then return end
    ran=true
    local version=g.save_get(key)
    assert(type(version)=="number")
    assert(g.save_set(key,version,"\0\255ok"))
    local current,value=g.save_get(key)
    assert(current==version and value=="\0\255ok")
    assert(g.save_set(key,version,string.rep("x",4097))==false)
    local updated=g.save_reset()
    assert(updated==version+1)
    assert(g.save_set(key,version,"old")==false)
    local now,blank=g.save_get(key)
    assert(now==updated and blank==nil)
end)
