local v=vise
local call=v.native.call
local function b(s) return buffer.fromstring(s.."\0") end
assert(v.native.resolve("VISE::_IS_MISSION_ACTIVE")=="0x5649534553544F02")
assert(v.gameui.mission_flag()==nil and v.story.is_mission_active()==nil)
assert(v.memory.read("0x00000000",4)==nil and v.memory.read_string(1)==nil)
assert(v.memory.read(4,4097)==nil)
local function test()
    local checkRestore="SCRIPT::_SAVEGAME_IS_RESTORE_PENDING"
    local ok,err=pcall(call,checkRestore,"->b")
    assert(not ok and string.find(tostring(err),"two restore output buffers",1,true))
    for _,size in {1,3} do
        local accepted,why=pcall(call,checkRestore,"buf,buf->b",buffer.create(size),buffer.create(4))
        assert(not accepted and string.find(tostring(why),"restore output too small",1,true))
    end
    local phone=v.gameui.phone
    assert(#phone.reminders()==0 and not phone.picture_set("bad"))
    local reminder=phone.reminder_add("Meet at the pier")
    assert(type(reminder)=="number" and phone.reminders()[1].title=="Meet at the pier")
    local sent=phone.message_send("Dock","See you")
    local msgs=phone.messages()
    assert(type(sent)=="number" and msgs[#msgs].body=="See you" and msgs[#msgs].thread_hash==v.joaat("Dock"))
    local _,pending=call("VISE::_SMS_POLL_REPLY","u32,i32->i32,u32",v.joaat("Dock"),-1)
    assert(pending==1)
    assert(call("VISE::_SMS_CLEAR_THREAD","u32->b",v.joaat("Dock")))
    for _,m in phone.messages() or {} do assert(m.thread_hash~=v.joaat("Dock")) end
    assert(#phone.reminders()==1)
    local photo=v.gameui.picture_rgba("pier",1,1,string.rep("x",4))
    assert(type(photo)=="number" and phone.picture_set(photo))
    assert(not phone.feed_post("","bad") and not phone.reminder_add("bad",string.rep("a",256)))
    local published=phone.feed_post("Pier","Now open",photo)
    assert(type(published)=="number" and published>0)
    assert(call("VISE::_SOCIAL_CLEAR","->b"))
    v.log("five phone services passed")
    assert(select(2,phone.message_send("",""))=="invalid_arg")
    local x,y,w,h=phone.screen_rect()
    assert(x>0 and y>0 and w>0 and h>0)
    assert(phone.set_screen_rect(0.25,0.125,0.5,0.75))
    assert(not phone.set_screen_rect(1,0,1,1) and phone.screen_rect()==0.25)
    assert(phone.set_screen_rect(x,y,w,h))
    local before=phone.home_status().free_slots
    local n=#phone.unlocked_apps()
    local app=assert(phone.app_add("fixture","Fixture"))
    assert(#phone.home_apps()>=n+1 and phone.home_status().free_slots==before-1)
    assert(phone.app_lock(app,true) and #phone.unlocked_apps()==n)
    assert(not phone.open_app(app) and phone.app_lock(app,false))
    assert(phone.overlay_set(19,true,"Test"))
    assert(phone.screen_state().overlay_token==19 and not phone.overlay_set(20,false))
    assert(phone.overlay_set(19,false) and not phone.screen_state().native_overlay_busy)
    assert(phone.app_remove(app) and phone.home_status().free_slots==before)
    local contact=345
    local id=assert(v.native.resolve("VISE::_SMS_SEND"))
    assert(id=="0x56495345534D5331")
    assert(call(id,"u32,buf,i32,u32->u32",contact,b("Hey"),0,0)>0)
    assert(call("VISE::_SMS_SET_REPLIES","u32,buf->i32",contact,b("Yes\nNo"))==2)
    assert(call("VISE::_SMS_SET_REPLIES","u32,buf->i32",contact,b("A\n\nB"))==-1)
    local function poll(n) return call("VISE::_SMS_POLL_REPLY","u32,i32->i32,u32",contact,n) end
    assert(poll(3)==-1 and poll(1)==1 and poll(0)==0)
    local a,unread=poll(-1)
    assert(a==1 and unread==1)
    a,unread=poll(-1)
    assert(a==0 and unread==0 and poll(-1)==-1)
    assert(call("VISE::_SMS_CLEAR_THREAD","u32->b",contact))
    assert(call("VISE::_PHONE_NOTIFY","u32,buf,buf,buf,u32->u32",contact,b("Sam"),b("Title"),b("Body"),0)>0)
    assert(call("VISE::_GET_BANK_BALANCE","u32->i64",0)==951)
    assert(call(v.native.resolve("VISE::_LX_BANK"),"u32->i64",1)==951)
    local function cue(k) return call("VISE::_PHONE_PLAY_SOUND","u32->b",k) end
    assert(not cue(0xe078da14) and not cue(99) and cue(0x175d347a))
    local token=call("VISE::_PHONE_INCOMING_CALL","u32,buf,buf,u32->u32",contact,b("Sam"),b("Calling"),0)
    assert(cue(0xe078da14) and cue(0xe078da14))
    assert(token>0)
    local function state(n) return call("VISE::_PHONE_CALL_STATE","i32->u32,u32,u32",n) end
    local function finish(n) return call("VISE::_PHONE_END_CALL","u32->b",n) end
    local phase,handle,who=state(0)
    assert(phase==1 and handle==token and who==contact)
    assert(not finish(0) and state(1)==2 and not finish(1))
    assert(not cue(0xe078da14) and cue(0xc45824e7))
    v.log("bank balances and phone sound passed")
    assert(finish(0) and state(0)==3 and finish(2) and state(0)==0)
    assert(call("VISE::_SOCIAL_CLEAR","->b"))
    local function event() return call("VISE::_SOCIAL_POLL_EVENT","->u32,u32,u32") end
    assert(event()==9)
    local person=call("VISE::_SOCIAL_REGISTER_PROFILE","buf,buf,buf,u64,u32,u32,u32,u32,u32->u32",
        b("mod"),b("Test"),b("Bio"),0,5,8,9,0,1)
    assert(person>0 and event()==1)
    local post=call("VISE::_SOCIAL_ADD_POST","u32,u64,buf,buf,buf,u32,u32,buf->u32",
        person,0,b("hello"),b("city"),b("now"),15,0,b("one"))
    assert(post>0 and event()==3)
    local reply=call("VISE::_SOCIAL_ADD_COMMENT","u32,u32,buf,buf,buf,u32->u32",post,person,b(""),b("hello again"),b("today"),0)
    assert(reply>0 and event()==5)
    local function like(x) return call("VISE::_SOCIAL_SET_LIKE","u32,u32,b->i32",2,post,x) end
    assert(like(true)==16 and like(true)==16 and like(false)==15)
    assert(event()==6 and event()==6 and event()==0)
    assert(call("VISE::_SOCIAL_SET_IMAGE","u32,u64,f32,f32,f32,f32->b",post,"0xABC",0,0,1,1))
    assert(call("VISE::_SOCIAL_SET_INTERACT","u32,buf->b",post,b("inspect")))
    local function snapshot(buf,n) return call("VISE::_SOCIAL_SNAPSHOT","buf,i32->i32",buf,n) end
    local small=b("guard")
    local size=snapshot(small,102400)
    assert(size>100 and buffer.tostring(small)=="guard\0")
    local output=buffer.create(size)
    assert(snapshot(output,size)==size)
    assert(buffer.readu8(output,size-1)==0 and string.find(buffer.tostring(output),"hello again"))
    assert(call("VISE::_SOCIAL_REMOVE","u32,u32->b",1,person))
    assert(like(false)==-1 and snapshot(small,0)<size)
    assert(call("VISE::_SOCIAL_CLEAR","->b"))
    v.log("community tests passed")
end
local done=false
v.on_tick(function()
    if not done then done=true test() end
end)
