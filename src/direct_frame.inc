// Commands are recorded into a list owned by BBC, then executed on the title's
// DIRECT queue before Present. Do not retain a game buffer across a callback.
struct Readback {
    ComPtr<ID3D12Resource> data;
    ComPtr<ID3D12Fence> fence;
    UINT64 value{};
    UINT width{},height{},pitch{};
    DXGI_FORMAT format{};
    bool record(const View &v){
        format=v.format;
        if(format!=DXGI_FORMAT_B8G8R8A8_UNORM && format!=DXGI_FORMAT_R8G8B8A8_UNORM &&
           format!=DXGI_FORMAT_R10G10B10A2_UNORM && format!=DXGI_FORMAT_R16G16B16A16_FLOAT)return false;
        width=UINT(v.width);height=UINT(v.height);
        auto source=v.target->GetDesc();
        D3D12_TEXTURE_COPY_LOCATION to{},from{};
        to.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        UINT64 total=0;
        v.device->GetCopyableFootprints(&source,0,1,0,&to.PlacedFootprint,nullptr,nullptr,&total);
        if(!total || total>256ull*1024*1024)return false;
        pitch=to.PlacedFootprint.Footprint.RowPitch;
        D3D12_HEAP_PROPERTIES props{};props.Type=D3D12_HEAP_TYPE_READBACK;
        D3D12_RESOURCE_DESC buffer{};
        buffer.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;buffer.Width=total;
        buffer.Height=1;buffer.DepthOrArraySize=1;buffer.MipLevels=1;buffer.SampleDesc.Count=1;
        buffer.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        if(FAILED(v.device->CreateCommittedResource(&props,D3D12_HEAP_FLAG_NONE,&buffer,
            D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&data))))return false;
        from.pResource=v.target;to.pResource=data.Get();
        D3D12_RESOURCE_BARRIER bar{};
        bar.Transition={v.target,0,D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_COPY_SOURCE};
        v.list->ResourceBarrier(1,&bar);
        v.list->CopyTextureRegion(&to,0,0,0,&from,nullptr);
        std::swap(bar.Transition.StateBefore,bar.Transition.StateAfter);
        v.list->ResourceBarrier(1,&bar);
        return true;
    }
    bool write(const fs::path &file){
        using namespace Gdiplus;
        if(!data || fence->GetCompletedValue()==UINT64_MAX)return false;
        Bitmap bmp(int(width),int(height),PixelFormat32bppRGB);
        BitmapData bits{};Rect area(0,0,int(width),int(height));
        if(bmp.LockBits(&area,ImageLockModeWrite,PixelFormat32bppRGB,&bits)!=Ok)return false;
        void *pixels{};
        if(FAILED(data->Map(0,nullptr,&pixels))){bmp.UnlockBits(&bits);return false;}
        for(UINT y=0;y<height;++y){
            auto dst=static_cast<BYTE*>(bits.Scan0)+ptrdiff_t(y)*bits.Stride;
            auto src=static_cast<const BYTE*>(pixels)+y*pitch;
            for(UINT x=0;x<width;++x,dst+=4){
                if(format==DXGI_FORMAT_R10G10B10A2_UNORM){
                    auto pixel=reinterpret_cast<const uint32_t*>(src)[x];
                    for(int i=0;i<3;++i)dst[2-i]=BYTE((pixel>>(i*10+2))&255);
                }else if(format==DXGI_FORMAT_R16G16B16A16_FLOAT){
                    for(int i=0;i<3;++i){
                        const auto h=reinterpret_cast<const uint16_t*>(src)[4*x+i];
                        float f=DirectX::PackedVector::XMConvertHalfToFloat(h);
                        float s=f>0.0031308f?1.055f*std::pow(f,1.f/2.4f)-.055f:12.92f*f;
                        dst[2-i]=BYTE(std::min(1.f,std::max(0.f,s))*255.f+.5f);
                    }
                }else for(int i=0;i<3;++i)dst[i]=src[4*x+(format==DXGI_FORMAT_B8G8R8A8_UNORM?i:2-i)];
                dst[3]=255;
            }
        }
        D3D12_RANGE empty{};data->Unmap(0,&empty);
        bmp.UnlockBits(&bits);
        const CLSID png{0x557cf406,0x1a04,0x11d3,{0x9a,0x73,0,0,0xf8,0x1e,0xf3,0x2e}};
        return bmp.Save(file.c_str(),&png,nullptr)==Ok;
    }
};
struct Submission {
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> list;
    ComPtr<ID3D12DescriptorHeap> heap;
    ComPtr<ID3D12Fence> fence;
    std::shared_ptr<Readback> hold;
    UINT64 value{};
    bool ready()const{return !fence || fence->GetCompletedValue()>=value;}
    bool begin(ID3D12Device *d){
        hold.reset();
        if(d==device.Get())return SUCCEEDED(allocator->Reset()) && SUCCEEDED(list->Reset(allocator.Get(),nullptr));
        *this={};
        D3D12_DESCRIPTOR_HEAP_DESC desc{D3D12_DESCRIPTOR_HEAP_TYPE_RTV,1,D3D12_DESCRIPTOR_HEAP_FLAG_NONE,0};
        if(FAILED(d->CreateDescriptorHeap(&desc,IID_PPV_ARGS(&heap))) ||
            FAILED(d->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,IID_PPV_ARGS(&allocator))) ||
            FAILED(d->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence))) ||
            FAILED(d->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,allocator.Get(),nullptr,IID_PPV_ARGS(&list))))return false;
        device=d;return true;
    }
};
std::mutex renderGate;
std::array<Submission,8> pool;
void onFrame(IDXGISwapChain *swap,ID3D12CommandQueue *queue)noexcept{
    try{
        if(!swap)return;
        std::unique_lock render(renderGate,std::defer_lock);
        if(!queue){
            render.lock();
            for(auto &job:pool){
                if(!job.ready()){
                    auto event=CreateEventW(nullptr,FALSE,FALSE,nullptr);
                    if(event && SUCCEEDED(job.fence->SetEventOnCompletion(job.value,event)))WaitForSingleObject(event,2000);
                    if(event)CloseHandle(event);
                }
                if(job.ready())job={};
            }
            shown=0;return;
        }
        if(!render.try_lock())return;
        ComPtr<IDXGISwapChain3> chain;
        DXGI_SWAP_CHAIN_DESC1 desc{};
        if(FAILED(swap->QueryInterface(IID_PPV_ARGS(&chain))) || FAILED(chain->GetDesc1(&desc)) ||
           !(desc.BufferUsage&DXGI_USAGE_RENDER_TARGET_OUTPUT) || (desc.BufferUsage&DXGI_USAGE_READ_ONLY) ||
           (desc.Flags&(DXGI_SWAP_CHAIN_FLAG_HW_PROTECTED|DXGI_SWAP_CHAIN_FLAG_RESTRICTED_CONTENT|DXGI_SWAP_CHAIN_FLAG_DISPLAY_ONLY)) ||
           !desc.Width || !desc.Height || desc.SampleDesc.Count!=1 || queue->GetDesc().Type!=D3D12_COMMAND_LIST_TYPE_DIRECT)return;
#ifndef BBC_RENDER_TEST
        HWND wnd{};DWORD pid{};
        if(FAILED(chain->GetHwnd(&wnd)) || !wnd || !GetWindowThreadProcessId(wnd,&pid) ||
            pid!=GetCurrentProcessId() || GetForegroundWindow()!=wnd || IsIconic(wnd))return;
#endif
        ComPtr<ID3D12Device> device,owner;
        ComPtr<ID3D12Resource> target;
        if(FAILED(chain->GetDevice(IID_PPV_ARGS(&device))) || FAILED(queue->GetDevice(IID_PPV_ARGS(&owner))) ||
           device.Get()!=owner.Get())return;
        shown=GetTickCount64();
        int id=0;bool overlay=false;
        {
            std::lock_guard lock(gate);expire();
            for(const auto &[key,r]:requests)if(!r.status && !r.writing && !r.result){id=key;overlay=r.overlay;break;}
            if(!id && clients.empty())return;
        }
        auto job=std::find_if(pool.begin(),pool.end(),[](const Submission &j){return j.ready();});
        if(job==pool.end() || FAILED(chain->GetBuffer(chain->GetCurrentBackBufferIndex(),IID_PPV_ARGS(&target))))return;
        auto shot=id?std::make_shared<Readback>():nullptr;
        if(!job->begin(device.Get())){*job={};return;}
        auto list=job->list.Get();
        auto color=job->heap->GetCPUDescriptorHandleForHeapStart();
        device->CreateRenderTargetView(target.Get(),nullptr,color);
        View view{sizeof(View),chain.Get(),queue,device.Get(),list,target.Get(),color,int(desc.Width),int(desc.Height),desc.Format};
        D3D12_RESOURCE_BARRIER bar{};
        bar.Transition={target.Get(),0,D3D12_RESOURCE_STATE_PRESENT,D3D12_RESOURCE_STATE_RENDER_TARGET};
        list->ResourceBarrier(1,&bar);
        if(shot && !overlay)shot->record(view);
        paint(view);
        if(shot && overlay)shot->record(view);
        std::swap(bar.Transition.StateBefore,bar.Transition.StateAfter);
        list->ResourceBarrier(1,&bar);
        if(FAILED(list->Close())){*job={};return;}
        ID3D12CommandList* commands[]={list};
        job->hold=shot;
        queue->ExecuteCommandLists(1,commands);
        if(FAILED(queue->Signal(job->fence.Get(),++job->value)))return;
        if(shot){
            shot->value=job->value;shot->fence=job->fence;
            std::lock_guard lock(gate);
            auto it=requests.find(id);
            if(it!=requests.end() && !it->second.status)it->second.result=shot;
        }
    }catch(...){}
}
bool connect(){
#ifdef BBC_RENDER_TEST
    return true;
#else
    if(!stock::profile(vice::host))return false;
    using Connect=int(*)(decltype(&onFrame));
    static const auto attach=reinterpret_cast<Connect>(GetProcAddress(GetModuleHandleW(L"bbc_mods.dll"),"bbc_sdk_renderer_v1"));
    static const bool bound=attach && attach(onFrame);
    return bound;
#endif
}
void finish(){
    int id=0;fs::path file;std::shared_ptr<Readback> shot;
    {
        std::lock_guard lock(gate);expire();
        for(auto &[key,r]:requests){
            if(!r.status && r.result && r.result->fence->GetCompletedValue()>=r.result->value){
                id=key;file=r.file;shot=std::move(r.result);r.writing=true;break;
            }
        }
    }
    if(!id)return;
    bool ok=false;
    try{ok=shot->write(file);}catch(...){}
    std::lock_guard lock(gate);
    auto it=requests.find(id);
    if(it!=requests.end()){it->second.status=ok?1:-1;it->second.writing=false;}
}
