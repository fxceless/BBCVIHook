#pragma once
#include <Windows.h>
#include <cstdint>
namespace vice {
struct Glyph {int x,y,w,h;float origin_x,origin_y,advance;};
static_assert(sizeof(Glyph)==28);
void atlas_region(int id,float sx,float sy,float sw,float sh,float x,float y,float w,float h,
                  uint32_t color,float radius);
}
extern "C" {
__declspec(dllexport) int gameAtlas(int*,int*,int*,float*);
__declspec(dllexport) int gameAtlasError(char*,int);
__declspec(dllexport) BOOL gameAtlasFont(int,char*,int,float*,float*);
__declspec(dllexport) BOOL gameAtlasIconName(int,char*,int);
__declspec(dllexport) BOOL gameAtlasIcon(const char*,vice::Glyph*);
__declspec(dllexport) BOOL gameAtlasAtIcon(float,const char*,vice::Glyph*);
__declspec(dllexport) BOOL gameAtlasGlyph(const char*,uint32_t,vice::Glyph*);
__declspec(dllexport) int gameAtlasAt(const char*,float,int*,int*,int*);
__declspec(dllexport) BOOL gameAtlasAtGlyph(const char*,float,const char*,uint32_t,vice::Glyph*);
__declspec(dllexport) int gameAtlasSdf(const char*,int*,int*,int*,float*,float*);
__declspec(dllexport) BOOL gameAtlasSdfGlyph(const char*,const char*,uint32_t,vice::Glyph*);
__declspec(dllexport) void drawImagePartSdf(int,float,float,float,float,float,float,float,float,uint32_t,float);
}
