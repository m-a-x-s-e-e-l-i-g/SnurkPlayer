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
int ff_audio(short *out,U rate,U channels){
    AVFrame *f=decoded[1];
    int status=avcodec_receive_frame(ctx[1],f);
    if(status==AVERROR(EAGAIN) || status==AVERROR_EOF)return 0;
    if(status<0 || f->sample_rate!=(int)rate || f->ch_layout.nb_channels!=(int)channels ||
       f->nb_samples<=0 || f->nb_samples>16384)return -1;
    int planar=f->format==AV_SAMPLE_FMT_S32P || f->format==AV_SAMPLE_FMT_S16P;
    int wide=f->format==AV_SAMPLE_FMT_S32P || f->format==AV_SAMPLE_FMT_S32;
    if(!wide && f->format!=AV_SAMPLE_FMT_S16P && f->format!=AV_SAMPLE_FMT_S16)return -1;
    for(int i=0;i<f->nb_samples;i++){
        for(U c=0;c<channels;c++){
            B *p=f->data[planar?c:0];
            U n=planar?(U)i:i*channels+c;
            *out++=wide?((int*)p)[n]>>16:((short*)p)[n];
        }
    }
    return f->nb_samples;
}
