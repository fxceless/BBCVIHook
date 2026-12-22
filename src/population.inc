R"BBC(
do
    local s=v.spawn
    local register=s._filter
    s._filter=nil
    local function key(x)
        if type(x)=="number" and x>=1 and x<2^53 and x==math.floor(x) then
            return string.format("0x%08X%08X",math.floor(x/2^32),x%2^32)
        end
        if type(x)~="string" or #x==0 then return nil end
        local hex=string.match(x,"^0[xX](%x+)$")
        if not hex and #x==16 then hex=string.match(x,"^%x+$") end
        if not hex then return v.mm3_64(x) end
        if #hex>16 or string.match(hex,"^0+$") then return nil end
        return "0x"..string.rep("0",16-#hex)..string.upper(hex)
    end
    function s.on_spawn(fn,kind,priority)
        if type(fn)~="function" or (kind~=nil and kind~="any" and kind~="ped" and kind~="vehicle") then
            return false,"invalid_argument"
        end
        return register(function(r)
            local ret=fn(r)
            if type(ret)=="table" then
                if ret.action=="block" or ret.action=="allow" then return ret.action end
                ret=ret.model
            end
            if ret=="block" then return "block" end
            if ret==nil or ret==false or ret==true or ret=="allow" then return "allow" end
            return assert(key(ret),"invalid model")
        end,kind or "any",priority)
    end
    function s.on_ped(fn,priority) return s.on_spawn(fn,"ped",priority) end
    function s.on_vehicle(fn,priority) return s.on_spawn(fn,"vehicle",priority) end
    local function keys(x)
        if x==nil then return {} end
        local a=if type(x)=="table" then x else {x}
        if #a>256 then return nil end
        local t={}
        for i=1,#a do
            t[i]=key(a[i])
            if not t[i] then return nil end
        end
        return t
    end
    function s.add_rule(r)
        if type(r)~="table" then return false,"invalid_argument" end
        local match=keys(r.match or r.model)
        local pool=keys(r.replace_with or r.replace)
        local action,chance=r.action,r.chance or 1
        if not match or not pool or (action~="block" and (action~="replace" or #pool==0))
            or type(chance)~="number" or not (chance>=0 and chance<=1) then
            return false,"invalid_argument"
        end
        return s.on_spawn(function(req)
            if #match>0 and not table.find(match,req.model) then return end
            if chance==0 or (chance<1 and math.random()>=chance) then return end
            if action=="block" then return "block" end
            return pool[math.random(1,#pool)]
        end,r.kind,r.priority)
    end
end
)BBC"
