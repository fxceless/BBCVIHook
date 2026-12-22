#include <Windows.h>
#include <filesystem>
#include <thread>
#include <string>
#include <cstdio>
#include <cstdint>
extern "C" void open_test(const wchar_t *);
extern "C" void advance_test(uint32_t, uint64_t);
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "Failed %s at %d\n", #x, __LINE__); return 1; } } while (0)
int wmain(int argc, wchar_t **argv) {
    namespace fs = std::filesystem;
    CHECK(argc == 4);
    auto dir = fs::absolute(argv[0]).parent_path() /
        (std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64())) / "scripts";
    CHECK(fs::create_directories(dir / "compat"));
    CHECK(fs::create_directories(dir / "vice"));
    fs::copy_file(argv[1], dir / "compat/ViceHook.dll");
    fs::copy_file(argv[2], dir / "vice/A.asi");
    fs::copy_file(argv[3], dir / "vice/B.dll");
    open_test(dir.c_str());
    auto a = GetModuleHandleW(L"A.asi"), b = GetModuleHandleW(L"B.dll");
    CHECK(a && b && GetModuleHandleW(L"ViceHook.dll") && !GetModuleHandleW(L"vise_core.dll"));
    auto first = reinterpret_cast<int (*)()>(GetProcAddress(a, "progress"));
    auto second = reinterpret_cast<int (*)()>(GetProcAddress(b, "progress"));
    auto install = reinterpret_cast<void (*)(bool)>(GetProcAddress(b, "registration"));
    CHECK(first && second && install);
    std::thread(install, true).join();
    advance_test(1, 1);
    CHECK(first() == 1 && second() == 1);
    std::thread(install, false).join();
    advance_test(2, 2);
    CHECK(first() == 1 && second() == 1);
    install(true);
    advance_test(3, 11);
    CHECK(first() == 2 && second() == 2);
    advance_test(4, 12);
    CHECK(first() == 2 && second() == 3);
    auto dll=GetModuleHandleW(L"ViceHook.dll");
    auto count=reinterpret_cast<int(*)()>(GetProcAddress(dll,"getPluginCount"));
    auto info=reinterpret_cast<int(*)(int,char*,int,uint32_t*)>(GetProcAddress(dll,"getPluginInfo"));
    char filename[24]{};
    uint32_t failure=1;
    CHECK(count && info && count()==2 && info(0,filename,24,&failure)==5 && !failure);
    CHECK(!strcmp(filename,"A.asi") && info(2,filename,24,&failure)==-1);
    auto reload=reinterpret_cast<void(*)()>(GetProcAddress(dll,"requestPluginReload"));
    auto cycles=reinterpret_cast<int(*)()>(GetProcAddress(a,"cycles"));
    auto set=reinterpret_cast<BOOL(*)(int,int)>(GetProcAddress(dll,"setHookKey"));
    auto hold=reinterpret_cast<uint32_t(*)(DWORD)>(GetProcAddress(dll,"holdGameSaves"));
    auto play=reinterpret_cast<int(*)(const wchar_t*,float,BOOL)>(GetProcAddress(dll,"audioPlay"));
    auto stop=reinterpret_cast<BOOL(*)(int)>(GetProcAddress(dll,"audioStop"));
    auto why=reinterpret_cast<int(*)(char*,int)>(GetProcAddress(dll,"audioError"));
    CHECK(reload && cycles && set && hold && play && stop && why);
    CHECK(!set(0,VK_F8) && hold(5)==UINT32_MAX && cycles()==1000);
    char error[8]{};
    CHECK(!play(L"not-a-real-file-bbc.wav",1,FALSE) && why(error,8)>7 && !error[7] && !stop(0));
    for (uint32_t i=1;i<=20;++i) {
        reload();reload();
        advance_test(4+i,12+i);
        CHECK(cycles()==1000+int(i)*1001);
    }
}
