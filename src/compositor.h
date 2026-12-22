#pragma once
#include <Windows.h>
namespace compositor {
bool requested();
void frame(HWND,unsigned,unsigned,BYTE*)noexcept;
void reset();
#ifdef BBC_RENDER_TEST
bool testDirect();
#endif
}
