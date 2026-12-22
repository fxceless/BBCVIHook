#pragma once
#include "title_checks.h"
#include "catalog_edit.h"
namespace stations {
struct Entry{uint32_t key,text;uint64_t icon,tail;};
using Data=catalog::Record<512>;
inline void configure(Data& record,uint32_t key){
    record.put(8,key);
    for(unsigned i=20;i<52;i+=4)if(record.at<uint32_t>(i))record.put(i,UINT32_MAX);
    for(unsigned i=52;i<124;i+=12){record.put(i,UINT32_MAX);record.put(i+8,0u);}
}
void update(bool reset);
}
extern "C" uint32_t radioStationAdd(const char*,const char*,const wchar_t*);
extern "C" BOOL radioStationRemove(uint32_t);
extern "C" BOOL radioStationIcon(uint32_t,uint64_t);
