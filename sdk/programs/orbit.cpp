// SPDX-License-Identifier: GPL-2.0-only
// A real window-v2 application. Every view is recomputed from its complex
// plane coordinates. This program is not part of the kernel or compositor.
#include "aster.h"

static AsterFrame pixels;
static const uint8_t glyphs[][5]={
    {126,17,17,17,126},{127,73,73,73,54},{62,65,65,65,34},{127,65,65,34,28},
    {127,73,73,73,65},{127,9,9,9,1},{62,65,73,73,122},{127,8,8,8,127},
    {0,65,127,65,0},{32,64,65,63,1},{127,8,20,34,65},{127,64,64,64,64},
    {127,2,12,2,127},{127,4,8,16,127},{62,65,65,65,62},{127,9,9,9,6},
    {62,65,81,33,94},{127,9,25,41,70},{70,73,73,73,49},{1,1,127,1,1},
    {63,64,64,64,63},{31,32,64,32,31},{63,64,56,64,63},{99,20,8,20,99},
    {3,4,120,4,3},{97,81,73,69,67}
};
static void label(int x,int y,const char *s,uint32_t color){
    for(;*s;s++,x+=6){
        if(*s<'A' || *s>'Z')continue;
        for(int i=0;i<5;i++)for(int j=0;j<7;j++)
            if(glyphs[*s-'A'][i]&(1<<j))pixels[y+j][x+i]=color;
    }
}
static uint32_t blend(uint32_t a,uint32_t b,unsigned t){
    unsigned m=256-t;
    return (((a&0xff00ff)*m+(b&0xff00ff)*t)&0xff00ff00)>>8 |
           (((a&0x00ff00)*m+(b&0x00ff00)*t)&0x00ff0000)>>8;
}
class Orbit {
    static constexpr int width=ASTER_WIDTH,height=ASTER_HEIGHT-26;
    int depth=0,palette=0;
    double cx=-0.57,cy=0,step=0.0064;
    uint32_t color(double x,double y) const {
        // Skip the main cardioid and period-2 bulb.
        double dx=x-0.25,q=dx*dx+y*y;
        if(q*(q+dx)<=0.25*y*y || (x+1)*(x+1)+y*y<=0.0625)return 0x081122;
        int end=72+depth*5;
        double u=0,v=0,r2=0;
        for(int n=0;n<end;n++){
            double next=u*u-v*v+x;
            v=2*u*v+y;u=next;
            r2=u*u+v*v;
            if(r2>16){
                static constexpr uint32_t tones[3][6]={
                    {0x10254b,0x155388,0x1686a5,0x54d4cd,0xffeed2,0xec795d},
                    {0x241541,0x633783,0xb05388,0xff946c,0xffdda7,0x8261c9},
                    {0x01202c,0x095964,0x159679,0x94d984,0xfff7ca,0x59b6b8}
                };
                unsigned weight=unsigned(n*93+150.0/(1.0+r2*0.01));
                int i=(weight>>8)%6;
                return blend(tones[palette][i],tones[palette][(i+1)%6],weight&255);
            }
        }
        return 0x081122;
    }
    void zoom(int x,int y,int dir){
        if(dir>0 && depth<34){
            cx+=(x-width/2)*step;cy+=(y-height/2)*step;
            step*=0.5;depth++;
        }else if(dir<0 && depth){step*=2;depth--;}
    }
public:
    bool draw() const {
        for(int y=0;y<height;y++)for(int x=0;x<width;x++)
            pixels[y][x]=color(cx+(x-width/2)*step,cy+(y-height/2)*step);
        for(int y=height;y<ASTER_HEIGHT;y++)for(int x=0;x<width;x++)
            pixels[y][x]=0x13223a;
        label(12,height+10,"CLICK ZOOM",0x89eee1);
        label(97,height+10,"ARROWS PAN",0xdce8fd);
        label(182,height+10,"C COLOR",0xdce8fd);
        label(253,height+10,"R RESET",0xdce8fd);
        label(324,height+10,"Q EXIT",0xdce8fd);
        for(int j=height+10;j<height+17;j++)for(int x=0;x<68;x++)
            pixels[j][397+x]=x<2*depth?0x70e9dd:0x344b68;
        return aster_present(pixels)==0;
    }
    int event(AsterEvent e){
        if(e.type==ASTER_CLICK){
            if(e.y<height)zoom(e.x,e.y,1);
            else if(e.x<90)zoom(width/2,height/2,1);
            else if(e.x>=315 && e.x<385)return 0;
            else if(e.x>=244 && e.x<315)*this=Orbit{};
            else if(e.x>=172 && e.x<244)palette=(palette+1)%3;
            else return -1;
            return 1;
        }
        switch(e.key){
        case 'q':case 'Q':return 0;
        case 'c':case 'C':palette=(palette+1)%3;break;
        case 'r':case 'R':*this=Orbit{};break;
        case '=':case '+':zoom(width/2,height/2,1);break;
        case '-':zoom(width/2,height/2,-1);break;
        case ASTER_LEFT:cx-=step*64;break;
        case ASTER_RIGHT:cx+=step*64;break;
        case ASTER_UP:cy-=step*48;break;
        case ASTER_DOWN:cy+=step*48;break;
        default:return -1;
        }
        return 1;
    }
};
int app_main(){
    Orbit orbit;
    unsigned views=0;
    int redraw=1;
    for(;;){
        if(redraw && orbit.draw()){redraw=0;views++;}
        AsterEvent event;
        while(aster_event(&event)==1){
            int action=orbit.event(event);
            if(!action){
                aster_text("Orbit frames drawn = ");aster_uint(views);
                return 0;
            }
            if(action>0)redraw=1;
        }
        if(aster_wait(redraw?1:100)<0)return 1;
    }
}
