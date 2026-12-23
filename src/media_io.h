/* Keep small, adjacent demuxer reads together. Large video packets bypass
   the cache. Both stream cursors share the two most recent 32 KiB windows. */
typedef unsigned long long Offset;
static Offset fileBytes;
static U seek(Offset offset){
    U high=(U)(offset>>32),lo=(U)offset;
    if(lo==~0u)((void(*)(U))imports[58])(0);
    return SetFilePointer(file,lo,&high,0)==lo && high==(U)(offset>>32) &&
           (lo!=~0u || !GetLastError());
}
#define WINDOW_BYTES 32768
typedef struct {Offset at;U used;B data[WINDOW_BYTES];} Window;
static Window cache[2];
static U recent;
static const B *windowAt(Offset at,U need){
    if(need>WINDOW_BYTES || at>fileBytes || need>fileBytes-at)return 0;
    for(U i=0;i<2;i++){
        U index=recent^i;
        Window *w=cache+index;
        if(at>=w->at && need<=w->used && at-w->at<=w->used-need){
            recent=index;
            return w->data+(U)(at-w->at);
        }
    }
    recent^=1;
    Window *w=cache+recent;
    U n=fileBytes-at<WINDOW_BYTES?(U)(fileBytes-at):WINDOW_BYTES;
    w->used=0;
    if(!seek(at) || !readBytes(w->data,n))return 0;
    w->at=at;w->used=n;
    return w->data;
}
static U readAt(Offset at,B *out,U n){
    if(at>fileBytes || n>fileBytes-at)return 0;
    if(n>WINDOW_BYTES)return seek(at) && readBytes(out,n);
    const B *p=windowAt(at,n);
    if(!p)return 0;
    ((void*(*)(void*,const void*,U))imports[29])(out,p,n);
    return 1;
}
static Offset big(const B *p,U n){
    Offset v=0;
    while(n--)v=(v<<8)|*p++;
    return v;
}
