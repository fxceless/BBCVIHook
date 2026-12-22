#include "script_api.h"
#include "panels.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <mutex>
#include <string>
#include <vector>

extern "C" void drawText(const char*,float,float,float,uint32_t,int);
extern "C" void drawRect(float,float,float,float,uint32_t);
extern "C" float getTextWidth(const char*,float);
extern "C" void blockGameInput(uint32_t);
#define EXPORT extern "C" __declspec(dllexport)
namespace {
using namespace vice;
using std::string;
struct Card {
    string title,body;
    std::vector<string> choices;
    int cursor{},answer{};
    bool visible{true};
};
struct Prompt {string text;uint32_t action;bool pressed{};};
struct Line {string text;ULONGLONG expiry{};};
struct Notification {uint32_t duration,buttons;char text[5][256];};
using Service=int32_t(*)(uint32_t,uint32_t,const Notification*);
Service service() {
    static auto post=reinterpret_cast<Service>(GetProcAddress(GetModuleHandleW(L"bbc_mods.dll"),"bbc_sdk_notice_v1"));
    return post;
}
std::map<int,Card> cards;
std::map<int,Prompt> prompts;
std::map<int,int> messages;
std::map<uint32_t,Line> subtitles;
Line objective;
int sequence=0x40000000;
int subtitle_count{};
bool valid(const char *s,size_t max,bool multiline=false) {
    if (!s || !*s || strnlen(s,max+1)>max) return false;
    for (auto p=s;*p;++p) if (uint8_t(*p)<32 && !(multiline && *p=='\n')) return false;
    return !!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,s,-1,nullptr,0);
}
bool prepare(Card &c,const char *title,const char *body,const char *buttons) {
    if (!valid(title,127) || !valid(body,4095,true)) return false;
    c.title=title;c.body=body;
    if (!buttons || !*buttons) buttons="Back";
    if (!valid(buttons,255,true)) return false;
    string list=buttons;
    size_t start=0;
    while (true) {
        auto end=list.find('\n',start);
        auto choice=list.substr(start,end-start);
        if (!valid(choice.c_str(),63) || c.choices.size()==4) return false;
        c.choices.push_back(choice);
        if (end==string::npos) return true;
        start=end+1;
    }
}
void line(const string &text,float y,float size,float max_width,float x=.5f,int align=1) {
    auto width=getTextWidth(text.c_str(),size);
    if (width>max_width) size*=max_width/width;
    drawText(text.c_str(),x,y,size,~0u,align);
}
int post(int kind,const char *title,const char *body,float seconds) {
    auto f=service();
    if (!script_thread() || !f || !valid(body,255) || (title && *title && !valid(title,255)) ||
        !(seconds>0 && seconds<=60) || sequence==INT_MAX || messages.size()>=32) return 0;
    Notification request{};
    request.duration=uint32_t(std::ceil(seconds*1000.f));
    if (title) strcpy_s(request.text[0],title);
    strcpy_s(request.text[1],body);
    int id=++sequence;
    if (f(1,id,&request)!=1) return 0;
    messages[id]=kind;
    return id;
}
void clear_notice(int kind,int id) {
    if (!script_thread()) return;
    auto it=messages.find(id);
    if (it==messages.end() || it->second!=kind) return;
    service()(2,id,nullptr);messages.erase(it);
}
uint32_t action(const char *s) {
    uint32_t h=0;
    for (;*s;++s) {h+=*s;h+=h<<10;h^=h>>6;}
    h+=h<<3;h^=h>>11;return h+(h<<15);
}
std::mutex label_lock;
std::map<uint32_t,string> text;
int copy_to(const string &s,char *out,int cap) {
    if (out && cap>0) {
        auto n=std::min(size_t(cap-1),s.size());
        while(n && n<s.size() && (s[n]&0xc0)==0x80) --n;
        std::memcpy(out,s.data(),n);out[n]=0;
    }
    return int(s.size());
}
}
EXPORT int hudHint(const char *title,const char *body,float seconds) {return post(7,title,body,seconds);}
EXPORT void hudHintClear(int id) {clear_notice(7,id);}
EXPORT int hudMessageStatus(int id) {
    auto f=service();
    if (!script_thread() || !f || !messages.count(id)) return -1;
    const auto handle=f(5,id,nullptr);
    if (!handle || handle==-1) return -1;
    const uint64_t input[]{uint32_t(messages.at(id)),uint32_t(handle)};
    BbcviResult out{};
    if (host.api->invoke(0x333B03B7D4BE2E66ULL,input,2,BBCVI_RAW,&out)!=BBCVI_OK) return -1;
    return int(out.words[0]);
}
EXPORT int hudNotice(int kind,const char *body,float seconds) {
    return kind==4 || kind==11 ? post(kind,nullptr,body,seconds) : 0;
}
EXPORT void hudNoticeClear(int kind,int id) {if (kind==4 || kind==11) clear_notice(kind,id);}
EXPORT BOOL hudObjective(const char *value,int ms) {
    if (!script_thread() || !valid(value,255) || ms<0 || ms>60000) return FALSE;
    objective={value,ms ? GetTickCount64()+ms : 0};return TRUE;
}
EXPORT BOOL hudObjectiveClear() {
    if (!script_thread() || objective.text.empty()) return FALSE;
    objective={};return TRUE;
}
EXPORT int hudObjectiveGet(char *out,int cap) {
    if (!script_thread()) return -1;
    return copy_to(objective.text,out,cap);
}
EXPORT uint32_t hudSubtitle(const char *value,int ms) {
    if (!script_thread() || !valid(value,511) || ms<=0 || ms>30000 || subtitles.size()>=32 || sequence==INT_MAX) return 0;
    subtitles[++sequence]={value,GetTickCount64()+ms};++subtitle_count;
    return uint32_t(sequence);
}
EXPORT BOOL hudSubtitleClear(uint32_t id) {
    if (!script_thread() || subtitles.empty()) return FALSE;
    return subtitles.erase(id?id:subtitles.rbegin()->first)>0;
}
EXPORT int hudSubtitleCount() {return script_thread() ? subtitle_count : -1;}
EXPORT int hudPromptFor(const char *value,uint32_t control) {
    if (!script_thread() || !valid(value,255) || !control || prompts.size()>=16 || sequence==INT_MAX) return 0;
    prompts[++sequence]={value,control};return sequence;
}
EXPORT int hudPrompt(const char *value) {return hudPromptFor(value,action("input_context_a"));}
EXPORT BOOL hudPromptShown(int id) {return script_thread() && prompts.count(id)!=0;}
EXPORT BOOL hudPromptPressed(int id) {return hudPromptShown(id) && prompts.at(id).pressed;}
EXPORT void hudPromptDelete(int id) {if (script_thread()) prompts.erase(id);}
EXPORT int alertOpen(const char *title,const char *body,const char *buttons) {
    if (!script_thread() || sequence==INT_MAX) return 0;
    Card page;
    if (!prepare(page,title,body,buttons)) return 0;
    if (cards.size()>=8) {
        auto it=std::find_if(cards.begin(),cards.end(),[](auto &p){return !p.second.visible && !p.second.answer;});
        if (it==cards.end()) return 0;
        cards.erase(it);
    }
    cards[++sequence]=std::move(page);
    return sequence;
}
EXPORT BOOL alertUpdate(int id,const char *title,const char *body,const char *buttons) {
    if (!script_thread() || !cards.count(id)) return FALSE;
    auto &prev=cards.at(id);
    Card next;
    string labels;
    if (!buttons) for (auto &s:prev.choices) {if (!labels.empty()) labels+='\n';labels+=s;}
    if (!prepare(next,title?title:prev.title.c_str(),body,buttons?buttons:labels.c_str())) return FALSE;
    prev=std::move(next);return TRUE;
}
EXPORT int alertState(int id) {
    if (!script_thread() || !cards.count(id)) return -1;
    auto &c=cards.at(id);
    return (c.visible?1:0)|(c.answer?2:0);
}
EXPORT int alertPoll(int id) {
    if (!script_thread() || !cards.count(id)) return -1;
    auto &c=cards.at(id);
    int value=c.answer;c.answer=0;return value;
}
EXPORT BOOL alertClose(int id) {return script_thread() && cards.erase(id)>0;}
EXPORT BOOL textLabelSet(uint32_t id,const char *value) {
    if (!host.api || !host.api->set_label || !id || !value || strnlen(value,512)>511) return FALSE;
    std::lock_guard guard(label_lock);
    if (text.size()>=256 && !text.count(id)) return FALSE;
    text[id]=value;
    host.api->set_label(id,reinterpret_cast<const uint8_t*>(value),text[id].size());return TRUE;
}
EXPORT void textLabelClear(uint32_t id) {
    std::lock_guard guard(label_lock);
    if (text.erase(id)) host.api->set_label(id,nullptr,0);
}
EXPORT int textLabelGet(uint32_t id,char *out,int cap) {
    std::lock_guard guard(label_lock);
    auto it=text.find(id);return copy_to(it==text.end()?"":it->second,out,cap);
}
namespace vice {
void reset_panels() {
    // A rejected Luau replacement keeps the previous VM and its pending UI.
    auto discard_native=[](auto &items) {
        for (auto i=items.begin();i!=items.end();) {
            if (scripts::retained_panel(int(i->first))) ++i;
            else i=items.erase(i);
        }
    };
    discard_native(cards);discard_native(prompts);discard_native(subtitles);objective={};
    for (auto &m:messages) service()(2,m.first,nullptr);
    messages.clear();
    std::lock_guard guard(label_lock);
    for (auto &kv:text) host.api->set_label(kv.first,nullptr,0);
    text.clear();
}
void render_panels() {
    auto now=GetTickCount64();
    for (auto it=messages.begin();it!=messages.end();) {
        if (service()(4,it->first,nullptr)<0) it=messages.erase(it);else ++it;
    }
    if (objective.expiry && objective.expiry<=now) objective={};
    if (!objective.text.empty()) line(objective.text,.91f,.026f,.65f);
    for (auto it=subtitles.begin();it!=subtitles.end();) {
        if (it->second.expiry<=now) it=subtitles.erase(it);else ++it;
    }
    if (!subtitles.empty()) line(subtitles.rbegin()->second.text,.865f,.024f,.7f);
    using scripts::key_pressed;
    auto top=std::find_if(cards.rbegin(),cards.rend(),[](auto &c){return c.second.visible;});
    float y=.84f;
    for (auto &it:prompts) {
        auto &p=it.second;
        p.pressed=false;
        if (top!=cards.rend()) continue;
        const uint64_t args[]{0,p.action};
        BbcviResult r{};
        p.pressed=host.api->invoke(0xE224B6D0A7FBE8EFULL,args,2,BBCVI_RAW,&r)==BBCVI_OK && r.words[0];
        const bool primary=p.action==action("input_context_a");
        if (primary) p.pressed|=key_pressed('E') || key_pressed(0xc3);
        line(primary?"[E / A] "+p.text:p.text,y,.022f,.27f,.96f,2);y-=.032f;
    }
    if (top==cards.rend()) return;
    auto &c=top->second;
    blockGameInput(15);
    const int count=int(c.choices.size());
    if (key_pressed(VK_UP)||key_pressed(0xcb)) c.cursor=(c.cursor+count-1)%count;
    if (key_pressed(VK_DOWN)||key_pressed(0xcc)) c.cursor=(c.cursor+1)%count;
    if (key_pressed(VK_RETURN)||key_pressed(0xc3)) c.answer=c.cursor+1;
    else if (key_pressed(VK_ESCAPE)||key_pressed(0xc4)) c.answer=count;
    if (c.answer) {c.visible=false;return;}
    drawRect(.23f,.215f,.54f,.57f,0x101822f6);
    line(c.title,.25f,.035f,.5f);
    y=.31f;
    size_t pos=0;
    while (pos<c.body.size() && y<.542f) {
        auto end=c.body.find('\n',pos);
        if (end==string::npos) end=c.body.size();
        if (end-pos>72) {
            auto split=c.body.rfind(' ',pos+72);
            if (split!=string::npos && split>pos) end=split;
        }
        line(c.body.substr(pos,end-pos),y,.021f,.49f);
        y+=.028f;pos=end+1;
    }
    for (int k=0;k<count;++k) {
        float row=.555f+.05f*k;
        drawRect(.265f,row,.47f,.045f,k==c.cursor?0x26598aff:0x1a2736ff);
        line(c.choices[k],row+.009f,.023f,.44f);
    }
}
}
