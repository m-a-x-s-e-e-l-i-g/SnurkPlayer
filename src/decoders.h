#pragma once
/* Each MaxVideo process plays one file. No external plug-in discovery. */
typedef unsigned char Byte;
int video_mpeg1(Byte *packet,unsigned size,unsigned width,unsigned height,Byte **pixels);
void mpeg_bgr(Byte *last_row,int stride);
int audio_mpeg(const Byte *packet,unsigned size,unsigned tag,unsigned rate,unsigned channels,short *out);
void reset_avi(void);
