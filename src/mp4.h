/* ISO BMFF preflight and track discovery for a self-contained movie. */
typedef struct {const B *p;U size;} Box;
static U be32(const B *p){
    return (U)p[0]<<24 | (U)p[1]<<16 | (U)p[2]<<8 | p[3];
}
static U takeBox(Box *rest,U *type,Box *body){
    if(rest->size<8)return 0;
    U len=be32(rest->p);
    if(len<8 || len>rest->size)return 0;
    *type=le32(rest->p+4);
    body->p=rest->p+8;body->size=len-8;
    rest->p+=len;rest->size-=len;
    return 1;
}
static U child(Box parent,U wanted,Box *result){
    U type,found=0;
    Box b;
    while(parent.size){
        if(!takeBox(&parent,&type,&b))return 0;
        if(type==wanted){
            if(found)return 0;
            *result=b;found=1;
        }
    }
    return found;
}
static U singleEntry(Box table,U *type,Box *entry){
    if(table.size<8 || be32(table.p) || be32(table.p+4)!=1)return 0;
    table.p+=8;table.size-=8;
    return takeBox(&table,type,entry) && !table.size;
}
#ifdef BUNDLED_MP4
#include "bundled/movie.h"
#endif
static U mp4Track(Box track,U *seen){
    Box media,info,refs,table,desc,entry;
    U type;
    if(!child(track,ID('m','d','i','a'),&media) ||
       !child(media,ID('m','i','n','f'),&info) ||
       !child(info,ID('d','i','n','f'),&refs) ||
       !child(refs,ID('d','r','e','f'),&table) ||
       !singleEntry(table,&type,&entry) || type!=ID('u','r','l',' ') ||
       entry.size!=4 || be32(entry.p)!=1)return 0;
    if(!child(info,ID('s','t','b','l'),&table) ||
       !child(table,ID('s','t','s','d'),&desc) ||
       !singleEntry(desc,&type,&entry) || entry.size<8 ||
       entry.p[6] || entry.p[7]!=1)return 0;
    U bit;
    if(type==ID('a','v','c','1') || type==ID('a','v','c','3') ||
       type==ID('m','p','4','v')){
        if(entry.size<78)return 0;
        bit=1;
    }else if((type==ID('m','p','4','a') || type==ID('f','L','a','C')) && entry.size>=28)bit=2;
    else {
        /* Ignore timed text and unsupported alternative soundtracks. */
        Box handler;
        if(!child(media,ID('h','d','l','r'),&handler) || handler.size<12)return 0;
        U role=le32(handler.p+8);
        if(role==ID('s','o','u','n')){*seen|=2;return 1;}
        return role==ID('s','u','b','t') || role==ID('t','e','x','t') || role==ID('s','b','t','l');
    }
    if(bit==1 && (*seen&bit))return 0;
#ifdef BUNDLED_MP4
    rememberTrack(bit-1,track,media,table,type,entry);
    if(bit==2){
        if(audioCount<MAX_AUDIO && openAudio(tracks+1,1)){
            Box mdhd;
            if(child(media,ID('m','d','h','d'),&mdhd) && mdhd.size>=22 && !be32(mdhd.p)){
                U code=mdhd.p[20]*256+mdhd.p[21];
                for(U k=0;k<3;k++){
                    U c=(code>>(10-5*k))&31;
                    languages[audioCount][k]=c && c<=26?(char)('A'+c-1):'?';
                }
            }
            choices[audioCount++]=tracks[1];
        }
        video.hz=video.channels=0;
    }
#endif
    *seen|=bit;
    return 1;
}
static U mp4Movie(Offset total){
    Offset index=0,pos=0;
    U bytes=0,data=0,seen=0;
    for(U count=0;pos<total;count++){
        B h[8];
        if(count>=256 || total-pos<8 || !readAt(pos,h,8))return 0;
        U type=le32(h+4),header=8;
        Offset len=be32(h);
        if(len==1){
            if(total-pos<16 || !readAt(pos+8,h,8))return 0;
            len=big(h,8);header=16;
        }
        if(!len)len=total-pos;
        if(len<header || len>total-pos || type==ID('m','o','o','f'))return 0;
        if(type==ID('m','o','o','v')){
            if(index || len>8*1024*1024)return 0;
            index=pos+header;bytes=(U)(len-header);
        }
        if(type==ID('m','d','a','t') && len>header)data=1;
#ifdef BUNDLED_MP4
        if(type==ID('m','d','a','t')){
            if(mediaStart)multipleMedia=1;
            mediaStart=pos+header;mediaEnd=pos+len;
        }
#endif
        pos+=len;
    }
    if(!bytes || !data)return 0;
    /* One file per process. The movie index is released on process exit. */
    B *p=((B*(*)(U))imports[32])(bytes);
    if(!p || !readAt(index,p,bytes))return 0;
    Box movie={p,bytes},b;
    while(movie.size){
        U type;
        if(!takeBox(&movie,&type,&b) || type==ID('m','v','e','x'))return 0;
        if(type==ID('t','r','a','k') && !mp4Track(b,&seen))return 0;
    }
    return (seen&1) && (!(seen&2) || audioCount);
}

/* CE quartz.dll uses the COM interfaces also used by MgrUSB. All filters
   must already be installed on the unit. No DLLs are loaded from the USB. */
static const U graphClass[]={0xe436ebb3,0x11ce524f,0x2000539f,0x70a70baf};
#define DSHOW(id) {0x56a86800u+(id),0x11ce0ad4,0x20003ab0,0x70a70baf}
static const U builderID[]=DSHOW(0xa9),controlID[]=DSHOW(0xb1),
               eventsID[]=DSHOW(0xc0),windowID[]=DSHOW(0xb4),basicID[]=DSHOW(0xb5);
#define Method(p,slot) ((*(U**)(p))[slot])
#define Query(p,id,out) ((int(*)(U,const U*,U*))Method(p,0))(p,id,out)
#define Set(p,slot,val) ((int(*)(U,U))Method(p,slot))(p,val)
#define Control(p,slot) ((int(*)(U))Method(p,slot))(p)
static U playMP4(const W *path,const W **error){
    U graph=0,control=0,events=0,view=0,basic=0,ok=0,owned=0,running=0;
    *error=L"Cannot start Windows CE DirectShow.";
    if(CoCreateInstance(graphClass,0,1,builderID,&graph) || !graph)return 0;
    /* Only S_OK. A partial success can mean silent video or audio alone. */
    U result=((U(*)(U,const W*,U))Method(graph,13))(graph,path,0);
    if(result){
        if(result==0x40258)*error=L"Cannot play the MP4 audio track. Check the audio decoder (e.g. AAC).";
        else if(result==0x40257)*error=L"Cannot play the MP4 video track. Check the video decoder (e.g. H.264).";
        else if(result==0x40242)*error=L"DirectShow could only open part of the MP4. Check the installed decoders.";
        else *error=L"Cannot open this MP4. Check for an installed MP4 splitter and compatible video and audio decoders.";
        goto end;
    }
    *error=L"DirectShow cannot display the MP4 video window.";
    if(Query(graph,controlID,&control) || Query(graph,eventsID,&events) ||
       Query(graph,windowID,&view) || Query(graph,basicID,&basic))goto end;
    U width=0,height=0,w=800,h=480;
    if(((int(*)(U,U*,U*))Method(basic,34))(basic,&width,&height) ||
       !width || width>8192 || !height || height>8192)goto end;
    if(width*h>height*w)h=w*height/width;
    else w=h*width/height;
    if(!w || !h || Set(view,29,window)<0)goto end;
    owned=1;
    if(Set(view,9,0x46000000)<0 || Set(view,31,window)<0 ||
       ((int(*)(U,U,U,U,U))Method(view,39))(view,(800-w)/2,(480-h)/2,w,h)<0 ||
       Set(view,19,~0u)<0)goto end;
    SetForegroundWindow(window);
    *error=L"MP4 playback failed. Check the USB drive and the installed decoders.";
    if(Control(control,7)<0)goto end;
    running=1;
    while(active()){
        U code,a,b;
        int hr=((int(*)(U,U*,U*,U*,U))Method(events,8))(events,&code,&a,&b,0);
        if((U)hr==0x80004004u){Sleep(15);continue;} /* E_ABORT, empty queue */
        if(hr)goto end;
        ((int(*)(U,U,U,U))Method(events,12))(events,code,a,b);
        if(code==1 || code==2){ok=code==2 || (int)a>=0;goto end;}
        if(code==3 || code==6 || code==7 || code==0x45)goto end; /* abort or stream error */
    }
    ok=1;
end:
    if(running)Control(control,9);
    if(owned){Set(view,19,0);Set(view,31,0);Set(view,29,0);}
    if(basic)Release(basic);
    if(view)Release(view);
    if(events)Release(events);
    if(control)Release(control);
    Release(graph);
    return ok;
}
