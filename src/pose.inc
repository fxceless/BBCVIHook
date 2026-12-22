R"BBC(
do
    local change=v._pose
    v._pose=nil
    local p={}
    v.anim.pose=p
    local function errorFor(n)
        if n==1 then return true end
        return false,({[0]="anim pose service unavailable",[-2]="bone_not_found",[-3]="bone_out_of_range",[-4]="pose capacity exceeded",[-5]="invalid ped"})[n] or "invalid pose"
    end
    local function key(x)
        return type(x)=="number" and x>=0 and x<8192 and x%1==0 or type(x)=="string" and #x>0 and #x<256
    end
    local function vec(row,i,v,n)
        if v==nil then return true end
        if i==12 and type(v)=="number" then v={v,v,v} end
        if type(v)~="table" and typeof(v)~="vector" then return false end
        for j=1,n do
            local a=v[string.sub("xyzw",j,j)] or v[j]
            if type(a)~="number" or not (math.abs(a)<3e38) then return false end
            row[i+j-1]=a
        end
        return true
    end
    function p.is_available() return change(0) end
    function p.clear_all() return errorFor(change(3)) end
    function p.clear(ped,bone)
        if bone~=nil and not key(bone) then return false,"bone_out_of_range" end
        return errorFor(change(2,ped,bone~=nil and {{bone}} or {}))
    end
    function p.set_many(ped,bones,shared)
        if type(bones)~="table" or next(bones)==nil then return false,"pose batch is empty" end
        if shared~=nil and type(shared)~="table" then return false,"invalid pose" end
        local opts,rows={},{}
        local function merge(name,x)
            if x==nil then return true end
            if opts[name]~=nil and opts[name]~=x then return false end
            opts[name]=x
            return true
        end
        for k,r in bones do
            if type(r)~="table" then return false,"invalid pose" end
            local b=r.bone
            if b==nil then b=k end
            if not key(b) then return false,"bone_out_of_range" end
            if not (merge("weight",r.weight) and merge("additive",r.additive) and merge("ttl",r.ttl) and merge("ttl",r.ttl_ms)) then return false,"pose_option_conflict" end
            local row={b,(r.rot and 1 or 0)+(r.pos and 2 or 0)+(r.scale and 8 or 0)}
            if row[2]==0 or not vec(row,5,r.rot,4) or not vec(row,9,r.pos,3) or not vec(row,12,r.scale,3) then return false,"invalid pose" end
            if #rows>=1024 then return false,"pose capacity exceeded" end
            table.insert(rows,row)
        end
        shared=shared or {}
        if opts.weight==nil then opts.weight=shared.weight end
        if opts.additive==nil then opts.additive=shared.additive end
        if opts.ttl==nil then opts.ttl=shared.ttl or shared.ttl_ms end
        local w,t=opts.weight or 1,opts.ttl or 0
        if opts.weight==false or opts.ttl==false or type(w)~="number" or not (w>=0 and w<=1) or type(t)~="number" or not (t>=0 and t%1==0 and t<=9007199254740991) or (opts.additive~=nil and type(opts.additive)~="boolean") then return false,"invalid pose" end
        for _,r in rows do
            if opts.additive then r[2]+=4 end
            r[3]=w
            r[4]=t
        end
        return errorFor(change(1,ped,rows))
    end
    function p.set(ped,bone,opts)
        if not key(bone) then return false,"bone_out_of_range" end
        if type(opts)~="table" then return false,"invalid pose" end
        local row=table.clone(opts)
        row.bone=bone
        return p.set_many(ped,{row})
    end
end
)BBC"
