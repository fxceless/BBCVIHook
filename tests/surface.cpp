#include "vice.h"
#include <Windows.h>
#include <cstdio>
#include <vector>
bool render_test(int, int, BYTE *);
extern "C" void drawText(const char *, float, float, float, uint32_t, int);
extern "C" void drawRect(float, float, float, float, uint32_t);
extern "C" float getTextWidth(const char *, float);
extern "C" int createTexture(const char *);
extern "C" int createTextureFromPixels(const uint32_t *,int,int);
extern "C" BOOL setTexturePixels(int,const uint32_t *,int,int);
extern "C" void releaseTexture(int);
extern "C" BOOL getImageInfo(int,int*,int*,int*,int*);
extern "C" void beginMask(const uint8_t *,int,int);
extern "C" void endMask();
extern "C" void drawImageAdd(int,float,float,float,float,uint32_t);
extern "C" void drawImage(int, float, float, float, float, float);
extern "C" int createFont(const char*,int,BOOL);
extern "C" float getTextWidthFont(const char*,float,int);
bool test_layer();
extern "C" int layerBegin(int);
extern "C" void layerEnd();
extern "C" void layerFree(int);
extern "C" void layerDraw(int,float,float);
extern "C" BOOL phoneScreenShow(int);
extern "C" void drawGradient(float,float,float,float,uint32_t,uint32_t,int,float,float);
extern "C" void drawImagePart(int,float,float,float,float,float,float,float,float,float);
#include "atlas.h"
#include "compositor.h"
#include <d3d12.h>
#include <dxgi1_4.h>
namespace vice {Host host{};}
struct TestView {
    uint32_t size;
    IDXGISwapChain3 *swap;
    ID3D12CommandQueue *queue;
    ID3D12Device *device;
    ID3D12GraphicsCommandList *cmd;
    ID3D12Resource *buffer;
    D3D12_CPU_DESCRIPTOR_HANDLE rtv;
    int w,h;
    uint32_t format;
};
extern "C" int presentRegister(void(*)(const TestView*,void*),void*);
extern "C" BOOL presentUnregister(int);
extern "C" BOOL presentSeen();
extern "C" int captureScreen(const char*,BOOL);
extern "C" int captureScreenState(int);
bool check_present(){
    if(captureScreen(nullptr,FALSE) || captureScreenState(0)!=-1 || presentRegister(nullptr,nullptr))return false;
    bool invoked=false;
    auto id=presentRegister([](const TestView* v,void *p){
        if(v->size!=sizeof(*v) || !v->swap || !v->device || !v->buffer || !v->rtv.ptr || v->w!=64 || v->h!=64)return;
        const float color[]{0,1,0,1};
        v->cmd->ClearRenderTargetView(v->rtv,color,0,nullptr);
        *static_cast<bool*>(p)=true;
    },&invoked);
    if(!id || !compositor::requested())return false;
    BYTE frame[64*64*4]{};
    compositor::frame(nullptr,64,64,frame);
    if(invoked && (!presentSeen() || frame[1]!=255 || frame[3]!=255))return false;
    std::puts(invoked?"D3D12 overlay round trip passed":"No D3D12 overlay device on this test host");
    if(invoked && !compositor::testDirect())return false;
    if(invoked)std::puts("D3D12 direct frame, before/after readback and resize passed, PNG pixels verified");
    return presentUnregister(id) && !presentUnregister(id) && !compositor::requested();
}
int main() {
    if (!check_present()) return 92;
    if (!test_layer()) return 40;
    std::vector<uint32_t> pixels(200*100);
    drawRect(0,0,0.5f,0.5f,0xFF000080u);
    drawText("BBCVIHook",0.1f,0.6f,0.1f,~0u,0);
    BITMAPFILEHEADER bmp{0x4d42,58,0,0,54};
    BITMAPINFOHEADER info{40,1,1,1,24,0,4,0,0,0,0};
    DWORD data = 0x00FF00;
    FILE *f{};
    if (fopen_s(&f,"test-picture.bmp","wb")) return 1;
    fwrite(&bmp,sizeof bmp,1,f); fwrite(&info,sizeof info,1,f); fwrite(&data,4,1,f);
    fclose(f);
    char path[MAX_PATH]{};
    GetFullPathNameA("test-picture.bmp",MAX_PATH,path,nullptr);
    const int id = createTexture(path);
    if (id < 0 || id != createTexture(path) || createTexture("") != -1) return 2;
    drawImage(id,0.7f,0,0.2f,0,1.f);
    auto *out = reinterpret_cast<BYTE *>(pixels.data());
    if (!render_test(200,100,out)) return 3;
    std::printf("alpha=%08x image=%08x background=%08x\n",pixels[2010],pixels[2150],pixels[2199]);
    if (pixels[2010] != 0x80800000 || pixels[2150] != 0xff00ff00 || pixels[2199]) return 4;
    if (getTextWidth("BBCVIHook",0.1f) <= 0) return 5;
    bool text = false;
    for (int i = 12000; i < 20000; ++i) if (pixels[i]) text = true;
    if (!text || !render_test(200,100,out)) return 6;
    for (auto p : pixels) if (p) return 7;
    uint32_t blue=0xff0000ff;
    auto pic=createTextureFromPixels(&blue,1,1);
    if (pic<0 || setTexturePixels(id,&blue,1,1) || !setTexturePixels(pic,&blue,1,1)) return 8;
    uint8_t mask[]{255,0};
    beginMask(mask,2,1);
    drawImage(pic,0,0,1,1,1);
    endMask();
    drawImageAdd(id,0.25f,0,0.5f,1,0xffffff80);
    if (!render_test(200,100,out) || pixels[10020]!=blue || pixels[10180] || !(pixels[10099]&0xFF00)) return 9;
    const int font=createFont("Arial",700,FALSE);
    if (font<64 || createFont("arial",700,FALSE)!=font || createFont("missing-bbc-test.ttf",400,FALSE)!=-1 ||
        getTextWidthFont("Measured",0.1f,font)<=0) return 10;
    int a{},b{};
    auto c=vice::canvas_new(&a,1,1);
    uint8_t rgba[]={0,200,0,255};
    if (!c || vice::canvas_update(&b,c,rgba,4,4) || vice::canvas_update(&a,c,rgba,3,4) ||
        !vice::canvas_update(&a,c,rgba,4,0)) return 11;
    vice::clip(0,0,.5f,.5f);
    if (!vice::canvas_draw(&a,c,0,0,1,1,~0u)) return 12;
    vice::pop_clip();
    vice::canvas_delete(&a,c);
    if (vice::canvas_draw(&a,c,0,0,1,1,~0u)) return 13;
    vice::gradient(0,.5f,1,.5f,0xff0000ffu,0x0000ffffu,0);
    if (!render_test(200,100,out) || pixels[2010]!=0xff00c800 || pixels[2180] ||
        (pixels[16180]&255)<180 || ((pixels[16020]>>16)&255)<180) return 14;
    int layer=layerBegin(0);
    if (layer<=0 || layerBegin(0)!=-1) return 15;
    drawGradient(0,0,.25f,.5f,0xff0000ff,0xff0000ff,1,.02f,0);
    layerEnd();
    layerDraw(layer,.5f,0);
    layerFree(layer);
    layerDraw(layer,0,0);
    drawImagePart(pic,0,0,1,1,0,.5f,.25f,.5f,1);
    if (!render_test(200,100,out) || pixels[2020] || pixels[2120]!=0xffff0000 || pixels[16020]!=blue) return 16;
    char atlas_face[48]{};
    int atlas_id{},aw{},ah{};
    float em{},up{},down{},spread{};
    if (gameAtlas(&atlas_id,&aw,&ah,&em)!=1 || !gameAtlasFont(0,atlas_face,sizeof atlas_face,&up,&down) || up<=0 || down<=0) return 17;
    releaseTexture(atlas_id);
    int retained{};
    if (setTexturePixels(atlas_id,pixels.data(),1,1) ||
        !getImageInfo(atlas_id,&retained,nullptr,nullptr,nullptr) || retained!=aw) return 43;
    vice::Glyph glyph{};
    char icon[64]{};
    if (!gameAtlasIconName(22,icon,sizeof icon) || !gameAtlasIcon(icon,&glyph) || glyph.y+glyph.h>ah ||
        !gameAtlasAtIcon(24,icon,&glyph) || gameAtlasIcon("missing",&glyph) || gameAtlasIconName(-1,icon,64)) return 47;
    if (!gameAtlasGlyph(atlas_face,'R',&glyph) || glyph.w<=0 || glyph.h<=0 || glyph.advance<=0 ||
        glyph.x+glyph.w>aw || glyph.y+glyph.h>ah || gameAtlasGlyph("missing",'R',&glyph)) return 18;
    if (gameAtlasAt(atlas_face,7,nullptr,nullptr,nullptr)!=-1 || gameAtlasError(nullptr,0)<1) return 19;
    if (gameAtlasAt(atlas_face,24,&atlas_id,&aw,&ah)!=1 || !gameAtlasAtGlyph(atlas_face,24,atlas_face,'A',&glyph)) return 20;
    if (gameAtlasSdf(atlas_face,&atlas_id,&aw,&ah,&em,&spread)!=1 || spread<=0 ||
        !gameAtlasSdfGlyph(atlas_face,atlas_face,'R',&glyph)) return 21;
    drawImagePartSdf(atlas_id,float(glyph.x),float(glyph.y),float(glyph.w),float(glyph.h),0,0,.5f,1,0xff0000ff,spread);
    if (!render_test(200,100,out)) return 22;
    int ink=0;
    for (int i=0;i<20000;++i) if ((pixels[i]>>24)>128 && ((pixels[i]>>16)&255)>100) ++ink;
    if (ink<30 || ink>8000) return 23;
    int phone=layerBegin(0);
    drawRect(-1,-1,3,3,0xff0000ff);
    layerEnd();
    if (!phoneScreenShow(phone) || phoneScreenShow(-1)) return 24;
    if (!vice::phone_layer(true,.25f,.25f,.5f,.5f) || !render_test(200,100,out) ||
        pixels[0] || pixels[10000+100]!=0xffff0000 || pixels[10000+175]) return 25;
    layerFree(phone);
    if (vice::phone_layer(false,0,0,0,0) || !phoneScreenShow(0)) return 26;
}
