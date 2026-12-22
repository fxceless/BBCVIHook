local v=vise
local n=v.native
local once=false
v.on_tick(function()
    if once then return end
    once=true
    local ped=string.rep("4",16)
    assert(not v.weapon.is_available() and not v.weapon.catalog().available)
    assert(#v.weapon.catalog().weapons==0 and #v.weapon.ammo_catalog().ammo==0)
    assert(v.weapon.default_ammo("test")==nil and v.weapon.find(0)==nil)
    assert(not pcall(v.weapon.find,true))
    assert(v.wardrobe.count()==nil and v.wardrobe.has(1)==nil and v.wardrobe.get(0)==nil)
    assert(v.wardrobe.get(ped,1)==nil and v.wardrobe.has(5,"0x10")==nil)
    assert(n.resolve("VISE::_ITEM_INFO_COUNT")=="0x5649534549544354")
    assert(n.resolve("VISE::_WARDROBE_HAS_ITEM")=="0x5649534557524448")
    assert(not pcall(n.call,"VISE::_ITEM_INFO_COUNT","->u32"))
    assert(not pcall(n.call,"VISE::_WARDROBE_GET_ITEM","h,u32->u32",ped,1))
    local route="VISE::_START_GPS_ROUTE"
    local sig="i32,u32,u32,v3,h->i32"
    local give="VISE::_GIVE_ITEM_TO_PED"
    assert(n.resolve(route)=="0x5649534547505331" and n.resolve(give)=="0x5649534547495631")
    assert(n.call(route,sig,255,0,0,1,2,3,nil)==1)
    assert(n.call("PATH::GET_GPS_BLIP_ROUTE_FOUND","->b"))
    assert(n.call(n.resolve(route),sig,8,0xfeed0001,11,1,2,3,ped)==1)
    assert(n.call("PATH::GET_GPS_BLIP_ROUTE_FOUND","->b"))
    assert(not pcall(n.call,route,sig,256,91,4,1,2,3,ped))
    assert(not pcall(n.call,route,sig,1,0,0,1,2,3,"bad"))
    assert(not pcall(n.call,route,sig,1,0,0,1,math.huge,3,nil))
    assert(not pcall(n.call,give,"h,u32,i32->i32",nil,45,1))
    assert(not pcall(n.call,give,"h,u32,i32->i32",ped,45,65536))
    assert(not pcall(n.call,give,"h,u32,i32,i32->i32",ped,45,1,4))
    -- This fixture has no running title heap. No accepted delivery should be reported.
    assert(n.call(give,"h,u32,i32->i32",ped,45,1)==0)
    assert(n.call(n.resolve(give),"h,u32,i32,i32->i32",ped,45,1,3)==0)
    v.log("route and inventory passed")
end)
