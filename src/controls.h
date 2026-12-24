/* 400 x 80 panel, doubled for the 800 x 480 CE screen. Coordinates below
   are in panel pixels except in the touch handler. Cache the CE image. */
#include "history.h"
#include "subtitles.h"
#define MAX_AUDIO 8
static U audioCount,audioIndex;
static char languages[MAX_AUDIO][4];
#define waveOutPause ((U(*)(U))imports[43])
#define waveOutRestart ((U(*)(U))imports[44])
#define SetCapture ((U(*)(U))imports[48])
#define ReleaseCapture ((U(*)(void))imports[49])
static struct {
    U length,pos,base,target,jump,quit,paused,visible,asking,drag,preview;
    U lastTouch,lastSave,side,lastTap,dirty,stamp,clear,landing;
    U image,holding,lastProbe,bytes,change;
    const W *name,*path;
} ui;
static B panel[54+400*80*3];
#define INK 0x201329u
#define CREAM 0xfff4dfu
#define SUN 0xffca32u
#define MINT 0x41c29du
#define RED 0xf34438u
#define PLUM 0x493156u
/* Each character consists of seven rows, 5 bits per row. */
static const B letters[][7]={
 {14,17,19,21,25,17,14},{4,12,4,4,4,4,14},{14,17,1,2,4,8,31},
 {30,1,1,14,1,1,30},{2,6,10,18,31,2,2},{31,16,16,30,1,1,30},
 {14,16,16,30,17,17,14},{31,1,2,4,8,8,8},{14,17,17,14,17,17,14},{14,17,17,15,1,1,14},
 {14,17,17,31,17,17,17},{30,17,17,30,17,17,30},{15,16,16,16,16,16,15},
 {30,17,17,17,17,17,30},{31,16,16,30,16,16,31},{31,16,16,30,16,16,16},
 {15,16,16,23,17,17,15},{17,17,17,31,17,17,17},{14,4,4,4,4,4,14},
 {7,2,2,2,2,18,12},{17,18,20,24,20,18,17},{16,16,16,16,16,16,31},
 {17,27,21,21,17,17,17},{17,25,25,21,19,19,17},{14,17,17,17,17,17,14},
 {30,17,17,30,16,16,16},{14,17,17,17,21,18,13},{30,17,17,30,20,18,17},
 {15,16,16,14,1,1,30},{31,4,4,4,4,4,4},{17,17,17,17,17,17,14},
 {17,17,17,17,17,10,4},{17,17,17,21,21,21,10},{17,17,10,4,10,17,17},
 {17,17,10,4,4,4,4},{31,1,2,4,8,16,31},
 {0,4,4,0,4,4,0},{0,0,0,31,0,0,0},{0,4,4,31,4,4,0},{0,0,0,0,0,6,6},
 {1,1,2,4,8,16,16},{14,17,1,2,4,0,4},{0,0,0,0,0,0,31}
};
static void box(U x,U y,U w,U h,U c){
    if(x>=400 || y>=80 || w>400-x || h>80-y)return;
    for(U j=0;j<h;j++){
        B *p=panel+54+((79-y-j)*400+x)*3;
        for(U i=0;i<w;i++){*p++=c;*p++=c>>8;*p++=c>>16;}
    }
}
static void glyph(U x,U y,U ch,U scale,U color){
    if(ch==' ')return;
    if(ch>='a' && ch<='z')ch-=32;
    U k=ch>='0'&&ch<='9'?ch-'0':ch>='A'&&ch<='Z'?ch-'A'+10:
        ch==':'?36:ch=='-'?37:ch=='+'?38:ch=='.'?39:ch=='/'?40:ch=='_'?42:41;
    for(U j=0;j<7;j++)for(U i=0;i<5;i++)
        if(letters[k][j]&(16>>i))box(x+i*scale,y+j*scale,scale,scale,color);
}
static void label(U x,U y,const char *s,U scale,U color){
    while(*s){glyph(x,y,*s++,scale,color);x+=scale*6;}
}
static void clockText(U x,U y,U ms,U size,U color){
    U sec=ms/1000;
    for(U i=0;i<3;i++){
        U n=(i==0?sec/3600:i==1?sec/60:sec)%60;
        glyph(x,y,'0'+n/10,size,color);
        glyph(x+6*size,y,'0'+n%10,size,color);
        if(i<2)glyph(x+12*size,y,':',size,color);
        x+=18*size;
    }
}
static void button(U x,U y,U w,U h,U color){
    box(x+3,y,w-6,h,color);
    box(x,y+3,w,h-6,color);
}
static void cross(U x,U y){
    for(U i=0;i<12;i++){
        box(x+i,y+i,3,3,CREAM);
        box(x+11-i,y+i,3,3,CREAM);
    }
}
static void panelArt(U ms){
    box(0,0,400,80,INK);
    U colors[]={RED,SUN,MINT,0x405bd5,0xa54cb4};
    for(U i=0;i<5;i++)for(U j=0;j<7;j++)box(13+i*7-j/2,10+j,6,1,colors[i]);
    if(ui.asking){
        label(58,10,"RESUME AT",2,CREAM);
        clockText(184,10,ui.target,2,SUN);
        button(48,38,144,34,PLUM);label(79,48,"RESTART",2,CREAM);
        button(208,38,144,34,MINT);label(245,48,"RESUME",2,INK);
        cross(371,9);
        return;
    }
    for(U i=0;i<34 && ui.name[i];i++)glyph(54+i*6,10,ui.name[i],1,CREAM);
    clockText(279,10,ms,1,SUN);
    glyph(334,10,'/',1,0x97789f);
    clockText(343,10,ui.length,1,CREAM);
    U width=(U)((unsigned long long)ms*376/ui.length);
    box(12,30,376,3,PLUM);
    box(12,30,width,3,MINT);
    box(8+width,27,8,9,CREAM);
    if(subs.tracks){
        button(8,43,35,33,subs.enabled?MINT:PLUM);
        label(20,48,"CC",1,subs.enabled?INK:CREAM);
        const char *tag=!subs.enabled?"OFF":subs.tag[subs.index][0]?subs.tag[subs.index]:"ON";
        U n=0;while(n<5 && tag[n])n++;
        for(U i=0;i<n;i++)glyph(26+i*6-3*n,62,tag[i],1,subs.enabled?INK:CREAM);
    }
    if(audioCount>1){
        button(48,43,38,33,PLUM);
        label(58,49,languages[audioIndex][0]?languages[audioIndex]:"AUD",1,CREAM);
        char number[]={'1'+audioIndex,'/','0'+audioCount,0};
        label(58,62,number,1,SUN);
    }
    if(!subs.tracks && audioCount<=1)label(22,56,ui.drag?"SEEK":ui.landing?"LOADING":ui.paused?"PAUSED":"PLAYING",1,MINT);
    button(92,43,68,33,PLUM);label(109,52,"-10",2,CREAM);
    button(166,43,68,33,SUN);
    if(ui.paused){
        for(U i=0;i<13;i++)box(195+i,51+i*2/3,1,17-2*(i*2/3),INK);
    }else {box(193,52,5,15,INK);box(202,52,5,15,INK);}
    button(240,43,68,33,PLUM);label(257,52,"+10",2,CREAM);
    button(336,43,54,33,RED);cross(356,52);
}
static void dropPanel(void){
    if(ui.image){Release(ui.image);ui.image=0;}
}
static void paintPanel(void){
    if(!ui.visible || !factory || !window)return;
    U ms=ui.drag?ui.preview:ui.landing?ui.base:ui.pos;
    if(ui.dirty || !ui.image || ms/1000!=ui.stamp){
        dropPanel();
        panel[0]='B';panel[1]='M';store32(panel+2,sizeof(panel));
        store32(panel+10,54);store32(panel+14,40);store32(panel+18,400);store32(panel+22,80);
        panel[26]=1;panel[28]=24;store32(panel+34,sizeof(panel)-54);
        panelArt(ms);
        if(FromBuffer(factory)(factory,panel,sizeof(panel),0,&ui.image) || !ui.image)return;
        ui.stamp=ms/1000;ui.dirty=0;
    }
    U y=ui.asking?160:320,rect[]={0,y,800,y+160};
    U dc=GetDC(window);
    if(dc){Draw(ui.image)(ui.image,dc,rect,0);ReleaseDC(window,dc);}
}
static void showControls(void){
    ui.visible=1;ui.dirty=1;ui.lastTouch=GetTickCount();
}
static void hideControls(void){
    ui.visible=0;ui.clear=1;
}
static void jumpTo(U ms){
    ui.target=ms<ui.length?ms:ui.length-1;
    ui.jump=1;ui.side=0;showControls();
}
static void skipTen(U forward){
    U pos=ui.landing?ui.base:ui.pos;
    jumpTo(forward?pos+10000:pos>10000?pos-10000:0);
}
static U scrub(U x){
    if(x<=24)return 0;
    if(x>=776)return ui.length-1;
    return (U)((unsigned long long)(x-24)*ui.length/752);
}
static void pointer(U id,U x,U y){
    if(ui.drag){
        ui.preview=scrub((int)x<0?0:x);
        ui.dirty=1;
        if(id==0x202){ReleaseCapture();ui.drag=0;jumpTo(ui.preview);}
        return;
    }
    if(id!=0x201 || x>=800 || y>=480)return;
    if(ui.asking){
        if(y>=160 && y<236 && x>=704)ui.quit=1;
        if(y>=236 && y<320 && x>=80 && x<720){
            ui.asking=0;hideControls();
            if(x<400){ui.target=0;saveMark(0);}
        }
        return;
    }
    if(!ui.length){ui.quit=1;return;}
    if(ui.visible && y>=360){
        showControls();ui.side=0;
        if(y<404){
            ui.drag=1;ui.preview=scrub(x);SetCapture(window);
        }else if(x>=666)ui.quit=1;
        else if(x<92 && subs.tracks){
            selectSub(ui.path,subs.enabled?subs.index+1:0);ui.clear=1;
            if(ui.paused)jumpTo(ui.pos);
        }else if(x>=92 && x<178 && audioCount>1){
            audioIndex=(audioIndex+1)%audioCount;
            ui.change=1;jumpTo(ui.pos);
        }else if(x>=178 && x<326)skipTen(0);
        else if(x>=326 && x<474)ui.paused^=1;
        else if(x>=474 && x<622)skipTen(1);
        return;
    }
    U side=x<280?1:x>=520?2:0,now=GetTickCount();
    if(side && side==ui.side && now-ui.lastTap<=350){skipTen(side==2);return;}
    ui.lastTap=now;ui.side=side;
    if(ui.visible && !ui.paused)hideControls();
    else showControls();
}
static void controlsInit(const W *path,U bytes,U length){
    ui.length=length;
    ui.path=path;ui.name=path;ui.bytes=bytes;
    for(const W *p=path;*p;p++)if(*p=='\\')ui.name=p+1;
    ui.target=loadHistory(path,bytes,length);
    ui.asking=ui.target!=0;ui.lastSave=GetTickCount();
    if(ui.asking)showControls();
}
static U detached(void){
    return ui.path && ((U(*)(const W*))imports[51])(ui.path)==~0u;
}
static U active(void){
    U since=GetTickCount();
    for(;;){
        Msg m;
        if(GetForegroundWindow()!=window)ui.quit=1;
        while(!ui.quit && !ui.jump && PeekMessageW(&m,0,0,0,1)){
            if(m.id==0x10 || m.id==0x12)ui.quit=1;
            else if(m.id==0x100){
                if(m.w==27 || m.w==8 || !ui.length)ui.quit=1;
                else if(!ui.asking && !(m.l&0x40000000)){
                    if(m.w==32 || m.w==13 || m.w==0xb3){ui.paused^=1;showControls();}
                    if(m.w==37 || m.w==39)skipTen(m.w==39);
                }
            }else if(m.id==0x201 || m.id==0x202 || (m.id==0x200 && ui.drag))
                pointer(m.id,(short)m.l,(short)(m.l>>16));
            else if(m.id==0x215 || m.id==0x1f)ui.drag=0;
            else {DispatchMessageW(&m);if(m.id==15){ui.dirty=1;ui.clear=1;}}
        }
        if(ui.quit || ui.jump)return 0;
        U now=GetTickCount();
        if(ui.visible && !ui.paused && !ui.drag && !ui.asking && now-ui.lastTouch>=4000)hideControls();
        if(ui.visible && ui.dirty)paintPanel();
        if(!ui.asking && !ui.landing && (ui.paused || ui.drag)){
            if(!ui.holding){
                if(wave && waveOutPause(wave)){ui.quit=1;return 0;}
                ui.holding=1;since=now;
                saveMark(ui.pos);
            }
        }else if(!ui.asking){
            if(ui.holding && !ui.landing){
                if(wave && waveOutRestart(wave)){ui.quit=1;return 0;}
                start+=now-since;
                ui.holding=0;ui.lastSave=now;
            }
            if(!ui.landing && now-ui.lastSave>=30000){saveMark(ui.pos);ui.lastSave=now;}
            return 1;
        }
        /* Even with no pending reads, yield if the USB stick was removed. */
        if(now-ui.lastProbe>=1000){
            ui.lastProbe=now;
            if(detached()){ui.quit=1;return 0;}
        }
        Sleep(16);
    }
}
