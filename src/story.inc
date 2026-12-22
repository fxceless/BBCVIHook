R"BBC(
do
    local w=v.weapon
    local create=w._create
    w._create=nil
    local function hash(x)
        if type(x)=="string" and #x>0 then return v.joaat(x) end
        if type(x)=="number" and x>0 and x<=4294967295 and x%1==0 then return x end
    end
    local function icon(x)
        if x==nil or x==false then return "","" end
        if type(x)=="number" and x>0 and x<=9007199254740991 and x%1==0 then
            return "",string.format("0x%08x%08x",math.floor(x/4294967296),x%4294967296)
        end
        if type(x)~="string" or #x==0 or #x>255 or string.find(x,"%c") then return nil end
        if string.match(x,"^0[xX]%x+$") then return "",x end
        return x,v.mm3_64(x)
    end
    function w.register(options)
        if type(options)~="table" or options.droppable==false then return false,"invalid_arg" end
        local id=hash(options.name)
        local spec=hash(options.spec or options.name)
        local base=hash(options.template)
        local label=options.label
        if not id or not spec or not base or (label~=nil and (type(label)~="string" or #label==0 or #label>255 or not utf8.len(label) or string.find(label,"%c"))) then
            return false,"invalid_arg"
        end
        local art,key=icon(options.icon)
        local original=options.template_icon
        if original==nil and key~="" and type(options.template)=="string" then original=options.template end
        local _,before=icon(original)
        if not before or not art then return false,"invalid_arg" end
        return create(id,spec,base,label or "",art,key,before)
    end
    function w.is_registered(x)
        local key=hash(x)
        for _,r in w.list_registered() do if r.weapon_hash==key or r.spec_hash==key then return true end end
        return false
    end
    local s=v.story
    local function call(op,signature,...)
        local ok,a,b=pcall(v.native.call,"VISE::_FLOW_"..op,signature,...)
        if ok then return a,b end
        return nil,"unavailable"
    end
    local function valid(value)
        return type(value)=="number" and value>=0 and value<=4294967295 and value%1==0
    end
    local phases={"idle","queued","running","completed","blocked","unavailable","faulted"}
    function s.flow_status()
        local node,phase=call("STATUS","->u32,i32")
        if not node then return nil,nil,phase end
        return phases[phase+1],node
    end
    function s.flow_refresh() return call("REFRESH","->b") end
    function s.flow_is_running() return call("IS_RUNNING","->b") end
    function s.flow_active_count() return call("ACTIVE_COUNT","->u32") end
    function s.flow_active_node(i)
        if not valid(i) then return nil,"invalid_arg" end
        return call("ACTIVE_NODE","u32->u32",i)
    end
    function s.flow_pass_node(node,result)
        result=result or 0
        if not valid(node) or node==0 or not valid(result) or result>4 then return nil,"invalid_arg" end
        return call("PASS_NODE","u32,i32->b",node,result)
    end
    function s.run_flow(node)
        if type(node)=="string" then
            local key=string.lower(node)
            node=tonumber(key)
            if not node and s.list_missions then
                for _,row in s.list_missions() do
                    if (row.id and string.lower(row.id)==key) or (row.title and string.lower(row.title)==key) then
                        if node then return nil,"ambiguous" end
                        node=row.node
                    end
                end
            end
        end
        if not valid(node) or node==0 then return nil,"invalid_arg" end
        return call("RUN","u32->b",node)
    end
end
)BBC"
