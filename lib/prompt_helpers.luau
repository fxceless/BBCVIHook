-- Spatial interaction prompts for scripts using the shared HUD.
local prompts, serial, nearest, chosen, held = {}, 0, nil, nil, false
local P = {}
local native, ui = vise.native, vise.ui
local function register(entity, text, x, y, z)
    assert(type(text) == "string", "expected a prompt label")
    serial += 1
    prompts[serial] = {entity=entity, text=text, x=x, y=y, z=z}
    return serial
end
function P.at(x,y,z,text)
    return register(nil,text,x,y,z)
end
function P.on(entity,text,x,y,z)
    if not native.handle_valid(entity) then return nil end
    return register(entity,text,x or 0,y or 0,z or 0)
end
function P.exists(id) return prompts[id] ~= nil end
function P.remove(id)
    local found = P.exists(id)
    prompts[id] = nil
    return found
end
function P.remove_all()
    table.clear(prompts)
    nearest,chosen = nil,nil
end
function P.set_text(id, text)
    if not prompts[id] or type(text) ~= "string" then return false end
    prompts[id].text = text
    return true
end
function P.pressed(id)
    if chosen ~= id or not prompts[id] then return false end
    chosen = nil
    return true
end
local function coords(entity)
    return pcall(native.call, "ENTITY::GET_ENTITY_COORDS","h,b->v3",entity,true)
end
vise.on_tick(function()
    nearest,chosen = nil,nil
    local down = vise.input.is_key_down(0x55) or vise.input.is_key_down(0xC6)
    local edge = down and not held
    held = down
    if next(prompts) == nil then return end
    local ok,ped = pcall(native.call,"PLAYER::PLAYER_PED_ID","->h")
    if not ok or not native.handle_valid(ped) then return end
    local ready,x,y,z = coords(ped)
    if not ready then return end
    local limit = 3.0 ^ 2
    for id,entry in prompts do
        local dx,dy,dz = entry.x-x,entry.y-y,entry.z-z
        if entry.entity then
            local valid,a,b,c = coords(entry.entity)
            if not valid then continue end
            dx,dy,dz = dx+a,dy+b,dz+c
        end
        local squared = dx*dx+dy*dy+dz*dz
        if squared < limit then nearest,limit = id,squared end
    end
    if edge then chosen = nearest end
end)
ui.on_hud(function()
    local item = prompts[nearest]
    if not item then return end
    local w,h = ui.viewport_size()
    local label = "[U / Y]  "..item.text
    local width = math.min(w-16,ui.measure_text(label)+32)
    ui.draw_rect((w-width)/2,h*.76,width,36,.06,.08,.12,.93)
    ui.draw_text((w-width)/2+16,h*.76+9,label,1,1,1,1)
end)
return P
