#include "phone.h"
int main() {
    scripts::PhoneMenu menu;
    int a{},b{};
    const int x=menu.add(&a,"shop","Shop",1);
    const int y=menu.add(&b,"shop","Garage",2);
    if (!x || !y || x==y || menu.add(&a,"shop","Home",3)!=x) return 1;
    if (menu.advance(false,1,false) || menu.advance(true,1,false)) return 2;
    menu.advance(true,0,false);
    if (menu.advance(true,2,false)!=y || menu.poll(&a,y)!=-1) return 3;
    if (menu.advance(true,2,false) || menu.poll(&b,y)!=y || menu.poll(&b,y)) return 4;
    menu.advance(true,0,true);
    if (menu.active || menu.advance(true,1,false)!=x) return 5;
    menu.advance(false,0,false);
    if (menu.poll(&a,x) || menu.poll(&a,x,true)!=x || menu.poll(&a,x)!=-1) return 6;
    menu.forget(&b);
    if (menu.add(&a,"hidden","Hidden",0,511)) return 7;
    if (!menu.add(&a,"one","One",0,3) || menu.apps[0].slot!=3) return 8;
    menu.apps[0].locked=true;
    menu.advance(false,0,false);
    if (menu.advance(true,1,false) || menu.active || menu.focused) return 9;
    menu.forget(&a);
    return !menu.apps.empty();
}
