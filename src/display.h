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
} surface;
static void releaseSurface(void){
    if(surface.old)SelectObject(surface.dc,surface.old);
    if(surface.dc)DeleteDC(surface.dc);
    if(surface.dib)DeleteObject(surface.dib);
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
/* Clip only when all four edges map to whole destination pixels.
   Subtitles, repaints, layout changes and seeks require a full refresh. */
static U transferSurface(U dc,const U *r,U w,U h,U sw,U sh){
    U panelChanged=ui.visible!=surface.lastPanel;
    surface.lastPanel=ui.visible;
    if(surface.partial && !panelChanged && !ui.clear && !ui.landing && !subs.enabled){
        const U *b=surface.region;
        U x=b[0],y=b[1],end=b[3]<sh?b[3]:sh;
        if(y<end && !(x*w%sw || b[2]*w%sw || y*h%sh || end*h%sh)){
            U dw=(b[2]-x)*w/sw,dh=(end-y)*h/sh;
            if(dw*dh<w*h){
                stats.partial++;
                stats.savedPixels+=w*h-dw*dh;
                return StretchBlt(dc,r[0]+x*w/sw,r[1]+y*h/sh,dw,dh,
                                  surface.dc,x,y,b[2]-x,end-y,0xcc0020);
            }
        }
    }
    return StretchBlt(dc,r[0],r[1],w,h,surface.dc,0,0,sw,sh,0xcc0020);
}
/* When a panel disappears, the incoming frame replaces everything except
   the letterbox margins. Never flash a full black frame between the two. */
static void margins(U dc,const U *r,U bottom){
    if(r[0])PatBlt(dc,0,0,r[0],bottom,0x42);
    if(r[2]<800)PatBlt(dc,r[2],0,800-r[2],bottom,0x42);
    if(r[1])PatBlt(dc,0,0,800,r[1],0x42);
    if(r[3]<bottom)PatBlt(dc,0,r[3],800,bottom-r[3],0x42);
}
