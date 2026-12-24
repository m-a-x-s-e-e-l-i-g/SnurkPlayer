/* SnurkPlayer for Windows CE MIPS. GPL-3.0. */
#include "avi.h"
#include "decoders.h"
#ifdef BUNDLED_MP4
volatile U imports[70] __attribute__((section(".data")));
#define waveOutGetPosition ((U(*)(U,U*,U))imports[42])
#else
volatile U imports[34];
#endif
#define GetCommandLineW ((U(*)(void))imports[0])
#define CreateFileW ((U(*)(const W*,U,U,U,U,U,U))imports[1])
#define ReadFile ((U(*)(U,B*,U,U*,U))imports[2])
#define SetFilePointer ((U(*)(U,U,U*,U))imports[3])
#define GetFileSize ((U(*)(U,U*))imports[4])
#define CloseHandle ((U(*)(U))imports[5])
#define GetTickCount ((U(*)(void))imports[6])
#define Sleep ((U(*)(U))imports[7])
#define CreateWindowExW ((U(*)(U,const W*,const W*,U,U,U,U,U,U,U,U,U))imports[8])
#define DestroyWindow ((U(*)(U))imports[9])
#define GetDC ((U(*)(U))imports[10])
#define ReleaseDC ((U(*)(U,U))imports[11])
#define PeekMessageW ((U(*)(Msg*,U,U,U,U))imports[12])
#define DispatchMessageW ((U(*)(Msg*))imports[13])
#define SetForegroundWindow ((U(*)(U))imports[14])
#define GetForegroundWindow ((U(*)(void))imports[15])
#define MessageBoxW ((U(*)(U,const W*,const W*,U))imports[16])
#define waveOutOpen ((U(*)(U*,U,WaveFmt*,U,U,U))imports[17])
#define waveOutPrepareHeader ((U(*)(U,Wave*,U))imports[18])
#define waveOutWrite ((U(*)(U,Wave*,U))imports[19])
#define waveOutUnprepareHeader ((U(*)(U,Wave*,U))imports[20])
#define waveOutReset ((U(*)(U))imports[21])
#define waveOutClose ((U(*)(U))imports[22])
#define GetAsyncKeyState ((U(*)(U))imports[23])
#define CreateMutexW ((U(*)(U,U,const W*))imports[24])
#define GetLastError ((U(*)(void))imports[25])
#define CoInitializeEx ((U(*)(U,U))imports[26])
#define CoCreateInstance ((U(*)(const U*,U,U,const U*,U*))imports[27])
#define CoUninitialize ((U(*)(void))imports[28])
typedef struct {B *data;U size,recorded,user;volatile U flags;U loops,next,reserved;} Wave;
typedef struct {W tag,channels;U rate,bytes;W block,bits,extra;} WaveFmt;
typedef struct {U window,id,w,l,time,x,y,extra;} Msg;
static U file,window,factory,wave,start;
static Video video;
#define FRAME_LIMIT (512*1024)
static B frame[FRAME_LIMIT+64]; /* codec lookahead */
static short audio[24][4096];
static Wave queue[24];
static U slot;
static const U clsid[]={0x327abda8,0x11d3072b,0x00007b9d,0x2ef31ef8};
static const U iid[]={0x327abda7,0x11d3072b,0x00007b9d,0x2ef31ef8};
#define Release(p) ((U(*)(U))(*(U**)(p))[2])(p)
#define Draw(p) ((U(*)(U,U,U*,U))(*(U**)(p))[6])
#define FromBuffer(p) ((U(*)(U,B*,U,U,U*))(*(U**)(p))[5])

static U readBytes(B *dst,U n){
    U got=0;
    return ReadFile(file,dst,n,&got,0) && got==n;
}
#include "media_io.h"
static void store32(B *,U);
#include "controls.h"
#include "stats.h"
static unsigned long long dropSamples;
/* Inspect the bitstream as well as both AVI declarations. Only one 8-bit
   baseline frame, with its own Huffman tables and matching dimensions. */
U baseline(const B *p,U n,const Video *v){
    if(n<16 || p[0]!=255 || p[1]!=216 || p[n-2]!=255 || p[n-1]!=217)return 0;
    U sof=0,tables=0;
    for(U i=2;i<=n-4;){
        if(p[i]!=255)return 0;
        U tag=p[i+1],len=((U)p[i+2]<<8)|p[i+3];
        i+=2;
        if(len<2 || len>n-i)return 0;
        if(tag==192){
            if(sof || len!=17 || p[i+2]!=8 || p[i+7]!=3 ||
               (p[i+3]*256u+p[i+4])!=v->height || (p[i+5]*256u+p[i+6])!=v->width)return 0;
            sof=1;
        }else if(tag==196)tables|=1;
        else if(tag==219)tables|=2;
        else if(tag==218)return sof && tables==3 && len==12 && p[i+2]==3 && i+len<n-2;
        else if(tag!=221 && tag!=254 && (tag<224 || tag>239))return 0;
        i+=len;
    }
    return 0;
}
static U png(const B *p,U n){
    /* Only non-interlaced, 8-bit RGB PNG with matching dimensions. */
    return n>=45 && le32(p)==0x474e5089 && le32(p+4)==0x0a1a0a0d &&
        le32(p+8)==0x0d000000 && le32(p+12)==ID('I','H','D','R') &&
        !le16(p+16) && p[18]*256u+p[19]==video.width &&
        !le16(p+20) && p[22]*256u+p[23]==video.height &&
        p[24]==8 && p[25]==2 && !p[26] && !p[27] && !p[28] &&
        !le32(p+n-12) && le32(p+n-8)==ID('I','E','N','D');
}
static void store32(B *p,U x){
    p[0]=x;p[1]=x>>8;p[2]=x>>16;p[3]=x>>24;
}
#include "display.h"
static U draw(B *image,U bytes){
    if(video.codec==MPG1){
        /* Reuse the CE bitmap renderer. The reference frames remain in YCbCr. */
        U row=(video.width*3+3)&~3u;
        bytes=54+video.height*row;
        image[0]='B';image[1]='M';store32(image+2,bytes);
        store32(image+10,54);store32(image+14,40);
        store32(image+18,video.width);store32(image+22,video.height);
        image[26]=1;image[28]=24;store32(image+34,bytes-54);
        mpeg_bgr(image+bytes-row,row);
    }
    U w=800,h=480;
    if(video.width*h>video.height*w)h=w*video.height/video.width;
    else w=h*video.width/video.height;
    U rect[]={400-w/2,240-h/2,400+(w+1)/2,240+(h+1)/2};
    U dc=GetDC(window);
    if(!dc)return 0;
    int saved=0;
    U clipped=0,ok=0;
    U bottom=ui.visible && rect[3]>320?320:rect[3];
    U top=captionTop(dc,ui.pos,ui.visible,rect);
    U refresh=ui.clear || ui.landing || subs.top!=top || subs.bottom!=bottom;
    if(refresh)surface.partial=0;
    if(surface.bits){
        /* Keep the native transfer itself out of the panel. This avoids
           scaling the bottom third even on drivers that clip after scaling. */
        U destH=h,sourceH=video.height;
        if(top<rect[3]){
            destH=top-rect[1];
            sourceH=(destH*video.height+h/2)/h;
            if(!sourceH)sourceH=1;
        }
        /* An input event may have hidden the panel while waiting for PTS. */
        if(surface.rows<sourceH){surface.partial=0;convertRows(video.height);}
        U sw=video.width;
        if(surface.preview){
            sw/=2;sourceH=(sourceH+1)/2;
        }
        ok=transferSurface(dc,rect,w,destH,sw,sourceH);
        if(ok){stats.dib++;stats.preview+=surface.preview;}
        clipped=ok && ui.visible;
        if(!ok){
            releaseSurface();
            convertFrame(image);
        }
    }
    if(!ok){
        /* The imaging factory scales a whole bitmap. Clip its target DC. */
        saved=(ui.visible || top<bottom)?SaveDC(dc):0;
        clipped=saved && IntersectClipRect(dc,0,0,800,top)>0;
        if(!clipped)refresh=1;
        U img=0;
        if(!FromBuffer(factory)(factory,image,bytes,0,&img) && img){
            ok=!Draw(img)(img,dc,rect,0);
            Release(img);
        }
    }
    if(ui.clear){margins(dc,rect,ui.visible?320:480);ui.clear=0;}
    if(saved)RestoreDC(dc,saved);
    if(ok)paintCaption(dc,rect,top,bottom,refresh);
    ReleaseDC(window,dc);
    if(ui.landing){
        ui.landing=0;ui.lastTouch=GetTickCount();ui.dirty=1;
        if(ui.paused)saveMark(ui.pos);
    }
    if(ok && ui.visible && (!clipped || ui.dirty || ui.pos/1000!=ui.stamp))paintPanel();
    return ok;
}
static U available(void){
    Wave *q=queue+slot;
    U then=GetTickCount()-start;
    if(!q->data)return 1;
    while(!(q->flags&1)){
        if(!active() || (GetTickCount()-start-then>1500 && !(q->flags&1)))return 0;
        Sleep(4);
    }
    if(waveOutUnprepareHeader(wave,q,sizeof(Wave)))return 0;
    q->data=0;
    return 1;
}
static U submit(U bytes){
    if(dropSamples){
        U stride=video.channels*2;
        U count=bytes/stride;
        if(dropSamples>=count){dropSamples-=count;return 1;}
        U skip=(U)dropSamples*stride;
        bytes-=skip;dropSamples=0;
        ((void*(*)(void*,const void*,U))imports[30])(audio[slot],(B*)audio[slot]+skip,bytes);
    }
    Wave *q=queue+slot;
    q->data=(B*)audio[slot];q->size=bytes;q->flags=0;
    for(U i=0;i<bytes/2;i+=61){
        int sample=audio[slot][i];
        U level=sample<0?-sample:sample;
        if(level>stats.peak)stats.peak=level;
    }
    stats.writeError=waveOutPrepareHeader(wave,q,sizeof(Wave));
    if(stats.writeError){q->data=0;return 0;}
    stats.writeError=waveOutWrite(wave,q,sizeof(Wave));
    if(stats.writeError)return 0;
    stats.buffers++;stats.bytes+=bytes;
    slot=(slot+1)%24;
    return 1;
}
/* Keep the next MPEG frame's header and side information for Layer III. */
static B packets[2][2056];
static U pending,bank;
static U compressedAudio(U bytes){
    if(bytes>2048 || (bytes && bytes<8))return 0;
    B *next=packets[bank^1],*current=packets[bank];
    if(bytes && !readBytes(next,bytes))return 0;
    if(pending){
        for(U i=0;i<8;i++)current[pending+i]=bytes?next[i]:0;
        if(!available() || !audio_mpeg(current,pending,video.audio,video.hz,
                                     video.channels,audio[slot]) ||
           !submit(1152*2*video.channels))return 0;
    }
    bank^=1;pending=bytes;
    return 1;
}
static short expand(U sample){
    if(video.audio==1)return (int)sample*256-32768;
    if(video.audio==6){
        U code=sample^0x55,segment=(code>>4)&7;
        int value=((code&15)<<4)+8;
        if(segment)value=(value+256)<<(segment-1);
        return (code&128)?value:-value;
    }
    U code=sample^255;
    int value=(((code&15)*8+132)<<((code>>4)&7))-132;
    return (code&128)?-value:value;
}
static U sound(U bytes){
    if(!wave)return 0;
    if(!bytes)return 1; /* AVI timing placeholder */
    if(video.audio==MP2 || video.audio==MP3)return compressedAudio(bytes);
    if(bytes%(video.channels*(video.bits/8)))return 0;
    while(bytes){
        U cap=video.bits==16?8192:4096;
        U size=bytes>cap?cap:bytes;
        B *raw=(B*)audio[slot];
        if(!available() || !readBytes(raw,size))return 0;
        if(video.bits==8){
            for(U i=size;i;i--)audio[slot][i-1]=expand(raw[i-1]);
        }
        if(!submit(video.bits==8?size*2:size))return 0;
        bytes-=size;
    }
    return 1;
}
#include "mp4.h"
#include "mkv.h"
#ifdef BUNDLED_MP4
/* AVI timestamps follow presentation order. Drain delayed B pictures at EOF. */
static int aviPictures(U size,U *ms,U *us,U *pictures){
    if(!ff_send(0,frame,size,*ms))return 0;
    for(;;){
        Ticks pts;
        int result=ff_video(&pts,video.width,video.height);
        if(!result)return 1;
        if(result<0 || ++*pictures>video.frames)return 0;
        if(*ms>=ui.base || *pictures==video.frames){
            if(ui.landing)start=GetTickCount()-ui.base;
            if(ui.landing || GetTickCount()-start<*ms+100){
                convertFrame(bitmap);
                while(!(ui.paused && ui.landing) && GetTickCount()-start<*ms){
                    if(!active())return -1;
                    Sleep(3);
                }
                ui.pos=*ms;
                if(!draw(bitmap,le32(bitmap+2)))return 0;
            }
        }
        *us+=video.usec;*ms+=*us/1000;*us%=1000;
    }
}
#endif
/* Classic RIFF idx1, offsets relative to the 'movi' FourCC. A missing
   index, an unknown layout or a dependent frame falls back to preroll. */
static void aviAnchor(U *pos,U *frameNo,U *ms,U *us){
    if(!ui.base || video.audio==MP2 || video.audio==MP3)return;
    U at=video.end+(video.end&1),bytes=ui.bytes;
    B h[12];
    if(at>=bytes || bytes-at<8 || !seek(at) || !readBytes(h,8) ||
       le32(h)!=ID('i','d','x','1'))return;
    U left=le32(h+4);
    if((left&15) || left>bytes-at-8)return;
    U best=0,bestFrame=0,bestSize=0,number=0;
    unsigned long long audioCount=0,bestAudio=0;
    U wanted=(U)((unsigned long long)ui.base*1000/video.usec);
    while(left && number<=wanted){
        U n=left>65536?65536:left;
        if(!active() || !readBytes(frame,n))return;
        left-=n;
        for(U j=0;j<n && number<=wanted;j+=16){
            const B *row=frame+j;
            U tag=le32(row),size=le32(row+12),offset=le32(row+8);
            if(tag==ID('0','1','w','b')){
                if(!video.channels || !video.bits)return;
                U stride=video.channels*(video.bits/8);
                if(size%stride)return;
                audioCount+=size/stride;
            }else if(tag==ID('0','0','d','c') || tag==ID('0','0','d','b')){
                if(offset<4 || offset-4>=video.end-video.start)return;
                if((le32(row+4)&16) && size>=4 && audioCount<=dropSamples){
                    best=video.start+(offset-4);bestFrame=number;bestSize=size;bestAudio=audioCount;
                }
                number++;
            }else return;
        }
    }
    if(!best || bestFrame>=video.frames || video.end-best<12 ||
       !seek(best) || !readBytes(h,12) || le32(h+4)!=bestSize ||
       (le32(h)!=ID('0','0','d','c') && le32(h)!=ID('0','0','d','b')))return;
    if(mpeg4Avi(video.codec) && le32(h+8)!=ID(0,0,1,0xb0))return;
    if(video.codec==MPG1 && le32(h+8)!=ID(0,0,1,0xb3))return;
    *pos=best;*frameNo=bestFrame;
    unsigned long long time=(unsigned long long)bestFrame*video.usec;
    *ms=(U)(time/1000);*us=(U)(time%1000);
    dropSamples-=bestAudio;
}
static U play(void){
    U pos=video.start,ms=0,us=0,frames=0;
#ifdef BUNDLED_MP4
    U pictures=0;
#endif
    dropSamples=(unsigned long long)ui.base*video.hz/1000;
    aviAnchor(&pos,&frames,&ms,&us);
    pictures=frames;
    if(ui.quit || ui.jump)return 1;
    if(!seek(pos))return 0;
    start=GetTickCount()-ui.base;
    while(pos<video.end){
        B h[8];
        if(!active())return 1;
        if(video.end-pos<8 || !readBytes(h,8))return 0;
        U step=chunk(h,video.end-pos),size=le32(h+4),tag=le32(h);
        if(!step)return 0;
        pos+=step;
        if(tag==ID('0','0','d','c') || tag==ID('0','0','d','b')){
            if(++frames>video.frames || size>FRAME_LIMIT)return 0;
#ifdef BUNDLED_MP4
            if(mpeg4Avi(video.codec)){
                if(size){
                    if(!readBytes(frame,size))return 0;
                    int r=aviPictures(size,&ms,&us,&pictures);
                    if(r<=0)return r<0;
                }
                if((size&1) && !readBytes(h,1))return 0;
                continue;
            }
#endif
            if(ms<ui.base && frames<video.frames && video.codec!=MPG1){
                us+=video.usec;ms+=us/1000;us%=1000;
                if(!seek(pos))return 0;
                continue;
            }
            B *image=frame;
            if(size){
                if(!readBytes(frame,size))return 0;
                if(video.codec==MJPG && !baseline(frame,size,&video))return 0;
                if(video.codec==MPNG && !png(frame,size))return 0;
                if(video.codec==MPG1 && !video_mpeg1(frame,size,video.width,video.height,&image))return 0;
            }else if(frames==1)return 0;
            if(ms<ui.base && frames<video.frames){
                us+=video.usec;ms+=us/1000;us%=1000;
                if((size&1) && !readBytes(h,1))return 0;
                continue;
            }
            if(ui.landing)start=GetTickCount()-ui.base;
            while(!(ui.paused && ui.landing) && GetTickCount()-start<ms){
                if(!active())return 1;
                Sleep(3);
            }
            if(size && (ui.landing || GetTickCount()-start<ms+100)){
                ui.pos=ms;
                if(!draw(image,size))return 0;
            }
            us+=video.usec;ms+=us/1000;us%=1000;
        }else if(tag==ID('0','1','w','b')){
            if(!sound(size))return 0;
        }else if(tag==ID('J','U','N','K')){
            if(!seek(pos))return 0;
            continue;
        }else return 0;
        if((size&1) && !readBytes(h,1))return 0;
    }
#ifdef BUNDLED_MP4
    if(mpeg4Avi(video.codec)){
        int r=aviPictures(0,&ms,&us,&pictures);
        if(r<=0)return r<0;
        if(!pictures)return 0;
    }
#endif
    if(pending && !compressedAudio(0))return 0;
    while(GetTickCount()-start<ms && active())Sleep(5);
    if(wave){
        U then=GetTickCount();
        Wave *last=queue+((slot+23)%24);
        while(last->data && !(last->flags&1) && active() && GetTickCount()-then<1500)Sleep(4);
    }
    return frames==video.frames;
}
static U openWave(void){
    if(!video.hz)return 1;
    WaveFmt fmt={1,video.channels,video.hz,video.hz*2*video.channels,video.channels*2,16,0};
    /* Match the primary PCM output used by MediaNav. Other CE devices
       may only accept this format through the wave mapper. */
    stats.device=0;
    stats.openError=waveOutOpen(&wave,0,&fmt,0,0,0);
    if(!stats.openError)return 1;
    wave=0;stats.device=~0u;
    if(!waveOutOpen(&wave,~0u,&fmt,0,0,0))return 1;
    wave=0;return 0;
}
int entry(void){
    const W *path=(const W*)GetCommandLineW();
    if(!path || !validPath(path,0))return 1;
    U lock=CreateMutexW(0,0,L"SnurkPlayer.WinCE.MIPS");
    if(!lock)return 1;
    if(GetLastError()==183){CloseHandle(lock);return 1;}
    stats.tick=GetTickCount();
    U ok=0,com=0,high=0,mp4=mp4Path(path),mkv=mkvPath(path),native=0;
    const W *error=mkv?L"Unsupported or incomplete MKV. Try H.264 with AAC-LC or MP3.":mp4?L"Unsupported or incomplete MP4. Use a local AVC or MPEG-4 video.":
                       L"Cannot play this AVI. Try Motion JPEG, PNG or MPEG-1 (I/P) with PCM, G.711, MP2 or MP3 audio.";
    file=CreateFileW(path,0x80000000u,1,0,3,0x80,0);
    if(file==~0u)goto done;
    ((void(*)(U))imports[58])(0);
    U total=GetFileSize(file,&high),n=!high && total<PREFIX?total:PREFIX;
    if((total==~0u && GetLastError()) || high>=256 || (high && !mp4 && !mkv))goto done;
    fileBytes=((Offset)high<<32)|total;
    if(mkv){
        if(!mkvHeader() || !mkvOpen()){ff_close();goto done;}
        native=1;
    }else if(mp4){
        const B *prefix=windowAt(0,n);
        if(!prefix || !mp4Signature(prefix,n) || !mp4Movie(fileBytes))goto done;
        error=L"Cannot initialize MP4 playback.";
#ifdef BUNDLED_MP4
        native=bundledOpen();
        if(!native){ff_close();video.hz=0;}
#endif
    }else if(!readBytes(frame,n) || !inspect(frame,n,total,&video))goto done;
#ifdef BUNDLED_MP4
    if(!mp4 && !mkv && mpeg4Avi(video.codec)){
        error=L"Unable to play this MPEG-4 AVI. Try a single video stream with MP3 or PCM audio.";
        if(!ff_open(0,"mpeg4",0,0) || !prepareBitmap())goto done;
    }
#endif
    if((int)CoInitializeEx(0,0)<0)goto done;
    com=1;
    if((!mp4 || native) && (CoCreateInstance(clsid,0,1,iid,&factory) || !factory))goto done;
    if(!openWave()){error=L"Cannot open the audio output.";goto done;}
    /* A foreground popup yields to the native camera, calls and other apps. */
    window=CreateWindowExW(0,L"STATIC",L"",0x90000104u,0,0,800,480,0,0,0,0);
    if(window){
        SetForegroundWindow(window);
        if(mp4 && !native){
            ok=playMP4(path,&error);
            goto done;
        }
        unsigned long long length=native?duration:(unsigned long long)video.frames*video.usec/1000;
        if(!length || length>86400000)goto done;
        if(native || mpeg4Avi(video.codec))initSurface();
        loadSubs(path);
        controlsInit(path,total,(U)length);
        if(ui.asking && !active()){ok=1;goto done;}
        if(native)error=L"Cannot decode this video. Try H.264 at 400x240 with AAC-LC or MP3 audio.";
        for(;;){
            ui.jump=0;
            ui.base=ui.target;ui.landing=1;
            if(ui.visible){ui.dirty=1;paintPanel();}
            ok=native?bundledPlay():play();
            if(ui.quit || (!ok && detached())){ui.quit=1;ok=1;break;}
            if(!ui.jump)break;
            if(wave){
                if(waveOutReset(wave)){ok=0;break;}
                for(U i=0;i<24;i++)if(queue[i].data){
                    if(waveOutUnprepareHeader(wave,queue+i,sizeof(Wave))){ok=0;goto done;}
                    queue[i].data=0;
                }
                slot=0;
                if(ui.change){
                    if(waveOutClose(wave)){ok=0;break;}
                    wave=0;
                }else if(ui.paused?waveOutPause(wave):(ui.holding && waveOutRestart(wave))){
                    ok=0;break;
                }
            }
            ui.holding=ui.paused;
            if(native || mpeg4Avi(video.codec)){
                ff_close();
                if(native?!(mkv?mkvOpen():bundledOpen()):!ff_open(0,"mpeg4",0,0)){ok=0;break;}
            }
            if(ui.change){
                ui.change=0;
                if(!openWave() || (ui.paused && waveOutPause(wave))){ok=0;break;}
            }
            if(!native){reset_avi();pending=bank=0;}
        }
        if(ok && !ui.quit)saveMark(0);
        else if(!ui.landing && !ui.asking)saveMark(ui.pos);
    }
done:
    if(ui.drag)ReleaseCapture();
    releaseSurface();
    dropPanel();
    freeSubs();
    if(subs.font)DeleteObject(subs.font);
#ifdef BUNDLED_MP4
    if(native || mpeg4Avi(video.codec))ff_close();
#endif
    if(wave){
        waveOutReset(wave);
        for(U i=0;i<24;i++)if(queue[i].data)waveOutUnprepareHeader(wave,queue+i,sizeof(Wave));
        waveOutClose(wave);
    }
    if(window)DestroyWindow(window);
    if(factory)Release(factory);
    if(com)CoUninitialize();
    if(file!=~0u)CloseHandle(file);
    reportPlayback(ok);
    if(!ok)MessageBoxW(0,error,L"SnurkPlayer",0x10);
    CloseHandle(lock);
    return !ok;
}
