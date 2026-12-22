#pragma once
namespace scripts {
using Action=void(*)(int,void*);
int sidebar_add(void*,const char*,const char*,Action,void*);
bool sidebar_remove(void*,int);
void sidebar_release(void*);
void sidebar_poll();
int section_add(void*,const char*);
bool section_remove(void*,int);
int option_add(void*,int,const char*,bool,Action,void*);
bool option_remove(void*,int);
int option_read(void*,int);
void release_settings(void*);
void poll_settings();
}
