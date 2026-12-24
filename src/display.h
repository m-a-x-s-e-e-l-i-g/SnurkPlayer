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
void ff_bitmap(B *out,U width,U height);
static struct {
    U dc,dib,old,rows,preview;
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
    convertRows(surface.rows);
}
/* When a panel disappears, the incoming frame replaces everything except
   the letterbox margins. Never flash a full black frame between the two. */
static void margins(U dc,const U *r,U bottom){
    if(r[0])PatBlt(dc,0,0,r[0],bottom,0x42);
    if(r[2]<800)PatBlt(dc,r[2],0,800-r[2],bottom,0x42);
    if(r[1])PatBlt(dc,0,0,800,r[1],0x42);
    if(r[3]<bottom)PatBlt(dc,0,r[3],800,bottom-r[3],0x42);
}
