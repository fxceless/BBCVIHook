#include "saves.h"
#include <initializer_list>
int main() {
    vice::RestoreCycle load;
    load.observe(0,0);
    load.observe(1,0);
    load.observe(1,1);
    load.observe(0,1);
    load.observe(0,-1);
    if(!load.pending || load.serial)return 7;
    load.observe(0,0);load.observe(0,0);
    if(load.pending || load.serial!=1)return 8;
    load.observe(0,1);load.observe(0,0);
    if(load.pending || load.serial!=2)return 9;
    vice::SaveQueue q;
    if (q.hold(20,50) || q.intercept(32,0,true) || q.intercept(32,3,false)) return 1;
    for (auto i:{0u,1u,2u,0u}) if (!q.intercept(32,i,false)) return 2;
    if (q.hold(50,100)!=7 || q.due(149)) return 3;
    q.drop(2);
    if (q.due(150)!=5 || q.intercept(150,2,false)) return 4;
    q.drop(1);
    if (q.due(10149)!=4 || q.due(10150) || q.pending) return 5;
    q.hold(11000,100);
    q.intercept(11001,0,false);
    q={};
    if (q.due(20000)) return 6;
}
