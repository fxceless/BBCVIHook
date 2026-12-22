R"BBC(
do
    local a=v.anim
    local native=v.native.call
    local function signed(x)
        assert(finite(x,2147483648)<2147483648 and x%1==0,"invalid int32")
        return x
    end
    function a.hash(name)
        if type(name)=="number" then
            assert(finite(name,4294967295)>=0 and name%1==0,"invalid hash")
            return name
        end
        assert(type(name)=="string" and #name>0,"missing animation key")
        if string.match(name,"^0[xX]") then
            assert(#name<=10 and string.match(name,"^0[xX]%x+$"),"invalid hex key")
            return tonumber(string.sub(name,3),16)
        end
        return v.joaat(name)
    end
    local graph={}
    a.graph=graph
    local list=v._motion_directory
    v._motion_directory=nil
    function a.list_custom() return list(false) end
    function graph.list() return list(true) end
    local function lookup(name)
        local hash=if type(name)=="number" or string.match(name,"^0[xX]") then a.hash(name) else nil
        for _,row in graph.list() do
            if hash and (hash==row.hash32 or hash==row.name_hash) then return row end
            if not hash and string.lower(name)==string.lower(row.name) then return row end
        end
        return nil
    end
    function graph.has(name) return lookup(name)~=nil end
    function graph.info(name)
        assert(type(name)=="string","expected animation graph name")
        return lookup(name)
    end
    local function command(name,tail,ped,key,...)
        if not v.native.handle_valid(ped) then return false end
        local ok=pcall(native,name,"h,u32"..tail.."->",ped,a.hash(key),...)
        return ok
    end
    function graph.send_signal(ped,key) return command("PED::_SEND_SIGNAL_TO_PED","",ped,key) end
    function graph.trigger_event(ped,key) return command("PED::_PED_BLACKBOARD_TRIGGER_EVENT","",ped,key) end
    function graph.request_transition(ped,key,force)
        if not v.native.handle_valid(ped) then return false end
        local ok,result=pcall(native,"TASK::_REQUEST_TASK_INTERACTION_STATE_TRANSITION","h,u32,b->b",ped,a.hash(key),force==true)
        return ok and result
    end
    for kind,sig in {bool="b",hash="u32",float="f32",int="i32"} do
        local suffix="_PED_BLACKBOARD_"..string.upper(kind)
        graph["set_"..kind]=function(ped,key,x,scope)
            if kind=="hash" then x=a.hash(x)
            elseif kind=="int" then x=signed(x)
            elseif kind=="float" then x=finite(x,3.4e38)
            else assert(type(x)=="boolean","expected boolean") end
            return command("PED::_SET"..suffix,","..sig..",i32",ped,key,x,signed(scope or 0))
        end
        graph["get_"..kind]=function(ped,key)
            if not v.native.handle_valid(ped) then return false end
            local ok,x=pcall(native,"PED::_GET"..suffix,"h,u32->"..sig,ped,a.hash(key))
            return ok and x
        end
    end
    a.flags={LOOP=1,HOLD_LAST_FRAME=2,UPPER_BODY=16,SECONDARY=32,ADDITIVE=131072,
        UPPER_BODY_ONLY=2097152,BLOCK_IK=67108864}
    a.ik_flags={DISABLE_LEG_IK=1,DISABLE_ARM_IK=2,DISABLE_HEAD_IK=4,DISABLE_TORSO_IK=8,DISABLE_ALL=15}
    local function duration(rate)
        if rate==nil or rate==0 then return 0.25 end
        local magnitude=math.abs(finite(rate,1e9))
        return if magnitude>1 then 1/math.min(magnitude,32) else magnitude
    end
    local function flags64(buf,offset,n)
        assert(finite(n,2^53-1)>=0 and n%1==0,"invalid bit flags")
        buffer.writeu32(buf,offset,n%2^32)
        buffer.writeu32(buf,offset+4,math.floor(n/2^32))
    end
    local function record(dict,clip,o)
        local data=buffer.create(144)
        local function real(at,x) buffer.writef32(data,at,finite(x,3.4e38)) end
        buffer.writeu32(data,8,dict)
        buffer.writeu32(data,12,clip)
        real(16,math.clamp(o.start_phase or 0,0,1))
        real(20,math.clamp(o.rate or 1,0.05,8))
        real(24,math.clamp(o.weight or 1,0,1))
        buffer.writeu32(data,28,a.hash(o.filter or 0))
        real(32,duration(o.blend_in))
        real(36,duration(o.blend_out))
        buffer.writei32(data,40,signed(o.duration_ms or -1))
        flags64(data,56,o.flags or 0)
        local low=buffer.readu32(data,56)
        for label,mask in a.flags do
            if o[string.lower(label)] then low=bit32.bor(low,mask) end
        end
        if o.movable then low=bit32.bor(low,48) end
        buffer.writeu32(data,56,low)
        flags64(data,64,o.secondary_flags or 0)
        flags64(data,72,o.ik_flags or 0)
        real(80,-1)
        for key,offset in {pos=88,rot=104} do
            local point=o[key]
            if point then real(offset,point.x or 0) real(offset+4,point.y or 0) real(offset+8,point.z or 0) end
        end
        return data
    end
    local function play(handle,packet)
        local ok=pcall(native,"TASK::PLAY_ENTITY_SCRIPTED_ANIM","h,buf->",handle,packet)
        return ok
    end
    local pending,held={},{}
    local record_hold=v._animation_hold
    v._animation_hold=nil
    local oldstop,release=a.stop,a.release_dict
    local function forget(dict,ped,clip)
        for i=#pending,1,-1 do
            local work=pending[i]
            if work.dict==dict and (not ped or work.ped==ped) and (not clip or work.clip==clip) then
                table.remove(pending,i)
            end
        end
    end
    function a.release_dict(key)
        local dict=a.hash(key)
        forget(dict)
        local ok=release(dict)
        if ok then held[dict]=nil record_hold(dict,false) end
        return ok
    end
    function a.stop(ped,dictionary,animation,rate)
        if dictionary then forget(a.hash(dictionary),ped,animation and a.hash(animation)) end
        return oldstop(ped,dictionary,animation,rate)
    end
    local listening=false
    local function advance(dt)
        for i=#pending,1,-1 do
            local p=pending[i]
            p.left-=math.max(0,dt)
            local ready=a.has_dict_loaded(p.dict)
            if ready then play(p.ped,p.packet) end
            if ready or p.left<=0 then table.remove(pending,i) end
        end
    end
    function a.play(ped,dictionary,animation,opts)
        local d,k=a.hash(dictionary),a.hash(animation)
        local result={status="unavailable",dict_hash=d,clip_hash=k}
        local o=opts or {}
        if not v.native.handle_valid(ped) then return result end
        local data=record(d,k,o)
        local ok,loaded=pcall(native,"STREAMING::HAS_ANIM_DICT_LOADED","u32->b",d)
        if not ok then return result end
        if loaded then
            if play(ped,data) then result.status="playing" end
        elseif #pending<64 then
            local timeout=math.clamp(finite(o.timeout or 5,1e6),0,120)
            if o.auto_request~=false and not held[d] then
                if not a.request_dict(d) then return result end
                held[d]=true
                record_hold(d,true)
            end
            if not listening then
                v.on_tick(advance)
                listening=true
            end
            table.insert(pending,{dict=d,clip=k,ped=ped,packet=data,left=timeout})
            result.status="queued"
        end
        return result
    end
end
)BBC"
