#pragma once
#include "driving.h"
namespace driving {
enum class Source {Weather,Relation,Box,Engine,Heat,Carry,Locomotion,Impact,Speed,Siren};
enum class Type {Integer,Float,Byte,Word,Mode};
struct Field {const char* name;Source source;Type type;uint32_t offset;};
constexpr Field fields[]{
    {"vehicle.top_speed_modifier",Source::Speed,Type::Float,0x460},
    {"vehicle.siren.state",Source::Siren,Type::Byte,96},
    {"ped.knock_off_vehicle",Source::Impact,Type::Mode,0xb08},
    {"weather.snow_level",Source::Weather,Type::Float,0xab46408},
    {"weather.forced_type",Source::Weather,Type::Integer,0xab461cc},
    {"weather.frozen",Source::Weather,Type::Byte,0xab461d0},
    {"weather.change_type",Source::Weather,Type::Integer,0xab461b0},
    {"weather.override_type",Source::Weather,Type::Integer,0xab46418},
    {"weather.stay_after_change",Source::Weather,Type::Byte,0xab461c5},
    {"weather.releasing",Source::Weather,Type::Byte,0xab461c6},
    {"weather.hold_until",Source::Weather,Type::Integer,0xab461c8},
    {"weather.scripted_type",Source::Weather,Type::Integer,0xab461e8},
    {"weather.day_offset",Source::Weather,Type::Integer,0xab46140},
    {"weather.time_offset",Source::Weather,Type::Float,0xab46144},
    {"weather.season_count",Source::Weather,Type::Word,0xab46540},
    {"weather.season",Source::Weather,Type::Integer,0xab46548},
    {"weather.season_part",Source::Weather,Type::Integer,0xab4654c},
    {"relationship.value",Source::Relation,Type::Integer,380},
    {"relationship.range_high",Source::Relation,Type::Integer,392},
    {"relationship.range_low",Source::Relation,Type::Integer,396},
    {"relationship.blocked",Source::Relation,Type::Byte,401},
    {"inventory.weapon_carry_limit.long",Source::Carry,Type::Integer,964},
    {"inventory.weapon_carry_limit.short",Source::Carry,Type::Integer,968},
    {"inventory.weapon_carry_limit.third",Source::Carry,Type::Integer,980},
    {"vehicle.gearbox.gear_count",Source::Box,Type::Integer,228},
    {"vehicle.gearbox.current_gear",Source::Box,Type::Integer,212},
    {"vehicle.gearbox.target_gear",Source::Box,Type::Integer,220},
    {"vehicle.gearbox.first_forward_gear",Source::Box,Type::Integer,248},
    {"vehicle.gearbox.reverse_gear",Source::Box,Type::Integer,244},
    {"vehicle.gearbox.final_drive",Source::Box,Type::Float,136},
    {"vehicle.gearbox.cvt",Source::Box,Type::Byte,261},
    {"vehicle.engine.speed",Source::Engine,Type::Float,52},
    {"vehicle.engine.idle_speed",Source::Engine,Type::Float,116},
    {"vehicle.engine.redline_speed",Source::Engine,Type::Float,112},
    {"ped.locomotion.low_0",Source::Locomotion,Type::Float,0x1424},
    {"ped.locomotion.low_1",Source::Locomotion,Type::Float,0x1428},
    {"ped.locomotion.low_2",Source::Locomotion,Type::Float,0x142c},
    {"ped.locomotion.low_3",Source::Locomotion,Type::Float,0x1430},
    {"ped.locomotion.high_0",Source::Locomotion,Type::Float,0x1438},
    {"ped.locomotion.high_1",Source::Locomotion,Type::Float,0x143c},
    {"ped.locomotion.high_2",Source::Locomotion,Type::Float,0x1440},
    {"ped.locomotion.high_3",Source::Locomotion,Type::Float,0x1444},
    {"police.heat_tier",Source::Heat,Type::Integer,0},
    {"police.known_look.appearance",Source::Heat,Type::Integer,1},
    {"police.known_look.clothing",Source::Heat,Type::Integer,2},
    {"police.known_look.vehicle",Source::Heat,Type::Integer,3}
};
inline const Field* field(const char *name){
    if(name)for(auto &f:fields)if(!std::strcmp(name,f.name))return &f;
    return nullptr;
}
inline bool field_profile(const vice::Host& h){
    constexpr uint8_t move[]{246,246,225,5,131,193,44,15,183,4,72,72};
    constexpr uint8_t hit[]{86,87,72,131,236,72,139,185,156};
    constexpr uint8_t heat[]{184,17,5,0,0,72,141,21,20};
    constexpr uint8_t drop[]{72,131,236,56,65,139,129,208,0};
    constexpr uint8_t speed0[]{190,101,224,5,255,193,15,183,4,72};
    constexpr uint8_t light[]{238,3,210,5,131,193,28,15,183,4};
    constexpr uint8_t motor[]{46,109,182,5,131,193,18,15,183,4};
    return supported(h) && stock::matches(h,0x4d9f7de,move) && stock::matches(h,0x1b61240,hit) &&
        stock::matches(h,0xc7ff90,heat) && stock::matches(h,0x2aed210,drop) &&
        stock::matches(h,0x4db7a2e,speed0) && stock::matches(h,0x4e9dbfe,light) && stock::matches(h,0x50572be,motor);
}
inline bool typed(Ptr address,Type t,double &value,bool change){
    if(address<65536 || address>=0x7ffffffff000ull || (change && !std::isfinite(value)))return false;
    __try {
        if(t==Type::Float){
            auto p=reinterpret_cast<volatile float*>(address);
            if(change){if(!std::isfinite(float(value)))return false;*p=float(value);}
            else value=*p;
            return std::isfinite(value);
        }
        if(change && std::floor(value)!=value)return false;
        if(t==Type::Byte){
            auto p=reinterpret_cast<volatile uint8_t*>(address);
            if(change){if(value<0||value>255)return false;*p=uint8_t(value);}else value=*p;
        }else if(t==Type::Word){
            auto p=reinterpret_cast<volatile uint16_t*>(address);
            if(change){if(value<0||value>65535)return false;*p=uint16_t(value);}else value=*p;
        }else if(t==Type::Mode){
            auto p=reinterpret_cast<volatile uint32_t*>(address);
            if(change){if(value<0||value>7)return false;*p=(*p&~7u)|uint32_t(value);}else value=*p&7;
        }else{
            auto p=reinterpret_cast<volatile int32_t*>(address);
            if(change){if(value<INT32_MIN||value>UINT32_MAX)return false;*p=int32_t(int64_t(value));}else value=*p;
        }
        return true;
    }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
}
