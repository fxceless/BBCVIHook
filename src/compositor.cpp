#include "compositor.h"
#include "vice.h"
#include <d3d12.h>
#include <dxgi1_4.h>
#include <wrl/client.h>
#include <gdiplus.h>
#include <DirectXPackedVector.h>
#include "stock.h"
#include "script_api.h"
#include <cmath>
#include <map>
#include <mutex>
#include <atomic>
#include <filesystem>
#include <array>
#include <memory>
#include <vector>
#include <string>
#include <algorithm>
#define EXPORT extern "C" __declspec(dllexport)
namespace compositor {
namespace {
using Microsoft::WRL::ComPtr;
namespace fs=std::filesystem;
struct View {
    uint32_t size;
    IDXGISwapChain3* chain;
    ID3D12CommandQueue* queue;
    ID3D12Device* device;
    ID3D12GraphicsCommandList* list;
    ID3D12Resource* target;
    D3D12_CPU_DESCRIPTOR_HANDLE color;
    int width,height;
    DXGI_FORMAT format;
};
static_assert(sizeof(View)==72 && offsetof(View,color)==48);
using Render=void(*)(const View*,void*);
struct Client {Render fn;void *ctx;};
struct Readback;
struct Capture {
    fs::path file;bool overlay;uint64_t deadline;int status;
    bool writing{};std::shared_ptr<Readback> result{};
};
std::recursive_mutex gate;
std::map<int,Client> clients;
std::map<int,Capture> requests;
std::atomic<ULONGLONG> shown{};
int serial{};
bool dispatch(Client c,const View &v){
    __try{c.fn(&v,c.ctx);return true;}
    __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
void paint(const View &view){
    std::array<int,32> ids{};
    size_t count=0;
    {std::lock_guard lock(gate);for(auto &[id,_]:clients)ids[count++]=id;}
    for(size_t i=0;i<count;i++){
        std::lock_guard lock(gate);
        auto it=clients.find(ids[i]);
        if(it==clients.end())continue;
        D3D12_VIEWPORT viewport{0,0,float(view.width),float(view.height),0,1};
        D3D12_RECT bounds{0,0,LONG(view.width),LONG(view.height)};
        view.list->RSSetViewports(1,&viewport);view.list->RSSetScissorRects(1,&bounds);
        view.list->OMSetRenderTargets(1,&view.color,FALSE,nullptr);
        if(!dispatch(it->second,view))clients.erase(ids[i]);
    }
}
#ifdef BBC_RENDER_TEST
void blend(BYTE* dst,const BYTE* src,unsigned pixels,bool opaque){
    for(unsigned i=0;i<pixels;i++,dst+=4,src+=4){
        unsigned inv=255-src[3];
        for(unsigned c=0;c<4;c++)dst[c]=BYTE(std::min(255u,unsigned(src[c])+(dst[c]*inv+127)/255));
        if(opaque)dst[3]=255;
    }
}
// Dedicated premultiplied layer. Plugins can submit D3D12 draw calls without
// borrowing or changing the game's render state, swap chain, or frame fences.
struct Layer {
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12CommandAllocator> scratch;
    ComPtr<ID3D12GraphicsCommandList> list;
    ComPtr<ID3D12DescriptorHeap> descriptors;
    ComPtr<ID3D12Resource> staging;
    ComPtr<ID3D12Fence> fence;
    ComPtr<IDXGISwapChain3> chain;
    HANDLE signal=CreateEventW(nullptr,FALSE,FALSE,nullptr);
    uint64_t seq{};
    unsigned w{},h{},stride{};
    ~Layer(){if(signal)CloseHandle(signal);}
    bool setup(unsigned width,unsigned height){
        w=width;h=height;
        ComPtr<IDXGIFactory2> factory;
        ComPtr<IDXGISwapChain1> surface;
        D3D12_COMMAND_QUEUE_DESC commands{};
        DXGI_SWAP_CHAIN_DESC1 conf{};
        conf.Width=w;conf.Height=h;conf.Format=DXGI_FORMAT_B8G8R8A8_UNORM;conf.SampleDesc.Count=1;
        conf.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT;conf.BufferCount=2;
        conf.SwapEffect=DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;conf.AlphaMode=DXGI_ALPHA_MODE_PREMULTIPLIED;
        D3D12_DESCRIPTOR_HEAP_DESC desc{D3D12_DESCRIPTOR_HEAP_TYPE_RTV,1,D3D12_DESCRIPTOR_HEAP_FLAG_NONE,0};
        if(!signal || FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) ||
            FAILED(D3D12CreateDevice(nullptr,D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&device))) ||
            FAILED(device->CreateCommandQueue(&commands,IID_PPV_ARGS(&queue))) ||
            FAILED(factory->CreateSwapChainForComposition(queue.Get(),&conf,nullptr,&surface)) ||
            FAILED(surface.As(&chain)) || FAILED(device->CreateDescriptorHeap(&desc,IID_PPV_ARGS(&descriptors))) ||
            FAILED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,IID_PPV_ARGS(&scratch))) ||
            FAILED(device->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,scratch.Get(),nullptr,IID_PPV_ARGS(&list))) ||
            FAILED(list->Close()) || FAILED(device->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence))))return false;
        stride=(4*w+255u)&~255u;
        D3D12_HEAP_PROPERTIES properties{};properties.Type=D3D12_HEAP_TYPE_READBACK;
        D3D12_RESOURCE_DESC buffer{};buffer.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;
        buffer.Width=uint64_t(stride)*h;buffer.Height=1;buffer.DepthOrArraySize=1;
        buffer.MipLevels=1;buffer.SampleDesc.Count=1;buffer.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        return SUCCEEDED(device->CreateCommittedResource(&properties,D3D12_HEAP_FLAG_NONE,&buffer,
            D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&staging)));
    }
    bool render(BYTE *pixels){
        ComPtr<ID3D12Resource> target;
        if(FAILED(chain->GetBuffer(chain->GetCurrentBackBufferIndex(),IID_PPV_ARGS(&target))) ||
           FAILED(scratch->Reset()) || FAILED(list->Reset(scratch.Get(),nullptr)))return false;
        auto rtv=descriptors->GetCPUDescriptorHandleForHeapStart();
        device->CreateRenderTargetView(target.Get(),nullptr,rtv);
        auto transition=[&](D3D12_RESOURCE_STATES a,D3D12_RESOURCE_STATES b){
            D3D12_RESOURCE_BARRIER bar{};
            bar.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            bar.Transition={target.Get(),D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,a,b};
            list->ResourceBarrier(1,&bar);
        };
        transition(D3D12_RESOURCE_STATE_PRESENT,D3D12_RESOURCE_STATE_RENDER_TARGET);
        const float transparent[4]{};
        list->ClearRenderTargetView(rtv,transparent,0,nullptr);
        D3D12_VIEWPORT viewport{0,0,float(w),float(h),0,1};
        D3D12_RECT bounds{0,0,LONG(w),LONG(h)};
        list->RSSetViewports(1,&viewport);list->RSSetScissorRects(1,&bounds);
        paint({sizeof(View),chain.Get(),queue.Get(),device.Get(),list.Get(),target.Get(),rtv,int(w),int(h),DXGI_FORMAT_B8G8R8A8_UNORM});
        transition(D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_COPY_SOURCE);
        D3D12_TEXTURE_COPY_LOCATION dst{},src{};
        dst.pResource=staging.Get();dst.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        dst.PlacedFootprint.Footprint={DXGI_FORMAT_B8G8R8A8_UNORM,w,h,1,stride};
        src.pResource=target.Get();src.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        list->CopyTextureRegion(&dst,0,0,0,&src,nullptr);
        transition(D3D12_RESOURCE_STATE_COPY_SOURCE,D3D12_RESOURCE_STATE_PRESENT);
        if(FAILED(list->Close()))return false;
        ID3D12CommandList *cmd[]{list.Get()};queue->ExecuteCommandLists(1,cmd);
        if(FAILED(queue->Signal(fence.Get(),++seq)) || FAILED(fence->SetEventOnCompletion(seq,signal)) ||
           WaitForSingleObject(signal,2000)!=WAIT_OBJECT_0 || FAILED(chain->Present(0,0)))return false;
        void *bits{};
        if(FAILED(staging->Map(0,nullptr,&bits)))return false;
        for(unsigned i=0;i<h;i++)blend(pixels+w*4*i,static_cast<const BYTE*>(bits)+stride*i,w,false);
        D3D12_RANGE empty{};staging->Unmap(0,&empty);
        return true;
    }
};
#endif
void expire(){
    for(auto &[_,r]:requests)if(!r.status && !r.writing && r.deadline<=GetTickCount64()){r.status=-1;r.result.reset();}
}
#include "direct_frame.inc"
}
bool requested(){
    std::lock_guard lock(gate);expire();
#ifdef BBC_RENDER_TEST
    if(!clients.empty())return true;
#endif
    for(auto &[_,r]:requests)if(!r.status)return true;
    return false;
}
#ifdef BBC_RENDER_TEST
void frame(HWND,unsigned w,unsigned h,BYTE *pixels)noexcept{
    finish();Layer l;if(l.setup(w,h) && l.render(pixels))shown=GetTickCount64();
}
bool testDirect(){
    Layer l;
    if(!l.setup(64,64))return false;
    auto read=[&](int id,bool overlay){
        {std::lock_guard lock(gate);requests.emplace(id,Capture{{},overlay,GetTickCount64()+10000,0});}
        onFrame(l.chain.Get(),l.queue.Get());
        onFrame(l.chain.Get(),nullptr);
        auto shot=requests.at(id).result;
        requests.erase(id);
        if(!shot || !shot->data || shot->fence->GetCompletedValue()<shot->value)return -1;
        void *pixels{};
        if(FAILED(shot->data->Map(0,nullptr,&pixels)))return -1;
        int green=static_cast<BYTE*>(pixels)[1];
        D3D12_RANGE none{};shot->data->Unmap(0,&none);
        return green;
    };
    // A fresh swap chain is initially undefined. Initialize to transparent black.
    std::map<int,Client> saved;clients.swap(saved);
    onFrame(l.chain.Get(),l.queue.Get());
    clients.emplace(-1,Client{[](const View* v,void*){const float black[4]{};v->list->ClearRenderTargetView(v->color,black,0,nullptr);},nullptr});
    onFrame(l.chain.Get(),l.queue.Get());
    clients.swap(saved);
    if(read(-1,false)!=0 || read(-2,true)!=255)return false;
    if(FAILED(l.chain->ResizeBuffers(2,64,64,DXGI_FORMAT_B8G8R8A8_UNORM,0)))return false;
    if(read(-3,true)!=255)return false;
    // Exercise deferred encoding against a fixture image, never a game window.
    Gdiplus::GdiplusStartupInput startup;ULONG_PTR token{};
    if(Gdiplus::GdiplusStartup(&token,&startup,nullptr)!=Gdiplus::Ok)return false;
    const auto out=fs::current_path()/(L"bbcvi-test-"+std::to_wstring(GetCurrentProcessId())+L"-"+
        std::to_wstring(GetTickCount64())+L".png");
    if(fs::exists(out)){Gdiplus::GdiplusShutdown(token);return false;}
    requests.emplace(-4,Capture{out,true,GetTickCount64()+10000,0});
    onFrame(l.chain.Get(),l.queue.Get());
    onFrame(l.chain.Get(),nullptr);
    finish();
    bool ok=requests.at(-4).status==1;
    requests.erase(-4);
    if(ok){
        Gdiplus::Bitmap png(out.c_str());
        Gdiplus::Color pixel;
        ok=png.GetWidth()==64 && png.GetHeight()==64 && png.GetPixel(31,31,&pixel)==Gdiplus::Ok &&
            pixel.GetGreen()==255 && !pixel.GetRed() && !pixel.GetBlue();
    }
    Gdiplus::GdiplusShutdown(token);
    return fs::remove(out) && ok;
}
#else
void frame(HWND,unsigned,unsigned,BYTE*)noexcept{try{finish();}catch(...){}}
#endif
void reset(){std::lock_guard lock(gate);clients.clear();requests.clear();shown=0;}
EXPORT int presentRegister(Render fn,void *ctx){
    std::lock_guard lock(gate);
    if(!fn || clients.size()>=32 || serial==INT_MAX || !connect())return 0;
    clients.emplace(++serial,Client{fn,ctx});return serial;
}
EXPORT BOOL presentUnregister(int id){std::lock_guard lock(gate);return clients.erase(id)!=0;}
EXPORT BOOL presentSeen(){if(!connect())return FALSE;auto now=shown.load();return now && GetTickCount64()-now<=2000;}
EXPORT int captureScreen(const char *file,BOOL overlay){
    try{
        if(!file || !*file || strnlen(file,2049)>2048 || !vice::host.image)return 0;
        auto path=fs::u8path(file);
        if(_wcsicmp(path.extension().c_str(),L".png") || path.native().find(L"..")!=std::wstring::npos ||
            path.native().find(L"\\\\")==0 || path.native().find(L"//")==0 ||
            path.relative_path().native().find(L':')!=std::wstring::npos)return 0;
        std::lock_guard lock(gate);expire();
        if(std::count_if(requests.begin(),requests.end(),[](const auto &p){return p.second.status==0;})>=8)return 0;
        if(requests.size()>=64){
            auto done=std::find_if(requests.begin(),requests.end(),[](const auto &p){return p.second.status!=0;});
            if(done!=requests.end())requests.erase(done);
        }
#ifndef BBC_RENDER_TEST
        if(path.is_relative())path=scripts::root/path;
#endif
        path=fs::absolute(path);
        if(!fs::is_directory(path.parent_path()) || requests.size()>=64 || serial==INT_MAX || !connect())return 0;
        requests.emplace(++serial,Capture{path,overlay!=FALSE,GetTickCount64()+10000,0});
        return serial;
    }catch(...){return 0;}
}
EXPORT int captureScreenState(int id){
    std::lock_guard lock(gate);expire();
    return requests.count(id)?requests[id].status:-1;
}
}
