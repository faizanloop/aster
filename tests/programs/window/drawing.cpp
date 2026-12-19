// SPDX-License-Identifier: GPL-2.0-only
#include <iostream>
#include <array>
#include <aster.h>
#include <stdio.h>
int main(int argc, char** argv){
    AsterCanvas *c=aster_open();
    if (!c){puts("not granted");return 1;}
    aster_clear(c,0xf4f6fa);
    aster_rect(c,30,25,420,221,0xffffff);
    aster_circle(c,70,65,22,0x50b278);
    aster_text(c,110,56,"Native C++",0x12213a,ASTER_HEADING);
    if(aster_present(c)<0)return 2;
    AsterEvent e;
    while(aster_next(c,&e)==ASTER_IDLE){}
    std::cout<<"Received "<<e.key<<std::endl;
    aster_close(c);
    return 0;
}
