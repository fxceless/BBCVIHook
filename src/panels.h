#pragma once
#include <Windows.h>
#include <cstdint>
namespace vice {
void render_panels();
void reset_panels();
void update_markers(bool clear);
}
extern "C" {
__declspec(dllexport) int hudPrompt(const char *);
__declspec(dllexport) BOOL hudPromptPressed(int);
__declspec(dllexport) void hudPromptDelete(int);
__declspec(dllexport) uint32_t hudSubtitle(const char *,int);
__declspec(dllexport) BOOL hudSubtitleClear(uint32_t);
__declspec(dllexport) int alertOpen(const char *,const char *,const char *);
__declspec(dllexport) BOOL alertUpdate(int,const char *,const char *,const char *);
__declspec(dllexport) int alertPoll(int);
__declspec(dllexport) int alertState(int);
__declspec(dllexport) BOOL alertClose(int);
}
