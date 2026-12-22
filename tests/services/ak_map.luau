local g=vise.gameui
local m=g.map
local p=g.phone
assert(not m.style_add("size", {size=0.49}))
assert(not m.style_add("color", {sprite_color=0x1000000}))
assert(not m.sprite_add("bad",{width=512,height=512,rgba="bad"}))
assert(not m.sprite_add("mixed",{shape="pin",frame="bank"}))
assert(not m.sprite_add("raw",{width=1,height=1,rgba="abcd",shape="circle"}))
assert(not m.row_add("bad",{label=""}))
assert(not m.row_add("bad",{label="Group",parent=8,glyph=true}))
assert(not m.sprite_remove(0) and not m.style_remove(0) and not m.row_remove(0))
assert(not m.sprite_swap("blip_location_bank",77))
assert(not g.picture_bind(0,1) and not g.picture_bind("0xFFFFFFFFFFFFFFFF",999999))
assert(g.texture_set(0)==nil and not g.texture_set_release(0))
assert(not p.label_rows(0) and not p.label_show(1,0) and not p.label_watch(0))
assert(not p.wallpaper_set("invalid"))
local missions=vise.story.list_missions()
assert(#missions==266 and missions[1].id=="int_cred" and missions[1].node==0x5c26b547)
local seen={}
local named=0
local levels={}
for _,row in missions do
    assert(row.node>0 and not seen[row.node] and type(row.self_start)=="boolean")
    assert(table.find({"Story","Task","Character","Contact"},row.category))
    seen[row.node]=true
    levels[row.chapter]=true
    if row.title then named+=1 end
end
assert(named==220 and #levels==5)
missions[1].node=1
assert(vise.story.list_missions()[1].node~=1)
local ok,err=vise.story.run_flow("Prologue")
assert(not ok and err=="ambiguous")
vise.log("map and story catalog passed")
