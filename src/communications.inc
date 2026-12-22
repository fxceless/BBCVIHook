R"BBC(
do
    local g=v.gameui
    local p=g.phone
    local inbox,stored=p._inbox,p.messages
    p._inbox=nil
    v.story={is_mission_active=g.mission_flag}
    -- Synthetic service numbers use the public wire IDs. Only advertise
    -- handlers provided by this runtime. A hash and its name take one route.
    local ids,reverse={},{}
    for key,tag in {
        SHOW_HINT="HNT1",CREATE_PED="PED1",CREATE_VEHICLE="CRV1",CREATE_OBJECT="CRO1",
        START_GPS_ROUTE="GPS1",GIVE_ITEM_TO_PED="GIV1",
        SET_UPDATE_REMINDER="UPDS",GET_TIMECYCLE_VAR="TCVG",SET_TIMECYCLE_VAR_OVERRIDE="TCV1",CLEAR_TIMECYCLE_VAR_OVERRIDE="TCV0",
        ADD_CASH="CAS1",BANK_ROOM="BKRM",BANK_CREDIT="BKCR",BANK_DEBIT="BKDB",
        GET_BANK_BALANCE="BANK",PHONE_PLAY_SOUND="PHS1",
        WARDROBE_ITEM_COUNT="WRDC",WARDROBE_GET_ITEM="WRDG",WARDROBE_HAS_ITEM="WRDH",
        ITEM_INFO_ADD="IIAD",ITEM_INFO_FIND="ITFN",ITEM_INFO_COUNT="ITCT",ITEM_INFO_HASH_AT="ITHA",
        SHOW_SUBTITLE="SUB1",CLEAR_SUBTITLE="SUB0",SHOW_OBJECTIVE="OBJ1",CLEAR_OBJECTIVE="OBJ0",
        GET_TEXT_LABEL="TXLG",SET_TEXT_LABEL="TXL1",CLEAR_TEXT_LABEL="TXL0",TEXT_SET="TXST",
        FLOW_RUN="STO\1",FLOW_STATUS="STO\3",STORY_SAVE_WRITE_COUNT="STO\4",FLOW_IS_RUNNING="STO\5",FLOW_ACTIVE_COUNT="STO\6",FLOW_ACTIVE_NODE="STO\7",FLOW_REFRESH="STO\8",FLOW_PASS_NODE="STO\9",
        LOAD_OUTFIT_COLLECTION="OCL1",GET_OUTFIT_COLLECTION_ITEM="OCI1",REQUEST_MODEL_OUTFIT="MOR1",SET_INTERACTION_PROMPT_TEXT="IPT1",SET_ENTITY_CAN_BREAK="FRG1",
        WARDROBE_ADD_ITEM="WRDA",WARDROBE_GRANT="WGRT",WARDROBE_GRANT_V="WGRV",WARDROBE_SLOT_OF="WSLT",ITEM_INFO_PRELOAD="IPRE",ITEM_SET_NAME="INAM",ITEM_SET_ADD_LIKE="SADL",ITEM_SET_ADD_SECTION="SADS",ITEM_SET_ADD_TO_NODE="SATN",STORE_KIT_LOADED="SKIT",
        STORE_COUNTER_OPEN="CNTR",STORE_ITEM_ADD="STIA",STORE_ITEM_INFO="STIF",STORE_OPEN_SECTION="OPSN",STORE_RACKS_WATCH="RKWT",
        ADD_TEXT_MESSAGE="TXM1",IS_MISSION_ACTIVE="STO\2",GAME_IMAGE_BASE="GBAS",PHONE_NOTIFY="PHN1",
        SMS_SEND="SMS1",SMS_SET_REPLIES="SMS2",SMS_POLL_REPLY="SMS3",SMS_CLEAR_THREAD="SMS0",
        PHONE_INCOMING_CALL="PHC1",PHONE_CALL_STATE="PHC2",PHONE_END_CALL="PHC0",
        SOCIAL_REGISTER_PROFILE="SOC1",SOCIAL_ADD_POST="SOC2",SOCIAL_ADD_COMMENT="SOC3",
        SOCIAL_SET_LIKE="SOC4",SOCIAL_POLL_EVENT="SOC5",SOCIAL_CLEAR="SOC6",SOCIAL_SNAPSHOT="SOC7",
        SOCIAL_REMOVE="SOC8",SOCIAL_SET_IMAGE="SOC9",SOCIAL_SET_INTERACT="SOCA"
    } do
        local hash="0x56495345"..string.format("%02X%02X%02X%02X",string.byte(tag,1,4))
        local name="VISE::_"..key
        ids[name],reverse[string.upper(hash)]=hash,name
    end
    ids["VISE::_LX_BANK"]="0x4C5842414E4B3031"
    reverse["0X4C5842414E4B3031"]="VISE::_LX_BANK"
    local resolve,invoke=v.native.resolve,v.native.call
    function v.native.resolve(name) return ids[name] or resolve(name) end
    local serial,threads,count=0,{},0
    local phase,active,caller=0,0,0
    local function takeId() serial+=1 return serial end
    local function text(b,max)
        local s=buffer.readstring(b,0,math.min(max+1,buffer.len(b)))
        local stop=string.find(s,"\0",1,true)
        if stop then s=string.sub(s,1,stop-1) end
        if #s<=max and utf8.len(s) then return s end
    end
    local function thread(key)
        if not threads[key] and count<32 and key>0 then
            threads[key]={messages={},answers={},queue={},unread=0,labels={}}
            count+=1
        end
        return threads[key]
    end
    local function clear(key)
        local t=threads[key]
        if not t then return false end
        for hash in t.labels do g.text_clear(hash) end
        inbox(-2,key)
        threads[key]=nil
        count-=1
        return true
    end
    local function announce(title,body)
        if g.notice and g.notice("tip",title,body) then return end
        pcall(invoke,"VISE::_SHOW_HINT","buf,buf,f32->i32",buffer.fromstring(title.."\0"),
            buffer.fromstring(body.."\0"),6)
    end
    local function comms(name,sig,a,b,c,d,e)
        if name=="VISE::_PHONE_NOTIFY" and sig=="u32,buf,buf,buf,u32->u32" then
            local sender,title,body=text(b,63),text(c,255),text(d,255)
            if not sender or not title or not body or (body=="" and title=="") then return 0 end
            announce(if title=="" then sender else title,body)
            return takeId()
        elseif name=="VISE::_SMS_SEND" and sig=="u32,buf,i32,u32->u32" then
            local body=text(b,255)
            if not body or body=="" or (c~=0 and c~=1) then return 0 end
            local t=thread(a)
            if not t or #t.messages==64 then return 0 end
            local id=takeId()
            table.insert(t.messages,{id=id,body=body,direction=c})
            if d~=0 and g.text_set(d,body) then t.labels[d]=true end
            if c==0 then
                t.unread+=1
                announce("Messages",body)
            end
            return id
        elseif name=="VISE::_SMS_SET_REPLIES" and sig=="u32,buf->i32" then
            local lines=text(b,511)
            if not lines then return -1 end
            local opts=if lines=="" then {} else string.split(lines,"\n")
            if #opts>8 then return -1 end
            for _,line in opts do if #line==0 or #line>63 then return -1 end end
            if #opts==0 and not threads[a] then return 0 end
            local t=thread(a)
            if not t then return -1 end
            t.answers=opts
            return #opts
        elseif name=="VISE::_SMS_POLL_REPLY" and sig=="u32,i32->i32,u32" then
            local t=threads[a]
            if not t then return -1,0 end
            if b==-2 or b==-3 then return -1,t.unread end
            if b<0 then
                local unread=t.unread
                t.unread=0
                return table.remove(t.queue,1) or -1,unread
            end
            if not t.answers[b+1] or #t.queue>=8 or #t.messages>=64 then return -1,t.unread end
            table.insert(t.queue,b)
            table.insert(t.messages,{id=takeId(),body=t.answers[b+1],direction=1})
            return b,t.unread
        elseif name=="VISE::_SMS_CLEAR_THREAD" and sig=="u32->b" then
            if a~=0 then return clear(a) end
            for k in threads do clear(k) end
            return true
        elseif name=="VISE::_PHONE_INCOMING_CALL" and sig=="u32,buf,buf,u32->u32" then
            local who,status=text(b,63),text(c,63)
            if phase==1 or phase==2 or not who or #who==0 or not status or a==0 then return 0 end
            local token=p.call_show(who,status)
            if not token then return 0 end
            phase,active,caller=1,token,a
            return active
        elseif name=="VISE::_PHONE_CALL_STATE" and sig=="i32->u32,u32,u32" then
            if phase==1 and a==1 and p.call_update(active,nil,"Connected",nil,nil,"connected") then phase=2 end
            return phase,active,caller
        elseif name=="VISE::_PHONE_END_CALL" and sig=="u32->b" then
            if phase==3 and a==2 then phase,active,caller=0,0,0 return true end
            if (phase==1 and (a==1 or a==2)) or (phase==2 and (a==0 or a==2)) then
                p.call_end(active)
                phase=3
                return true
            end
            return false
        end
        error("unsupported communication service or signature")
    end
    function v.native.call(name,sig,...)
        if type(name)=="string" and #name==18 and string.lower(string.sub(name,1,2))=="0x" then
            name=reverse[string.upper(name)] or name
        end
        if name=="VISE::_PHONE_PLAY_SOUND" then return invoke(name,sig,...) end
        if type(name)=="string" and (string.sub(name,1,11)=="VISE::_SMS_" or string.sub(name,1,13)=="VISE::_PHONE_") then
            return comms(name,sig,...)
        end
        if name=="VISE::_SOCIAL_CLEAR" and sig=="->b" then
            local ok=invoke(name,sig,...)
            if ok then inbox(-3) end
            return ok
        end
        return invoke(name,sig,...)
    end
    local function valid(s,n,empty)
        return type(s)=="string" and (empty or #s>0) and #s<=n and utf8.len(s)~=nil and not string.find(s,"\0",1,true)
    end
    local function buf(s) return buffer.fromstring(s.."\0") end
    function p.reminders() return inbox(0) end
    function p.reminder_add(title,body)
        if body==nil then body="" end
        if not valid(title,127) or not valid(body,255,true) then return false,"invalid_arg" end
        local id=takeId()
        local ok,err=inbox(1,id,title,body)
        if not ok then return false,err end
        announce(title,body)
        return id
    end
    function p.message_send(name,body)
        if not valid(name,127) or not valid(body,255) then return false,"invalid_arg" end
        local key=v.joaat(name)
        local t=thread(key)
        if not t or #t.messages>=64 then return false,"out_of_memory" end
        local id=takeId()
        local ok,err=inbox(2,id,name,body,nil,key)
        if not ok then return false,err end
        table.insert(t.messages,{id=id,body=body,direction=0})
        t.unread+=1
        announce(name,body)
        return id
    end
    function p.messages()
        local result,err=stored()
        local extra=inbox(-1)
        if #extra==0 then return result,err end
        if not result then result={} end
        for _,record in extra do table.insert(result,record) end
        return result
    end
    function p.feed_post(author,body,art)
        if body==nil then body="" end
        if not valid(author,48) or not valid(body,255,true) or (#body==0 and not art) then return false,"invalid_arg" end
        if art~=nil and (not tonumber(art) or tonumber(art)<=0) then return false,"invalid_arg" end
        local handle="bbc_"..string.format("%08x",v.joaat(author))
        local user=invoke("VISE::_SOCIAL_REGISTER_PROFILE","buf,buf,buf,u64,u32,u32,u32,u32,u32->u32",
                          buf(handle),buf(author),buf(""),0,0,0,0,0,0)
        if user==0 then return false,"out_of_memory" end
        local id=invoke("VISE::_SOCIAL_ADD_POST","u32,u64,buf,buf,buf,u32,u32,buf->u32",
                        user,art or 0,buf(body),buf(""),buf(""),0,0,buf(""))
        if id==0 then return false,"out_of_memory" end
        local ok,err=inbox(3,id,author,body,art)
        if not ok then
            invoke("VISE::_SOCIAL_REMOVE","u32,u32->b",2,id)
            return false,err
        end
        announce(author,body)
        return id
    end
    function p.picture_set(key)
        if key==nil then return false,"invalid_arg" end
        return inbox(4,takeId(),"Photo","",key)
    end
    local function wardrobe(action,ped,arg)
        if ped==nil then ped=0 end
        local kind=if type(ped)=="string" and #ped==16 then "h" else "u32"
        local name="VISE::_WARDROBE_"..action
        local ok,value
        if action=="ITEM_COUNT" then
            ok,value=pcall(invoke,name,kind.."->u32",ped)
        else
            local sig=kind..(if action=="HAS_ITEM" then ",u32->b" else ",u32->u32")
            ok,value=pcall(invoke,name,sig,ped,arg)
        end
        if not ok then return nil,value end
        return value
    end
    v.wardrobe={
        count=function(ped) return wardrobe("ITEM_COUNT",ped) end,
        get=function(ped,index)
            if index==nil then return wardrobe("GET_ITEM",0,ped) end
            return wardrobe("GET_ITEM",ped,index)
        end,
        has=function(key,ped) return wardrobe("HAS_ITEM",ped,key) end,
        add=function(item,slot,ped)
            local kind=if type(ped)=="string" and #ped==16 then "h" else "u64"
            local ok,accepted=pcall(invoke,"VISE::_WARDROBE_ADD_ITEM",kind..",u32,u32->b",ped or 0,item,slot or 0)
            if not ok then return nil,accepted end
            return accepted
        end,
    }
end
)BBC"
