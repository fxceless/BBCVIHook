#pragma once
#include "vice.h"
#include <string>
#include <vector>
namespace screen {
using Key=uint32_t;
using Name=uint64_t;
struct Pixels {int w{},h{};std::vector<uint32_t> rgba;};
bool snapshot(int,Pixels&);
using Signal=void(*)(uintptr_t);
Signal fieldSignal();
void preparePhone();
void fields(unsigned,const uint64_t*,int)noexcept;
void frame();
void mapObject(uintptr_t,bool);
void legend();
void scaleMarker(Key,Key);
bool watch(void*,Key,bool);
bool show(void*,Key,Key);
bool rows(void*,Key,bool,bool);
bool wallpaper(void*,Name);
void release(void*);
void prepareImages();
bool imagesReady();
Name id(const std::string&);
int request(void*,Name,bool dictionary=false);
bool drop(void*,Name);
bool bindPicture(void*,Name,int);
Name upload(void*,int);
void freePicture(void*,int);
struct Style {Key parent=0xfa79d23f,sprite{},category{},glyph{},border{};float scale=1;bool color{},frame{};};
Key addStyle(void*,std::string,Style);
Key addSprite(void*,std::string,const Pixels&,bool);
Key addRow(void*,std::string,std::string,Key,const Pixels*);
bool swap(void*,Key,Key);
bool remove(void*,int,Key);
void cleanup(void*);
}
