/* GPL-3.0. Only this translation unit depends on FFmpeg headers. */
#include "libavcodec/avcodec.h"
#include "libavutil/mem.h"
#include <string.h>

typedef unsigned char B;
typedef unsigned U;
static AVCodecContext *ctx[2];
static AVFrame *decoded[2];
static AVPacket *packet;

int ff_open(U audio,const char *name,const B *extra,U len){
    const AVCodec *codec=avcodec_find_decoder_by_name(name);
    if(!codec || len>65536)return 0;
    av_max_alloc(8*1024*1024);
    if(!packet)packet=av_packet_alloc();
    decoded[audio]=av_frame_alloc();
    AVCodecContext *c=ctx[audio]=avcodec_alloc_context3(codec);
    if(!c || !decoded[audio] || !packet)return 0;
    c->thread_count=1;
    c->thread_type=0;
    c->max_pixels=1280*736;
    c->max_samples=32768;
    if(len){
        c->extradata=av_mallocz(len+AV_INPUT_BUFFER_PADDING_SIZE);
        if(!c->extradata)return 0;
        memcpy(c->extradata,extra,len);
        c->extradata_size=len;
    }
    return avcodec_open2(c,codec,NULL)>=0;
}
/* Short overload intervals only. Continue decoding every reference
   picture and keep filtering keyframes to limit visible drift. */
void ff_pressure(U busy){
    if(ctx[0]->codec_id==AV_CODEC_ID_H264)
        ctx[0]->skip_loop_filter=busy?AVDISCARD_NONKEY:AVDISCARD_DEFAULT;
}
void ff_close(void){
    for(int i=0;i<2;i++){
        av_frame_free(&decoded[i]);
        avcodec_free_context(&ctx[i]);
    }
    av_packet_free(&packet);
}
int ff_send(U audio,B *data,U size,long long pts){
    if(!size)return avcodec_send_packet(ctx[audio],NULL)>=0;
    memset(data+size,0,AV_INPUT_BUFFER_PADDING_SIZE);
    packet->data=data;packet->size=size;packet->pts=pts;
    int status=avcodec_send_packet(ctx[audio],packet);
    av_packet_unref(packet);
    return status>=0;
}
int ff_video(long long *pts,U width,U height){
    AVFrame *f=decoded[0];
    int status=avcodec_receive_frame(ctx[0],f);
    if(status==AVERROR(EAGAIN) || status==AVERROR_EOF)return 0;
    if(status<0 || (f->format!=AV_PIX_FMT_YUV420P && f->format!=AV_PIX_FMT_YUVJ420P) ||
       f->width!=(int)width || f->height!=(int)height || f->decode_error_flags ||
       f->pts==AV_NOPTS_VALUE)return -1;
    *pts=f->pts;
    return 1;
}
/* Convert only frames selected for presentation. Reuse 4:2:0 chroma for
   each output pair. Sampling at display resolution avoids a full HD bitmap. */
static B clip(int v){return v<0?0:v>255?255:v;}
void ff_bitmap(B *out,U width,U height){
    AVFrame *f=decoded[0];
    U pitch=(width*3+3)&~3u;
    int full=f->color_range==AVCOL_RANGE_JPEG || f->format==AV_PIX_FMT_YUVJ420P;
    int hd=f->colorspace==AVCOL_SPC_BT709;
    int gain=full?256:298, bias=full?128:128-16*298;
    int kr=hd?(full?403:459):(full?359:409);
    int kb=hd?(full?475:541):(full?454:516);
    int gu=hd?(full?48:55):(full?88:100);
    int gv=hd?(full?120:136):(full?183:208);
    U dx=((U)f->width<<16)/width,dy=((U)f->height<<16)/height;
    for(U y=0;y<height;y++){
        B *dst=out+pitch*(height-y-1);
        U row=(dy/2+dy*y)>>16;
        const B *luma=f->data[0]+row*f->linesize[0];
        const B *cb=f->data[1]+(row/2)*f->linesize[1];
        const B *cr=f->data[2]+(row/2)*f->linesize[2];
        U pos=dx/2;
        for(U x=0;x<width;x+=2){
            U c=pos>>17;
            int u=cb[c]-128,v=cr[c]-128;
            int blue=bias+kb*u,green=bias-gu*u-gv*v,red=bias+kr*v;
            int l=gain*luma[pos>>16];pos+=dx;
            *dst++=clip((l+blue)>>8);
            *dst++=clip((l+green)>>8);
            *dst++=clip((l+red)>>8);
            if(x+1<width){
                l=gain*luma[pos>>16];pos+=dx;
                *dst++=clip((l+blue)>>8);
                *dst++=clip((l+green)>>8);
                *dst++=clip((l+red)>>8);
            }
        }
    }
}
/* RGB565 for the reusable CE DIB. One chroma lookup per 2x2 luma block
   at source resolution. The three shifted tables fold saturation and packing
   into a load each. The widest supported range is -289..546. */
static unsigned short r565[1024],g565[1024],b565[1024];
static int lum[256],bu[256],gu[256],gv[256],rv[256];
static unsigned matrix;
static void tables565(AVFrame *f){
    int full=f->color_range==AVCOL_RANGE_JPEG || f->format==AV_PIX_FMT_YUVJ420P;
    int hd=f->colorspace==AVCOL_SPC_BT709;
    unsigned kind=1+full+2*hd;
    if(matrix==kind)return;
    if(!matrix){
        for(int i=0;i<1024;i++){
            int v=clip(i-384);
            r565[i]=(v>>3)<<11;
            g565[i]=(v>>2)<<5;
            b565[i]=v>>3;
        }
    }
    for(int i=0;i<256;i++){
        int c=i-128;
        lum[i]=((full?i*256:(i-16)*298)+128)>>8;
        rv[i]=384+((c*(hd?(full?403:459):(full?359:409)))>>8);
        bu[i]=384+((c*(hd?(full?475:541):(full?454:516)))>>8);
        gu[i]=-c*(hd?(full?48:55):(full?88:100));
        gv[i]=-c*(hd?(full?120:136):(full?183:208));
    }
    matrix=kind;
}
static inline U pixel565(U y,const unsigned short *r,const unsigned short *g,
                        const unsigned short *b){
    int i=lum[y];
    return r[i]|g[i]|b[i];
}
/* Under load, average the four luma samples that share a chroma
   pair. The existing DIB stays allocated at its full pitch. */
void ff_preview565(void *out,U width,U height,U rows){
    AVFrame *f=decoded[0];
    tables565(f);
    for(U y=0;y<rows;y+=2){
        unsigned short *dst=(unsigned short*)out+width*(height-1-y/2);
        const B *a=f->data[0]+y*f->linesize[0],*d=a+f->linesize[0];
        const B *cb=f->data[1]+(y/2)*f->linesize[1];
        const B *cr=f->data[2]+(y/2)*f->linesize[2];
        for(U x=0;x<width/2;x++,a+=2,d+=2){
            U l=(a[0]+a[1]+d[0]+d[1]+2)>>2;
            int u=cb[x],v=cr[x];
            dst[x]=pixel565(l,r565+rv[v],g565+384+((gu[u]+gv[v])>>8),b565+bu[u]);
        }
    }
}
/* Compare aligned 16x2 strips, including both chroma planes. The
   regular BMP fallback buffer is idle while the DIB is in use. Its
   pixel space is more than twice the size needed for this snapshot.
   The cache describes presented pictures, not reference or skipped ones. */
typedef unsigned Word __attribute__((may_alias));
static inline int sameStrip(const Word *old,const Word *a,const Word *b,
                            const Word *u,const Word *v){
    return !( (old[0]^a[0]) | (old[1]^a[1]) | (old[2]^a[2]) | (old[3]^a[3])
            | (old[4]^b[0]) | (old[5]^b[1]) | (old[6]^b[2]) | (old[7]^b[3])
            | (old[8]^u[0]) | (old[9]^u[1]) | (old[10]^v[0]) | (old[11]^v[1]) );
}
static inline void saveStrip(Word *old,const Word *a,const Word *b,
                             const Word *u,const Word *v){
    old[0]=a[0];old[1]=a[1];old[2]=a[2];old[3]=a[3];
    old[4]=b[0];old[5]=b[1];old[6]=b[2];old[7]=b[3];
    old[8]=u[0];old[9]=u[1];old[10]=v[0];old[11]=v[1];
}
static inline __attribute__((always_inline)) void pair565(U *dst,U pitch,const B *a,const B *d,int u,int v){
    const unsigned short *r=r565+rv[v],*b=b565+bu[u];
    const unsigned short *g=g565+384+((gu[u]+gv[v])>>8);
    if(a[0]==a[1] && d[0]==d[1] && a[0]==d[0]){
        U z=pixel565(a[0],r,g,b);
        *dst=*(dst-pitch)=z|(z<<16);
        return;
    }
    *dst=pixel565(a[0],r,g,b)|(pixel565(a[1],r,g,b)<<16);
    *(dst-pitch)=pixel565(d[0],r,g,b)|(pixel565(d[1],r,g,b)<<16);
}
/* Returns zero when the usual scaler is required. Otherwise returns
   one plus the number of changed strips. Bounds use source coordinates. */
U ff_update565(void *out,U width,U height,U rows,void *snapshot,U previous,U *box,U preview){
    AVFrame *f=decoded[0];
    if((width&15) || (height&1) || (rows&1) || width!=(U)f->width || height!=(U)f->height ||
       (((U)snapshot|(U)f->data[0]|(U)f->data[1]|(U)f->data[2]|
           f->linesize[0]|f->linesize[1]|f->linesize[2])&3))return 0;
    U oldMatrix=matrix;
    tables565(f);
    if(matrix!=oldMatrix)previous=0;
    U left=width,right=0,top=rows,bottom=0,pitch=width/2,changed=0;
    Word *old=snapshot;
    for(U y=0;y<rows;y+=2){
        U *dst=(U*)out+pitch*(height-y-1);
        const B *a=f->data[0]+y*f->linesize[0],*d=a+f->linesize[0];
        const B *cb=f->data[1]+(y/2)*f->linesize[1];
        const B *cr=f->data[2]+(y/2)*f->linesize[2];
        for(U x=0;x<width;x+=16,old+=12){
            const Word *p=(const Word*)(a+x),*q=(const Word*)(d+x);
            const Word *u=(const Word*)(cb+x/2),*v=(const Word*)(cr+x/2);
            if(y<previous && sameStrip(old,p,q,u,v))continue;
            saveStrip(old,p,q,u,v);
            changed++;
            if(x<left)left=x;
            if(x+16>right)right=x+16;
            if(y<top)top=y;
            bottom=y+2;
            if(preview){
                unsigned short *line=(unsigned short*)out+width*(height-1-y/2);
                for(U j=x;j<x+16;j+=2){
                    U l=(a[j]+a[j+1]+d[j]+d[j+1]+2)>>2;
                    int u=cb[j/2],v=cr[j/2];
                    line[j/2]=pixel565(l,r565+rv[v],g565+384+((gu[u]+gv[v])>>8),b565+bu[u]);
                }
            }else{
                for(U j=x;j<x+16;j+=2)pair565(dst+j/2,pitch,a+j,d+j,cb[j/2],cr[j/2]);
            }
        }
    }
    box[0]=left;box[1]=top;box[2]=right;box[3]=bottom;
    return changed+1;
}
void ff_rgb565(void *out,U width,U height,U rows){
    AVFrame *f=decoded[0];
    tables565(f);
    U pitch=(width+1)/2;
    U dx=((U)f->width<<16)/width,dy=((U)f->height<<16)/height;
    if(dx==65536 && dy==65536 && !(width&1) && !(height&1)){
        for(U y=0;y<rows;y+=2){
            U *dst=(U*)out+pitch*(height-y-1);
            const B *a=f->data[0]+y*f->linesize[0],*d=a+f->linesize[0];
            const B *cb=f->data[1]+(y/2)*f->linesize[1];
            const B *cr=f->data[2]+(y/2)*f->linesize[2];
            for(U x=0;x<pitch;x++,a+=2,d+=2){
                pair565(dst+x,pitch,a,d,cb[x],cr[x]);
            }
        }
        return;
    }
    for(U y=0;y<rows;y++){
        unsigned short *dest=(unsigned short*)out+2*pitch*(height-y-1);
        U row=(dy/2+dy*y)>>16;
        const B *a=f->data[0]+row*f->linesize[0];
        const B *cb=f->data[1]+(row/2)*f->linesize[1];
        const B *cr=f->data[2]+(row/2)*f->linesize[2];
        U pos=dx/2;
        for(U x=0;x<width;x++,pos+=dx){
            int u=cb[pos>>17],v=cr[pos>>17];
            dest[x]=pixel565(a[pos>>16],r565+rv[v],g565+384+((gu[u]+gv[v])>>8),b565+bu[u]);
        }
    }
}
int ff_audio(short *out,U rate,U channels){
    AVFrame *f=decoded[1];
    int status=avcodec_receive_frame(ctx[1],f);
    if(status==AVERROR(EAGAIN) || status==AVERROR_EOF)return 0;
    if(status<0 || f->sample_rate!=(int)rate || f->ch_layout.nb_channels!=(int)channels ||
       f->nb_samples<=0 || f->nb_samples>16384)return -1;
    int planar=f->format==AV_SAMPLE_FMT_S32P || f->format==AV_SAMPLE_FMT_S16P;
    int wide=f->format==AV_SAMPLE_FMT_S32P || f->format==AV_SAMPLE_FMT_S32;
    if(!wide && f->format!=AV_SAMPLE_FMT_S16P && f->format!=AV_SAMPLE_FMT_S16)return -1;
    if(planar && channels==2){
        const int *a=(const int*)f->data[0],*b=(const int*)f->data[1];
        const short *x=(const short*)f->data[0],*y=(const short*)f->data[1];
        if(wide){
            for(int i=0;i<f->nb_samples;i++){out[2*i]=a[i]>>16;out[2*i+1]=b[i]>>16;}
        }else{
            for(int i=0;i<f->nb_samples;i++){out[2*i]=x[i];out[2*i+1]=y[i];}
        }
        return f->nb_samples;
    }
    for(int i=0;i<f->nb_samples;i++){
        for(U c=0;c<channels;c++){
            B *p=f->data[planar?c:0];
            U n=planar?(U)i:i*channels+c;
            *out++=wide?((int*)p)[n]>>16:((short*)p)[n];
        }
    }
    return f->nb_samples;
}
