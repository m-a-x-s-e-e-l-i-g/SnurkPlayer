/* Reuse one bottom-up RGB565 DIB for decoded video. The CE image factory
   remains available for JPEG/PNG and devices that cannot blit the DIB. */
#define CreateDIBSection ((U(*)(U,const void*,U,void**,U,U))imports[59])
#define CreateCompatibleDC ((U(*)(U))imports[60])
#define DeleteDC ((U(*)(U))imports[61])
#define StretchBlt ((U(*)(U,U,U,U,U,U,U,U,U,U,U))imports[62])
#define IntersectClipRect ((int(*)(U,int,int,int,int))imports[63])
#define SaveDC ((int(*)(U))imports[64])
#define RestoreDC ((U(*)(U,int))imports[65])
#define PatBlt ((U(*)(U,U,U,U,U,U))imports[50])
void ff_rgb565(void *out,U width,U height,U rows);
U ff_update565(void *,U,U,U,void *,U,U *,U);
void ff_bitmap(B *out,U width,U height);
static struct {
    U dc,dib,old,rows,preview,valid,cooldown,region[4],partial,lastPanel,lastPreview;
    void *bits;
    U slow,attempted,screen,mapWidth,mapSource;
    W *scaled,xmap[800];
} surface;
static void releaseSurface(void){
    if(surface.old)SelectObject(surface.dc,surface.old);
    if(surface.dc)DeleteDC(surface.dc);
    if(surface.dib)DeleteObject(surface.dib);
    if(surface.screen)DeleteObject(surface.screen);
    surface.screen=0;surface.scaled=0;
    surface.bits=0;
    surface.old=surface.dib=surface.dc=0;
}
static void initSurface(void){
    U dc=GetDC(window);
    if(!dc)return;
    U info[]={40,video.width,video.height,1|(16u<<16),3,0,0,0,0,0,0xf800,0x07e0,0x001f};
    surface.dc=CreateCompatibleDC(dc);
    if(surface.dc)surface.dib=CreateDIBSection(dc,info,0,&surface.bits,0,0);
    ReleaseDC(window,dc);
    if(surface.dib && surface.bits)surface.old=SelectObject(surface.dc,surface.dib);
    if(surface.old==~0u)surface.old=0;
    if(!surface.old)releaseSurface();
}
void ff_preview565(void *,U,U,U);
static void convertRows(U rows){
    if(surface.preview)ff_preview565(surface.bits,video.width,video.height,rows);
    else ff_rgb565(surface.bits,video.width,video.height,rows);
}
static void convertFrame(B *bmp){
    if(!surface.bits){
        ff_bitmap(bmp+54,video.width,video.height);
        return;
    }
    U h=video.height;
    surface.rows=h;
    if(ui.visible){
        U display=video.width*480>h*800?h*800/video.width:480;
        U top=240-display/2;
        if(top+display>320){
            /* Round up to a complete chroma pair, including one guard pair
               for rounding at the clip boundary during stretching. */
            U n=(((320-top)*h+display-1)/display+3)&~1u;
            if(n<h)surface.rows=n;
        }
    }
    surface.partial=0;
    if(surface.preview!=surface.lastPreview){
        surface.valid=0;
        surface.lastPreview=surface.preview;
    }
    if(!surface.cooldown){
        U previous=surface.valid;
        U result=ff_update565(surface.bits,video.width,h,surface.rows,bmp+56,previous,surface.region,surface.preview);
        if(result){
            surface.valid=surface.rows;
            surface.partial=previous && result>1;
            if(surface.partial && surface.preview){
                for(U i=0;i<4;i++)surface.region[i]/=2;
            }
            /* On high-motion footage stop comparing for the next second
               or so. Invalidate the snapshot before resuming comparisons. */
            if(previous && (result-1)*32*4>video.width*surface.rows*3)surface.cooldown=12;
            return;
        }
    }
    if(surface.cooldown)surface.cooldown--;
    surface.valid=0;
    convertRows(surface.rows);
}
/* Several CE drivers spend more than 100 ms stretching a small image,
   but copy a screen-sized DIB quickly. After repeated slow stretches,
   keep the original DIB as conversion storage and select a 1:1 target.
   No extra surface is needed on fast drivers or for native-sized movies. */
static void tryScreen(U dc){
    surface.attempted=1;
    U info[]={40,800,480,1|(16u<<16),3,0,0,0,0,0,0xf800,0x07e0,0x001f};
    void *pixels=0;
    U handle=CreateDIBSection(dc,info,0,&pixels,0,0);
    if(!handle)return;
    U old=pixels?SelectObject(surface.dc,handle):0;
    if(!old || old==~0u){DeleteObject(handle);return;}
    surface.screen=handle;surface.scaled=pixels;
}
/* Destination coordinates are relative to the movie. Sample the full
   frame grid, even when only a dirty rectangle is being refreshed. */
static void scaleRegion(U w,U h,U sw,U sh,U x,U y,U dw,U dh){
    if(surface.mapWidth!=w || surface.mapSource!=sw){
        for(U i=0;i<w;i++)surface.xmap[i]=i*sw/w;
        surface.mapWidth=w;surface.mapSource=sw;
    }
    U stride=(video.width+1)&~1u,previous=~0u;
    for(U row=y;row<y+dh;row++){
        W *dst=surface.scaled+(479-row)*800+x;
        U sy=row*sh/h;
        if(sy==previous){
            ((void*(*)(void*,const void*,U))imports[29])(dst,dst+800,dw*2);
            continue;
        }
        previous=sy;
        const W *src=(W*)surface.bits+(video.height-1-sy)*stride;
        if(w==sw*2 && !((x|dw)&1)){
            U *out=(U*)dst;
            src+=x/2;
            for(U i=0;i<dw/2;i++){U p=src[i];out[i]=p|(p<<16);}
        }else if(w==sw*4 && !((x|dw)&3)){
            U *out=(U*)dst;
            src+=x/4;
            for(U i=0;i<dw/4;i++){U p=src[i];out[2*i]=out[2*i+1]=p|(p<<16);}
        }else{
            for(U i=0;i<dw;i++)dst[i]=src[surface.xmap[x+i]];
        }
    }
}
/* Clip only when all four edges map to whole destination pixels.
   Caption changes, repaints, layout changes and seeks require a full refresh. */
static U transferSurface(U dc,const U *r,U w,U h,U sw,U sh){
    U panelChanged=ui.visible!=surface.lastPanel;
    surface.lastPanel=ui.visible;
    U x=0,y=0,dw=w,dh=h,sx=0,sy=0,cw=sw,ch=sh;
    if(surface.partial && !panelChanged && !ui.clear && !ui.landing){
        const U *b=surface.region;
        U end=b[3]<sh?b[3]:sh;
        if(b[1]<end && !(b[0]*w%sw || b[2]*w%sw || b[1]*h%sh || end*h%sh)){
            sx=b[0];sy=b[1];cw=b[2]-sx;ch=end-sy;
            x=sx*w/sw;y=sy*h/sh;dw=cw*w/sw;dh=ch*h/sh;
            if(dw*dh<w*h){
                stats.partial++;
                stats.savedPixels+=w*h-dw*dh;
            }
        }
    }
    if(!surface.attempted && surface.slow>=3)tryScreen(dc);
    if(surface.scaled){
        scaleRegion(w,h,sw,sh,x,y,dw,dh);
        stats.scaled++;
        return StretchBlt(dc,r[0]+x,r[1]+y,dw,dh,surface.dc,x,y,dw,dh,0xcc0020);
    }
    U tick=GetTickCount();
    U ok=StretchBlt(dc,r[0]+x,r[1]+y,dw,dh,surface.dc,sx,sy,cw,ch,0xcc0020);
    if(!surface.attempted)
        surface.slow=(cw<dw || ch<dh) && GetTickCount()-tick>=45?surface.slow+1:0;
    return ok;
}
/* When a panel disappears, the incoming frame replaces everything except
   the letterbox margins. Never flash a full black frame between the two. */
static void margins(U dc,const U *r,U bottom){
    if(r[0])PatBlt(dc,0,0,r[0],bottom,0x42);
    if(r[2]<800)PatBlt(dc,r[2],0,800-r[2],bottom,0x42);
    if(r[1])PatBlt(dc,0,0,800,r[1],0x42);
    if(r[3]<bottom)PatBlt(dc,0,r[3],800,bottom-r[3],0x42);
}
