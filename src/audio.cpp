#include "vice.h"
#include <Windows.h>
#include <mfplay.h>
#include <mfapi.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>

#define EXPORT extern "C" __declspec(dllexport)
namespace {
namespace fs=std::filesystem;
struct Sound {
    std::wstring path;
    int id{};
    std::atomic<float> volume{};
    std::atomic<float> attenuation{1.f},pan{};
    vice::Position position{};
    float range{};
    std::atomic<bool> stopped{},done{};
    bool repeat{};
    // The worker is the only thread allowed to touch the player.
    IMFPMediaPlayer *player{};
    std::atomic<float> pitch{1};
    float rate{1},applied{-1};
    float balance{};
    bool started{};
    std::atomic<uint64_t> samples{};
    uint32_t sample_rate{};
    uint64_t prior{},completed{};
    ULONGLONG requested{};
};
using Ptr=std::shared_ptr<Sound>;
using Bank=std::array<Ptr,32>;
struct Mixer {
    std::mutex gate;
    Bank bank{};
    int serial{};
    HANDLE wake{};
    decltype(&MFPCreateMediaPlayer) create{};
    decltype(&MFStartup) startup{};
    std::atomic<bool> failed{};
};
// Resident runtime. Do not release COM interfaces from the Windows loader lock.
Mixer &mixer() {static auto *m=new Mixer;return *m;}
thread_local const char *error="";
int fail(const char *reason) {error=reason;return 0;}
Ptr find_sound(int id) {
    auto &m=mixer();
    std::lock_guard lock(m.gate);
    for (auto &s:m.bank) if (s && s->id==id && !s->stopped) return s;
    return {};
}
void finish(Sound &s,bool failed=false) {
    if (s.player) {s.player->Shutdown();s.player->Release();s.player=nullptr;}
    s.done=true;
    if (failed && vice::host.api) vice::host.api->log("Media Foundation could not play a client audio file");
}
void sample_clock(Sound &s) {
    if (!s.sample_rate) {
        IMFPMediaItem *item{};
        if (FAILED(s.player->GetMediaItem(&item)) || !item) return;
        DWORD streams{};
        item->GetNumberOfStreams(&streams);
        for (DWORD i=0;i<streams && !s.sample_rate;++i) {
            PROPVARIANT rate{};
            if (SUCCEEDED(item->GetStreamAttribute(i,MF_MT_AUDIO_SAMPLES_PER_SECOND,&rate)) &&
                rate.vt==VT_UI4 && rate.ulVal>0 && rate.ulVal<=768000) s.sample_rate=rate.ulVal;
            PropVariantClear(&rate);
        }
        item->Release();
        if (!s.sample_rate) s.sample_rate=48000;
    }
    PROPVARIANT position{};
    const GUID hundred_ns{};
    if (SUCCEEDED(s.player->GetPosition(hundred_ns,&position)) &&
        (position.vt==VT_I8 || position.vt==VT_UI8)) {
        auto ticks=position.uhVal.QuadPart;
        auto n=ticks/10000000*s.sample_rate+ticks%10000000*s.sample_rate/10000000;
        if (n>=s.prior) {s.samples.store(s.completed+n);s.prior=n;}
    }
    PropVariantClear(&position);
}
void advance(Sound &s) {
    if (s.done) return;
    if (s.stopped) {finish(s);return;}
    if (!s.player) {
        if (FAILED(mixer().create(s.path.c_str(),FALSE,MFP_OPTION_FREE_THREADED_CALLBACK,
                                  nullptr,nullptr,&s.player)) || !s.player) {finish(s,true);return;}
        s.requested=GetTickCount64();
    }
    const auto v=s.volume.load()*s.attenuation.load();
    const auto pan=s.pan.load();
    const float pitch=s.pitch.load();
    if (s.started && std::abs(pitch-s.rate)>.005f && SUCCEEDED(s.player->SetRate(pitch))) s.rate=pitch;
    if (s.balance!=pan && SUCCEEDED(s.player->SetBalance(pan))) s.balance=pan;
    if (s.applied!=v && SUCCEEDED(s.player->SetVolume(v))) s.applied=v;
    MFP_MEDIAPLAYER_STATE state{};
    if (FAILED(s.player->GetState(&state))) {finish(s,true);return;}
    if (state==MFP_MEDIAPLAYER_STATE_PLAYING) {s.started=true;sample_clock(s);}
    else if (state==MFP_MEDIAPLAYER_STATE_STOPPED || state==MFP_MEDIAPLAYER_STATE_PAUSED) {
        if (s.started && !s.repeat) {finish(s);return;}
        if (s.started || s.requested) {
            if (s.started) {s.completed+=s.prior;s.prior=0;}
            s.started=false;
            s.requested=0;
            if (FAILED(s.player->Play())) {finish(s,true);return;}
        }
    } else if (!s.requested || GetTickCount64()-s.requested>5000) finish(s,true);
}
DWORD WINAPI worker(void *arg) {
    auto &m=*static_cast<Mixer*>(arg);
    if (FAILED(CoInitializeEx(nullptr,COINIT_MULTITHREADED)) ||
        FAILED(m.startup(MF_VERSION,MFSTARTUP_FULL))) {m.failed=true;return 1;}
    for (;;) {
        Bank copy;
        {std::lock_guard lock(m.gate);copy=m.bank;}
        bool busy=false;
        for (auto &s:copy) if (s && !s->done) {advance(*s);busy|=!s->done;}
        WaitForSingleObject(m.wake,busy?16:INFINITE);
    }
}
bool start(Mixer &m) {
    if (m.failed) return false;
    if (m.wake) return true;
    auto play=LoadLibraryExW(L"mfplay.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
    auto plat=LoadLibraryExW(L"mfplat.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
    m.create=reinterpret_cast<decltype(m.create)>(GetProcAddress(play,"MFPCreateMediaPlayer"));
    m.startup=reinterpret_cast<decltype(m.startup)>(GetProcAddress(plat,"MFStartup"));
    if (!m.create || !m.startup) {m.failed=true;return false;}
    m.wake=CreateEventW(nullptr,FALSE,FALSE,nullptr);
    auto thread=m.wake ? CreateThread(nullptr,0,worker,&m,0,nullptr) : nullptr;
    if (!thread) {m.failed=true;return false;}
    CloseHandle(thread);
    return true;
}
}
EXPORT int audioPlay(const wchar_t *name,float volume,BOOL loop) {
    error="";
    if (!name || !*name || !std::isfinite(volume)) return fail("Invalid audio request");
    try {
        fs::path path(name);
        if (path.is_relative()) {
            wchar_t exe[32768]{};
            if (!GetModuleFileNameW(nullptr,exe,32768)) return fail("Cannot resolve audio path");
            auto base=fs::path(exe).parent_path();
            if (!_wcsicmp(base.filename().c_str(),L"bin")) base=base.parent_path();
            for (auto &p:{base/L"mods"/path,base/L"mods"/L"BBCVIHook"/L"vice"/path,base/path})
                if (fs::is_regular_file(p)) {path=p;break;}
        }
        if (!fs::is_regular_file(path)) return fail("Audio file not found");
        auto s=std::make_shared<Sound>();
        s->path=fs::absolute(path).wstring();
        s->volume=std::clamp(volume,0.f,1.f);
        s->repeat=!!loop;
        auto &m=mixer();
        std::lock_guard lock(m.gate);
        if (!start(m)) return fail("Windows Media Foundation unavailable");
        for (auto &item:m.bank) if (!item || item->done) {
            if (m.serial==INT_MAX) return fail("Audio id exhausted");
            s->id=++m.serial;
            item=s;SetEvent(m.wake);return s->id;
        }
    } catch (...) {return fail("Invalid audio file");}
    return fail("All audio channels are in use");
}
EXPORT BOOL audioStop(int id) {
    auto s=find_sound(id);
    if (!s || s->stopped.exchange(true)) return FALSE;
    SetEvent(mixer().wake);
    return TRUE;
}
EXPORT int audioPlaying(int id) {
    auto s=find_sound(id);
    return !s ? -1 : (s->done ? 0 : 1);
}
EXPORT BOOL audioState(int id,uint64_t *samples,float *volume) {
    auto s=find_sound(id);
    if (!s) return FALSE;
    if (samples) *samples=s->samples.load();
    if (volume) *volume=s->volume.load()*s->attenuation.load();
    return TRUE;
}
EXPORT BOOL audioVolume(int id,float volume) {
    auto s=find_sound(id);
    if (!s || !std::isfinite(volume)) return FALSE;
    s->volume=std::clamp(volume,0.f,1.f);return TRUE;
}
namespace {
bool point(vice::Position p) {
    return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z);
}
}
EXPORT int audioPlayAt(const wchar_t *name,vice::Position pos,float range,float level,BOOL loop) {
    if (!point(pos) || !std::isfinite(range) || range<=0 || !std::isfinite(level)) return fail("Invalid position or range");
    int id=audioPlay(name,0,loop);
    if (!id) return 0;
    auto s=find_sound(id);
    if (!s) return fail("Channel unavailable");
    std::lock_guard lock(mixer().gate);
    s->attenuation=0;s->position=pos;s->range=range;s->volume=std::clamp(level,0.f,1.f);
    return id;
}
EXPORT BOOL audioMove(int id,vice::Position pos) {
    auto s=find_sound(id);
    if (!s || !point(pos)) return FALSE;
    std::lock_guard lock(mixer().gate);
    if (!s->range || s->done) return FALSE;
    s->position=pos;
    return TRUE;
}
extern "C" void bbc_pitch_channel(int id,float ratio){
    if (auto s=find_sound(id);s && std::isfinite(ratio)) s->pitch=std::clamp(ratio,.25f,4.f);
}
extern "C" void bbc_mix_channel(int id,float volume,float balance) {
    if (auto s=find_sound(id)) {
        s->volume=std::clamp(volume,0.f,1.f);
        s->pan=std::clamp(balance,-1.f,1.f);
    }
}
void vice::update_audio() {
    auto &m=mixer();
    {
        std::lock_guard lock(m.gate);
        if (std::none_of(m.bank.begin(),m.bank.end(),[](const auto &s){return s && s->range>0 && !s->done;})) return;
    }
    BbcviResult r{};
    if (host.api->invoke(0xF467A691A6ACDFDFULL,nullptr,0,BBCVI_RAW,&r)!=BBCVI_OK) return;
    Position cam{};
    std::memcpy(&cam,r.words,sizeof(cam));
    if (!point(cam)) return;
    std::lock_guard lock(m.gate);
    for (auto &s:m.bank) if (s && s->range>0 && !s->done) {
        auto &p=s->position;
        auto distance=std::hypot(p.x-cam.x,p.y-cam.y,p.z-cam.z);
        s->attenuation=std::max(0.f,1.f-float(distance)/s->range);
    }
}
EXPORT int audioError(char *out,int cap) {
    if (out && cap>0) strncpy_s(out,cap,error,_TRUNCATE);
    return int(std::strlen(error));
}
