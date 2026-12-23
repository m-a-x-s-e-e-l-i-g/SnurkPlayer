/* Local, seekable Matroska files. Bounds are always relative to the parent
   element. Skip large payloads by offset, never allocate by Segment size. */
#define SEGMENT 0x18538067
#define CLUSTER 0x1f43b675
typedef struct {U id;Offset at,end;} Element;
static U vintWidth(U b){
    if(!b)return 0;
    U n=1;
    while(!(b&128)){n++;b<<=1;}
    return n;
}
static U element(Offset *cursor,Offset end,Element *e){
    Offset left=end-*cursor;
    if(*cursor>=end || left<2)return 0;
    const B *p=windowAt(*cursor,left<12?(U)left:12);
    if(!p)return 0;
    U a=vintWidth(*p);
    if(!a || a>4 || a>=left)return 0;
    U b=vintWidth(p[a]);
    if(!b || a+b>left)return 0;
    e->id=(U)big(p,a);
    e->at=*cursor+a+b;
    Offset mask=(1ULL<<(7*b))-1,n=big(p+a,b)&mask;
    if(n==mask){
        if(e->id!=SEGMENT)return 0;
        n=end-e->at;
    }
    if(n>end-e->at)return 0;
    *cursor=e->end=e->at+n;
    return 1;
}
static U integer(Element e,U *out){
    U n=(U)(e.end-e.at);
    if(!n || e.end-e.at>8)return 0;
    const B *p=windowAt(e.at,n);
    if(!p || big(p,n)>0xffffffffu)return 0;
    *out=(U)big(p,n);
    return 1;
}
/* Read positive IEEE-754 fields without pulling floating point into the
   demuxer. Retain up to 48 integer bits for nanosecond time bases. */
static Offset number(Element e){
    if(e.end-e.at!=4 && e.end-e.at!=8)return 0;
    U n=(U)(e.end-e.at),bits=n==4?23:52;
    const B *p=windowAt(e.at,n);
    if(!p)return 0;
    Offset v=big(p,n),one=1ULL<<bits;
    int exponent=(int)(v>>bits)-(n==4?127:1023);
    if(exponent<0 || exponent>47)return 0;
    v=one|(v&(one-1));
    return exponent>(int)bits?v<<(exponent-bits):v>>(bits-exponent);
}
static U equals(const B *p,U n,const char *name){
    for(U i=0;i<n;i++)if(!name[i] || p[i]!=name[i])return 0;
    return !name[n];
}
typedef struct {
    U id,hz,channels,width,height;
    Element extra;
    const char *codec;
    char lang[4];
} Stream;
static Stream picture,soundtracks[MAX_AUDIO];
static Offset firstCluster,segmentStart,segmentEnd;
static U tickNs=1000000,hasDefault,hasAudio;
static U mkvTrack(Element entry){
    Stream s={0};
    U kind=0,enabled=1,preferred=1;
    Element codec={0},settings={0},e;
    for(Offset at=entry.at;at<entry.end;){
        if(!element(&at,entry.end,&e))return 0;
        switch(e.id){
        case 0xd7:if(!integer(e,&s.id))return 0;break;
        case 0x83:if(!integer(e,&kind))return 0;break;
        case 0x88:if(!integer(e,&preferred))return 0;break;
        case 0xb9:if(!integer(e,&enabled))return 0;break;
        case 0x86:codec=e;break;
        case 0x63a2:s.extra=e;break;
        case 0x6d80:return 1; /* no ContentEncodings */
        case 0xe0:case 0xe1:settings=e;break;
        case 0x22b59c:
            if(e.end-e.at==3){
                const B *p=windowAt(e.at,3);
                if(!p)return 0;
                for(U k=0;k<3;k++){
                    U c=p[k]|32;
                    s.lang[k]=c>='a' && c<='z'?c-32:'?';
                }
            }
        }
    }
    if(!enabled || !s.id || (kind!=1 && kind!=2))return 1;
    if(kind==2)hasAudio=1;
    if(!codec.at || codec.end-codec.at>64 || s.extra.end-s.extra.at>65536)return 1;
    s.channels=1;s.hz=8000;
    for(Offset at=settings.at;at<settings.end;){
        if(!element(&at,settings.end,&e))return 0;
        switch(e.id){
        case 0xb0:if(!integer(e,&s.width))return 0;break;
        case 0xba:if(!integer(e,&s.height))return 0;break;
        case 0xb5:{Offset hz=number(e);s.hz=hz<=48000?(U)hz:0;break;}
        case 0x9f:if(!integer(e,&s.channels))return 0;break;
        }
    }
    U n=(U)(codec.end-codec.at),bytes=(U)(s.extra.end-s.extra.at);
    const B *p=windowAt(codec.at,n);
    if(!p)return 0;
    if(kind==1){
        if(picture.id)return 1;
        if(equals(p,n,"V_MPEG4/ISO/AVC") && bytes>=7)s.codec="h264";
        else if(equals(p,n,"V_MPEG4/ISO/ASP") || equals(p,n,"V_MPEG4/ISO/SP"))s.codec="mpeg4";
        else if(equals(p,n,"V_MPEG2"))s.codec="mpeg2video";
        else return 1;
        picture=s;
    }else if(audioCount<MAX_AUDIO){
        if(equals(p,n,"A_AAC")){
            if(bytes<2 || !(p=windowAt(s.extra.at,2)) || p[0]>>3!=2 || (p[1]&7))return 1;
            s.codec="aac_fixed";
        }else if(equals(p,n,"A_MPEG/L3"))s.codec="mp3";
        else if(equals(p,n,"A_FLAC")){
            if(bytes<42 || !(p=windowAt(s.extra.at,8)) || !equals(p,4,"fLaC") ||
               (be32(p+4)&0x7fffffff)!=34)return 1;
            s.extra.at+=8;s.extra.end=s.extra.at+34;s.codec="flac";
        }else return 1;
        if(!s.channels || s.channels>2 || s.hz<8000 || s.hz>48000)return 1;
        if(preferred && !hasDefault){audioIndex=audioCount;hasDefault=1;}
        for(U k=0;k<3;k++)languages[audioCount][k]=s.lang[k];
        soundtracks[audioCount++]=s;
    }
    return 1;
}
/* SeekHead and Cues are optional. Read them only for a seek. A missing
   index leaves the cluster scan available. All positions are Segment-relative. */
#define CUES 0x1c53bb6b
static Element seekHead,cueTable;
static Offset relative(Element e){
    if(e.end<=e.at || e.end-e.at>8)return 0;
    U n=(U)(e.end-e.at);
    const B *p=windowAt(e.at,n);
    if(!p)return 0;
    Offset delta=big(p,n);
    return delta<segmentEnd-segmentStart?segmentStart+delta:0;
}
static U findCues(void){
    if(cueTable.at)return 1;
    if(seekHead.end-seekHead.at>65536)return 0;
    for(Offset at=seekHead.at;at<seekHead.end;){
        Element e,b;
        if(!element(&at,seekHead.end,&e))return 0;
        if(e.id!=0x4dbb)continue;
        U id=0;
        Offset pos=0;
        for(Offset k=e.at;k<e.end;){
            if(!element(&k,e.end,&b))return 0;
            if(b.id==0x53ab && !integer(b,&id))return 0;
            if(b.id==0x53ac)pos=relative(b);
        }
        if(id==CUES && pos && element(&pos,segmentEnd,&b) && b.id==CUES){
            cueTable=b;
            return 1;
        }
    }
    return 0;
}
static Offset cueBefore(U ms){
    Offset best=firstCluster;
    if(!findCues() || cueTable.end-cueTable.at>8*1024*1024)return best;
    U count=0;
    for(Offset at=cueTable.at;at<cueTable.end;){
        if(!(count++&255) && !active())break;
        Element e,b,d;
        if(!element(&at,cueTable.end,&e))break;
        if(e.id!=0xbb)continue;
        U time=~0u;
        Offset cluster=0;
        for(Offset i=e.at;i<e.end;){
            if(!element(&i,e.end,&b))return best;
            if(b.id==0xb3 && !integer(b,&time))return best;
            if(b.id!=0xb7)continue;
            U track=0;
            Offset pos=0;
            for(Offset j=b.at;j<b.end;){
                if(!element(&j,b.end,&d))return best;
                if(d.id==0xf7 && !integer(d,&track))return best;
                if(d.id==0xf1)pos=relative(d);
            }
            if(track==picture.id)cluster=pos;
        }
        if((Offset)time*tickNs>(Offset)ms*1000000)break;
        if(cluster>=firstCluster)best=cluster;
    }
    Offset probe=best;
    Element e;
    return element(&probe,segmentEnd,&e) && e.id==CLUSTER?best:firstCluster;
}
static U mkvHeader(void){
    Offset at=0,length=0;
    Element e,b;
    if(!element(&at,fileBytes,&e) || e.id!=0x1a45dfa3)return 0;
    U type=0;
    for(Offset j=e.at;j<e.end;){
        if(!element(&j,e.end,&b))return 0;
        if(b.id==0x4282 && b.end-b.at==8){
            const B *p=windowAt(b.at,8);
            type=p && equals(p,8,"matroska");
        }
    }
    if(!type || !element(&at,fileBytes,&e) || e.id!=SEGMENT)return 0;
    at=segmentStart=e.at;segmentEnd=e.end;
    for(U count=0;at<segmentEnd && count<4096;count++){
        Offset here=at;
        if(!element(&at,segmentEnd,&e))return 0;
        if(e.id==0x114d9b74)seekHead=e;
        if(e.id==CUES)cueTable=e;
        if(e.id==CLUSTER){firstCluster=here;break;}
        if(e.id!=0x1549a966 && e.id!=0x1654ae6b)continue;
        if(e.end-e.at>8*1024*1024)return 0;
        for(Offset j=e.at;j<e.end;){
            if(!element(&j,e.end,&b))return 0;
            if(e.id==0x1654ae6b){
                if(b.id==0xae && !mkvTrack(b))return 0;
            }else if(b.id==0x4489)length=number(b);
            else if(b.id==0x2ad7b1 && !integer(b,&tickNs))return 0;
        }
    }
    if(!firstCluster || !picture.id || (hasAudio && !audioCount) || !tickNs ||
       !length || length>86400000000000ULL/tickNs)return 0;
    duration=(U)(length*tickNs/1000000);
    scale=1000;matroska=1;
    srcWidth=picture.width;srcHeight=picture.height;
    return duration && fitScreen();
}
static U openStream(Stream *s,U audioStream){
    U bytes=(U)(s->extra.end-s->extra.at);
    return (!bytes || readAt(s->extra.at,frame,bytes)) && ff_open(audioStream,s->codec,frame,bytes);
}
static U mkvOpen(void){
    if(!openStream(&picture,0))return 0;
    if(audioCount){
        Stream *s=soundtracks+audioIndex;
        video.hz=s->hz;video.channels=s->channels;
        if(!openStream(s,1))return 0;
    }
    return bitmap || prepareBitmap();
}

/* Separate stream cursors let the wave driver queue ahead of video without
   keeping a second copy of interleaved packets. */
typedef struct {
    Offset next,at,end,data;
    U time,parts,part,sizes[256],ms;
} Cursor;
static Cursor cursors[2];
static U splitBlock(Cursor *c,Offset at,Offset end,U lace){
    c->part=0;c->parts=1;
    U sum=0;
    if(lace){
        const B *p=windowAt(at++,1);
        if(!p || at>=end || !*p)return 0;
        c->parts=*p+1;
        for(U i=0;i<c->parts-1;i++){
            U size=0;
            if(lace==2){ /* equal-sized frames */
                if((end-at)%c->parts)return 0;
                size=(U)((end-at)/c->parts);
            }else if(lace==1){ /* Xiph */
                do{
                    if(at>=end || !(p=windowAt(at++,1)))return 0;
                    size+=*p;
                }while(*p==255 && size<=FRAME_LIMIT);
            }else{ /* first size unsigned, subsequent sizes signed deltas */
                if(at>=end || !(p=windowAt(at,end-at<4?(U)(end-at):4)))return 0;
                U n=vintWidth(*p);
                if(!n || n>4 || n>end-at)return 0;
                U mask=(1u<<(7*n))-1;
                size=(U)big(p,n)&mask;
                if(i)size+=c->sizes[i-1]-(mask>>1);
                at+=n;
            }
            if(!size || size>FRAME_LIMIT)return 0;
            c->sizes[i]=size;sum+=size;
        }
    }
    if(end-at<=sum || end-at-sum>FRAME_LIMIT)return 0;
    c->sizes[c->parts-1]=(U)(end-at-sum);
    c->data=at;
    return 1;
}
static int block(Cursor *c,U id,U audioStream,U *key){
    Element e;
    for(U count=0;;count++){
        if(count && !(count&255) && !active())return -1;
        if(c->at==c->end){
            if(c->next==segmentEnd)return 0;
            if(!element(&c->next,segmentEnd,&e))return -1;
            if(e.id==CLUSTER){c->at=e.at;c->end=e.end;c->time=~0u;}
            continue;
        }
        if(!element(&c->at,c->end,&e))return -1;
        if(e.id==0xe7){
            if(!integer(e,&c->time))return -1;
            continue;
        }
        U group=e.id==0xa0;
        *key=1;
        if(group){
            Offset j=e.at,end=e.end;
            e.at=0;
            while(j<end){
                Element b;
                if(!element(&j,end,&b))return -1;
                if(b.id==0xa1)e=b;
                if(b.id==0xfb)*key=0;
            }
            if(!e.at)return -1;
        }else if(e.id!=0xa3)continue;
        if(c->time==~0u || e.end-e.at<5)return -1;
        const B *p=windowAt(e.at,e.end-e.at<7?(U)(e.end-e.at):7);
        if(!p)return -1;
        U n=vintWidth(*p);
        if(!n || n>4 || n+3>=e.end-e.at)return -1;
        if(((U)big(p,n)&((1u<<(7*n))-1))!=id)continue;
        Ticks ticks=(Ticks)c->time+(short)big(p+n,2);
        if(ticks<0 || ticks>86400000000000LL/tickNs)return -1;
        c->ms=(U)(ticks*tickNs/1000000);
        U flags=p[n+2],lace=(flags>>1)&3;
        if(!group)*key=flags&128;
        if((lace && !audioStream) || !splitBlock(c,e.at+n+3,e.end,lace))return -1;
        return 1;
    }
}
/* Keyframe anchor for seeks. Skip whole clusters by size, inspecting only
   their timestamp and first video block. Keep an earlier cluster for audio
   decoder preroll. A file without a usable key falls back to the beginning. */
static U mkvSeek(void){
    Offset videoAt=firstCluster,audioAt=firstCluster;
    if(ui.base){
        Cursor scan={.next=ui.base>600?cueBefore(ui.base-600):firstCluster};
        for(;;){
            if(!active())return 0;
            Offset here=scan.next;
            U key;
            int r=block(&scan,picture.id,0,&key);
            if(r<0)return 0;
            if(!r || scan.ms>ui.base)break;
            if(key)videoAt=here;
            if(scan.ms+600<ui.base)audioAt=here;
            scan.at=scan.end;
        }
    }
    cursors[0]=(Cursor){.next=videoAt};
    cursors[1]=(Cursor){.next=audioAt};
    tracks[1].sample=0;tracks[1].count=!!audioCount;
    skipAudio=silence=lastPacket=maxVideoTime=0;
    if(audioCount){
        U key;
        Cursor *c=cursors+1;
        int r=block(c,soundtracks[audioIndex].id,1,&key);
        if(r<0)return 0;
        if(!r)tracks[1].count=0;
        else if(c->ms<ui.base)skipAudio=(U)((Offset)(ui.base-c->ms)*video.hz/1000);
        else if(c->ms>ui.base){
            /* Pad delayed audio tracks with silence, in small batches. */
            Offset count=(Offset)(c->ms-ui.base)*video.hz/1000;
            if(count>0xffffffffu)return 0;
            silence=(U)count;
        }
    }
    return 1;
}
static int mkvPacket(U audioStream){
    Cursor *c=cursors+audioStream;
    if(c->part==c->parts){
        U key,id=audioStream?soundtracks[audioIndex].id:picture.id;
        int r=block(c,id,audioStream,&key);
        if(r<=0)return r;
    }
    U n=c->sizes[c->part++];
    if(!readAt(c->data,frame,n) || !ff_send(audioStream,frame,n,c->ms))return -1;
    c->data+=n;
    if(!audioStream && ui.landing && ui.base){
        /* Look ahead during seek so a target in the final frame's display
           interval still lands on a picture, including delayed B pictures. */
        if(c->ms>maxVideoTime)maxVideoTime=c->ms;
        U key;
        int r=block(c,picture.id,0,&key);
        if(r<0)return -1;
        lastPacket=!r;
    }
    return 1;
}
