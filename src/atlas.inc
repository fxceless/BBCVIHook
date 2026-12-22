// Windows fallback for clients which lay out text from measured glyphs.
// Keep all geometry in pixels, including padding around the distance field.
namespace {
struct LocalFace {const char *alias;int type;const char *script;};
constexpr LocalFace atlas_faces[]={{"futura_book",2,"plain"},{"pricedown",1,"heavy"},
                                   {"futura_bold",0,"bold"},{"futura_light",4,"light"}};
int face_index(const char *name) {
    if (!name || !*name) return -1;
    for (int i=0;i<int(std::size(atlas_faces));++i) {
        if (!_stricmp(name,atlas_faces[i].alias) || !_stricmp(name,atlas_faces[i].script)) return i;
    }
    return -2;
}
// Original fallback legends, rendered in the same coordinates as the text.
constexpr const wchar_t *legends[]{L"A",L"B",L"X",L"Y",L"LB",L"RB",L"LT",L"RT",
    L"LS",L"RS",L"Up",L"Dn",L"L",L"R",L"+",L"=",L"Esc",L"Tab",L"E",L"F",
    L"G",L"H",L"V",L"M",L"1",L"2",L"3",L"4",L"5",L"6",L"7",L"8"};
std::string button_name(int i){return "Main_Button_"+std::to_string(i+1);}
struct Sheet {
    std::map<std::string,vice::Glyph> icons;
    int image{-1},w{},h{},em{},filter{-1},radius{};
    float asc[4]{},desc[4]{};
    std::map<std::pair<int,uint32_t>,vice::Glyph> entries;
};
std::map<std::array<int,3>,std::unique_ptr<Sheet>> atlases;
std::mutex atlas_lock;
size_t atlas_pixels{};
thread_local const char *atlas_problem="";
int atlas_error(char *out,int cap) {
    const int n=int(std::strlen(atlas_problem));
    if (out && cap>0) {
        auto copied=std::min(cap-1,n);
        std::memcpy(out,atlas_problem,copied);out[copied]=0;
    }
    return n;
}
void distance_field(std::vector<uint32_t> &pixels,int w,int h,int reach) {
    // Two chamfer transforms, one inside the outline and one outside.
    std::vector<int> steps(pixels.size());
    for (bool filled:{false,true}) {
        for (size_t i=0;i<pixels.size();++i)
            steps[i]=((pixels[i]>>24)>=128)==filled?reach*3:0;
        for (int dir:{1,-1}) {
            for (int y=dir==1?0:h-1;y>=0 && y<h;y+=dir) {
                for (int x=dir==1?0:w-1;x>=0 && x<w;x+=dir) {
                    const int i=y*w+x;
                    if (!steps[i]) continue;
                    auto relax=[&](int j,int cost){steps[i]=std::min(steps[i],steps[j]+cost);};
                    if (x!= (dir==1?0:w-1)) relax(i-dir,3);
                    if (y!= (dir==1?0:h-1)) {
                        const int k=i-dir*w;
                        relax(k,3);
                        if (x>0) relax(k-1,4);
                        if (x<w-1) relax(k+1,4);
                    }
                }
            }
        }
        for (size_t i=0;i<pixels.size();++i) if (steps[i]) {
            int v=std::min(127,steps[i]*127/(3*reach));
            pixels[i]=uint32_t(filled?128+v:127-v)*0x01010101u;
        }
    }
}
bool bake(Sheet &sheet) {
    if (!graphics_ready()) return false;
    const int px=sheet.em,margin=sheet.radius+2;
    const int cols=sheet.filter<0?32:16,rows=sheet.filter<0?25:12;
    const int dx=(px*13+9)/10+margin*2,dy=(px*15+9)/10+margin*2;
    sheet.w=cols*dx;sheet.h=rows*dy;
    const size_t area=size_t(sheet.w)*sheet.h;
    if (sheet.w>8192 || sheet.h>8192 || area+atlas_pixels>32u*1024*1024) {
        atlas_problem="Atlas exceeds the local texture budget";return false;
    }
    std::vector<uint32_t> pixels(area);
    {
        Bitmap bitmap(sheet.w,sheet.h,sheet.w*4,PixelFormat32bppPARGB,reinterpret_cast<BYTE*>(pixels.data()));
        Graphics painter(&bitmap);
        painter.Clear(Color(0u));
        painter.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
        SolidBrush white(Color(0xffffffffu));
        StringFormat format(StringFormat::GenericTypographic());
        format.SetFormatFlags(format.GetFormatFlags()|StringFormatFlagsMeasureTrailingSpaces|StringFormatFlagsNoWrap);
        int index=0;
        for (int i=0;i<int(std::size(atlas_faces));++i) {
            if (sheet.filter>=0 && sheet.filter!=i) continue;
            auto font=make_font(atlas_faces[i].type,float(px));
            if (!font || font->GetLastStatus()!=Ok) font=std::make_unique<Font>(L"Arial",float(px),0,UnitPixel);
            FontFamily family;
            if (font->GetFamily(&family)!=Ok || !family.GetEmHeight(0)) return false;
            float ratio=float(px)/family.GetEmHeight(0);
            sheet.asc[i]=family.GetCellAscent(0)*ratio;
            sheet.desc[i]=family.GetCellDescent(0)*ratio;
            for (unsigned code=32;code<=255;++code) {
                if (code>126 && code<160) continue;
                wchar_t symbol[2]{wchar_t(code),0};
                int x=(index%cols)*dx,y=(index/cols)*dy;++index;
                RectF size{};
                const PointF origin(float(x+margin),float(y+margin));
                if (painter.MeasureString(symbol,1,font.get(),origin,&format,&size)!=Ok) continue;
                if (painter.DrawString(symbol,1,font.get(),origin,&format,&white)!=Ok) continue;
                sheet.entries[{i,code}]={x,y,std::min(dx,int(std::ceil(size.Width))+2*margin),dy,
                                         float(margin),sheet.asc[i]+margin,size.Width};
            }
        }
        if (sheet.filter<0) {
            painter.SetSmoothingMode(SmoothingModeAntiAlias);
            StringFormat center;
            center.SetAlignment(StringAlignmentCenter);
            center.SetLineAlignment(StringAlignmentCenter);
            Font text(L"Arial",px*.45f,FontStyleBold,UnitPixel);
            Pen border(Color(0xffffffffu),std::max(1.f,px*.055f));
            for (int i=0;i<int(std::size(legends));i++){
                int x=dx*i,y=24*dy;
                RectF r(float(x+margin),float(y+margin),float(px),float(px));
                if (painter.DrawEllipse(&border,r)!=Ok ||
                    painter.DrawString(legends[i],-1,&text,r,&center,&white)!=Ok) return false;
                sheet.icons.emplace(button_name(i),vice::Glyph{x,y,px+2*margin,px+2*margin,
                    float(margin),float(px+margin),float(px)});
            }
        }
    }
    if (sheet.entries.empty()) return false;
    if (sheet.radius) distance_field(pixels,sheet.w,sheet.h,sheet.radius);
    sheet.image=store_pixels(pixels.data(),sheet.w,sheet.h,true);
    if (sheet.image<0) return false;
    atlas_pixels+=area;
    return true;
}
const Sheet *atlas(const char *family,float em,int radius=0) {
    int selector=face_index(family);
    if (selector==-2 || !(em>=8 && em<=512)) {
        atlas_problem=selector==-2?"Unknown font":"Atlas em must be 8 to 512";
        return nullptr;
    }
    try {
        int px=int(std::round(em));
        const std::array<int,3> key{selector,px,radius};
        std::lock_guard lock(atlas_lock);
        auto found=atlases.find(key);
        if (found!=atlases.end()) {atlas_problem="";return found->second.get();}
        auto sheet=std::make_unique<Sheet>();
        sheet->em=px;sheet->filter=selector;sheet->radius=radius;
        atlas_problem="Unable to create font bitmap";
        if (!bake(*sheet)) return nullptr;
        atlas_problem="";
        return atlases.emplace(key,std::move(sheet)).first->second.get();
    } catch (...) {atlas_problem="Out of memory building font bitmap";return nullptr;}
}
int describe(const Sheet *sheet,int *tex,int *w,int *h,float *em=nullptr,float *radius=nullptr) {
    if (!sheet) return -1;
    if (tex) *tex=sheet->image;
    if (w) *w=sheet->w;
    if (h) *h=sheet->h;
    if (em) *em=float(sheet->em);
    if (radius) *radius=float(sheet->radius);
    return 1;
}
BOOL locate(const Sheet *sheet,const char *family,uint32_t code,vice::Glyph *result) {
    if (!sheet || !result) return FALSE;
    auto i=sheet->entries.find({face_index(family),code});
    if (i==sheet->entries.end()) return FALSE;
    *result=i->second;return TRUE;
}
const Sheet *sdf(const char *family) {
    return family && *family?atlas(family,48,6):atlas(nullptr,32,4);
}
}
EXPORT int gameAtlas(int *t,int *w,int *h,float *em) {return describe(atlas(nullptr,32),t,w,h,em);}
EXPORT BOOL gameAtlasIconName(int index,char* name,int cap){
    if(index<0 || index>=int(std::size(legends)) || !name || cap<1)return FALSE;
    auto key=button_name(index);
    strncpy_s(name,size_t(cap),key.c_str(),_TRUNCATE);
    return TRUE;
}
EXPORT BOOL gameAtlasAtIcon(float em,const char *name,vice::Glyph* out){
    if(!name || !out || strnlen(name,128)>=128)return FALSE;
    auto sheet=atlas(nullptr,em);
    if(!sheet)return FALSE;
    auto found=sheet->icons.find(name);
    if(found==sheet->icons.end())return FALSE;
    *out=found->second;
    return TRUE;
}
EXPORT BOOL gameAtlasIcon(const char* name,vice::Glyph* out){return gameAtlasAtIcon(32,name,out);}
EXPORT int gameAtlasError(char *out,int cap) {return atlas_error(out,cap);}
EXPORT BOOL gameAtlasFont(int index,char *name,int cap,float *ascent,float *descent) {
    if (index<0 || index>=int(std::size(atlas_faces))) return FALSE;
    auto sheet=atlas(nullptr,32);
    if (!sheet) return FALSE;
    if (name && cap>0) strncpy_s(name,size_t(cap),atlas_faces[index].alias,_TRUNCATE);
    if (ascent) *ascent=sheet->asc[index];
    if (descent) *descent=sheet->desc[index];
    return TRUE;
}
EXPORT BOOL gameAtlasGlyph(const char *font,uint32_t c,vice::Glyph *p) {return locate(atlas(nullptr,32),font,c,p);}
EXPORT int gameAtlasAt(const char *f,float em,int *t,int *w,int *h) {return describe(atlas(f,em),t,w,h);}
EXPORT int gameAtlasAtError(const char *f,float em,char *out,int cap) {
    atlas(f,em);return atlas_error(out,cap);
}
EXPORT BOOL gameAtlasAtGlyph(const char *sheet,float em,const char *font,uint32_t c,vice::Glyph *p) {
    return locate(atlas(sheet,em),font,c,p);
}
EXPORT int gameAtlasSdf(const char *f,int *t,int *w,int *h,float *em,float *spread) {
    return describe(sdf(f),t,w,h,em,spread);
}
EXPORT int gameAtlasSdfError(const char *f,char *out,int cap) {sdf(f);return atlas_error(out,cap);}
EXPORT BOOL gameAtlasSdfGlyph(const char *sheet,const char *font,uint32_t c,vice::Glyph *p) {
    return locate(sdf(sheet),font,c,p);
}
void vice::atlas_region(int id,float sx,float sy,float sw,float sh,float x,float y,float w,float h,
                        uint32_t color,float radius) {
    if (id<0 || !(w>0 && h>0 && sw>0 && sh>0 && radius>=0 && radius<=512)) return;
    for (float f:{sx,sy,sw,sh,x,y,w,h}) if (!(std::abs(f)<=1e6f)) return;
    Command c{Op::image,x,y,w,h,color,(color&255)/255.f,id};
    c.source=RectF(sx,sy,sw,sh);c.radius=radius;
    append(std::move(c));
}
EXPORT void drawImagePartSdf(int id,float u,float v,float a,float b,float x,float y,float w,float h,
                             uint32_t color,float spread) {
    vice::atlas_region(id,u,v,a,b,x,y,w,h,color,spread);
}
EXPORT void drawGameText(const char *font,const char *text,float x,float y,float w,float h,int style) {
    auto idx=face_index(font);
    if (idx<0 || style<0) return;
    paint_styled(text,x,y,w,h,style,atlas_faces[idx].type);
}
