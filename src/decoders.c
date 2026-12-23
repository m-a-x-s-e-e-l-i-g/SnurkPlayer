/* MAXmade MPEG decoder adapters, GPL-3.0. Upstream files are unmodified.
   Only the integer picture decoder from PL_MPEG and fixed-point libmad are linked. */
#include <stddef.h>
#include <string.h>
#include "decoders.h"
#define PLM_NO_STDIO
#define PL_MPEG_IMPLEMENTATION
#include "pl_mpeg.h"
#include "frame.h"
#include "synth.h"

extern unsigned volatile imports[];
void *memcpy(void *dst,const void *src,size_t n){
    return ((void *(*)(void *,const void *,size_t))imports[29])(dst,src,n);
}
void *memmove(void *dst,const void *src,size_t n){
    return ((void *(*)(void *,const void *,size_t))imports[30])(dst,src,n);
}
void *memset(void *dst,int c,size_t n){
    return ((void *(*)(void *,int,size_t))imports[31])(dst,c,n);
}
void *malloc(size_t n){return ((void *(*)(size_t))imports[32])(n);}
void *calloc(size_t n,size_t size){
    if(!size || n>0x7fffffffu/size)return NULL;
    void *p=malloc(n*size);
    return p?memset(p,0,n*size):NULL;
}

/* AVI supplies the clock. Use only default MPEG-1 matrices and one I/P
   picture per packet. Do not silently interpret MPEG-2 or B pictures as P. */
static plm_video_t decoder;
static plm_buffer_t bits;
static Byte *rgb;
static int init_sequence(unsigned w,unsigned h){
    if(!w || w>800 || !h || h>480 || ((w|h)&1))return 0;
    decoder.width=w;decoder.height=h;
    decoder.mb_width=(w+15)/16;decoder.mb_height=(h+15)/16;
    decoder.mb_size=decoder.mb_width*decoder.mb_height;
    decoder.luma_width=16*decoder.mb_width;decoder.luma_height=16*decoder.mb_height;
    decoder.chroma_width=8*decoder.mb_width;decoder.chroma_height=8*decoder.mb_height;
    unsigned plane=decoder.mb_size*384;
    Byte *memory=calloc(1,plane*3+54+((w*3+3)&~3u)*h);
    if(!memory)return 0;
    decoder.frames_data=memory;
    rgb=memory+3*plane;
    plm_video_init_frame(&decoder,&decoder.frame_current,memory);
    plm_video_init_frame(&decoder,&decoder.frame_forward,memory+plane);
    plm_video_init_frame(&decoder,&decoder.frame_backward,memory+2*plane);
    memcpy(decoder.intra_quant_matrix,PLM_VIDEO_INTRA_QUANT_MATRIX,64);
    memcpy(decoder.non_intra_quant_matrix,PLM_VIDEO_NON_INTRA_QUANT_MATRIX,64);
    decoder.buffer=&bits;
    return 1;
}
int video_mpeg1(Byte *packet,unsigned size,unsigned width,unsigned height,Byte **pixels){
    int sequence=0;
    unsigned picture=0,kind=0,slices=0;
    for(unsigned i=0;i+3<size;i++){
        if(packet[i] || packet[i+1] || packet[i+2]!=1)continue;
        unsigned code=packet[i+3];
        const Byte *p=packet+i+4;
        if(code==0xb3){
            if(i+12>size || picture || sequence || (p[7]&3) ||
               ((unsigned)p[0]*16+(p[1]>>4))!=width ||
               ((p[1]&15u)*256+p[2])!=height)return 0;
            sequence=1;
        }else if(code==0){
            if(picture || i+8>size)return 0;
            picture=i+4;kind=(p[1]>>3)&7;
            if((kind!=1 && kind!=2) || (kind==2 && (i+9>size || (!(p[3]&3) && !(p[4]&128)))))return 0;
        }else if(code>=1 && code<=0xaf){
            if(!picture || code>(height+15)/16 || i+5>size)return 0;
            slices++;
        }else if(code!=0xb8 && code!=0xb2 && code!=0xb7)return 0;
        i+=3;
    }
    if(!picture || !slices)return 0;
    if(!rgb && (!sequence || kind!=1 || !init_sequence(width,height)))return 0;
    if(width!=(unsigned)decoder.width || height!=(unsigned)decoder.height)return 0;
    /* AVI chunks end at the last slice. PL_MPEG peeks 23 bits ahead to
       detect a following start code, even when only a few coded bits remain. */
    packet[size]=packet[size+1]=0;packet[size+2]=1;packet[size+3]=0xb7;packet[size+4]=0;
    bits.bytes=packet;bits.length=bits.capacity=bits.total_size=size+5;
    bits.bit_index=picture*8;bits.has_ended=0;bits.mode=PLM_BUFFER_MODE_FIXED_MEM;
    decoder.macroblock_address=-1;
    plm_video_decode_picture(&decoder);
    if(decoder.macroblock_address!=decoder.mb_size-1)return 0;
    *pixels=rgb;
    return 1;
}
void mpeg_bgr(Byte *last_row,int stride){
    plm_frame_to_bgr(&decoder.frame_backward,last_row,-stride);
}

/* The caller provides one complete MPEG audio frame plus 8 bytes of
   lookahead, including the next frame's side information for the reservoir. */
static struct mad_stream stream;
static struct mad_frame compressed;
static struct mad_synth synth;
static int ready;
int audio_mpeg(const Byte *packet,unsigned size,unsigned tag,unsigned rate,unsigned channels,short *out){
    if(size<4 || packet[0]!=255 || (packet[1]&0xfe)!=(tag==0x55?0xfa:0xfc) ||
       !(packet[2]&0xf0) || (packet[2]&0xf0)==0xf0)return 0;
    if(!ready){
        mad_stream_init(&stream);
        mad_frame_init(&compressed);
        mad_synth_init(&synth);
        ready=1;
    }
    mad_stream_buffer(&stream,packet,size+MAD_BUFFER_GUARD);
    if(mad_frame_decode(&compressed,&stream) || stream.next_frame!=packet+size ||
       compressed.header.samplerate!=rate || MAD_NCHANNELS(&compressed.header)!=channels)return 0;
    mad_synth_frame(&synth,&compressed);
    if(synth.pcm.length!=1152)return 0;
    for(unsigned i=0;i<1152;i++){
        for(unsigned c=0;c<channels;c++){
            int n=synth.pcm.samples[c][i]>>13;
            *out++=n>32767?32767:n< -32768?-32768:n;
        }
    }
    return 1;
}

void reset_avi(void){
    if(rgb){
        ((void (*)(void *))imports[33])(decoder.frames_data);
        memset(&decoder,0,sizeof(decoder));
        memset(&bits,0,sizeof(bits));
        rgb=NULL;
    }
    if(ready){
        mad_stream_finish(&stream);
        mad_frame_finish(&compressed);
        ready=0;
    }
}
