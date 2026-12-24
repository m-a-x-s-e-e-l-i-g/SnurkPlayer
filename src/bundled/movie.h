/* Local bench build. Read sample tables from the bounded moov already in RAM.
   One video track, selectable audio tracks and one local mdat. */
typedef long long Ticks;
int ff_open(U,const char*,const B*,U);
int ff_send(U,B*,U,Ticks);
int ff_video(Ticks*,U,U);
void ff_bitmap(B*,U,U);
int ff_audio(short*,U,U);
void ff_close(void);
void ff_pressure(U);
typedef struct {
    Box track,media,table,entry;
    U type,count,sample,chunks,chunk,run,runs,left,unit,stride;
    Offset pos;
    const B *sizes,*offsets,*map;
} Track;
static Track tracks[2],choices[MAX_AUDIO];
static Offset mediaStart,mediaEnd;
static U multipleMedia,skipAudio;
static U srcWidth,srcHeight,scale,duration;
typedef struct {const B *p; U left,value;} Timing;
static Timing decodeTime,composition;
static U signedOffsets;
static Ticks dts;
static B *bitmap;
static void rememberTrack(U i,Box track,Box media,Box table,U type,Box entry){
    Track *t=&tracks[i];
    t->track=track;t->media=media;t->table=table;t->type=type;t->entry=entry;
}
static U rows(Box parent,U tag,U stride,const B **p,U *count){
    Box b;
    if(!child(parent,tag,&b) || b.size<8 || be32(b.p))return 0;
    *count=be32(b.p+4);*p=b.p+8;
    return *count && *count<=(b.size-8)/stride;
}
static U indexTrack(Track *t){
    t->sample=t->chunk=t->run=t->left=t->pos=0;
    Box b;
    if(!child(t->table,ID('s','t','s','z'),&b) || b.size<12 || be32(b.p))return 0;
    t->count=be32(b.p+8);t->unit=be32(b.p+4);t->sizes=b.p+12;
    if(!t->count || t->count>1000000 || (!t->unit && t->count>(b.size-12)/4))return 0;
    if(rows(t->table,ID('s','t','c','o'),4,&t->offsets,&t->chunks))t->stride=4;
    else if(rows(t->table,ID('c','o','6','4'),8,&t->offsets,&t->chunks))t->stride=8;
    else return 0;
    if(!rows(t->table,ID('s','t','s','c'),12,&t->map,&t->runs))return 0;
    U total=0;
    for(U i=0;i<t->runs;i++){
        const B *r=t->map+i*12;
        U first=be32(r),next=i+1<t->runs?be32(r+12):t->chunks+1,n=be32(r+4);
        if((!i && first!=1) || next<=first || next>t->chunks+1 ||
           be32(r+8)!=1 || !n || n>(t->count-total)/(next-first))return 0;
        total+=n*(next-first);
    }
    return total==t->count;
}
/* Validate the full run lengths before walking the tables in decode order.
   The decoder returns composition timestamps in presentation order. */
static U timing(Timing *t,Box b,U offsets){
    if(b.size<8 || be32(b.p)>(offsets?0x1000000u:0) ||
       (be32(b.p)&0xffffff))return 0;
    if(offsets)signedOffsets=b.p[0];
    U n=be32(b.p+4),samples=0;
    if(!n || n>(b.size-8)/8)return 0;
    t->p=b.p+8;
    Ticks total=0;
    for(U i=0;i<n;i++){
        const B *p=t->p+i*8;
        U count=be32(p),step=be32(p+4);
        if(!count || count>tracks->count-samples)return 0;
        samples+=count;
        if(!offsets){
            if(!step || step>scale*10u)return 0;
            total+=(Ticks)step*count;
        }
    }
    if(samples!=tracks->count)return 0;
    if(!offsets){
        if(total>(Ticks)scale*86400 || total*60<(Ticks)scale*samples)return 0;
        duration=(U)(total*1000/scale);
    }
    return 1;
}
static U advance(Timing *t){
    if(!t->p)return 0;
    if(!t->left){t->left=be32(t->p);t->value=be32(t->p+4);t->p+=8;}
    t->left--;
    return t->value;
}
static U packet(U i){
    Track *t=tracks+i;
    if(t->sample>=t->count)return 0;
    if(!t->left){
        if(t->chunk>=t->chunks)return 0;
        t->pos=big(t->offsets+t->stride*t->chunk++,t->stride);
        if(t->run+1<t->runs && be32(t->map+12*(t->run+1))==t->chunk)t->run++;
        t->left=be32(t->map+12*t->run+4);
    }
    U bytes=t->unit?t->unit:be32(t->sizes+4*t->sample);
    if(!bytes || bytes>FRAME_LIMIT || t->pos<mediaStart || t->pos>=mediaEnd ||
       bytes>mediaEnd-t->pos || !readAt(t->pos,frame,bytes))return 0;
    t->sample++;t->left--;t->pos+=bytes;
    Ticks pts=0;
    if(!i){
        U offset=advance(&composition);
        pts=dts+(signedOffsets?(Ticks)(int)offset:(Ticks)offset);
        dts+=advance(&decodeTime);
    }
    return ff_send(i,frame,bytes,pts);
}
/* Descend into an MPEG-4 Systems descriptor with 1 to 4 length bytes. */
static U descriptor(Box *b,U skip,U tag){
    if(skip>=b->size || b->p[skip++]!=tag)return 0;
    U len=0;
    for(U i=0;i<4 && skip<b->size;i++){
        U c=b->p[skip++];
        len=(len<<7)|(c&127);
        if(!(c&128)){
            if(len>b->size-skip)return 0;
            b->p+=skip;b->size=len;
            return 1;
        }
    }
    return 0;
}
/* ES_Descriptor, DecoderConfigDescriptor and optional DecoderSpecificInfo. */
static U config(Box extra,U *object,Box *specific){
    Box b;
    if(!child(extra,ID('e','s','d','s'),&b) || !descriptor(&b,4,3) ||
       b.size<3 || (b.p[2]&0xe0) || !descriptor(&b,3,4) || b.size<13)return 0;
    *object=b.p[0];
    specific->size=0;specific->p=0;
    if(b.size>13 && b.p[13]==5){
        if(!descriptor(&b,13,5))return 0;
        *specific=b;
    }
    return 1;
}
static U openAudio(Track *t,U probe){
    Box extra={t->entry.p+28,t->entry.size-28},asc,edits,elst;
    if(!indexTrack(t))return 0;
    U object;
    const char *name;
    if(t->type==ID('f','L','a','C')){
        Box b;
        if(!child(extra,ID('d','f','L','a'),&b) || b.size<42 ||
           be32(b.p) || (be32(b.p+4)&0x7fffffffu)!=34)return 0;
        asc.p=b.p+8;asc.size=34;
        U header=be32(asc.p+10);
        video.hz=header>>12;video.channels=1+((header>>9)&7);
        name="flac";
    }else{
        if(!config(extra,&object,&asc))return 0;
        if(object==0x40 || object==0x67){
            static const U rates[]={96000,88200,64000,48000,44100,32000,24000,22050,16000,12000,11025,8000,7350};
            if(asc.size<2 || asc.p[0]>>3!=2 || (asc.p[1]&7))return 0;
            U freq=((asc.p[0]&7)<<1)|(asc.p[1]>>7);
            if(freq>=13)return 0;
            video.hz=rates[freq];video.channels=(asc.p[1]>>3)&15;
            name="aac_fixed";
        }else if(object==0x6b || object==0x69){
            video.hz=be32(t->entry.p+24)>>16;
            video.channels=be32(t->entry.p+16)>>16;
            name="mp3";
        }else return 0;
    }
    if(video.hz<8000 || video.hz>48000 || !video.channels || video.channels>2)return 0;
    if(child(t->track,ID('e','d','t','s'),&edits) &&
       child(edits,ID('e','l','s','t'),&elst)){
        if(elst.size!=20 || be32(elst.p) || be32(elst.p+4)!=1)return 0;
        skipAudio=be32(elst.p+12);
        if(skipAudio>4096)return 0;
    }
    return probe || ff_open(1,name,asc.p,asc.size);
}
static U prepareBitmap(void){
    U size=54+((video.width*3+3)&~3u)*video.height;
    bitmap=((B*(*)(U))imports[32])(size);
    if(!bitmap)return 0;
    for(U i=0;i<54;i++)bitmap[i]=0;
    bitmap[0]='B';bitmap[1]='M';store32(bitmap+2,size);store32(bitmap+10,54);
    store32(bitmap+14,40);store32(bitmap+18,video.width);store32(bitmap+22,video.height);
    bitmap[26]=1;bitmap[28]=24;store32(bitmap+34,size-54);
    return 1;
}
static U fitScreen(void){
    if(!srcWidth || srcWidth>1280 || !srcHeight || srcHeight>720)return 0;
    video.width=srcWidth;video.height=srcHeight;
    if(srcWidth>800 || srcHeight>480){
        if(srcWidth*480>srcHeight*800){
            video.width=800;video.height=(srcHeight*800/srcWidth)&~1u;
        }else{
            video.height=480;video.width=(srcWidth*480/srcHeight)&~1u;
        }
        if(!video.width || !video.height)return 0;
    }
    return 1;
}
static U bundledOpen(void){
    dts=0;skipAudio=0;
    tracks[1]=choices[audioIndex];
    decodeTime=(Timing){0};composition=(Timing){0};
    Track *v=tracks;
    Box mdhd,codec,b;
    if(multipleMedia || !indexTrack(v) ||
       !child(v->media,ID('m','d','h','d'),&mdhd) || mdhd.size<20 || be32(mdhd.p))return 0;
    scale=be32(mdhd.p+12);
    if(!scale || scale>100000000 || !child(v->table,ID('s','t','t','s'),&b) ||
       !timing(&decodeTime,b,0))return 0;
    if(child(v->table,ID('c','t','t','s'),&b) && !timing(&composition,b,1))return 0;
    const B *e=v->entry.p;
    srcWidth=e[24]*256u+e[25];srcHeight=e[26]*256u+e[27];
    if(!fitScreen())return 0;
    Box extra={e+78,v->entry.size-78};
    const char *name="h264";
    if(v->type==ID('m','p','4','v')){
        U object;
        if(!config(extra,&object,&codec))return 0;
        if(object==0x20)name="mpeg4";
        else if(object>=0x60 && object<=0x65)name="mpeg2video";
        else return 0;
    }else if(!child(extra,ID('a','v','c','C'),&codec) || codec.size<7 || codec.p[0]!=1)return 0;
    if(!ff_open(0,name,codec.p,codec.size) || (tracks[1].type && !openAudio(tracks+1,0)))return 0;
    return bitmap || prepareBitmap();
}
static U queued,rem;
static short pcm[16384*2];
static U matroska,silence,lastPacket,maxVideoTime;
static int mkvPacket(U audio);
static U mkvSeek(void);
static U audioUntil(U ms){
    Track *t=tracks+1;
    while(t->sample<t->count && queued<ms){
        if(silence){
            if(!available())return 0;
            U count=silence>2048?2048:silence;
            U bytes=count*video.channels*2;
            ((void*(*)(void*,int,U))imports[31])(audio[slot],0,bytes);
            if(!submit(bytes))return 0;
            silence-=count;
            rem+=count*1000;queued+=rem/video.hz;rem%=video.hz;
            continue;
        }
        if(matroska){
            int r=mkvPacket(1);
            if(r<0)return 0;
            if(!r){t->sample=t->count;break;}
        }else if(!packet(1))return 0;
        int n=ff_audio(pcm,video.hz,video.channels);
        if(n<=0)return 0;
        U first=skipAudio>(U)n?(U)n:skipAudio;
        skipAudio-=first;
        while(first<(U)n){
            if(!available())return 0;
            U count=(U)n-first;
            if(count>2048)count=2048;
            U bytes=count*video.channels*2;
            ((void*(*)(void*,const void*,U))imports[29])(audio[slot],pcm+first*video.channels,bytes);
            if(!submit(bytes))return 0;
            first+=count;
            rem+=count*1000;queued+=rem/video.hz;rem%=video.hz;
        }
    }
    return 1;
}
/* Prefer the sound driver's played samples. Fall back to an anchored timer
   if CE has no position counter, the counter stalls or audio finishes early. */
static U clockLast,clockAnchor,clockValid;
static U playClock(void){
    U last=clockLast,anchor=clockAnchor,havePosition=clockValid;
    U now=GetTickCount()-start;
    if(wave){
        U time[3]={2,0,0};
        if(!waveOutGetPosition(wave,time,sizeof(time))){
            U pos=time[1];
            if(time[0]==4)pos/=video.channels*2;
            if(time[0]==2 || time[0]==4)pos=(U)((Ticks)pos*1000/video.hz);
            else if(time[0]!=1)pos=~0u;
            if(pos<=queued-ui.base && (!havePosition || pos+ui.base>last)){
                stats.clockReads++;stats.position=pos;
                clockLast=last=pos+ui.base;clockAnchor=anchor=now;clockValid=havePosition=1;
            }
        }
        if(havePosition){
            if(now-anchor<250 && (last<queued || tracks[1].sample<tracks[1].count))return last;
            return last+(now-anchor);
        }
    }
    return now+ui.base;
}
/* Seek through sample tables in RAM. No USB reads for skipped MP4 packets.
   Start at a sync sample, then decode reference pictures without presenting. */
static U locate(Track *t,U sample){
    if(sample>=t->count)return 0;
    for(U r=0;r<t->runs;r++){
        const B *row=t->map+r*12;
        U begin=be32(row),end=r+1<t->runs?be32(row+12):t->chunks+1;
        U per=be32(row+4),span=(end-begin)*per;
        if(sample>=span){sample-=span;t->sample+=span;continue;}
        t->run=r;
        t->chunk=begin+sample/per;
        t->pos=big(t->offsets+(t->chunk-1)*t->stride,t->stride);
        t->sample+=sample;
        U inner=sample%per;
        t->left=per-inner;
        for(U j=t->sample-inner;j<t->sample;j++){
            U size=t->unit?t->unit:be32(t->sizes+4*j);
            if(t->pos>mediaEnd || size>mediaEnd-t->pos)return 0;
            t->pos+=size;
        }
        return 1;
    }
    return 0;
}
static U offsetAudio(U ms){
    Track *t=tracks+1;
    if(!t->type)return 1;
    Box mdhd;
    const B *p;
    U rowsCount;
    if(!child(t->media,ID('m','d','h','d'),&mdhd) || mdhd.size<20 || be32(mdhd.p)
       || be32(mdhd.p+12)!=video.hz || !rows(t->table,ID('s','t','t','s'),8,&p,&rowsCount))return 0;
    Ticks desired=(Ticks)ms*video.hz/1000+skipAudio;
    U sample=0;
    /* Include warm-up packets for audio filters and MP3 bit reservoirs. */
    Ticks preroll=desired>16384?desired-16384:0;
    for(U i=0;i<rowsCount;i++,p+=8){
        U n=be32(p),step=be32(p+4);
        if(!n || n>t->count-sample || !step || step>16384)return 0;
        U skip=preroll/step<n?(U)(preroll/step):n;
        sample+=skip;
        desired-=(Ticks)skip*step;
        preroll-=(Ticks)skip*step;
        if(skip<n)break;
    }
    if(sample==t->count){t->sample=sample;return 1;}
    skipAudio=(U)desired;
    return locate(t,sample);
}
static U offsetVideo(U ms,Ticks *origin){
    Track *v=tracks;
    Timing ct=composition;
    U off=advance(&ct);
    *origin=signedOffsets?(int)off:(Ticks)off;
    Ticks goal=(Ticks)ms*scale/1000,at=0;
    U sample=0;
    for(const B *p=decodeTime.p;sample<v->count;p+=8){
        U count=be32(p),step=be32(p+4);
        Ticks n=(goal-at)/step;
        if(n<count){sample+=(U)n;break;}
        sample+=count;at+=(Ticks)count*step;
    }
    if(sample==v->count)sample--;
    Box sync;
    if(child(v->table,ID('s','t','s','s'),&sync)){
        if(sync.size<8 || be32(sync.p))return 0;
        U n=be32(sync.p+4),prev=0;
        if(!n || n>(sync.size-8)/4)return 0;
        for(U j=0;j<n;j++){
            U key=be32(sync.p+8+j*4);
            if(key<=prev || key>v->count)return 0;
            if(key>sample+1)break;
            prev=key;
        }
        sample=prev?prev-1:0;
    }else sample=0;
    Timing *tables[]={&decodeTime,&composition};
    for(U i=0;i<2;i++){
        Timing *t=tables[i];
        if(!t->p)continue;
        U remaining=sample;
        while(remaining){
            U count=be32(t->p);
            U used=count<remaining?count:remaining;
            t->value=be32(t->p+4);t->left=count-used;t->p+=8;
            if(!i)dts+=(Ticks)used*t->value;
            remaining-=used;
        }
    }
    return locate(v,sample) && offsetAudio(ms);
}
static U bundledPlay(void){
    U shown=0,previous=0,rendered=0;
    Ticks origin=0;
    queued=ui.base;rem=clockLast=clockAnchor=clockValid=0;
    if(matroska){if(!mkvSeek())return 0;}
    else if(ui.base && !offsetVideo(ui.base,&origin))return 0;
    U initial=tracks[0].sample,presented=0;
    U draining=0,lastLate=0,busy=0,strikes=0;
    for(U i=initial;!draining;i++){
        if(!active())return 1;
        U decodeStart=GetTickCount();
        int r=matroska?mkvPacket(0):i==tracks[0].count?0:packet(0)?1:-1;
        if(r<0)return 0;
        draining=!r;
        if(draining && !ff_send(0,0,0,0))return 0;
        for(;;){
            Ticks pts;
            int got=ff_video(&pts,srcWidth,srcHeight);
            stats.decodeMs+=GetTickCount()-decodeStart;
            if(got<0)return 0;
            if(!got)break;
            stats.decoded++;decodeStart=GetTickCount();
            if(!matroska && !shown && !ui.base)origin=pts;
            if(pts<origin || pts-origin>(Ticks)scale*86400)return 0;
            U ms=(U)((pts-origin)*1000/scale);
            if(ms<previous)return 0;
            U interval=ms-previous;
            previous=ms;shown++;
            if(ms<ui.base && (matroska?(!lastPacket || ms<maxVideoTime):initial+shown<tracks[0].count))continue;
            if(!presented)start=GetTickCount();
            U audioStart=GetTickCount();
            if(!audioUntil(ms+(busy?320:160)))return 0;
            stats.audioMs+=GetTickCount()-audioStart;
            decodeStart=GetTickCount();
            U grace=interval>100?100:interval<32?32:interval;
            if(presented){
                U late=playClock()>ms+grace;
                if(late){
                    if(strikes && ms-lastLate<=500 && !busy){busy=1;ff_pressure(1);}
                    lastLate=ms;strikes=1;
                }else if(busy && ms-lastLate>=1500){
                    busy=0;strikes=0;ff_pressure(0);
                }
                /* Never let sustained stalls suppress every remaining
                   picture. Preserve the regular frame-rate cap. */
                if((late && ms-rendered<250) || ms-rendered<32)continue;
            }
            /* Keep full screen output. Under sustained pressure reduce
               conversion bandwidth for even, unscaled 4:2:0 pictures. */
            surface.preview=busy && surface.bits && video.width>=320 && video.height>=180 &&
                !((video.width|video.height)&1) && video.width==srcWidth && video.height==srcHeight;
            U convertStart=GetTickCount();
            convertFrame(bitmap);
            stats.convertMs+=GetTickCount()-convertStart;
            while(!(ui.paused && ui.landing) && playClock()<ms){
                if(!active())return 1;
                Sleep(3);
            }
            ui.pos=ms;presented=1;
            U drawStart=GetTickCount();
            if(!draw(bitmap,le32(bitmap+2)))return 0;
            stats.drawMs+=GetTickCount()-drawStart;
            stats.displayed++;rendered=ms;decodeStart=GetTickCount();
        }
    }
    if(!audioUntil(duration))return 0;
    while(playClock()<duration && active())Sleep(4);
    return presented && (matroska || initial+shown==tracks[0].count);
}
