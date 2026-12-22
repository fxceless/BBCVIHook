#include "controller.h"
#include "phone.h"
int main() {
    scripts::PhoneMenu apps;
    int one{},two{};
    const int first=apps.add(&one,"a","A",0);
    const int second=apps.add(&two,"b","B",0);
    std::array<bool,256> keys{};
    XINPUT_GAMEPAD p{};
    p.wButtons=XINPUT_GAMEPAD_Y|XINPUT_GAMEPAD_LEFT_SHOULDER|XINPUT_GAMEPAD_DPAD_RIGHT;
    p.bRightTrigger=31;p.bLeftTrigger=30;p.sThumbRX=-32768;p.sThumbLY=9000;
    vice::map_pad(keys,p);
    if (!keys[0xc6] || !keys[0xc8] || !keys[0xce] || !keys[0xca] || keys[0xc9] ||
        !keys[0xda] || !keys[0xd3] || keys[0xd7]) return 1;
    if (apps.advance(true,keys[0xc6],false)!=first || apps.poll(&two,second)!=0) return 2;
    for (int n=0;n<600;n++) if (apps.advance(true,keys[0xc6],false)) return 3;
    if (apps.poll(&one,first)!=first || apps.poll(&one,first)!=0) return 4;
    p={};p.wButtons=XINPUT_GAMEPAD_B;vice::map_pad(keys,p);
    apps.advance(true,keys[0xc6],keys[0xc4]);
    if (apps.active || keys[0xda] || keys[0xca] || !keys[0xc4]) return 5;
    vice::map_pad(keys,{});
    for (auto k:keys) if (k) return 6;
}
