#pragma once
#include <Windows.h>
#include <Xinput.h>
#include <array>
namespace vice {
inline void map_pad(std::array<bool,256> &keys,const XINPUT_GAMEPAD &p) {
    constexpr WORD buttons[]{0x1000,0x2000,0x4000,0x8000,0x0200,0x0100,
        0,0,1,2,4,8,0x10,0x20,0x40,0x80};
    for (size_t i=0;i<std::size(buttons);++i) keys[0xc3+i]=(p.wButtons&buttons[i])!=0;
    keys[0xc9]=p.bLeftTrigger>XINPUT_GAMEPAD_TRIGGER_THRESHOLD;
    keys[0xca]=p.bRightTrigger>XINPUT_GAMEPAD_TRIGGER_THRESHOLD;
    auto directions=[&](unsigned start,int x,int y,int dead) {
        keys[start]=y>dead;keys[start+1]=y< -dead;
        keys[start+2]=x>dead;keys[start+3]=x< -dead;
    };
    directions(0xd3,p.sThumbLX,p.sThumbLY,XINPUT_GAMEPAD_LEFT_THUMB_DEADZONE);
    directions(0xd7,p.sThumbRX,p.sThumbRY,XINPUT_GAMEPAD_RIGHT_THUMB_DEADZONE);
}
}
