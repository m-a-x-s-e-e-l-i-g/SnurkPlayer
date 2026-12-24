/* One best-effort report after releasing playback resources, only on
   diagnostic drives with an existing MAXmade logs directory. No media paths. */
static struct {
    U tick,device,openError,writeError,buffers,bytes,peak,position,clockReads;
    U decoded,displayed,preview,dib,partial,scaled,convertMs,drawMs,decodeMs,audioMs;
    unsigned long long savedPixels;
} stats;
static char *metricNumber(char *p,unsigned long long x){
    if(x>=10)p=metricNumber(p,x/10);
    *p++='0'+x%10;
    return p;
}
static void reportPlayback(U ok){
    if(!stats.decoded && !stats.openError && !stats.buffers && !stats.writeError)return;
    W name[]=L"\\MD\\MAXmade\\logs\\snurk-00000000.txt";
    U now=GetTickCount();
    for(U n=0;n<8;n++)name[sizeof(name)/sizeof(W)-6-n]="0123456789abcdef"[(now>>(4*n))&15];
    U f=CreateFileW(name,0x40000000,1,0,1,0x80,0);
    if(f==~0u)return;
    char data[768],*p=data;
#define METRIC(key,value) do{ const char *q=key "="; while(*q)*p++=*q++; p=metricNumber(p,value); *p++='\r';*p++='\n'; }while(0)
    METRIC("success",ok);METRIC("elapsed_ms",now-stats.tick);
    METRIC("width",video.width);METRIC("height",video.height);
    METRIC("hz",video.hz);METRIC("channels",video.channels);
    METRIC("device",stats.device);METRIC("device0_error",stats.openError);
    METRIC("write_error",stats.writeError);METRIC("buffers",stats.buffers);
    METRIC("pcm_bytes",stats.bytes);METRIC("sample_peak",stats.peak);
    METRIC("position_ms",stats.position);METRIC("clock_reads",stats.clockReads);
    METRIC("decoded",stats.decoded);METRIC("displayed",stats.displayed);
    METRIC("preview",stats.preview);METRIC("dib",stats.dib);
    METRIC("scaled",stats.scaled);
    METRIC("partial",stats.partial);METRIC("saved_pixels",stats.savedPixels);
    METRIC("video_decode_ms",stats.decodeMs);METRIC("audio_work_ms",stats.audioMs);
    METRIC("convert_ms",stats.convertMs);METRIC("draw_ms",stats.drawMs);
#undef METRIC
    U n;
    WriteFile(f,data,(U)(p-data),&n,0);
    CloseHandle(f);
}
