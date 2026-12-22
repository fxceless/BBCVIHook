R"BBC(
-- Built into the adapter. Each script gets independent services and callbacks.
local v=vise
do
    local items=v.item
    local add=items._register
    items._register=nil
    local function key(x)
        if type(x)=="string" then return v.joaat(x) end
        assert(type(x)=="number" and x>=0 and x<=4294967295 and x%1==0,"invalid wheel item key")
        return x
    end
    function items.register_wheel_item(opts)
        assert(type(opts)=="table" and (opts.name==nil or type(opts.name)=="string"),"invalid wheel configuration")
        return add(key(opts.item_id),key(opts.template_id or 0),key(opts.icon_hash or 0),key(opts.model_hash or 0),opts.name or "")
    end
    function items.is_registered(item)
        local hash=key(item)
        for _,v in items.list_registered() do if v.item_id==hash then return true end end
        return false
    end
end
local function finite(x,limit)
    assert(type(x)=="number" and math.abs(x)<=limit,"invalid number")
    return x
end
function v.version() return {version="BBCVIHook 0.5.8",abi_major=1,abi_minor=10,engine="luau"} end
function v.platform() return "windows" end
v.time={
    clock=os.clock,
    diff=function(a,b) return finite(a,1e15)-finite(b,1e15) end,
    now=function(fields)
        if fields then
            for _,key in {"year","month","day","hour","min","sec"} do
                if fields[key]~=nil then finite(fields[key],1e6) end
            end
        end
        local t=os.time(fields)
        assert(t and t>=0,"invalid UTC date")
        return t
    end,
    date=function(format,t)
        if t~=nil then assert(finite(t,1e15)>=0 and t<=32535215999,"invalid date") end
        local result=os.date(format or "%c",t)
        assert(result,"invalid date")
        return result
    end,
}

-- The game only advances these clocks during script frames. Queue a stable
-- set of due IDs before invoking anything so callbacks can cancel one another.
do
    local now,serial,total=0,0,0
    local pending={}
    local register,report,canWait=v.on_tick,v._timers,v._can_wait
    v._timers,v._can_wait=nil,nil
    local function schedule(ms,fn,repeatable)
        assert(type(fn)=="function" and total<4096,"invalid timer")
        local delay=math.max(repeatable and 1 or 0,finite(ms,1e15))
        serial+=1
        pending[serial]={due=now+delay,run=fn,period=repeatable and delay}
        total+=1
        report(total)
        return serial
    end
    local function cancel(id)
        if not pending[id] then return false end
        pending[id]=nil
        total-=1
        report(total)
        return true
    end
    v.timer={
        after=function(ms,f) return schedule(ms,f,false) end,
        every=function(ms,f) return schedule(ms,f,true) end,
        cancel=cancel,
        clear=function()
            local n=total
            table.clear(pending)
            total=0
            report(0)
            return n
        end
    }
    register(function(dt)
        now+=math.max(dt,0)*1000
        if total==0 then return end
        local ready={}
        for id,t in pending do if t.due<=now then table.insert(ready,id) end end
        table.sort(ready)
        for _,id in ready do
            local t=pending[id]
            if t then
                if t.period then t.due=now+t.period else cancel(id) end
                local ok,msg=pcall(t.run)
                if not ok then cancel(id) v.log("timer failed "..tostring(msg)) end
            end
        end
    end)
    local active
    local function wait(ms)
        assert(active and coroutine.running()==active and canWait(),"wait requires a tick handler")
        return coroutine.yield(math.clamp(finite(ms,1e15),0,60000))
    end
    v.wait=wait
    WAIT=wait
    function v.on_tick(fn)
        assert(type(fn)=="function","expected a tick handler")
        local thread,due
        return register(function(dt)
            if due and now<due then return end
            if not thread then thread=coroutine.create(fn) end
            active=thread
            local ok,delay
            if due then ok,delay=coroutine.resume(thread) else ok,delay=coroutine.resume(thread,dt) end
            active=nil
            if not ok then error(delay,0) end
            if coroutine.status(thread)=="dead" then thread,due=nil,nil
            else due=now+(tonumber(delay) or 0) end
        end)
    end
end

-- Store a graph as indexed nodes. Alias identity, cycles and embedded zeros
-- survive replacement. No function, userdata or metatable crosses VMs.
do
    local keep,take=v.hot.keep,v.hot.take
    function v.hot.keep(fn)
        if fn==nil then return keep(nil) end
        assert(type(fn)=="function")
        keep(function()
            local nodes,seen,bytes={},{},0
            local function pack(value)
                local kind=type(value)
                if kind=="nil" then return 0 end
                if seen[value] then return seen[value] end
                if kind=="string" then bytes+=#value
                elseif kind=="buffer" then bytes+=buffer.len(value)
                elseif kind~="table" and kind~="number" and kind~="boolean" then error("unsupported hot value") end
                bytes+=16
                assert(bytes<=4194304,"state too large")
                local id=#nodes+1
                seen[value]=id
                local node={kind}
                nodes[id]=node
                if kind=="table" then
                    for k,x in next,value do
                        table.insert(node,pack(k))
                        table.insert(node,pack(x))
                    end
                elseif kind=="buffer" then node[2]=buffer.tostring(value)
                else node[2]=value end
                return id
            end
            local value=fn()
            pack(value)
            return nodes
        end)
    end
    function v.hot.take()
        local nodes=take()
        if not nodes then return nil end
        local result={}
        for id,node in nodes do
            if node[1]=="table" then result[id]={}
            elseif node[1]=="buffer" then result[id]=buffer.fromstring(node[2])
            else result[id]=node[2] end
        end
        for id,node in nodes do
            if node[1]=="table" then
                for j=2,#node,2 do result[id][result[node[j]]]=result[node[j+1]] end
            end
        end
        return result[1]
    end
end

do
    local i=v.input
    local keys={}
    local function key(code,names)
        for name in string.gmatch(names,"%S+") do keys[name]=code end
    end
    for n=1,24 do keys["F"..n]=111+n end
    for n=0,9 do key(96+n,"NUMPAD"..n.." NUM"..n) end
    for n=48,90 do if n<58 or n>=65 then key(n,string.char(n)) end end
    key(1,"LMB MOUSE1") key(2,"RMB MOUSE2") key(4,"MMB MOUSE3")
    key(5,"MOUSE4 XBUTTON1") key(6,"MOUSE5 XBUTTON2")
    key(8,"BACK BACKSPACE") key(9,"TAB") key(13,"ENTER RETURN")
    key(16,"SHIFT") key(17,"CTRL CONTROL") key(18,"ALT MENU") key(19,"PAUSE")
    key(20,"CAPSLOCK CAPS") key(27,"ESC ESCAPE") key(32,"SPACE SPACEBAR")
    key(33,"PAGEUP PGUP") key(34,"PAGEDOWN PGDN") key(35,"END") key(36,"HOME")
    key(37,"LEFT") key(38,"UP") key(39,"RIGHT") key(40,"DOWN")
    key(45,"INSERT INS") key(46,"DELETE DEL") key(106,"MULTIPLY") key(107,"ADD")
    key(109,"SUBTRACT") key(110,"DECIMAL") key(111,"DIVIDE")
    key(160,"LSHIFT") key(161,"RSHIFT") key(162,"LCTRL LCONTROL") key(163,"RCTRL RCONTROL")
    key(164,"LALT LMENU") key(165,"RALT RMENU")
    key(186,"SEMICOLON ;") key(187,"EQUALS PLUS =") key(188,"COMMA ,")
    key(189,"MINUS -") key(190,"PERIOD .") key(191,"SLASH /")
    key(192,"GRAVE TILDE "..string.char(96)) key(219,"LBRACKET [") key(220,"BACKSLASH \\")
    key(221,"RBRACKET ]") key(222,"APOSTROPHE '")
    local pad={}
    for j,names in {"A CROSS","B CIRCLE","X SQUARE","Y TRIANGLE","RB R1 RIGHT_SHOULDER",
        "LB L1 LEFT_SHOULDER","LT L2 LEFT_TRIGGER","RT R2 RIGHT_TRIGGER","DPAD_UP","DPAD_DOWN",
        "DPAD_LEFT","DPAD_RIGHT","START OPTIONS MENU","BACK VIEW SELECT SHARE CREATE",
        "LS L3 LEFT_STICK","RS R3 RIGHT_STICK"} do
        for name in string.gmatch(names,"%S+") do pad[name]=194+j end
    end
    local function code(k) return type(k)=="number" and k or keys[string.upper(k)] or 0 end
    local pressed,snapshot=v._pressed,v._pad
    v._pressed,v._pad=nil,nil
    function i.is_down(k) return i.is_key_down(code(k)) end
    function i.just_pressed(k) return pressed(code(k)) end
    function i.pad_is_down(k) return i.is_key_down(pad[string.upper(k)] or 0) end
    function i.pad_just_pressed(k) return pressed(pad[string.upper(k)] or 0) end
    function i.pad_connected() return (snapshot()) end
    function i.pad_backend() return snapshot() and "xinput" or "none" end
    function i.pad_type() return snapshot() and "xbox" or "none" end
    function i.pad_name() return snapshot() and "XInput Gamepad" or nil end
    function i.pad_axis(k)
        local _,lx,ly,rx,ry,lt,rt=snapshot()
        return ({LX=lx,LY=ly,RX=rx,RY=ry,LT=lt,RT=rt})[string.upper(k)] or 0
    end
end

)BBC"
R"BBC(
do
    local audio=v.audio
    local play,stop,mix=audio._start,audio._stop,audio._mix
    audio._start,audio._stop,audio._mix=nil,nil,nil
    local voices,listener={},nil
    local function adjust(id,t)
        if not listener then mix(id,t.volume,0) return end
        local dx,dy,dz=t.x-listener.x,t.y-listener.y,t.z-listener.z
        local distance=math.sqrt(dx*dx+dy*dy+dz*dz)
        local gain=math.clamp((t.far-distance)/(t.far-t.near),0,1)
        local pan=(dx*math.cos(listener.heading)+dy*math.sin(listener.heading))/math.max(.1,distance)
        mix(id,gain*t.volume,pan)
    end
    function audio.listener(x,y,z,h)
        listener={x=finite(x,1e8),y=finite(y,1e8),z=finite(z,1e8),heading=finite(h,1e8)}
        for id,t in voices do adjust(id,t) end
    end
    function audio.play_at(path,x,y,z,opts)
        opts=opts or {}
        local t={x=finite(x,1e8),y=finite(y,1e8),z=finite(z,1e8),
            near=finite(opts.near or 2,1e8),far=finite(opts.far or 40,1e8),
            volume=math.clamp(finite(opts.volume or 1,1e8),0,4)}
        if t.near<0 or t.far<=t.near then return nil end
        local id=play(path)
        if id then voices[id]=t adjust(id,t) end
        return id
    end
    function audio.stop(id) voices[id]=nil return stop(id) end
    local engines,seq,rate={},0,audio._rate
    audio._rate=nil
    function audio.engine_unbind(id)
        local e=engines[id]
        if not e then return false end
        for _,t in e.layers do stop(t.id) end
        engines[id]=nil
        return true
    end
    function audio.engine_bind(vehicle,opts)
        if type(vehicle)=="number" then
            assert(vehicle>0 and vehicle%1==0 and vehicle<=9007199254740991,"invalid vehicle")
            local data=buffer.create(16)
            buffer.writeu32(data,0,vehicle%4294967296)
            buffer.writeu32(data,4,math.floor(vehicle/4294967296))
            vehicle=buffer.tostring(data)
        end
        assert(type(vehicle)=="string" and #vehicle==16 and vehicle~=string.rep("\0",16),"invalid vehicle")
        local loops=opts.loops
        assert(type(loops)=="table" and #loops>=1 and #loops<=4,"expected one to four layers")
        local e={vehicle=vehicle,layers={},volume=finite(opts.volume or 1,4),near=finite(opts.near or 3,1e8),
                 far=finite(opts.far or 60,1e8),control=opts.throttle_control,ref=opts.ref_rpm}
        assert(e.volume>=0 and e.near>0 and e.far>e.near,"invalid audio settings")
        if e.ref~=nil then assert(finite(e.ref,100000)>0,"invalid reference RPM") end
        if type(e.control)=="string" then e.control=v.joaat(e.control) end
        if e.control~=nil then assert(finite(e.control,4294967295)>=0 and e.control%1==0,"invalid control") end
        local last=0
        for i=1,#loops do
            local r=loops[i]
            assert(type(r.path)=="string" and finite(r.rpm,100000)>last,"expected increasing RPM")
            last=r.rpm
            e.layers[i]={rpm=last,path=r.path}
        end
        for i,t in e.layers do
            t.id=play(t.path,true)
            if not t.id then
                for j=1,i-1 do stop(e.layers[j].id) end
                return nil
            end
        end
        seq+=1
        engines[seq]=e
        return seq
    end
    local function render(e)
        local call=v.native.call
        local ok,rpm=pcall(call,"VEHICLE::GET_VEHICLE_ENVEFF_SCALE","h->f32",e.vehicle)
        if not ok or type(rpm)~="number" or not (rpm>=0 and rpm<1e6) then
            for _,t in e.layers do mix(t.id,0,0) end
            return
        end
        local gain=e.volume
        if e.control and e.control~=0 then
            local ready,f=pcall(call,"PAD::GET_CONTROL_NORMAL","i32,u32->f32",0,e.control)
            if ready and f then gain*=.35+.65*math.clamp(f,0,1) end
        end
        local pos,x,y,z=pcall(call,"ENTITY::GET_ENTITY_COORDS","h,b->v3",e.vehicle,true)
        for i,t in e.layers do
            local prev,nextBand=e.layers[i-1],e.layers[i+1]
            local k=1
            if prev and rpm<t.rpm then k=(rpm-prev.rpm)/(t.rpm-prev.rpm)
            elseif nextBand and rpm>t.rpm then k=(nextBand.rpm-rpm)/(nextBand.rpm-t.rpm) end
            t.volume=gain*math.sqrt(math.clamp(k,0,1))
            rate(t.id,rpm/(e.ref or t.rpm))
            if pos and z then
                t.near,t.far,t.x,t.y,t.z=e.near,e.far,x,y,z
                adjust(t.id,t)
            else mix(t.id,t.volume,0) end
        end
    end
    function audio.move(id,x,y,z)
        local t=voices[id]
        if not t or not audio.playing(id) then return false end
        t.x,t.y,t.z=finite(x,1e8),finite(y,1e8),finite(z,1e8)
        adjust(id,t)
        return true
    end
    v.on_tick(function()
        for id in voices do if not audio.playing(id) then voices[id]=nil end end
        for id,e in engines do
            local live=true
            for _,t in e.layers do if not audio.playing(t.id) then live=false break end end
            if live then render(e) else audio.engine_unbind(id) end
        end
    end)
end
)BBC"
R"BBC(
-- Pixel UI on the same command list used by the native clients.
do
    local ui,i=v.ui,v.input
    local load,draw,measure=ui._load,ui._draw,ui._measure
    ui._load,ui._draw,ui._measure=nil,nil,nil
    local fonts,stack,colors,windows={},{},{},{}
    function ui.load_font(path,size)
        if type(size)~="number" or not (size>0 and size<=256) then return nil end
        local handle=load(path)
        if not handle then return nil end
        for k,f in fonts do if f.id==handle and f.px==size then return k end end
        if #fonts>=256 then return nil end
        table.insert(fonts,{id=handle,px=size})
        return #fonts
    end
    function ui.push_font(id)
        if not fonts[id] or #stack>=64 then return false end
        table.insert(stack,id)
        return true
    end
    function ui.pop_font() table.remove(stack) end
    local function font(id) return fonts[id or stack[#stack]] or {id=0,px=16} end
    function ui.draw_text(x,y,s,r,g,b,a,id)
        local f=font(id)
        draw(x,y,s,f.px,r,g,b,a,0,f.id)
    end
    function ui.measure_text(s,id) local f=font(id) return measure(s,f.px,f.id) end
    function ui.draw_text_px(x,y,s,px,r,g,b,a,weight,align)
        if not (px>0 and px<=512) then return false end
        return draw(x,y,s,px,r,g,b,a,align or 0,font().id)
    end
    function ui.measure_text_px(s,px,weight) return measure(s,px,font().id) end
    local names={"window_bg","text","button","button_hover","border","title_bg"}
    local palette={window_bg={.06,.08,.1,.97},text={1,1,1,1},button={.14,.16,.19,1},
        button_hover={.16,.35,.54,1},border={.35,.39,.42,1},title_bg={.1,.2,.32,1}}
    function ui.push_color(target,r,g,b,a)
        local k=type(target)=="number" and names[target+1] or target
        assert(palette[k] and #colors<64,"bad UI color")
        table.insert(colors,{k,palette[k]})
        palette[k]={r,g,b,a}
    end
    function ui.pop_color(count)
        for n=1,math.min(count or 1,#colors) do local c=table.remove(colors) palette[c[1]]=c[2] end
    end
    local view
    local function area()
        assert(view,"expected ui.window")
        local x,y,w=view.x,view.y,view.w
        if view.inline then
            view.inline=false
            x+=view.w/2
            w=view.w/2
            y-=28
        else view.y+=28 end
        return x,y,w
    end
    local function label(x,y,text) ui.draw_text(x,y,tostring(text),unpack(palette.text)) end
    function ui.text(s) local x,y=area() label(x,y+3,s) end
    function ui.same_line() if view then view.inline=true end end
    function ui.separator()
        local x,y,w=area()
        ui.draw_rect(x,y+12,w,1,unpack(palette.border))
    end
    local function edge(key,pad) return i.just_pressed(key) or i.pad_just_pressed(pad) end
    local function row(title)
        local x,y,w=area()
        view.n+=1
        local selected=view.n==view.cursor
        ui.draw_rect(x,y,w,25,unpack(selected and palette.button_hover or palette.button))
        label(x+6,y+4,title)
        return selected
    end
    function ui.button(s) return row(s) and edge("ENTER","A") end
    function ui.checkbox(s,value)
        local changed=ui.button((value and "[x] " or "[ ] ")..s)
        if changed then value=not value end
        return value,changed
    end
    local function slider(label,value,lo,hi,integer)
        local initial=value
        if row(label.."  "..string.format("%.3g",value)) then
            local sign=edge("RIGHT","DPAD_RIGHT") and 1 or edge("LEFT","DPAD_LEFT") and -1 or 0
            value=math.clamp(value+sign*(integer and 1 or (hi-lo)/100),lo,hi)
            if integer then value=math.round(value) end
        end
        return value,value~=initial
    end
    function ui.slider_int(...) local s,x,l,h=... return slider(s,x,l,h,true) end
    function ui.slider_float(...) local s,x,l,h=... return slider(s,x,l,h,false) end
    function ui.window(title,body,options)
        local opts=options or {}
        local x,y,w,h=opts.x or 80,opts.y or 80,opts.w or 390,opts.h or 340
        local parent=view
        local last=windows[title] or {cursor=1,n=1}
        local d=edge("DOWN","DPAD_DOWN") and 1 or edge("UP","DPAD_UP") and -1 or 0
        view={cursor=(last.cursor-1+d)%math.max(last.n,1)+1,n=0,x=x+10,y=y+10,w=w-20}
        windows[title]=view
        ui.push_clip_rect(x,y,w,h)
        if not opts.no_bg then
            local bg=opts.bg or palette.window_bg
            ui.draw_rect(x,y,w,h,bg.r or bg[1],bg.g or bg[2],bg.b or bg[3],bg.a or bg[4] or 1)
        end
        if not opts.no_title then
            ui.draw_rect(x,y,w,30,unpack(palette.title_bg))
            label(x+10,y+6,title)
            view.y+=30
        end
        local ok,msg=pcall(body)
        ui.pop_clip_rect()
        view=parent
        if not ok then error(msg,0) end
    end
end
do
    local a={}
    v.anim=a
    function a.hash(key) return type(key)=="number" and key or v.joaat(key) end
    local function dict(name,key,query)
        local ok,answer=pcall(v.native.call,"STREAMING::"..name,query and "u32->b" or "u32->",a.hash(key))
        return ok and (not query or answer)
    end
    function a.dict_exists(key) return dict("DOES_ANIM_DICT_EXIST",key,true) end
    function a.request_dict(key) return dict("REQUEST_ANIM_DICT",key,false) end
    function a.has_dict_loaded(key) return dict("HAS_ANIM_DICT_LOADED",key,true) end
    function a.release_dict(key) return dict("REMOVE_ANIM_DICT",key,false) end
    function a.is_playing(entity,dictionary,clip,flag)
        if not v.native.handle_valid(entity) then return false end
        return v.native.call("ENTITY::IS_ENTITY_PLAYING_ANIM","h,u32,u32,i32->b",entity,
            a.hash(dictionary),a.hash(clip),flag or 3)
    end
    function a.stop(entity,dictionary,clip,blend)
        if not v.native.handle_valid(entity) or not dictionary or not clip then return false end
        local ok=pcall(v.native.call,"TASK::STOP_ANIM_TASK","h,u32,u32,f32->",entity,
            a.hash(dictionary),a.hash(clip),blend or -4)
        return ok
    end
end
do
    local g=v.gameui
    local p=g.phone
    g.text_set=g.text_override
    local open,edit=g._page,g._update
    g._page,g._update=nil,nil
    local function choices(buttons)
        if not buttons then return nil end
        assert(type(buttons)=="table" and #buttons<=4)
        for _,text in buttons do
            assert(type(text)=="string" and #text>0 and #text<=63 and not string.find(text,"%c"))
        end
        return table.concat(buttons,"\n")
    end
    function g.page(title,body,buttons)
        local handle,why=open(title,body,choices(buttons))
        if not handle then return nil,why end
        return tostring(handle)
    end
    function g.page_update(key,title,body,buttons) return edit(key,title,body,choices(buttons)) end
    function g.group(heading,buttons) return open(heading or "Choose",heading or "Choose",choices(buttons)) end
    g.group_poll=g.page_poll
    g.group_close=g.page_close
    function g.generation() return 1 end -- the active profile is immutable for this process
    local notice=g.notice
    if notice then
        local kinds={"tip","toast","banner","big","card","choice"}
        function g.notice(kind,...)
            if type(kind)=="number" then kind=kinds[kind+1] end
            if not kind then return nil,"invalid_argument" end
            return notice(kind,...)
        end
        function g.hud(kind,...)
            local layout=({[1]="card",[4]="tip",[7]="tip",[11]="toast"})[kind]
            if not layout then return nil,"not_supported" end
            return notice(layout,...)
        end
    end
    local id,show,update,finish=p._call_id,p.call_show,p.call_update,p.call_end
    p._call_id=nil
    local state="idle"
    function p.call_show(name,text,icon,bg,status)
        local key,why=show(name,text,icon,status)
        if key then state=status or "ringing" end
        return key,why
    end
    function p.call_update(key,name,text,icon,bg,status)
        local ok,why=update(key,name,text,icon,status)
        if ok and status then state=status end
        return ok,why
    end
    function p.call_end(key)
        local ok,why=finish(key)
        if ok then state="ended" end
        return ok,why
    end
    function p.call_state()
        return {active_id=id(),state=state,applied=id()>0,is_on_call=state=="connected",
            can_launch=id()==0,screen_registered=false}
    end
    local contacts={}
    local clear=p.contact_clear
    function p.contact_clear()
        for _,c in contacts do if c.panel then g.group_close(c.panel) end end
        table.clear(contacts)
        return clear()
    end
    function p.contact_add(name,detail,icon,options,arm,existing)
        if options then choices(options) end
        if existing and contacts[existing] then
            local c=contacts[existing]
            if c.name~=name then return nil,"not_supported" end
            c.detail,c.icon,c.options,c.arm=detail,icon,options,arm
            return existing
        end
        local key,why=g.phone_contact_add(name,detail,icon)
        if not key then return nil,why end
        contacts[key]={name=name,detail=detail,icon=icon,options=options,arm=arm}
        return key
    end
    function p.contact_remove(key)
        local c=contacts[key]
        if not c then return nil,"not_found" end
        if c.panel then g.group_close(c.panel) end
        contacts[key]=nil
        return g.phone_contact_remove(key)
    end
    function p.contact_choose(key,index)
        local c=contacts[key]
        if not c or not c.options or not c.options[index] then return nil,"not_found" end
        c.selection=index
        return true
    end
    function p.contact_poll(key)
        local c=contacts[key]
        if not c then return nil,"not_found" end
        local pick=c.selection
        if c.panel and not pick then pick=g.group_poll(c.panel) end
        if pick then
            if c.panel then g.group_close(c.panel) end
            c.panel,c.selection=nil,nil
        elseif c.panel then return nil
        else
            local id,why=g.phone_contact_poll(key)
            if not id then return nil,why end
            if c.options and #c.options>0 then
                c.panel,why=g.group(c.name,c.options)
                return nil,why
            end
        end
        local callId=c.arm and p.call_show(c.name,c.detail,c.icon) or 0
        return {kind=pick and "choice" or callId~=0 and "call" or "select",choice=pick or 0,contact_id=key,call_id=callId or 0}
    end
end
)BBC"
