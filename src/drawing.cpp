#include "vice.h"
#include <Windows.h>
#include <objidl.h>
#include <gdiplus.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <filesystem>
#include <memory>
#include <mutex>
#include <map>
#include <string>
#include <vector>
#include <cstring>
#include "atlas.h"
#include "compositor.h"
#include "screen.h"

#define EXPORT extern "C" __declspec(dllexport)
namespace {
using namespace Gdiplus;
namespace fs = std::filesystem;
enum class Op { box, text, line, image, polygon, mask, unmask, add, gradient, clip, pop };
struct Command {
    Op op;
    float x, y, w, h;
    uint32_t color;
    float amount{};
    int option{}, font{};
    std::wstring text;
    std::vector<PointF> points;
    std::vector<BYTE> alpha;
    std::shared_ptr<Bitmap> snapshot;
    uint32_t end_color{};
    RectF source{};
    float radius{},stroke{};
};
struct Toast { ULONGLONG expiry; std::wstring label; };
struct Texture {
    fs::path path;
    std::shared_ptr<Bitmap> bitmap;
    uint64_t last{};
    bool memory{},shared_atlas{};
};
std::mutex guard;
std::vector<Texture> textures;
std::vector<Toast> toasts;
using List = std::vector<Command>;
List building, pending;
std::map<int,List> layers;
int layer_id{};
int handset{};
thread_local int recording{};
thread_local List recorded;
HANDLE wake{};
bool was_active{};
std::atomic<int> width{1920}, height{1080};

bool graphics_ready() {
    static const bool ready = [] {
        GdiplusStartupInput options;
        ULONG_PTR token;
        return GdiplusStartup(&token, &options, nullptr) == Ok;
    }();
    return ready;
}
std::wstring wide(const char *s) {
    if (!s || !*s) return {};
    const auto n = strnlen_s(s, 32768);
    if (n == 32768) return {};
    std::wstring value(n, L'\0');
    value.resize(MultiByteToWideChar(CP_UTF8, 0, s, static_cast<int>(n), value.data(), static_cast<int>(n)));
    return value;
}
void append(Command c) {
    if (((c.color|c.end_color) & 255) == 0 || !std::isfinite(c.amount)) return;
    for (float f : {c.x, c.y, c.w, c.h}) if (!(std::abs(f) <= 1e6f)) return;
    if (recording) {
        if (recorded.size()<65536) recorded.emplace_back(std::move(c));
        return;
    }
    std::lock_guard lock(guard);
    if (building.size() < 8192) building.emplace_back(std::move(c));
}
std::shared_ptr<Bitmap> picture(int id) {
    std::unique_lock lock(guard);
    if (id < 0 || static_cast<size_t>(id) >= textures.size()) return {};
    const auto path = textures[id].path;
    textures[id].last = GetTickCount64();
    if (textures[id].bitmap || textures[id].memory) return textures[id].bitmap;
    lock.unlock();
    auto decoded = std::make_shared<Bitmap>(path.c_str());
    if (decoded->GetLastStatus() != Ok || !decoded->GetWidth() || !decoded->GetHeight() ||
        decoded->GetWidth() > 8192 || decoded->GetHeight() > 8192) return {};
    lock.lock();
    if (std::count_if(textures.begin(), textures.end(), [](const auto &t) {return !!t.bitmap;}) >= 64) {
        auto it = std::min_element(textures.begin(), textures.end(), [](const auto &a, const auto &b) {
            return (a.bitmap && !a.memory ? a.last : UINT64_MAX) < (b.bitmap && !b.memory ? b.last : UINT64_MAX);
        });
        if (it != textures.end() && !it->memory) it->bitmap.reset();
    }
    return textures[id].bitmap = decoded;
}
const wchar_t *face(int id) {
    constexpr const wchar_t *names[]{L"Segoe UI Semibold",L"Impact",L"Bahnschrift",L"Bahnschrift",L"Bahnschrift Light",L"Georgia"};
    return names[id > 0 && id < 6 ? id : 0];
}
struct Typeface {
    std::wstring name;
    int weight,style;
    bool italic;
    std::unique_ptr<PrivateFontCollection> collection;
    FontFamily family;
    std::unique_ptr<FontFamily> installed;
};
std::vector<std::unique_ptr<Typeface>> fonts;
std::unique_ptr<Font> make_font(int id,float px) {
    std::lock_guard lock(guard);
    if (id>=64 && size_t(id-64)<fonts.size()) {
        auto &f=*fonts[id-64];
        return std::make_unique<Font>(f.installed ? f.installed.get() : &f.family,px,f.style,UnitPixel);
    }
    return std::make_unique<Font>(face(id),px,FontStyleRegular,UnitPixel);
}
void render(const List &list, int w, int h, BYTE *pixels) {
    Bitmap target(w, h, w * 4, PixelFormat32bppPARGB, pixels);
    Graphics g(&target);
    g.Clear(Color(0U));
    g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
    g.SetInterpolationMode(InterpolationModeBilinear);
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    const auto sx = static_cast<float>(w), sy = static_cast<float>(h);
    struct Layer { const Command *mask; std::vector<BYTE> previous; };
    std::vector<Layer> masks;
    std::vector<GraphicsState> clips;
    auto finish_mask=[&] {
        if (masks.empty()) return;
        auto &layer=masks.back();
        if (!layer.previous.empty()) {
            g.Flush(FlushIntentionSync);
            const int mw=layer.mask->option,mh=layer.mask->font;
            const auto &a=layer.mask->alpha;
            for (int y=0;y<h;++y) {
                const int row=(y*mh/h)*mw;
                for (int x=0;x<w;++x) {
                    const int opacity=a[row+x*mw/w];
                    if (opacity==255) continue;
                    const int at=(y*w+x)*4;
                    for (int j=at;j<at+4;++j)
                        pixels[j]=static_cast<BYTE>((pixels[j]*opacity + layer.previous[j]*(255-opacity)+127)/255);
                }
            }
        }
        masks.pop_back();
    };
    for (const auto &c : list) {
        const Color color((c.color >> 8) | (c.color << 24));
        SolidBrush brush(color);
        RectF r(c.x * sx, c.y * sy, c.w * sx, c.h * sy);
        switch (c.op) {
        case Op::mask: {
            g.Flush(FlushIntentionSync);
            const auto size=size_t(w)*h*4;
            if (c.alpha.empty() || (masks.size()+1)*size>128*1024*1024) masks.push_back({&c,{}});
            else masks.push_back({&c,std::vector<BYTE>(pixels,pixels+size)});
            break;
        }
        case Op::unmask: finish_mask(); break;
        case Op::add: {
            if (!masks.empty() || !(r.Width>0 && r.Height>0)) break;
            const auto t=picture(c.option);
            if (!t) break;
            const int x0=int(std::clamp(r.X,0.f,sx)),y0=int(std::clamp(r.Y,0.f,sy));
            const int x1=int(std::clamp(std::ceil(r.X+r.Width),0.f,sx)),y1=int(std::clamp(std::ceil(r.Y+r.Height),0.f,sy));
            const int nx=x1-x0,ny=y1-y0;
            if (nx<1 || ny<1) break;
            std::vector<BYTE> light(size_t(nx)*ny*4);
            Bitmap tile(nx,ny,nx*4,PixelFormat32bppPARGB,light.data());
            Graphics paint(&tile);
            paint.DrawImage(t.get(),RectF(r.X-float(x0),r.Y-float(y0),r.Width,r.Height));
            paint.Flush(FlushIntentionSync);
            g.Flush(FlushIntentionSync);
            const int strength=c.color&255;
            for (int y=0;y<ny;++y) for (int x=0;x<nx;++x) {
                BYTE *dst=pixels+((y0+y)*w+x0+x)*4;
                const BYTE *src=light.data()+(y*nx+x)*4;
                for (int j=0;j<3;++j) {
                    const int gain=(c.color>>(8*(j+1)))&255;
                    const int value=dst[j]+src[j]*gain*strength/(255*128);
                    dst[j]=BYTE(std::min(value,255));
                    dst[3]=std::max(dst[3],dst[j]);
                }
            }
            break;
        }
        case Op::clip:
            clips.push_back(g.Save());
            g.SetClip(r,CombineModeIntersect);
            break;
        case Op::pop:
            if (!clips.empty()) { g.Restore(clips.back()); clips.pop_back(); }
            break;
        case Op::gradient: {
            const Color end((c.end_color>>8)|(c.end_color<<24));
            LinearGradientBrush fill(r,color,end,c.option ? LinearGradientModeVertical : LinearGradientModeHorizontal);
            const float line=std::clamp(c.stroke*sy,0.f,std::min(r.Width,r.Height));
            const float d=std::clamp(2*c.radius*sy-line,0.f,std::min(r.Width,r.Height)-line);
            GraphicsPath border;
            RectF bounds=r;
            bounds.Inflate(-line/2,-line/2);
            if (d>0) {
                border.AddArc(bounds.X,bounds.Y,d,d,180,90);
                border.AddArc(bounds.GetRight()-d,bounds.Y,d,d,270,90);
                border.AddArc(bounds.GetRight()-d,bounds.GetBottom()-d,d,d,0,90);
                border.AddArc(bounds.X,bounds.GetBottom()-d,d,d,90,90);
                border.CloseFigure();
            } else border.AddRectangle(bounds);
            if (line>0) {Pen pen(&fill,line);g.DrawPath(&pen,&border);}
            else g.FillPath(&fill,&border);
            break;
        }
        case Op::box: g.FillRectangle(&brush, r); break;
        case Op::line: {
            Pen pen(color, std::max(0.5f, c.amount * sy));
            g.DrawLine(&pen, r.X, r.Y, r.Width, r.Height);
            break;
        }
        case Op::polygon: {
            auto pts = c.points;
            for (auto &p : pts) { p.X *= sx; p.Y *= sy; }
            g.FillPolygon(&brush, pts.data(), static_cast<int>(pts.size()));
            break;
        }
        case Op::text: {
            auto font=make_font(c.font,std::clamp(r.Height,6.f,2048.f));
            StringFormat layout(StringFormat::GenericTypographic());
            layout.SetAlignment(c.option == 1 ? StringAlignmentCenter :
                                c.option == 2 ? StringAlignmentFar : StringAlignmentNear);
            g.DrawString(c.text.c_str(), -1, font.get(), PointF(r.X, r.Y), &layout, &brush);
            break;
        }
        case Op::image: {
            const auto t = c.snapshot ? c.snapshot : picture(c.option);
            if (!t) break;
            const UINT count=t->GetFrameCount(&FrameDimensionTime);
            if (count>1) t->SelectActiveFrame(&FrameDimensionTime,static_cast<UINT>(c.font)%count);
            const float iw = static_cast<float>(t->GetWidth()), ih = static_cast<float>(t->GetHeight());
            const RectF src=c.source.Width>0 ? c.source : RectF(0,0,iw,ih);
            if (r.Height <= 0) r.Height = r.Width * src.Height/src.Width;
            ColorMatrix matrix{};
            for (int i = 0; i < 5; ++i) matrix.m[i][i] = 1;
            for (int i=0;i<3;++i) matrix.m[i][i]=float((c.color>>(24-8*i))&255)/255.f;
            matrix.m[3][3] = c.amount;
            if (c.radius>0) {
                const float slope=std::clamp(2*c.radius*r.Height/src.Height,1.f,512.f);
                matrix.m[3][3]=slope*c.amount;
                matrix.m[4][3]=(.5f-.5f*slope)*c.amount;
            }
            ImageAttributes attrs;
            attrs.SetWrapMode(WrapModeTileFlipXY);
            attrs.SetColorMatrix(&matrix);
            g.DrawImage(t.get(), r, src.X,src.Y,src.Width,src.Height,UnitPixel,&attrs);
            break;
        }
        }
    }
    while (!masks.empty()) finish_mask();
}

EXPORT void beginMask(const uint8_t *alpha,int w,int h) {
    Command c{Op::mask,0,0,0,0,~0u,0,w,h};
    if (alpha && w>0 && w<=512 && h>0 && h<=512) c.alpha.assign(alpha,alpha+w*h);
    append(std::move(c));
}
EXPORT void endMask() { append({Op::unmask,0,0,0,0,~0u}); }
EXPORT void drawImageAdd(int id,float x,float y,float w,float h,uint32_t tint) {
    if (id>=0 && w>0 && h>0) append({Op::add,x,y,w,h,tint,0,id});
}

// Only the worker owns the window, graphics context and DIB. Pending frames
// replace each other so a slow draw never stalls the script scheduler.
struct Surface {
    HDC dc = CreateCompatibleDC(nullptr);
    HBITMAP bitmap{};
    HGDIOBJ old{};
    BYTE *bits{};
    int w{}, h{};
    void clear() {
        if (bitmap) { SelectObject(dc, old); DeleteObject(bitmap); bitmap = nullptr; }
    }
    ~Surface() { clear(); if (dc) DeleteDC(dc); }
    bool resize(int x, int y) {
        if (!dc || x < 1 || y < 1 || x > 8192 || y > 8192) return false;
        if (bitmap && w == x && h == y) return true;
        clear();
        BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth = w = x;
        info.bmiHeader.biHeight = -(h = y);
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, reinterpret_cast<void **>(&bits), nullptr, 0);
        if (!bitmap) return false;
        old = SelectObject(dc, bitmap);
        return true;
    }
};
HWND make_layer(HWND owner) {
    const auto instance=GetModuleHandleW(nullptr);
    constexpr auto cls=L"BBCVIHook.Overlay.4";
    WNDCLASSW wc{};
    wc.lpfnWndProc=DefWindowProcW;
    wc.hInstance=instance;
    wc.lpszClassName=cls;
    if (!RegisterClassW(&wc) && GetLastError()!=ERROR_CLASS_ALREADY_EXISTS) return nullptr;
    return CreateWindowExW(WS_EX_LAYERED|WS_EX_NOACTIVATE|WS_EX_TRANSPARENT|WS_EX_TOOLWINDOW|WS_EX_TOPMOST,
        cls,L"BBCVIHook",WS_POPUP,0,0,1,1,owner,nullptr,instance,nullptr);
}
bool present(HWND layer,Surface &s,POINT origin) {
    SIZE size{s.w,s.h};
    POINT src{};
    BLENDFUNCTION blend{AC_SRC_OVER,0,255,AC_SRC_ALPHA};
    return UpdateLayeredWindow(layer,nullptr,&origin,&size,s.dc,&src,0,&blend,ULW_ALPHA)!=FALSE;
}
void report(const std::string &line) {
#ifdef BBC_RENDER_TEST
    (void)line;
#else
    if (vice::host.api) vice::host.api->log(line.c_str());
#endif
}
DWORD WINAPI worker(void *arg) {
    const auto event=static_cast<HANDLE>(arg);
    if (!graphics_ready()) {report("Overlay graphics unavailable"); return 1;}
    SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    HWND layer{},owner{};
    Surface surface;
    bool seen{},menu{},warned{};
    for (;;) {
        DWORD status=MsgWaitForMultipleObjects(1,&event,FALSE,500,QS_ALLINPUT);
        MSG msg;
        while (PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) {
            if (msg.message==WM_QUIT) {if (layer) DestroyWindow(layer); return 0;}
            DispatchMessageW(&msg);
        }
        if (status==WAIT_FAILED) {report("Overlay event failed"); return 1;}
        if (status!=WAIT_OBJECT_0 && status!=WAIT_TIMEOUT) continue;
        List frame;
        {std::lock_guard lock(guard); frame.swap(pending);}
        HWND game=GetForegroundWindow();
        DWORD pid{};
        POINT origin{};
        RECT bounds{};
        if ((frame.empty() && !compositor::requested()) || !game || !GetWindowThreadProcessId(game,&pid) || pid!=GetCurrentProcessId() ||
            IsIconic(game) || !GetClientRect(game,&bounds) || !ClientToScreen(game,&origin) ||
            bounds.right<1 || bounds.bottom<1) {
            if (layer && IsWindowVisible(layer)) ShowWindow(layer,SW_HIDE);
            continue;
        }
        if (!IsWindow(layer) || owner!=game) {
            if (IsWindow(layer)) DestroyWindow(layer);
            layer=make_layer(game);
            owner=game;
        }
        auto failed=[&](const char *step) {
            DWORD code=GetLastError();
            if (!warned) report(std::string("Overlay failed at ")+step+" (Win32 "+std::to_string(code)+")");
            warned=true;
            if (layer) DestroyWindow(layer);
            layer=nullptr;
        };
        if (!layer) {failed("create");continue;}
        if (!surface.resize(bounds.right,bounds.bottom)) {failed("resize");continue;}
        width=surface.w; height=surface.h;
        render(frame,surface.w,surface.h,surface.bits);
        compositor::frame(game,unsigned(surface.w),unsigned(surface.h),surface.bits);
        if (!present(layer,surface,origin)) {failed("publish");continue;}
        if (GetForegroundWindow()!=game) {ShowWindow(layer,SW_HIDE);continue;}
        if (!IsWindowVisible(layer) &&
            !SetWindowPos(layer,HWND_TOPMOST,0,0,0,0,SWP_NOACTIVATE|SWP_NOSIZE|SWP_NOMOVE|SWP_SHOWWINDOW)) {
            failed("show");continue;
        }
        if (!seen || warned || (!menu && frame.size()>=10)) {
            report("Overlay presented "+std::to_string(frame.size())+" commands at "+
                   std::to_string(surface.w)+"x"+std::to_string(surface.h));
            seen=true; warned=false; menu=menu || frame.size()>=10;
        }
    }
}
}

bool screen::snapshot(int id,Pixels &target){
    if(!graphics_ready())return false;
    auto source=picture(id);
    if(!source)return false;
    auto w=int(source->GetWidth()),h=int(source->GetHeight());
    if(w<=0 || h<=0 || w>2048 || h>2048)return false;
    Pixels next{w,h,std::vector<uint32_t>(w*h)};
    Rect bounds(0,0,w,h);BitmapData data{};
    if(source->LockBits(&bounds,ImageLockModeRead,PixelFormat32bppARGB,&data)!=Ok)return false;
    for(int y=0;y<h;y++){
        auto row=reinterpret_cast<const uint32_t*>(static_cast<const BYTE*>(data.Scan0)+y*data.Stride);
        for(int x=0;x<w;x++){
            auto color=row[x];
            next.rgba[y*w+x]=(color&0xff00ff00u)|((color&255)<<16)|((color>>16)&255);
        }
    }
    source->UnlockBits(&data);
    target=std::move(next);return true;
}

EXPORT int createTexture(const char *path) {
    try {
        auto name = fs::path(wide(path));
        if (name.empty()) return -1;
        if (!name.is_absolute()) {
            wchar_t exe[32768];
            auto length = GetModuleFileNameW(nullptr, exe, 32768);
            if (!length || length >= 32768) return -1;
            auto root = fs::path(exe).parent_path();
            if (!_wcsicmp(root.filename().c_str(), L"bin")) root = root.parent_path();
            if (fs::is_regular_file(root / L"mods" / name)) name = root / L"mods" / name;
            else if (fs::is_regular_file(root / name)) name = root / name;
            else name = root / L"mods" / L"BBCVIHook" / L"vice" / name;
        }
        name = name.lexically_normal();
        if (!fs::is_regular_file(name)) return -1;
        std::lock_guard lock(guard);
        for (size_t i = 0; i < textures.size(); ++i)
            if (textures[i].path == name) return static_cast<int>(i);
        if (textures.size() >= 16384) return -1;
        textures.push_back({name});
        return static_cast<int>(textures.size() - 1);
    } catch (...) { return -1; }
}
EXPORT void releaseTexture(int id) {
    std::lock_guard lock(guard);
    if (id >= 0 && static_cast<size_t>(id) < textures.size() && !textures[id].shared_atlas)
        textures[id].bitmap.reset();
}
EXPORT void preloadTextures(const int *ids,int count) {
    if (ids) for (int i=0;i<std::min(count,16384);++i) picture(ids[i]);
}
EXPORT void drawImagePart(int id,float sx,float sy,float sw,float sh,float x,float y,float w,float h,float opacity) {
    if (id<0 || !(w>0 && sw>0 && sh>0 && opacity>0)) return;
    for (float f:{sx,sy,sw,sh}) if (!(std::abs(f)<=1e6f)) return;
    Command c{Op::image,x,y,w,h,~0u,std::min(1.f,opacity),id};
    c.source=RectF(sx,sy,sw,sh);
    append(std::move(c));
}
EXPORT void drawGradient(float x,float y,float w,float h,uint32_t from,uint32_t to,int across,float radius,float line) {
    if (!(w>0 && h>0 && std::isfinite(radius) && std::isfinite(line))) return;
    Command c{Op::gradient,x,y,w,h,from,0,across?0:1};
    c.end_color=to;c.radius=radius;c.stroke=line;append(std::move(c));
}
EXPORT void drawBlur(float x,float y,float w,float h,float,uint32_t tint) {
    // A separate overlay window can only draw the requested tint.
    if (w>0 && h>0) append({Op::box,x,y,w,h,tint});
}
EXPORT void clipBegin(float x,float y,float w,float h) {vice::clip(x,y,w,h);}
EXPORT void clipEnd() {vice::pop_clip();}
EXPORT int layerBegin(int id) {
    std::lock_guard lock(guard);
    if (recording || id<0 || (id && !layers.count(id))) return -1;
    if (!id) {
        if (layers.size()>=1024 || layer_id==INT_MAX) return -1;
        id=++layer_id;
        layers.emplace(id,List{});
    }
    recorded.clear();
    recording=id;
    return id;
}
EXPORT void layerEnd() {
    if (!recording) return;
    std::lock_guard lock(guard);
    auto i=layers.find(recording);
    if (i!=layers.end()) i->second=std::move(recorded);
    recorded.clear();
    recording=0;
}
EXPORT void layerFree(int id) {
    std::lock_guard lock(guard);
    if (handset==id) handset=0;
    layers.erase(id);
}
EXPORT BOOL phoneScreenShow(int id) {
    std::lock_guard lock(guard);
    if (id && !layers.count(id)) return FALSE;
    handset=id;return TRUE;
}
bool vice::phone_layer(bool open,float x,float y,float w,float h) {
    List list;
    {
        std::lock_guard lock(guard);
        if (!handset) return false;
        if (!open) return true;
        list=layers.at(handset);
    }
    vice::clip(x,y,w,h);
    unsigned nested=0;
    for (auto &c:list) {
        if (c.op==Op::clip) ++nested;
        if (c.op==Op::pop) {if (!nested) continue;--nested;}
        if (c.op==Op::polygon) for (auto &p:c.points) {p.X=x+p.X*w;p.Y=y+p.Y*h;}
        if (c.op==Op::line) {
            c.w=x+c.w*w;c.h=y+c.h*h;c.amount*=h;
        } else if (c.op!=Op::mask) {
            c.w*=w;c.h*=h;
            if (c.op==Op::gradient) {c.radius*=h;c.stroke*=h;}
        }
        if (c.op!=Op::mask) {c.x=x+c.x*w;c.y=y+c.y*h;}
        append(std::move(c));
    }
    while (nested) {--nested;vice::pop_clip();}
    vice::pop_clip();
    return true;
}
EXPORT void layerDraw(int id,float dx,float dy) {
    List list;
    {
        std::lock_guard lock(guard);
        auto it=layers.find(id);
        if (it==layers.end()) return;
        list=it->second;
    }
    for (auto &c:list) {
        if (c.op==Op::line) {c.w+=dx;c.h+=dy;}
        if (c.op==Op::polygon) for (auto &p:c.points) {p.X+=dx;p.Y+=dy;}
        if (c.op!=Op::mask) {c.x+=dx;c.y+=dy;}
        append(std::move(c));
    }
}
EXPORT void drawImage(int id, float x, float y, float w, float h, float opacity) {
    if (id >= 0 && w > 0 && opacity > 0)
        append({Op::image, x,y,w,h,~0u, std::min(opacity,1.f), id});
}
EXPORT void drawTextFont(const char *s, float x, float y, float size, uint32_t color, int align, int font) {
    if (s && *s && size > 0) append({Op::text,x,y,0,size,color,0,align,font,wide(s)});
}
EXPORT void drawText(const char *s, float x, float y, float size, uint32_t color, int align) {
    drawTextFont(s,x,y,size,color,align,0);
}
EXPORT void drawRect(float x, float y, float w, float h, uint32_t color) {
    if (w > 0 && h > 0) append({Op::box,x,y,w,h,color});
}
EXPORT void drawLine(float x, float y, float u, float v, float thickness, uint32_t color) {
    append({Op::line,x,y,u,v,color,thickness});
}
EXPORT void drawPoly(const float *xy, int n, uint32_t color) {
    if (!xy || n < 3 || n > 64) return;
    Command shape{Op::polygon,0,0,0,0,color};
    for (int i = 0; i < 2*n; i += 2) {
        if (!(std::abs(xy[i]) <= 1e6f && std::abs(xy[i+1]) <= 1e6f)) return;
        shape.points.emplace_back(xy[i],xy[i+1]);
    }
    append(std::move(shape));
}
EXPORT void showNotification(const char *s) {
    if (!s || !*s) return;
    std::lock_guard lock(guard);
    if (toasts.size() == 5) toasts.erase(toasts.begin());
    toasts.push_back({GetTickCount64()+3500,wide(s)});
}
EXPORT float getTextWidthFont(const char *s, float size, int id) {
    const float w = static_cast<float>(width.load()), h = static_cast<float>(height.load());
    if (!s || !*s || !w || !h || !graphics_ready()) return 0;
    Bitmap pixel(1,1);
    Graphics g(&pixel);
    auto font=make_font(id,std::clamp(h*size,6.f,2048.f));
    StringFormat layout(StringFormat::GenericTypographic());
    layout.SetFormatFlags(layout.GetFormatFlags() | StringFormatFlagsMeasureTrailingSpaces);
    RectF box;
    g.MeasureString(wide(s).c_str(),-1,font.get(),PointF(),&layout,&box);
    return box.Width / w;
}
EXPORT float getTextWidth(const char *s, float size) { return getTextWidthFont(s,size,0); }
namespace {
struct Style {
    uint32_t size;
    int font;
    float px;
    uint32_t ink,bottom;
    float stroke;
    uint32_t edge;
    float dx,dy,blur;
    uint32_t shadow;
    float spacing;
    int fixed,align,fit;
    float height;
};
static_assert(sizeof(Style)==64);
std::vector<Style> styles;
}
EXPORT int textStyleCreate(const Style *src) {
    if (!src || src->size<8) return -1;
    Style style{};
    std::memcpy(&style,src,std::min<size_t>(src->size&~3u,sizeof(style)));
    style.size=sizeof(style);
    std::lock_guard lock(guard);
    for (size_t i=0;i<styles.size();++i) if (!std::memcmp(&style,&styles[i],sizeof(style))) return int(i);
    if (styles.size()>=256) return -1;
    styles.push_back(style);
    return int(styles.size())-1;
}
static void paint_styled(const char *s,float x,float y,float w,float h,int id,int font) {
    if (!s || !*s || strnlen(s,32769)>32768 || id<0) return;
    Style f{};
    {
        std::lock_guard lock(guard);
        if (size_t(id)>=styles.size()) return;
        f=styles[id];
    }
    if (font>=0) f.font=font;
    if (!(f.px>0 && f.px<2)) return;
    float aspect=float(height.load())/float(std::max(1,width.load()));
    if (w>0) x+=f.align==1?w*.5f:f.align==2?w:0.f;
    std::string input(s);
    std::vector<std::string> rows;
    size_t begin=0;
    while (begin<input.size() && rows.size()<512) {
        auto end=input.find('\n',begin);
        if (end==input.npos) end=input.size();
        if (w>0 && f.fit) {
            size_t pos=begin;
            for (;;) {
                auto next=input.find(' ',pos);
                if (next==input.npos || next>=end) next=end;
                if (getTextWidthFont(input.substr(begin,next-begin).c_str(),f.px,f.font)>w) {
                    if (pos>begin) end=pos-1;
                    else end=next;
                    break;
                }
                if (next==end) break;
                pos=next+1;
            }
        }
        rows.push_back(input.substr(begin,end-begin));
        begin=end+1;
    }
    float spacing=f.height>0?f.height:1.f;
    if (h>0 && f.fit==2 && !rows.empty()) f.px=std::min(f.px,h/(spacing*float(rows.size())));
    const auto limit=y+h;
    for (auto &row:rows) {
        if (h>0 && y>=limit) break;
        auto draw=[&](float u,float v,uint32_t ink){drawTextFont(row.c_str(),x+u*aspect,y+v,f.px,ink,f.align,f.font);};
        if (f.shadow) draw(f.dx,f.dy,f.shadow);
        if (f.stroke>0 && f.edge) {
            auto d=std::min(f.stroke,16.f/float(std::max(1,height.load())));
            draw(-d,0,f.edge);draw(d,0,f.edge);draw(0,-d,f.edge);draw(0,d,f.edge);
        }
        draw(0,0,f.ink);
        y+=f.px*spacing;
    }
}

EXPORT void drawTextStyled(const char *s,float x,float y,float w,float h,int id) {
    paint_styled(s,x,y,w,h,id,-1);
}
void vice::paint_frame() {
    bool extra=compositor::requested();
    std::lock_guard lock(guard);
    const auto now = GetTickCount64();
    float top = 0.91f;
    while (!toasts.empty() && toasts.front().expiry <= now) toasts.erase(toasts.begin());
    for (auto &t : toasts) {
        building.push_back({Op::box,0.02f,top,0.34f,0.045f,0x10151BDF});
        building.push_back({Op::text,0.03f,top+0.008f,0,0.022f,~0u,0,0,0,t.label});
        top -= 0.052f;
    }
    if (building.empty() && !was_active && !extra) return;
    was_active = !building.empty() || extra;
    if (!wake) {
        wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        HANDLE thread = wake ? CreateThread(nullptr,0,worker,wake,0,nullptr) : nullptr;
        if (!thread) {
            if (wake) CloseHandle(wake);
            wake = nullptr;
            building.clear();
            return;
        }
        CloseHandle(thread);
    }
    pending.clear();
    building.swap(pending);
    SetEvent(wake);
}

#ifdef BBC_RENDER_TEST
bool test_layer() {
    HWND parent=CreateWindowExW(0,L"STATIC",L"BBC test",WS_POPUP,0,0,50,50,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    if (!parent) return false;
    HWND layer=make_layer(parent);
    Surface s;
    bool ok=layer && GetWindow(layer,GW_OWNER)==parent;
    for (int size:{32,64}) {
        RECT r{};
        ok=ok && s.resize(size,32) && present(layer,s,{8,12}) && GetWindowRect(layer,&r) &&
           r.right-r.left==size && r.bottom-r.top==32 && !IsWindowVisible(layer);
    }
    if (layer) DestroyWindow(layer);
    DestroyWindow(parent);
    return ok;
}
bool render_test(int w, int h, BYTE *pixels) {
    if (!graphics_ready()) return false;
    width = w; height = h;
    render(building,w,h,pixels);
    building.clear();
    return true;
}
#endif
namespace {
std::shared_ptr<Bitmap> copy_pixels(const uint32_t *pixels,int w,int h) {
    if (!pixels || w<1 || h<1 || w>8192 || h>8192 || !graphics_ready()) return {};
    auto result=std::make_shared<Bitmap>(w,h,PixelFormat32bppPARGB);
    Rect area(0,0,w,h);
    BitmapData data{};
    if (result->LockBits(&area,ImageLockModeWrite,PixelFormat32bppPARGB,&data)!=Ok) return {};
    for (int row=0;row<h;++row)
        std::memcpy(static_cast<BYTE *>(data.Scan0)+row*data.Stride,pixels+row*w,size_t(w)*4);
    result->UnlockBits(&data);
    return result;
}
}
static int store_pixels(const uint32_t *pixels,int w,int h,bool shared_atlas) {
    auto t=copy_pixels(pixels,w,h);
    if (!t) return -1;
    std::lock_guard lock(guard);
    if (textures.size()>=16384) return -1;
    textures.push_back({{},std::move(t),0,true,shared_atlas});
    return static_cast<int>(textures.size()-1);
}
EXPORT int createTextureFromPixels(const uint32_t *pixels,int w,int h) {
    return store_pixels(pixels,w,h,false);
}
EXPORT BOOL setTexturePixels(int id,const uint32_t *pixels,int w,int h) {
    auto t=copy_pixels(pixels,w,h);
    if (!t) return FALSE;
    std::lock_guard lock(guard);
    if (id<0 || size_t(id)>=textures.size() || !textures[id].memory || textures[id].shared_atlas) return FALSE;
    textures[id].bitmap=std::move(t);
    return TRUE;
}
#include "atlas.inc"
EXPORT BOOL getImageInfo(int id,int *w,int *h,int *frames,int *duration) {
    if (!graphics_ready()) return FALSE;
    auto t=picture(id);
    if (!t) return FALSE;
    if (w) *w=int(t->GetWidth());
    if (h) *h=int(t->GetHeight());
    UINT n=t->GetFrameCount(&FrameDimensionTime);
    if (frames) *frames=static_cast<int>(n?n:1);
    if (duration) {
        *duration=0;
        const auto bytes=t->GetPropertyItemSize(PropertyTagFrameDelay);
        if (bytes && n>1) {
            std::vector<BYTE> storage(bytes);
            auto item=reinterpret_cast<PropertyItem *>(storage.data());
            if (t->GetPropertyItem(PropertyTagFrameDelay,bytes,item)==Ok && item->length/4>=n) {
                auto delays=static_cast<const uint32_t *>(item->value);
                for (UINT i=0;i<n;++i) *duration+=delays[i]<2?100:int(delays[i]*10);
            }
        }
    }
    return TRUE;
}
EXPORT void drawImageFrame(int id,int frame,float x,float y,float w,float h,float opacity) {
    if (frame>=0 && id>=0 && w>0 && opacity>0)
        append({Op::image,x,y,w,h,~0u,std::min(opacity,1.f),id,frame});
}
EXPORT int createFont(const char *name,int weight,BOOL italic) {
    try {
        if (!graphics_ready() || !name || !*name || weight<0 || weight>999) return -1;
        auto key=wide(name);
        if (key.empty()) return -1;
        fs::path path(key);
        const bool file=path.has_extension() || path.has_parent_path();
        if (file) {
            if (path.is_relative()) {
                wchar_t exe[32768]{};
                if (!GetModuleFileNameW(nullptr,exe,32768)) return -1;
                auto base=fs::path(exe).parent_path();
                if (!_wcsicmp(base.filename().c_str(),L"bin")) base=base.parent_path();
                for (auto &p:{base/L"mods"/path,base/L"mods"/L"BBCVIHook"/L"vice"/path,base/path})
                    if (fs::is_regular_file(p)) {path=p;break;}
            }
            if (!fs::is_regular_file(path)) return -1;
            key=fs::canonical(path).wstring();
        }
        std::lock_guard lock(guard);
        int id=64;
        for (auto &f:fonts) {
            if (!_wcsicmp(f->name.c_str(),key.c_str()) && f->weight==weight && f->italic==!!italic) return id;
            ++id;
        }
        if (id>=128) return -1;
        auto f=std::make_unique<Typeface>();
        if (file) {
            f->collection=std::make_unique<PrivateFontCollection>();
            int count=0;
            if (f->collection->AddFontFile(key.c_str())!=Ok ||
                f->collection->GetFamilies(1,&f->family,&count)!=Ok || count!=1) return -1;
        } else {
            InstalledFontCollection installed;
            FontFamily lookup(key.c_str(),&installed);
            if (lookup.GetLastStatus()!=Ok) return -1;
            // Keep the family independent of the temporary enumeration.
            f->collection.reset();
            auto *stored=lookup.Clone();
            if (!stored) return -1;
            f->installed.reset(stored);
        }
        auto &family=f->installed ? *f->installed : f->family;
        f->name=key; f->italic=!!italic; f->weight=weight;
        const int wanted=(weight>=600 ? 1 : 0) | (italic ? 2 : 0);
        for (int style:{wanted,0,1,2,3}) if (family.IsStyleAvailable(style)) {
            f->style=style; fonts.push_back(std::move(f));return id;
        }
    } catch (...) {}
    return -1;
}
namespace vice {
void image_tint(int id,float x,float y,float w,float h,uint32_t color) {
    if (id>=0 && w>0 && h>0) append({Op::image,x,y,w,h,color,float(color&255)/255.f,id});
}
void gradient(float x,float y,float w,float h,uint32_t a,uint32_t b,int direction) {
    if (!(w>0 && h>0)) return;
    Command c{Op::gradient,x,y,w,h,a,0,direction};
    c.end_color=b;append(std::move(c));
}
void clip(float x,float y,float w,float h) {
    append({Op::clip,x,y,std::max(w,0.f),std::max(h,0.f),~0u});
}
void pop_clip() {append({Op::pop,0,0,0,0,~0u});}
namespace {
struct CanvasImage { void *owner; uint32_t w,h; std::shared_ptr<Bitmap> image; };
std::map<uint32_t,CanvasImage> canvases;
uint32_t serial{};
}
uint32_t canvas_new(void *owner,uint32_t w,uint32_t h) {
    if (!owner || !w || !h || w>4096 || h>4096 || canvases.size()>=128 || serial==UINT32_MAX) return 0;
    size_t pixels=w*h;
    for (auto &item:canvases) pixels+=item.second.w*item.second.h;
    if (pixels>16777216) return 0;
    canvases.emplace(++serial,CanvasImage{owner,w,h,{}});
    return serial;
}
int canvas_update(void *owner,uint32_t id,const uint8_t *src,size_t bytes,uint32_t stride) {
    auto i=canvases.find(id);
    if (i==canvases.end() || i->second.owner!=owner || !src) return 0;
    auto &c=i->second;
    if (!stride) stride=c.w*4;
    if (stride<c.w*4 || bytes<size_t(stride)*(c.h-1)+4*c.w) return 0;
    std::vector<uint32_t> data(size_t(c.w)*c.h);
    for (size_t y=0;y<c.h;++y) for (size_t x=0;x<c.w;++x) {
        const auto *p=src+y*stride+x*4;
        const uint32_t a=p[3];
        auto pm=[&](uint32_t v){return (v*a+127)/255;};
        data[y*c.w+x]=(a<<24)|(pm(p[0])<<16)|(pm(p[1])<<8)|pm(p[2]);
    }
    auto pixels=copy_pixels(data.data(),c.w,c.h);
    if (!pixels) return 0;
    c.image=std::move(pixels);
    return 1;
}
int canvas_draw(void *owner,uint32_t id,float x,float y,float w,float h,uint32_t tint) {
    auto i=canvases.find(id);
    if (i==canvases.end() || i->second.owner!=owner || !i->second.image || !(w>0 && h>0)) return 0;
    Command c{Op::image,x,y,w,h,tint,float(tint&255)/255.f};
    c.snapshot=i->second.image;
    append(std::move(c));return 1;
}
void canvas_delete(void *owner,uint32_t id) {
    auto i=canvases.find(id);
    if (i!=canvases.end() && i->second.owner==owner) canvases.erase(i);
}
}
