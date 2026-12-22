-- Each script has a separate list. Row indices exposed to scripts start at 1.
local ui, down = vise.ui, vise.input.is_key_down
local list = {LABEL_POOL={}}
local rows, cursor, stay, last, event = {},1,false,{},nil
function list.is_open() return #rows > 0 end
function list.highlighted() return if list.is_open() then cursor else nil end
function list.close()
    table.clear(rows)
    ui._list_cursor(0)
    return true
end
function list.open(items,options)
    if type(items) ~= "table" or #items < 1 or #items > 256 then return false,"invalid_argument" end
    local copy = {}
    for i,item in ipairs(items) do
        if type(item) == "string" then item = {text=item} end
        if type(item) ~= "table" or item.text == nil then return false,"invalid_argument" end
        copy[i] = {text=tostring(item.text),enabled=item.enabled ~= false}
    end
    rows = copy
    options = options or {}
    cursor = math.clamp(math.floor(options.highlight or 1),1,#rows)
    stay,event = options.stay_open == true,nil
    ui._list_cursor(cursor)
    return true
end
function list.is_enabled(i) return rows[i] ~= nil and rows[i].enabled end
function list.set_enabled(i,enabled)
    if not rows[i] then return false end
    rows[i].enabled = enabled == true
    return true
end
function list.update()
    local action = event
    event = nil
    return action,cursor
end
local function edge(i,k,pad,alternate)
    local now = down(k) or down(pad) or down(alternate)
    local first = now and not last[i]
    last[i] = now
    return first
end
vise.on_tick(function()
    local up = edge(1,0x49,0xCB,0x26)
    local dn = edge(2,0x4B,0xCC,0x28)
    local pick = edge(3,0x55,0xC3,0x0D)
    local back = edge(4,0x4F,0xC4,0x08)
    if not list.is_open() then return end
    cursor = math.clamp(ui._list_cursor(),1,#rows)
    if up ~= dn then
        cursor = (cursor-1+(if up then -1 else 1))%#rows+1
        ui._list_cursor(cursor)
    end
    if back then
        event = "cancel"
        if not stay then list.close() end
    elseif pick and list.is_enabled(cursor) then
        event = "select"
        if not stay then list.close() end
    end
end)
ui.on_hud(function()
    if not list.is_open() then return end
    cursor = math.clamp(ui._list_cursor(),1,#rows)
    local w,h = ui.viewport_size()
    local n = math.clamp(math.floor(h/45),1,12)
    local start = math.max(1,math.min(#rows-n+1,cursor-math.floor(n/2)))
    local x,y,width = w*.055,h*.22,math.min(560,w*.48)
    for i=start,math.min(start+n-1,#rows) do
        local row = rows[i]
        local a = if row.enabled then 1 else .48
        ui.draw_rect(x,y,width,31,.06,if i==cursor then .37 else .09,if i==cursor then .48 else .14,.95)
        ui.draw_text(x+12,y+7,row.text,a,a,a,1)
        y+=32
    end
end)
return list
